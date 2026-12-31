#!/usr/bin/env python3
"""Verify UEFI verified boot gate, PCI BusMaster clear, and TPM 2.0 fallback in QEMU."""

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
OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()

REQUIRED_LINES = (
    "[VICTORIOS-UEFI] Verified boot: PCI BusMaster cleared",
    "[VICTORIOS] Microkernel booted",
    "[VICTORIOS] Blk AHCI: OK",
    "[VICTORIOS] M6 self-test PASS",
)


def _build_qemu_cmd(esp_img: pathlib.Path, disk_img: pathlib.Path, ovmf_vars: pathlib.Path) -> list[str]:
    """Assemble the QEMU command line for the verified boot test."""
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


def _check_serial_output(output: str) -> bool:
    """Confirm required boot and TPM fallback markers appear in serial output."""
    for marker in REQUIRED_LINES:
        if marker not in output:
            print(f"Missing verified boot marker: {marker}", file=sys.stderr)
            print(output, file=sys.stderr)
            return False
    has_tpm_msg = (
        "[VICTORIOS-UEFI] Verified boot: TPM2 absent, software Argon2id fallback" in output
        or "[VICTORIOS-UEFI] Verified boot: TPM2 present, PCR extended" in output
    )
    if not has_tpm_msg:
        print("Missing TPM 2.0 status or software fallback log", file=sys.stderr)
        print(output, file=sys.stderr)
        return False
    return True


def main() -> int:
    """Boot VictoriOS under QEMU and confirm verified boot gate and fallback logging."""
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <build_dir>", file=sys.stderr)
        return 2
    build_dir = pathlib.Path(sys.argv[1])
    esp_img = build_dir / "victorios-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_img = build_dir / "test-verified-boot-disk.img"
    ovmf_vars = build_dir / "OVMF_VARS_vboot.fd"
    if not esp_img.exists() or not disk_src.exists():
        print("Missing ESP or disk image", file=sys.stderr)
        return 1
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(disk_src, disk_img)
    if shutil.which("swtpm") is None:
        print("NOTE: swtpm absent; verifying software fallback and PCI BusMaster gate only.")
    try:
        proc = subprocess.run(_build_qemu_cmd(esp_img, disk_img, ovmf_vars), capture_output=True, text=True, timeout=30)
    except subprocess.TimeoutExpired as exc:
        print("QEMU verified boot test timed out after 30 s", file=sys.stderr)
        if exc.stdout:
            print(exc.stdout, file=sys.stderr)
        return 1
    if proc.returncode != EXPECTED_EXIT:
        print(f"Unexpected QEMU exit code: got {proc.returncode}, expected {EXPECTED_EXIT}", file=sys.stderr)
        print(proc.stdout, file=sys.stderr)
        return 1
    if not _check_serial_output(proc.stdout):
        return 1
    print("[PASS] qemu_verified_boot_test")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
