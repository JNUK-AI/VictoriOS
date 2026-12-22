#!/usr/bin/env python3
"""Boot victorios in QEMU with OVMF (interactive shell by default, or --self-test)."""

from __future__ import annotations

import argparse
import io
import os
import pathlib
import shutil
import subprocess
import sys
import tarfile

OVMF_CODE = pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd")
OVMF_VARS_SRC = pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")
QEMU_SUCCESS_EXIT = (0x10 << 1) | 1


def make_interactive_ramdisk(src_tar: pathlib.Path, dst_tar: pathlib.Path) -> None:
    init_script = (
        b"export PATH=/bin:/usr/bin\n"
        b"export HOME=/root\n"
        b"export TERM=vt100\n"
        b"export PS1='victorios# '\n"
        b"echo ''\n"
        b"echo '=== victorios interactive shell (type exit or Ctrl-A X to quit) ==='\n"
        b"exec /bin/sh -i\n"
    )
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            if member.name.lstrip("./") in ("etc/init.sh", "etc/interactive"):
                continue
            payload = zin.extractfile(member) if member.isfile() else None
            zout.addfile(member, payload)

        init_info = tarfile.TarInfo(name="etc/init.sh")
        init_info.size = len(init_script)
        init_info.mode = 0o755
        zout.addfile(init_info, io.BytesIO(init_script))

        marker_info = tarfile.TarInfo(name="etc/interactive")
        marker_info.size = 1
        marker_info.mode = 0o644
        zout.addfile(marker_info, io.BytesIO(b"\n"))

    dst_tar.write_bytes(buf.getvalue())


def main() -> int:
    repo_root = pathlib.Path(__file__).resolve().parent.parent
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
    parser.add_argument("--memory", default="512M", help="QEMU guest RAM size (default: 512M)")
    parser.add_argument("--cpu", default="Haswell", help="QEMU CPU model (default: Haswell)")
    args = parser.parse_args()

    build_dir = pathlib.Path(args.build_dir).resolve()
    esp_src = build_dir / "victorios-esp.img"
    ramdisk_src = build_dir / "ramdisk.tar"

    if args.build or not esp_src.exists() or not ramdisk_src.exists():
        print(f"Building victorios in {build_dir}...", flush=True)
        subprocess.run(["cmake", "--build", str(build_dir)], check=True)

    if not OVMF_CODE.exists() or not OVMF_VARS_SRC.exists():
        print("Missing OVMF firmware files under /usr/share/edk2/ovmf", file=sys.stderr)
        return 1

    ovmf_vars = build_dir / "run-qemu-OVMF_VARS.fd"
    esp_run = build_dir / "run-qemu-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_run = build_dir / "run-qemu-disk.img"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(esp_src, esp_run)
    if disk_src.exists() and not disk_run.exists():
        shutil.copyfile(disk_src, disk_run)

    if not args.self_test:
        ramdisk_run = build_dir / "run-qemu-ramdisk.tar"
        make_interactive_ramdisk(ramdisk_src, ramdisk_run)
        subprocess.run(
            ["mcopy", "-o", "-i", str(esp_run), str(ramdisk_run), "::/EFI/VICTORIOS/ramdisk.tar"],
            check=True,
        )

    cmd = [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-device",
        "intel-iommu,intremap=off",
        "-cpu",
        args.cpu,
        "-m",
        args.memory,
        "-nographic",
        "-no-reboot",
        "-netdev",
        "user,id=net0",
        "-device",
        "e1000,netdev=net0",
        "-drive",
        f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive",
        f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive",
        f"format=raw,file={esp_run}",
    ]
    if disk_run.exists():
        cmd.extend([
            "-drive",
            f"if=none,id=disk0,format=raw,file={disk_run}",
            "-device",
            "ide-hd,drive=disk0,bus=ide.1",
        ])
    cmd.extend([
        "-device",
        "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ])

    proc = subprocess.run(cmd)
    if proc.returncode in (0, QEMU_SUCCESS_EXIT):
        return 0
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
