#!/usr/bin/env python3
"""Airgapped QEMU -net none integration test verifying offline installer artefacts and advisor binaries."""

import pathlib
import shutil
import subprocess
import sys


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


EXPECTED_EXIT = (0x10 << 1) | 1
EXPECTED_AIRGAP_EXIT = (0x11 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()
REQUIRED_LINES = (
    "[VICTORIOS] Microkernel booted",
    "[VICTORIOS] M5 self-test PASS",
)


def _build_airgapped_cmd(esp_img: pathlib.Path, disk_img: pathlib.Path, ovmf_vars: pathlib.Path) -> list[str]:
    """Assemble QEMU command line with zero network interfaces (-net none)."""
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
        "-net",
        "none",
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


def main() -> int:
    """Confirm herald_app and bosun binaries run cleanly and QEMU boots airgapped (-net none)."""
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <build_dir>", file=sys.stderr)
        return 2
    build_dir = pathlib.Path(sys.argv[1])
    herald_bin = build_dir / "userspace" / "programs" / "herald" / "herald_app"
    bosun_bin = build_dir / "userspace" / "programs" / "bosun" / "bosun"
    if not herald_bin.is_file() or not bosun_bin.is_file():
        print("Missing herald_app or bosun build artefact", file=sys.stderr)
        return 1
    assert subprocess.run([str(herald_bin)], check=False).returncode == 0
    for cmd in ("status", "explain", "ask", "configure"):
        assert subprocess.run([str(bosun_bin), cmd], check=False).returncode == 0
    esp_img = build_dir / "victorios-esp.img"
    disk_img = build_dir / "test-airgapped-bosun-disk.img"
    ovmf_vars = build_dir / "OVMF_VARS_airgap.fd"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
    proc = subprocess.run(_build_airgapped_cmd(esp_img, disk_img, ovmf_vars), capture_output=True, text=True, timeout=30)
    if proc.returncode not in (EXPECTED_EXIT, EXPECTED_AIRGAP_EXIT):
        print(f"Unexpected airgapped exit code: {proc.returncode}", file=sys.stderr)
        print(proc.stdout, file=sys.stderr)
        return 1
    if "[VICTORIOS] PCI e1000: OK" in proc.stdout:
        print("Unexpected e1000 NIC detected in airgapped -net none run", file=sys.stderr)
        return 1
    for marker in REQUIRED_LINES:
        if marker not in proc.stdout:
            print(f"Missing airgapped marker: {marker}", file=sys.stderr)
            print(proc.stdout, file=sys.stderr)
            return 1
    print("[PASS] qemu_airgapped_bosun_test")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
