#!/usr/bin/env python3
"""Boot victorios in QEMU with OVMF (interactive shell by default, or --self-test)."""

from __future__ import annotations

import argparse
import io
import os
import pathlib
import posixpath
import re
import shutil
import subprocess
import sys
import tarfile
from typing import IO

_VFIO_BDF_RE = re.compile(r"^(?:[0-9a-fA-F]{4}:)?[0-9a-fA-F]{2}:[0-9a-fA-F]{2}\.[0-7]$")

def _resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora, Debian, local, or Homebrew OVMF firmware pair."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    candidates = (
        (pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"), pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")),
        (pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
        (
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_CODE.fd",
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_VARS.fd",
        ),
        (pathlib.Path("/opt/homebrew/share/qemu/edk2-x86_64-code.fd"), pathlib.Path("/opt/homebrew/share/qemu/edk2-i386-vars.fd")),
    )
    for code_path, vars_path in candidates:
        if code_path.exists() and vars_path.exists():
            return code_path, vars_path
    return candidates[0]


OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()
QEMU_SUCCESS_EXIT = (0x10 << 1) | 1


def _extract_safe_tar_member(
    archive: tarfile.TarFile,
    member: tarfile.TarInfo,
) -> IO[bytes] | None:
    """Return a file handle for a regular member inside the archive root."""
    if not member.isfile():
        return None
    root = pathlib.PurePosixPath("/ramdisk")
    norm = pathlib.PurePosixPath(posixpath.normpath(f"/ramdisk/{member.name}"))
    if not norm.is_relative_to(root):
        raise ValueError(f"Unsafe tar member path: {member.name!r}")
    return archive.extractfile(member)


def patch_ramdisk(
    src_tar: pathlib.Path,
    dst_tar: pathlib.Path,
    interactive: bool,
    skip_selftests: bool,
    shell: str = "sh",
) -> None:
    """Repack the ramdisk with interactive shell and selftest control markers."""
    exec_line = b"exec /usr/bin/vsh\n" if shell == "vsh" else b"exec /bin/sh -i\n"
    init_script = (
        b"export PATH=/bin:/usr/bin:/usr/local/bin\n"
        b"export HOME=/root\n"
        b"export TERM=vt100\n"
        b"export PS1='victorios# '\n"
        b"echo ''\n"
        b"echo '=== victorios interactive shell (vsh and vtop available in /usr/bin; Ctrl-A X to quit) ==='\n"
        + exec_line
    )
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            norm = member.name.lstrip("./")
            if norm in ("etc/interactive", "etc/skip_selftests"):
                continue
            if interactive and norm == "etc/init.sh":
                continue
            payload = _extract_safe_tar_member(zin, member)
            zout.addfile(member, payload)

        if interactive:
            init_info = tarfile.TarInfo(name="etc/init.sh")
            init_info.size = len(init_script)
            init_info.mode = 0o755
            zout.addfile(init_info, io.BytesIO(init_script))

            marker_info = tarfile.TarInfo(name="etc/interactive")
            marker_info.size = 1
            marker_info.mode = 0o644
            zout.addfile(marker_info, io.BytesIO(b"\n"))

        if skip_selftests:
            skip_info = tarfile.TarInfo(name="etc/skip_selftests")
            skip_info.size = 1
            skip_info.mode = 0o644
            zout.addfile(skip_info, io.BytesIO(b"\n"))

    dst_tar.write_bytes(buf.getvalue())


def add_display_args(parser: argparse.ArgumentParser) -> None:
    """Register graphical window, display backend, and SMP arguments."""
    parser.add_argument(
        "--window",
        action="store_true",
        help="Open a graphical QEMU window (GTK by default) with mirrored stdio serial output",
    )
    parser.add_argument(
        "--display",
        choices=("none", "gtk", "sdl"),
        default="none",
        help="QEMU display backend (default: none for headless serial mode)",
    )
    parser.add_argument(
        "--smp",
        type=int,
        default=1,
        help="Number of virtual CPUs (default: 1)",
    )
    parser.add_argument(
        "--ironduke-img",
        default="",
        help="Attach a raw or GPT Iron Duke disk image on AHCI port 2 (ide.2)",
    )
    parser.add_argument(
        "--ironduke-rootfs",
        default="",
        help="Optional ironduke.cfg file installed to ::/EFI/VICTORIOS/ironduke.cfg on the ESP copy",
    )
    parser.add_argument(
        "--shell",
        choices=("sh", "vsh"),
        default="sh",
        help="Interactive shell launched by default (default: sh; use vsh for the modern shell)",
    )


def append_ironduke_drive(cmd: list[str], args: argparse.Namespace) -> None:
    """Attach an optional Iron Duke disk image on AHCI port 2 (ide.2)."""
    ironduke_img = getattr(args, "ironduke_img", "")
    if ironduke_img and pathlib.Path(ironduke_img).is_file():
        cmd.extend([
            "-drive", f"if=none,id=ironduke0,format=raw,file={ironduke_img}",
            "-device", "ide-hd,drive=ironduke0,bus=ide.2",
        ])


