#!/usr/bin/env python3
"""Boot VictoriOS under QEMU Q35 with dual Intel igb NICs and verify port selection."""

from __future__ import annotations

import io
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile

from qemu_kvm import apply_kvm_flags, check_kvm_available, parse_qemu_test_args, resolve_ovmf_paths

EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()

REQUIRED_LINES = (
    "[VICTORIOS] PCI i210/igb: OK",
    "[VICTORIOS] PCI AHCI: OK",
    "[VICTORIOS] Blk c610_ahci: OK",
    "[VICTORIOS] Net i210: OK",
    "[VICTORIOS] Net i210 port: 0/2",
    "[VICTORIOS] Net ping 10.0.2.2: OK",
    "[VICTORIOS] Net socket smoke: OK",
    "[VICTORIOS] Ext2 storage smoke: OK",
    "[VICTORIOS] M5 self-test PASS",
    "[VICTORIOS] M6 self-test PASS",
)


def _prepare_images(
    build_dir: pathlib.Path,
    work_dir: pathlib.Path,
) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path] | None:
    """Validate required images and copy isolated writable test artefacts into work_dir."""
    esp_src = build_dir / "victorios-esp.img"
    esp_img = work_dir / "victorios-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_img = work_dir / "test-i210-disk.img"
    ovmf_vars = work_dir / "OVMF_VARS_I210.fd"

    if not esp_src.exists() or not disk_src.exists():
        print("Missing ESP or ext2 disk image in build directory", file=sys.stderr)
        return None
    if not OVMF_CODE.exists() or not OVMF_VARS_SRC.exists():
        print("Missing OVMF firmware files", file=sys.stderr)
        return None

    shutil.copyfile(esp_src, esp_img)
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(disk_src, disk_img)
    return esp_img, disk_img, ovmf_vars


