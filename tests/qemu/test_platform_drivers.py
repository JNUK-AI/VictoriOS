#!/usr/bin/env python3
"""Boot VictoriOS under QEMU Q35 with SMBus, xHCI, dual EHCI, HDA, ECAM RAS, and failover checks."""

from __future__ import annotations

import io
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile

EXPECTED_EXIT = (0x10 << 1) | 1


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


OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()

REQUIRED_LINES = (
    "[VICTORIOS] IOMMU VT-d: OK",
    "[VICTORIOS] PCI i801_smbus: OK",
    "[VICTORIOS] Drv i801_smbus: OK",
    "[VICTORIOS] PCI ecam/ras: OK",
    "[VICTORIOS] Drv ras: OK",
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

FAILOVER_INIT_SCRIPT = (
    b"echo PCM_AUDIO_TEST01 > /dev/audio0\n"
    b"sleep 2\n"
    b'echo "[LIVE-FAILOVER] probe trigger"\n'
    b"sleep 1\n"
    b"echo PCM_AUDIO_TEST02 > /dev/audio0\n"
    b"cat /dev/audio0\n"
    b'echo "===DEV_NODES==="\n'
    b"test -e /dev/audio0 && test -e /dev/gpu0 && test -e /dev/ellesmere0 && ls -l /dev/audio0 /dev/gpu0 /dev/ellesmere0\n"
    b'echo "===PROC_RAS==="\n'
    b"cat /proc/ras\n"
    b'echo "[PLATFORM-RUNTIME] verified"\n'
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


def _build_qemu_cmd(
    esp_img: pathlib.Path,
    disk_img: pathlib.Path,
    ovmf_vars: pathlib.Path,
    smp_count: int = 1,
) -> list[str]:
    """Assemble the QEMU Q35 command line with SMBus, xHCI, dual EHCI, and HDA."""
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
        "usb-ehci,id=ehci1",
        "-device",
        "usb-mouse,bus=ehci1.0",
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
    if smp_count > 1:
        cmd.extend(["-smp", str(smp_count)])
    return cmd


def _run_qemu(cmd: list[str], timeout_s: int = 40) -> subprocess.CompletedProcess[str] | None:
    """Execute QEMU and verify the debug-exit status code."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout_s)
    except subprocess.TimeoutExpired as exc:
        print(f"QEMU platform drivers test timed out after {timeout_s} s", file=sys.stderr)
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
    """Verify all required SMBus, ECAM/RAS, xHCI, EHCI, and HDA markers appear."""
    for marker in REQUIRED_LINES:
        if marker not in stdout:
            print(f"Missing serial output marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    return True


def _check_disk(disk_img: pathlib.Path) -> bool:
    """Verify ext2 integrity and persisted file contents after platform boot."""
    e2fs_path = "/opt/homebrew/opt/e2fsprogs/sbin:/usr/local/opt/e2fsprogs/sbin:/usr/sbin:/sbin"
    e2fsck_bin = shutil.which("e2fsck") or shutil.which("e2fsck", path=e2fs_path) or "/usr/sbin/e2fsck"
    e2fsck = subprocess.run([e2fsck_bin, "-fn", str(disk_img)], capture_output=True, text=True)
    if e2fsck.returncode != 0:
        print("e2fsck -fn failed on test-platform-disk.img:", file=sys.stderr)
        print(e2fsck.stdout, file=sys.stderr)
        return False
    debugfs_bin = shutil.which("debugfs") or shutil.which("debugfs", path=e2fs_path) or "/usr/sbin/debugfs"
    dbg = subprocess.run([debugfs_bin, "-R", "cat persist.txt", str(disk_img)], capture_output=True, text=True)
    if dbg.returncode != 0 or "victorios-ext2-persist-ok" not in dbg.stdout:
        print("Missing persisted /mnt/persist.txt content in test-platform-disk.img", file=sys.stderr)
        return False
    return True


def _add_tar_entry(archive: tarfile.TarFile, name: str, payload: bytes, mode: int) -> None:
    """Append an in-memory file entry to a USTAR archive."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    info.mtime = 0
    archive.addfile(info, io.BytesIO(payload))


def _build_failover_ramdisk(src_tar: pathlib.Path, dst_tar: pathlib.Path) -> None:
    """Create a patched ramdisk enabling scrub failover and runtime /proc/ras plus /dev/audio0 checks."""
    skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests", "etc/edac_fault_inject"}
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            payload = zin.extractfile(member) if member.isfile() else None
            zout.addfile(member, payload)
        _add_tar_entry(zout, "etc/skip_selftests", b"\n", 0o644)
        _add_tar_entry(zout, "etc/edac_fault_inject", b"scrub\n", 0o644)
        _add_tar_entry(zout, "etc/init.sh", FAILOVER_INIT_SCRIPT, 0o755)
    dst_tar.write_bytes(buf.getvalue())


def _parse_kv_values(section: str) -> dict[str, int]:
    """Parse decimal and hex key-value counters from text output."""
    values: dict[str, int] = {}
    for line in section.splitlines():
        if ":" not in line:
            continue
        key, raw = line.split(":", 1)
        token = raw.strip()
        if token.startswith("0x"):
            values[key.strip()] = int(token, 16)
        elif token.isdigit():
            values[key.strip()] = int(token)
    return values


def _check_failover_output(stdout: str) -> bool:
    """Assert SMP-4 platform failover, /dev/audio0 PCM stats, and /proc/ras telemetry."""
    required = (
        "[VICTORIOS] Live drv Active-Standby failover: OK",
        "[VICTORIOS] Drv platform failover: OK",
        "===DEV_NODES===",
        "===PROC_RAS===",
        "[PLATFORM-RUNTIME] verified",
    )
    for marker in required:
        if marker not in stdout:
            print(f"Missing failover marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    audio_part, rest = stdout.split("===DEV_NODES===", 1)
    dev_part, ras_part = rest.split("===PROC_RAS===", 1)
    for dev_name in ("/dev/audio0", "/dev/gpu0", "/dev/ellesmere0"):
        if not any(line.startswith("c") and dev_name in line for line in dev_part.splitlines()):
            print(f"Missing character device node listing for {dev_name}:\n{dev_part}", file=sys.stderr)
            return False
    audio_kv = _parse_kv_values(audio_part)
    ras_kv = _parse_kv_values(ras_part)
    ok = (
        audio_kv.get("BytesSubmitted", 0) >= 16
        and ras_kv.get("EcamBus0", 0) == 1
        and ras_kv.get("EhciCount", 0) == 2
        and ras_kv.get("PlatformMsiMask", 0) != 0
        and ras_kv.get("PlatformFailovers", 0) >= 1
    )
    if not ok:
        print(f"Unexpected runtime counters: audio={audio_kv}, ras={ras_kv}", file=sys.stderr)
        print(stdout, file=sys.stderr)
    return ok


def _run_failover_pass(build_dir: pathlib.Path) -> bool:
    """Run the SMP-4 scrub failover pass exercising persistent runtime platform drivers."""
    with tempfile.TemporaryDirectory(prefix="victorios-plat-") as tmp:
        work = pathlib.Path(tmp)
        esp_img = work / "esp-plat.img"
        disk_img = work / "disk-plat.img"
        ovmf_vars = work / "OVMF_VARS_PLAT_SMP4.fd"
        tar_path = work / "ramdisk-plat.tar"
        shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
        shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
        shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
        _build_failover_ramdisk(build_dir / "ramdisk.tar", tar_path)
        subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(tar_path), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
        proc = _run_qemu(_build_qemu_cmd(esp_img, disk_img, ovmf_vars, smp_count=4), timeout_s=60)
        return proc is not None and _check_failover_output(proc.stdout)


def main() -> int:
    """Run the QEMU platform drivers integration and failover tests."""
    if len(sys.argv) != 2:
        print("usage: test_platform_drivers.py <build_dir>", file=sys.stderr)
        return 2
    build_dir = pathlib.Path(sys.argv[1]).resolve()
    images = _prepare_images(build_dir)
    if images is None:
        return 1
    esp_img, disk_img, ovmf_vars = images
    proc = _run_qemu(_build_qemu_cmd(esp_img, disk_img, ovmf_vars))
    if proc is None or not _check_serial(proc.stdout) or not _check_disk(disk_img):
        return 1
    if not _run_failover_pass(build_dir):
        return 1
    print("PASS: QEMU i801_smbus, ecam/ras, xhci, dual ehci, hda, and SMP-4 failover verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