def add_vfio_args(parser: argparse.ArgumentParser) -> None:
    """Register VFIO PCI and primary GPU passthrough arguments."""
    parser.add_argument(
        "--vfio-pci",
        action="append",
        default=[],
        help="Attach a host PCI BDF via VFIO passthrough (for example 05:00.0)",
    )
    parser.add_argument(
        "--vfio-gpu",
        default="",
        help="Attach a primary host GPU BDF for HDMI UEFI GOP output (for example 01:00.0)",
    )
    parser.add_argument(
        "--vfio-gpu-audio",
        default="",
        help="Attach a companion HDMI audio BDF as function 1 on the GPU root port (for example 01:00.1)",
    )
    parser.add_argument(
        "--vfio-gpu-rom",
        default="",
        help="Optional clean UEFI GOP Option ROM file path for --vfio-gpu",
    )


def parse_args(repo_root: pathlib.Path) -> argparse.Namespace:
    """Parse command-line arguments for QEMU boot."""
    parser = argparse.ArgumentParser(description="Boot victorios in QEMU with OVMF.")
    parser.add_argument(
        "--build-dir",
        default=str(repo_root / "build"),
        help="CMake build directory (default: ./build)",
    )
    parser.add_argument(
        "--build",
        action="store_true",
        help="Run `cmake --build` before starting QEMU",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="Run the automated /etc/init.sh self-test image instead of an interactive shell",
    )
    parser.add_argument(
        "--with-selftests",
        action="store_true",
        help="Run all kernel M3-M6 boot self-tests even in interactive mode",
    )
    parser.add_argument(
        "--skip-selftests",
        action="store_true",
        help="Skip kernel M3-M6 boot self-tests even with --self-test",
    )
    parser.add_argument("--memory", default="512M", help="QEMU guest RAM size (default: 512M)")
    parser.add_argument("--cpu", default="Haswell", help="QEMU CPU model (default: Haswell)")
    parser.add_argument(
        "--kvm",
        action="store_true",
        help="Enable hardware KVM acceleration (-enable-kvm -cpu host) when /dev/kvm is accessible",
    )
    add_vfio_args(parser)
    parser.add_argument(
        "--no-e1000",
        action="store_true",
        help="Omit the default emulated e1000 NIC (use when testing a VFIO-attached physical NIC such as Intel I210)",
    )
    add_display_args(parser)
    return parser.parse_args()


def check_kvm_available() -> bool:
    """Verify that /dev/kvm exists and permits read and write access."""
    kvm_dev = pathlib.Path("/dev/kvm")
    if kvm_dev.exists() and os.access(kvm_dev, os.R_OK | os.W_OK):
        return True
    print("--kvm requested, but /dev/kvm is missing or not read/write accessible", file=sys.stderr)
    return False


def prepare_run_images(
    build_dir: pathlib.Path,
    args: argparse.Namespace,
) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path]:
    """Copy runtime firmware and disk images and patch the ramdisk when needed."""
    ovmf_vars = build_dir / "run-qemu-OVMF_VARS.fd"
    esp_run = build_dir / "run-qemu-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_run = build_dir / "run-qemu-disk.img"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(build_dir / "victorios-esp.img", esp_run)
    if disk_src.exists() and not disk_run.exists():
        shutil.copyfile(disk_src, disk_run)

    interactive = not args.self_test
    skip_selftests = args.skip_selftests if args.self_test else (not args.with_selftests)
    if interactive or skip_selftests:
        ramdisk_run = build_dir / "run-qemu-ramdisk.tar"
        patch_ramdisk(
            build_dir / "ramdisk.tar",
            ramdisk_run,
            interactive=interactive,
            skip_selftests=skip_selftests,
            shell=getattr(args, "shell", "sh"),
        )
        subprocess.run(
            ["mcopy", "-o", "-i", str(esp_run), str(ramdisk_run), "::/EFI/VICTORIOS/ramdisk.tar"],
            check=True,
        )
    if args.ironduke_rootfs and pathlib.Path(args.ironduke_rootfs).is_file():
        subprocess.run(
            ["mcopy", "-o", "-i", str(esp_run), args.ironduke_rootfs, "::/EFI/VICTORIOS/ironduke.cfg"],
            check=True,
        )
    return ovmf_vars, esp_run, disk_run


def append_vfio_devices(cmd: list[str], vfio_bdfs: list[str]) -> None:
    """Validate and attach VFIO PCIe passthrough devices behind dedicated root ports."""
    for idx, raw_bdf in enumerate(vfio_bdfs, start=1):
        bdf = raw_bdf.strip()
        if not _VFIO_BDF_RE.fullmatch(bdf):
            raise ValueError(f"Invalid VFIO PCI BDF '{raw_bdf}' (expected BB:DD.F or DDDD:BB:DD.F)")
        port_id = f"vfio_rp{idx}"
        cmd.extend([
            "-device", f"pcie-root-port,id={port_id},chassis={idx},slot={idx}",
            "-device", f"vfio-pci,host={bdf},bus={port_id}",
        ])


