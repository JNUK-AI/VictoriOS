#!/usr/bin/env python3
"""Boot VictoriOS with four virtual CPUs under QEMU and verify SMP output."""

import pathlib
import shutil
import subprocess
import sys

def _resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora, Debian, local, or Homebrew OVMF firmware pair."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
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


EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()

REQUIRED_LINES = (
    "[VICTORIOS] Microkernel booted",
    "BootInfo: valid",
    "KernelVirtBase: 0xffffffff80000000",
    "[VICTORIOS] PMM: OK",
    "[VICTORIOS] Heap: OK",
    "[VICTORIOS] EDAC: OK",
    "[VICTORIOS] EDAC self-test: OK",
    "[VICTORIOS] Redundancy: OK",
    "[VICTORIOS] Redundancy self-test: OK",
    "[VICTORIOS] IDT int3: OK",
    "[VICTORIOS] LAPIC timer: OK",
    "[VICTORIOS] IOAPIC: OK",
    "[VICTORIOS] IOMMU VT-d: OK",
    "[VICTORIOS] SMP CPUs online: 4/4",
    "[VICTORIOS] SMP TLB shootdown: OK",
    "[VICTORIOS] SMP IPI + SpinLock: OK",
    "[VICTORIOS] SMP AP user sched: OK",
    "[VICTORIOS] Preempt: OK",
    "[VICTORIOS] Ring-3 syscall: OK",
    "[VICTORIOS] Ring-3 exit: OK",
    "[VICTORIOS] M3 self-test PASS",
    "[VICTORIOS] Init server: OK",
    "[VICTORIOS] Ring-3 IPC: OK",
    "[VICTORIOS] M4 self-test PASS",
    "[VICTORIOS] M5 self-test PASS",
    "[XCU] self-test PASS",
    "[VICTORIOS] M6 self-test PASS",
)


def _prepare_boot_images(
    build_dir: pathlib.Path,
) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path] | None:
    """Validate required images and copy writable SMP test artefacts."""
    esp_img = build_dir / "victorios-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_img = build_dir / "test-smp-disk.img"
    ovmf_vars = build_dir / "OVMF_VARS_SMP.fd"

    if not esp_img.exists():
        print(f"Missing ESP disk image: {esp_img}", file=sys.stderr)
        return None
    if not disk_src.exists():
        print(f"Missing ext2 disk image: {disk_src}", file=sys.stderr)
        return None
    if not OVMF_CODE.exists() or not OVMF_VARS_SRC.exists():
        print("Missing OVMF firmware files (OVMF_CODE / OVMF_VARS)", file=sys.stderr)
        return None

    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(disk_src, disk_img)
    return esp_img, disk_img, ovmf_vars


def _build_qemu_cmd(
    esp_img: pathlib.Path,
    disk_img: pathlib.Path,
    ovmf_vars: pathlib.Path,
) -> list[str]:
    """Assemble the QEMU SMP-4 UEFI boot command line."""
    return [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-device",
        "intel-iommu,intremap=off",
        "-smp",
        "4",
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


def _run_qemu(cmd: list[str]) -> subprocess.CompletedProcess[str] | None:
    """Execute QEMU and verify the debug-exit status code."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    except subprocess.TimeoutExpired as exc:
        print("QEMU SMP-4 boot test timed out after 60 s", file=sys.stderr)
        if exc.stdout:
            print(exc.stdout, file=sys.stderr)
        if exc.stderr:
            print(exc.stderr, file=sys.stderr)
        return None

    if proc.returncode != EXPECTED_EXIT:
        print(
            f"Unexpected QEMU exit code: got {proc.returncode}, expected {EXPECTED_EXIT}",
            file=sys.stderr,
        )
        print(proc.stdout, file=sys.stderr)
        print(proc.stderr, file=sys.stderr)
        return None
    return proc


def _check_serial_output(stdout: str) -> bool:
    """Verify all required SMP boot markers appear without errors."""
    for marker in REQUIRED_LINES:
        if marker not in stdout:
            print(f"Missing serial output marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    if "not found" in stdout:
        print("Unexpected 'not found' error in QEMU serial output", file=sys.stderr)
        print(stdout, file=sys.stderr)
        return False
    return True


def main() -> int:
    """Run the SMP-4 UEFI boot test and return the process exit code."""
    if len(sys.argv) != 2:
        print("usage: test_smp_boot.py <build_dir>", file=sys.stderr)
        return 2

    build_dir = pathlib.Path(sys.argv[1]).resolve()
    images = _prepare_boot_images(build_dir)
    if images is None:
        return 1

    esp_img, disk_img, ovmf_vars = images
    proc = _run_qemu(_build_qemu_cmd(esp_img, disk_img, ovmf_vars))
    if proc is None:
        return 1
    if not _check_serial_output(proc.stdout):
        return 1

    print("QEMU SMP-4 UEFI boot test passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
