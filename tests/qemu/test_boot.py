#!/usr/bin/env python3
"""Boot VictoriOS under QEMU with OVMF and verify serial and ext2 state."""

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
    "[VICTORIOS] Preempt: OK",
    "[VICTORIOS] Ring-3 syscall: OK",
    "[VICTORIOS] Ring-3 exit: OK",
    "[VICTORIOS] M3 self-test PASS",
    "[VICTORIOS] Init server: OK",
    "[VICTORIOS] Ring-3 IPC: OK",
    "[VICTORIOS] M4 self-test PASS",
    "[VICTORIOS] CMOS RTC: OK",
    "[VICTORIOS] IOMMU VT-d: OK",
    "[VICTORIOS] PCI e1000: OK",
    "[VICTORIOS] PCI AHCI: OK",
    "[VICTORIOS] PCI i801_smbus: OK",
    "[VICTORIOS] Drv i801_smbus: OK",
    "[VICTORIOS] Blk AHCI: OK",
    "[VICTORIOS] Blk c610_ahci: OK",
    "[VICTORIOS] VFS ext2 /mnt: OK",
    "[VICTORIOS] Net e1000: OK",
    "[VICTORIOS] Net e1000 IRQ: OK",
    "[VICTORIOS] Ring-3 VFS+POSIX: OK",
    "[VICTORIOS] M5 self-test PASS",
    "[VICTORIOS] Net ping 10.0.2.2: OK",
    "[VICTORIOS] Net socket smoke: OK",
    "[VICTORIOS] Ext2 storage smoke: OK",
    "[VICTORIOS] Hardware RTC smoke: OK",
    "[VICTORIOS] PTY smoke: OK",
    "[VICTORIOS] CoW fork smoke: OK",
    "[VICTORIOS] POSIX *at/chown/utimens smoke: OK",
    "[VICTORIOS] libc smoke: OK (heap-ok)",
    "[VICTORIOS] CoW fork: OK",
    "[XCU] sh started",
    "victorios x86_64",
    "Welcome to victorios M5",
    "init.sh",
    "pipe-test-ok",
    "[XCU] dynamic loader: OK",
    "[XCU] shared libc: OK",
    "[XCU] dlfcn: OK",
    "[XCU] self-test PASS",
    "[VICTORIOS] native libc Phase 1 smoke: OK",
    "[VICTORIOS] native libc Phase 2 smoke: OK",
    "[VICTORIOS] native libc Phase 3 smoke: OK",
    "[VICTORIOS] native libc Phase 4 smoke: OK",
    "[VICTORIOS] native libc Phase 5 smoke: OK",
    "[VICTORIOS] M6 self-test PASS",
)


def _prepare_boot_images(
    build_dir: pathlib.Path,
) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path] | None:
    """Validate required images and copy writable test artefacts."""
    esp_img = build_dir / "victorios-esp.img"
    disk_src = build_dir / "victorios-disk.img"
    disk_img = build_dir / "test-boot-disk.img"
    ovmf_vars = build_dir / "OVMF_VARS.fd"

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
    """Assemble the QEMU UEFI boot command line."""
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


def _run_qemu(cmd: list[str]) -> subprocess.CompletedProcess[str] | None:
    """Execute QEMU and verify the debug-exit status code."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    except subprocess.TimeoutExpired as exc:
        print("QEMU boot test timed out after 30 s", file=sys.stderr)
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
    """Verify all required boot markers appear without errors."""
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


def _check_disk_persistence(disk_img: pathlib.Path) -> bool:
    """Verify ext2 filesystem integrity and persisted file contents."""
    e2fs_path = "/opt/homebrew/opt/e2fsprogs/sbin:/usr/local/opt/e2fsprogs/sbin:/usr/sbin:/sbin"
    e2fsck_bin = shutil.which("e2fsck") or shutil.which("e2fsck", path=e2fs_path) or "/usr/sbin/e2fsck"
    e2fsck = subprocess.run([e2fsck_bin, "-fn", str(disk_img)], capture_output=True, text=True)
    if e2fsck.returncode != 0:
        print("e2fsck -fn failed on test-boot-disk.img:", file=sys.stderr)
        print(e2fsck.stdout, file=sys.stderr)
        print(e2fsck.stderr, file=sys.stderr)
        return False

    debugfs_bin = shutil.which("debugfs") or shutil.which("debugfs", path=e2fs_path) or "/usr/sbin/debugfs"
    dbg = subprocess.run(
        [debugfs_bin, "-R", "cat persist.txt", str(disk_img)], capture_output=True, text=True
    )
    if dbg.returncode != 0 or "victorios-ext2-persist-ok" not in dbg.stdout:
        print("Missing persisted /mnt/persist.txt content in test-boot-disk.img", file=sys.stderr)
        print(dbg.stdout, file=sys.stderr)
        print(dbg.stderr, file=sys.stderr)
        return False
    return True


def main() -> int:
    """Run the UEFI boot test and return the process exit code."""
    if len(sys.argv) != 2:
        print("usage: test_boot.py <build_dir>", file=sys.stderr)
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
    if not _check_disk_persistence(disk_img):
        return 1

    print("QEMU UEFI boot test passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