def append_vfio_gpu(cmd: list[str], gpu_bdf: str, audio_bdf: str, rom_path: str) -> None:
    """Attach a primary VFIO GPU and optional HDMI audio function on one root port.

    @satisfies VICTORIOS-VTY-005-01
    """
    bdf = gpu_bdf.strip()
    if not _VFIO_BDF_RE.fullmatch(bdf):
        raise ValueError(f"Invalid VFIO GPU PCI BDF '{gpu_bdf}' (expected BB:DD.F or DDDD:BB:DD.F)")
    gpu_opt = f"vfio-pci,host={bdf},bus=vfio_gpu_rp,addr=0x0.0,multifunction=on,rombar=1"
    if rom_path:
        rom_file = pathlib.Path(rom_path)
        if not rom_file.is_file():
            raise FileNotFoundError(f"VFIO GPU Option ROM file not found: {rom_path}")
        gpu_opt = f"{gpu_opt},romfile={rom_file.resolve()}"
    cmd.extend([
        "-device", "pcie-root-port,id=vfio_gpu_rp,chassis=9,slot=9",
        "-device", gpu_opt,
    ])
    if audio_bdf:
        abdf = audio_bdf.strip()
        if not _VFIO_BDF_RE.fullmatch(abdf):
            raise ValueError(f"Invalid VFIO GPU audio PCI BDF '{audio_bdf}' (expected BB:DD.F or DDDD:BB:DD.F)")
        cmd.extend(["-device", f"vfio-pci,host={abdf},bus=vfio_gpu_rp,addr=0x0.1"])


def append_display_flags(cmd: list[str], display: str, vfio_gpu: str) -> None:
    """Append graphics backend flags for headless, windowed, or VFIO GPU boot."""
    if vfio_gpu:
        cmd.extend(["-vga", "none", "-display", "none", "-serial", "stdio"])
    elif display == "none":
        cmd.append("-nographic")
    else:
        cmd.extend(["-vga", "std", "-display", display, "-serial", "stdio"])


def build_qemu_command(
    args: argparse.Namespace,
    ovmf_vars: pathlib.Path,
    esp_run: pathlib.Path,
    disk_run: pathlib.Path,
) -> list[str]:
    """Build the QEMU command-line invocation.

    @satisfies VICTORIOS-VTY-005-01
    """
    cpu_model = "host" if (args.kvm and args.cpu == "Haswell") else args.cpu
    display = "gtk" if (args.window and args.display == "none") else args.display
    vfio_gpu = getattr(args, "vfio_gpu", "")
    has_vfio = bool(args.vfio_pci or vfio_gpu)
    cmd = ["qemu-system-x86_64", "-machine", "q35"]
    if args.kvm:
        cmd.append("-enable-kvm")
    if args.smp > 1:
        cmd.extend(["-smp", str(args.smp)])
    iommu_dev = "intel-iommu,intremap=off,caching-mode=on" if has_vfio else "intel-iommu,intremap=off"
    cmd.extend(["-device", iommu_dev, "-cpu", cpu_model, "-m", args.memory])
    append_display_flags(cmd, display, vfio_gpu)
    cmd.append("-no-reboot")
    if not getattr(args, "no_e1000", False):
        cmd.extend(["-netdev", "user,id=net0", "-device", "e1000,netdev=net0"])
    cmd.extend([
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_run}",
    ])
    if disk_run.exists():
        cmd.extend([
            "-drive", f"if=none,id=disk0,format=raw,file={disk_run}",
            "-device", "ide-hd,drive=disk0,bus=ide.1",
        ])
    append_ironduke_drive(cmd, args)
    append_vfio_devices(cmd, args.vfio_pci)
    if vfio_gpu:
        append_vfio_gpu(cmd, vfio_gpu, getattr(args, "vfio_gpu_audio", ""), getattr(args, "vfio_gpu_rom", ""))
    cmd.extend(["-device", "isa-debug-exit,iobase=0xf4,iosize=0x04"])
    return cmd


def main() -> int:
    """Build if needed, prepare images, and boot victorios in QEMU."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    args = parse_args(repo_root)

    if args.kvm and not check_kvm_available():
        return 1

    build_dir = pathlib.Path(args.build_dir).resolve()
    esp_src = build_dir / "victorios-esp.img"
    ramdisk_src = build_dir / "ramdisk.tar"
    if args.build or not esp_src.exists() or not ramdisk_src.exists():
        print(f"Building victorios in {build_dir}...", flush=True)
        subprocess.run(["cmake", "--build", str(build_dir)], check=True)

    if not OVMF_CODE.exists() or not OVMF_VARS_SRC.exists():
        print("Missing OVMF firmware files (OVMF_CODE / OVMF_VARS)", file=sys.stderr)
        return 1

    ovmf_vars, esp_run, disk_run = prepare_run_images(build_dir, args)
    cmd = build_qemu_command(args, ovmf_vars, esp_run, disk_run)
    proc = subprocess.run(cmd)
    return 0 if proc.returncode in (0, QEMU_SUCCESS_EXIT) else proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