def _build_qemu_cmd(
    esp_img: pathlib.Path,
    disk_img: pathlib.Path,
    ovmf_vars: pathlib.Path,
    use_kvm: bool = False,
    smp_count: int = 1,
) -> list[str]:
    """Assemble the QEMU UEFI Q35 command line with dual Intel igb NICs and AHCI."""
    cmd = [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-device",
        "intel-iommu,intremap=off",
        "-m",
        "256M",
        "-nographic",
        "-no-reboot",
        "-netdev",
        "user,id=net0",
        "-device",
        "pcie-root-port,id=igb_rp1,chassis=1,slot=1",
        "-device",
        "igb,netdev=net0,bus=igb_rp1",
        "-netdev",
        "user,id=net1",
        "-device",
        "pcie-root-port,id=igb_rp2,chassis=2,slot=2",
        "-device",
        "igb,netdev=net1,bus=igb_rp2",
        "-drive",
        f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive",
        f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive",
        f"format=raw,file={esp_img}",
        "-drive",
        f"if=none,id=disk0,format=raw,file={disk_img}",
        "-device",
        "ide-hd,drive=disk0,bus=ide.1",
        "-device",
        "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    if smp_count > 1:
        cmd.extend(["-smp", str(smp_count)])
    return apply_kvm_flags(cmd, use_kvm)


def _run_qemu(cmd: list[str]) -> subprocess.CompletedProcess[str] | None:
    """Execute QEMU and verify the debug-exit status code."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    except subprocess.TimeoutExpired as exc:
        print("QEMU igb/I210 test timed out after 30 s", file=sys.stderr)
        if exc.stdout:
            print(exc.stdout, file=sys.stderr)
        if exc.stderr:
            print(exc.stderr, file=sys.stderr)
        return None

    if proc.returncode != EXPECTED_EXIT:
        print(f"Unexpected QEMU exit code: got {proc.returncode}, expected {EXPECTED_EXIT}", file=sys.stderr)
        print(proc.stdout, file=sys.stderr)
        print(proc.stderr, file=sys.stderr)
        return None
    return proc


def _check_serial(stdout: str, required: tuple[str, ...]) -> bool:
    """Verify all required serial output markers appear."""
    for marker in required:
        if marker not in stdout:
            print(f"Missing serial output marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    return True


def _check_disk(disk_img: pathlib.Path) -> bool:
    """Verify ext2 integrity and persisted file contents after igb/AHCI boot."""
    e2fsck_bin = shutil.which("e2fsck") or "/usr/sbin/e2fsck"
    e2fsck = subprocess.run([e2fsck_bin, "-fn", str(disk_img)], capture_output=True, text=True)
    if e2fsck.returncode != 0:
        print("e2fsck -fn failed on test-i210-disk.img:", file=sys.stderr)
        print(e2fsck.stdout, file=sys.stderr)
        return False
    debugfs_bin = shutil.which("debugfs") or "/usr/sbin/debugfs"
    dbg = subprocess.run([debugfs_bin, "-R", "cat persist.txt", str(disk_img)], capture_output=True, text=True)
    if dbg.returncode != 0 or "victorios-ext2-persist-ok" not in dbg.stdout:
        print("Missing persisted /mnt/persist.txt content in test-i210-disk.img", file=sys.stderr)
        return False
    return True


def _add_tar_entry(archive: tarfile.TarFile, name: str, payload: bytes, mode: int) -> None:
    """Append an in-memory file entry to a USTAR archive."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    info.mtime = 0
    archive.addfile(info, io.BytesIO(payload))


def _run_eth1_pass(build_dir: pathlib.Path, use_kvm: bool = False, smp_count: int = 1) -> bool:
    """Verify selecting secondary Intel igb port via etc/net_port."""
    with tempfile.TemporaryDirectory(prefix="victorios-i210-") as tmp:
        work = pathlib.Path(tmp)
        esp_img = work / "esp-eth1.img"
        disk_img = work / "disk-eth1.img"
        ovmf_vars = work / "OVMF_VARS_ETH1.fd"
        tar_path = work / "ramdisk-eth1.tar"
        shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
        shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
        shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
        buf = io.BytesIO()
        skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests", "etc/net_port"}
        with tarfile.open(build_dir / "ramdisk.tar", "r:*") as zin, tarfile.open(
            fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
        ) as zout:
            for member in zin.getmembers():
                if member.name.lstrip("./") in skipped:
                    continue
                zout.addfile(member, zin.extractfile(member) if member.isfile() else None)  # clean-allow: PY_ARCHIVE_PATH_TRAVERSAL
            _add_tar_entry(zout, "etc/skip_selftests", b"\n", 0o644)
            _add_tar_entry(zout, "etc/net_port", b"eth1\n", 0o644)
            _add_tar_entry(zout, "etc/init.sh", b'echo "[MULTI-NIC] eth1 ready"\n', 0o755)
        tar_path.write_bytes(buf.getvalue())
        subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(tar_path), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
        proc = _run_qemu(_build_qemu_cmd(esp_img, disk_img, ovmf_vars, use_kvm=use_kvm, smp_count=smp_count))
        return proc is not None and _check_serial(
            proc.stdout,
            (
                "[VICTORIOS] PCI i210/igb: OK",
                "[VICTORIOS] Net i210: OK",
                "[VICTORIOS] Net i210 port: 1/2",
                "[MULTI-NIC] eth1 ready",
            ),
        )


def main() -> int:
    """Run the dual-port QEMU igb/I210 integration tests."""
    parsed = parse_qemu_test_args(sys.argv, default_smp=1)
    if parsed is None or parsed[0] is None:
        return 2
    build_dir, use_kvm, smp_count = parsed
    if use_kvm and not check_kvm_available():
        return 1
    with tempfile.TemporaryDirectory(prefix="victorios-i210-main-") as tmp:
        images = _prepare_images(build_dir, pathlib.Path(tmp))
        if images is None:
            return 1
        esp_img, disk_img, ovmf_vars = images
        proc = _run_qemu(_build_qemu_cmd(esp_img, disk_img, ovmf_vars, use_kvm=use_kvm, smp_count=smp_count))
        if proc is None or not _check_serial(proc.stdout, REQUIRED_LINES) or not _check_disk(disk_img):
            return 1
    if not _run_eth1_pass(build_dir, use_kvm=use_kvm, smp_count=smp_count):
        return 1
    print("PASS: QEMU dual igb/I210 + eth1 selection + c610_ahci integration test verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
