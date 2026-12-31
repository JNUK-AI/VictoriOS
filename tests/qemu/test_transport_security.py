#!/usr/bin/env python3
"""Verify tlsd.elf, sshd.elf, and wg.elf artefacts and transport security regression in QEMU."""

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
DAEMONS = ("tlsd.elf", "sshd.elf", "wg.elf")
REQUIRED_LINES = (
    "[VICTORIOS] Net socket smoke: OK",
    "[VICTORIOS] M6 self-test PASS",
)


def _build_qemu_cmd(esp_img: pathlib.Path, disk_img: pathlib.Path, ovmf_vars: pathlib.Path) -> list[str]:
    """Assemble QEMU command line for transport security regression verification."""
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


def main() -> int:
    """Confirm transport security daemon artefacts exist and QEMU boot passes cleanly."""
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <build_dir>", file=sys.stderr)
        return 2
    build_dir = pathlib.Path(sys.argv[1])
    for daemon in DAEMONS:
        if not (build_dir / daemon).exists():
            print(f"Missing {daemon} build artefact", file=sys.stderr)
            return 1
    esp_img = build_dir / "victorios-esp.img"
    disk_img = build_dir / "test-transport-sec-disk.img"
    ovmf_vars = build_dir / "OVMF_VARS_transsec.fd"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
    proc = subprocess.run(_build_qemu_cmd(esp_img, disk_img, ovmf_vars), capture_output=True, text=True, timeout=30)
    if proc.returncode != EXPECTED_EXIT:
        print(f"Unexpected exit code: {proc.returncode}", file=sys.stderr)
        print(proc.stdout, file=sys.stderr)
        return 1
    for marker in REQUIRED_LINES:
        if marker not in proc.stdout:
            print(f"Missing transport security marker: {marker}", file=sys.stderr)
            print(proc.stdout, file=sys.stderr)
            return 1
    print("[PASS] qemu_transport_security_test")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
