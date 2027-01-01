#!/usr/bin/env python3
"""Boot VictoriOS with four virtual CPUs under QEMU and verify SMP output."""

import pathlib
import shutil
import subprocess
import sys
import tempfile

from qemu_kvm import apply_kvm_flags, check_kvm_available, parse_qemu_test_args, resolve_ovmf_paths

EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()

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
    work_dir: pathlib.Path,
) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path] | None:
    """Validate required images and copy writable SMP test artefacts into work_dir."""
    esp_src = build_dir / "victorios-esp.img"
    esp_img = work_dir / "victorios-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_img = work_dir / "test-smp-disk.img"
    ovmf_vars = work_dir / "OVMF_VARS_SMP.fd"

    if not esp_src.exists():
        print(f"Missing ESP disk image: {esp_src}", file=sys.stderr)
        return None
    if not disk_src.exists():
        print(f"Missing ext2 disk image: {disk_src}", file=sys.stderr)
        return None
    if not OVMF_CODE.exists() or not OVMF_VARS_SRC.exists():
        print("Missing OVMF firmware files under /usr/share/edk2/ovmf", file=sys.stderr)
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
    smp_count: int = 4,
) -> list[str]:
    """Assemble the QEMU SMP UEFI boot command line."""
    return apply_kvm_flags(
        [
            "qemu-system-x86_64",
            "-machine",
            "q35",
            "-device",
            "intel-iommu,intremap=off",
            "-smp",
            str(smp_count),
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
        ],
        use_kvm,
    )


def _run_qemu(cmd: list[str], timeout_s: int = 60) -> subprocess.CompletedProcess[str] | None:
    """Execute QEMU and verify the debug-exit status code."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout_s)
    except subprocess.TimeoutExpired as exc:
        print(f"QEMU SMP boot test timed out after {timeout_s} s", file=sys.stderr)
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


def _check_serial_output(stdout: str, smp_count: int = 4) -> bool:
    """Verify all required SMP boot markers appear without errors."""
    expected_online = f"[VICTORIOS] SMP CPUs online: {smp_count}/{smp_count}"
    for marker in REQUIRED_LINES:
        target = expected_online if marker.startswith("[VICTORIOS] SMP CPUs online:") else marker
        if target not in stdout:
            print(f"Missing serial output marker: {target!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    if "not found" in stdout:
        print("Unexpected 'not found' error in QEMU serial output", file=sys.stderr)
        print(stdout, file=sys.stderr)
        return False
    return True


def main() -> int:
    """Run the SMP UEFI boot test and return the process exit code."""
    parsed = parse_qemu_test_args(sys.argv, default_smp=4)
    if parsed is None or parsed[0] is None:
        return 2
    build_dir, use_kvm, smp_count = parsed
    if use_kvm and not check_kvm_available():
        return 1
    with tempfile.TemporaryDirectory(prefix="victorios-smp-") as tmp:
        images = _prepare_boot_images(build_dir, pathlib.Path(tmp))
        if images is None:
            return 1
        esp_img, disk_img, ovmf_vars = images
        timeout_s = 90 if smp_count > 4 else 60
        proc = _run_qemu(
            _build_qemu_cmd(esp_img, disk_img, ovmf_vars, use_kvm=use_kvm, smp_count=smp_count),
            timeout_s=timeout_s,
        )
        if proc is None or not _check_serial_output(proc.stdout, smp_count=smp_count):
            return 1

    print(f"QEMU SMP-{smp_count} UEFI boot test passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
