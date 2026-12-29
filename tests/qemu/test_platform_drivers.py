#!/usr/bin/env python3
"""Boot VictoriOS under QEMU Q35 with SMBus, xHCI, EHCI, and HDA devices."""

import pathlib
import shutil
import subprocess
import sys

EXPECTED_EXIT = (0x10 << 1) | 1


def _resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora or Debian OVMF firmware pair."""
    candidates = (
        (pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"), pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")),
        (pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
    )
    for code_path, vars_path in candidates:
        if code_path.exists() and vars_path.exists():
            return code_path, vars_path
    return candidates[0]


OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()

REQUIRED_LINES = (
    "[VICTORIOS] IOMMU VT-d: OK",
    "[VICTORIOS] PCI i801_smbus: OK",
    "[VICTORIOS] Drv i801_smbus: OK",
    "[VICTORIOS] PCI xhci: OK",
    "[VICTORIOS] Drv xhci: OK",
    "[VICTORIOS] PCI ehci: OK",
    "[VICTORIOS] Drv ehci: OK",
    "[VICTORIOS] PCI hda: OK",
    "[VICTORIOS] Drv hda: OK",
    "[VICTORIOS] Blk c610_ahci: OK",
    "[VICTORIOS] M5 self-test PASS",
    "[VICTORIOS] M6 self-test PASS",
)


def _prepare_images(build_dir: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path] | None:
    """Validate required images and copy isolated writable test artefacts."""
    esp_img = build_dir / "victorios-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_img = build_dir / "test-platform-disk.img"
    ovmf_vars = build_dir / "OVMF_VARS_PLATFORM.fd"

    if not esp_img.exists() or not disk_src.exists():
        print("Missing ESP or ext2 disk image in build directory", file=sys.stderr)
        return None
    if not OVMF_CODE.exists() or not OVMF_VARS_SRC.exists():
        print("Missing OVMF firmware files", file=sys.stderr)
        return None

    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(disk_src, disk_img)
    return esp_img, disk_img, ovmf_vars


def _build_qemu_cmd(esp_img: pathlib.Path, disk_img: pathlib.Path, ovmf_vars: pathlib.Path) -> list[str]:
    """Assemble the QEMU Q35 command line with SMBus, xHCI, EHCI, and HDA."""
    return [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-device",
        "intel-iommu,intremap=off",
        "-m",
        "256M",
        "-nographic",
        "-no-reboot",
        "-audiodev",
        "none,id=aud0",
        "-device",
        "qemu-xhci,id=xhci0",
        "-device",
        "usb-kbd,bus=xhci0.0",
        "-device",
        "ich9-usb-ehci1,id=ehci0",
        "-device",
        "usb-mouse,bus=ehci0.0",
        "-device",
        "ich9-intel-hda,id=hda0",
        "-device",
        "hda-duplex,bus=hda0.0,audiodev=aud0",
        "-netdev",
        "user,id=net0",
        "-device",
        "e1000,netdev=net0",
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


def _run_qemu(cmd: list[str]) -> subprocess.CompletedProcess[str] | None:
    """Execute QEMU and verify the debug-exit status code."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    except subprocess.TimeoutExpired as exc:
        print("QEMU platform drivers test timed out after 30 s", file=sys.stderr)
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


def _check_serial(stdout: str) -> bool:
    """Verify all required SMBus, xHCI, EHCI, and HDA markers appear."""
    for marker in REQUIRED_LINES:
        if marker not in stdout:
            print(f"Missing serial output marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    return True


def _check_disk(disk_img: pathlib.Path) -> bool:
    """Verify ext2 integrity and persisted file contents after platform boot."""
    e2fsck_bin = shutil.which("e2fsck") or "/usr/sbin/e2fsck"
    e2fsck = subprocess.run([e2fsck_bin, "-fn", str(disk_img)], capture_output=True, text=True)
    if e2fsck.returncode != 0:
        print("e2fsck -fn failed on test-platform-disk.img:", file=sys.stderr)
        print(e2fsck.stdout, file=sys.stderr)
        return False
    debugfs_bin = shutil.which("debugfs") or "/usr/sbin/debugfs"
    dbg = subprocess.run([debugfs_bin, "-R", "cat persist.txt", str(disk_img)], capture_output=True, text=True)
    if dbg.returncode != 0 or "victorios-ext2-persist-ok" not in dbg.stdout:
        print("Missing persisted /mnt/persist.txt content in test-platform-disk.img", file=sys.stderr)
        return False
    return True


def main() -> int:
    """Run the QEMU platform drivers integration test and return the exit code."""
    if len(sys.argv) != 2:
        print("usage: test_platform_drivers.py <build_dir>", file=sys.stderr)
        return 2
    images = _prepare_images(pathlib.Path(sys.argv[1]).resolve())
    if images is None:
        return 1
    esp_img, disk_img, ovmf_vars = images
    proc = _run_qemu(_build_qemu_cmd(esp_img, disk_img, ovmf_vars))
    if proc is None or not _check_serial(proc.stdout) or not _check_disk(disk_img):
        return 1
    print("PASS: QEMU i801_smbus, xhci, ehci, and hda integration test verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
