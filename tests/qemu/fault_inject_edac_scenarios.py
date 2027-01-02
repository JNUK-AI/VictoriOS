#!/usr/bin/env python3
"""Two-boot SMP-4 QEMU test verifying UEFI pre-scan and persistent bad-RAM quarantine."""

from __future__ import annotations

import io
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

from qemu_kvm import extract_safe_tar_member

INIT_SCRIPT_BADRAM_PERSIST = (
    b"cat /proc/edac_badram > /mnt/edac_badram.conf || exit 1\n"
    b'echo "===PROC_BADRAM==="\n'
    b"cat /proc/edac_badram || exit 1\n"
    b'echo "===PROC_EDAC==="\n'
    b"cat /proc/edac || exit 1\n"
    b'echo "[BADRAM-PERSIST] procfs verified"\n'
)

_BAD_FRAME_RE = re.compile(r"^bad_frame = (0x[0-9a-fA-F]{16})\s*$", re.MULTILINE)


def _extract_bad_frames(stdout: str) -> list[str]:
    """Extract unique hex bad-frame addresses printed from /proc/edac_badram."""
    if "===PROC_BADRAM===" not in stdout or "===PROC_EDAC===" not in stdout:
        return []
    section = stdout.split("===PROC_BADRAM===", 1)[1].split("===PROC_EDAC===", 1)[0]
    return list(dict.fromkeys(_BAD_FRAME_RE.findall(section)))


def _parse_kv(section: str) -> dict[str, int]:
    """Parse key: decimal-integer pairs from /proc/edac output."""
    out: dict[str, int] = {}
    for line in section.splitlines():
        if ":" not in line:
            continue
        key, raw = line.split(":", 1)
        val = raw.strip()
        if val.isdigit():
            out[key.strip()] = int(val)
    return out


def _add_tar_bytes(tar: tarfile.TarFile, name: str, data: bytes, mode: int) -> None:
    """Append one deterministic USTAR file entry to `tar`."""
    info = tarfile.TarInfo(name=name)
    info.size = len(data)
    info.mode = mode
    info.mtime = 0
    info.uid = 0
    info.gid = 0
    tar.addfile(info, io.BytesIO(data))


def _build_badram_ramdisk(
    base_tar: pathlib.Path,
    out_tar: pathlib.Path,
    init_script: bytes,
    fault_payload: bytes | None,
) -> None:
    """Create a USTAR ramdisk with optional fault-injection trigger payload."""
    buf = io.BytesIO()
    skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests", "etc/edac_fault_inject"}
    with tarfile.open(base_tar, "r:") as src, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as dst:
        for member in src.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            handle = extract_safe_tar_member(src, member)
            dst.addfile(member, handle)
        _add_tar_bytes(dst, "etc/skip_selftests", b"\n", 0o644)
        if fault_payload is not None:
            _add_tar_bytes(dst, "etc/edac_fault_inject", fault_payload, 0o644)
        _add_tar_bytes(dst, "etc/init.sh", init_script, 0o755)
    out_tar.write_bytes(buf.getvalue())


def _run_boot1(
    build_dir: pathlib.Path,
    work: pathlib.Path,
    run_qemu_fn,
) -> list[str] | None:
    """Boot 1 triggers live CE/Replica quarantine and captures /proc/edac_badram."""
    esp_img = work / "badram-esp.img"
    disk_img = work / "badram-disk.img"
    ovmf_vars = work / "OVMF_VARS_BADRAM.fd"
    tar_img = work / "badram-boot1.tar"
    _build_badram_ramdisk(build_dir / "ramdisk.tar", tar_img, INIT_SCRIPT_BADRAM_PERSIST, b"none\n")
    subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(tar_img), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
    boot1 = run_qemu_fn(esp_img, disk_img, ovmf_vars)
    if boot1 is None:
        return None
    for marker in (
        "[VICTORIOS-UEFI] RAM pre-scan: OK",
        "[VICTORIOS] UEFI RAM pre-scan imported: OK",
        "[VICTORIOS] Fault-inject CE->migrate->quarantine: OK",
        "[VICTORIOS] Fault-inject ReplicaCrc burst heal: OK",
        "[BADRAM-PERSIST] procfs verified",
    ):
        if marker not in boot1:
            print(f"[badram_persist boot1] Missing marker: {marker!r}", file=sys.stderr)
            print(boot1, file=sys.stderr)
            return None
    frames = _extract_bad_frames(boot1)
    if len(frames) < 2:
        print(f"[badram_persist boot1] Expected >= 2 bad frames, got {frames}", file=sys.stderr)
        print(boot1, file=sys.stderr)
        return None
    return frames


def run_badram_persistence_test(
    build_dir: pathlib.Path,
    ovmf_vars_src: pathlib.Path,
    run_qemu_fn,
) -> bool:
    """Verify Boot 1 pre-scan exports bad frames and Boot 2 reloads them from ESP."""
    with tempfile.TemporaryDirectory(prefix="victorios-badram-") as tmp:
        work = pathlib.Path(tmp)
        esp_img = work / "badram-esp.img"
        disk_img = work / "badram-disk.img"
        ovmf_vars = work / "OVMF_VARS_BADRAM.fd"
        tar2_img = work / "badram-boot2.tar"
        badram_conf = work / "badram.conf"
        shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
        shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
        shutil.copyfile(ovmf_vars_src, ovmf_vars)

        boot1_frames = _run_boot1(build_dir, work, run_qemu_fn)
        if boot1_frames is None:
            return False

        conf_lines = ["# VictoriOS persisted EDAC bad-RAM quarantine list\n"]
        conf_lines.extend(f"bad_frame = {addr}\n" for addr in boot1_frames)
        badram_conf.write_text("".join(conf_lines), encoding="ascii")
        _build_badram_ramdisk(build_dir / "ramdisk.tar", tar2_img, INIT_SCRIPT_BADRAM_PERSIST, None)
        subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(tar2_img), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
        subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(badram_conf), "::/EFI/VICTORIOS/badram.conf"], check=True)

        boot2 = run_qemu_fn(esp_img, disk_img, ovmf_vars)
        if boot2 is None:
            return False
        for marker in (
            "[VICTORIOS-UEFI] Persisted badram.conf loaded: OK",
            "[VICTORIOS-UEFI] RAM pre-scan: OK",
            "[VICTORIOS] UEFI RAM pre-scan imported: OK",
            "[BADRAM-PERSIST] procfs verified",
        ):
            if marker not in boot2:
                print(f"[badram_persist boot2] Missing marker: {marker!r}", file=sys.stderr)
                print(boot2, file=sys.stderr)
                return False
        boot2_frames = set(_extract_bad_frames(boot2))
        missing = [addr for addr in boot1_frames if addr not in boot2_frames]
        if missing:
            print(f"[badram_persist boot2] Missing persisted frames: {missing}", file=sys.stderr)
            return False
        edac_vals = _parse_kv(boot2.split("===PROC_EDAC===", 1)[1])
        if edac_vals.get("BootScreenedFrames", 0) < 80 or edac_vals.get("QuarantinedFrames", 0) < len(boot1_frames):
            print(f"[badram_persist boot2] Low /proc/edac counters: {edac_vals}", file=sys.stderr)
            return False
    return True


INIT_SCRIPT_CE_MIGRATE = (
    b"sleep 1\n"
    b"/usr/libexec/tests/hello_libc.elf || exit 1\n"
    b"date +%Y\n"
    b'echo "===PROC_BADRAM==="\n'
    b"cat /proc/edac_badram || exit 1\n"
    b'echo "===PROC_EDAC==="\n'
    b"cat /proc/edac || exit 1\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy || exit 1\n"
    b'echo "[CE-MIGRATE] procfs verified"\n'
)


def _check_ce_migrate_output(stdout: str) -> bool:
    """Validate serial markers and procfs counters for live CE migration without failover."""
    for marker in (
        "[VICTORIOS] SMP CPUs online: 4/4",
        "[VICTORIOS] Kernel RO EDAC scrub: OK",
        "[VICTORIOS] Live server SECDED CE fault planted (scrub): OK",
        "[VICTORIOS] Live EDAC CE->migrate->quarantine: OK",
        "[CE-MIGRATE] procfs verified",
    ):
        if marker not in stdout:
            print(f"[ce_migrate] Missing marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    frames = _extract_bad_frames(stdout)
    if len(frames) < 3:
        print(f"[ce_migrate] Expected >= 3 bad frames, got {frames}", file=sys.stderr)
        return False
    edac_section, red_section = stdout.split("===PROC_EDAC===", 1)[1].split("===PROC_REDUNDANCY===", 1)
    edac_vals = _parse_kv(edac_section)
    red_vals = _parse_kv(red_section)
    edac_minimums = {
        "CorrectedErrors": 3,
        "MigratedFrames": 3,
        "QuarantinedFrames": 3,
        "BootScreenedFrames": 80,
        "ScrubbedPages": 1,
    }
    for key, minimum in edac_minimums.items():
        if edac_vals.get(key, 0) < minimum:
            print(f"[ce_migrate] /proc/edac {key}={edac_vals.get(key)} < {minimum}", file=sys.stderr)
            return False
    if red_vals.get("Failovers", 0) != 1:
        print(f"[ce_migrate] Expected Failovers==1 (no live failover), got {red_vals}", file=sys.stderr)
        return False
    return True


def run_ce_migrate_live_test(
    build_dir: pathlib.Path,
    ovmf_vars_src: pathlib.Path,
    run_qemu_fn,
) -> bool:
    """Verify kernel RO scrub and live server SECDED CE migration without server failover."""
    with tempfile.TemporaryDirectory(prefix="victorios-cemig-") as tmp:
        work = pathlib.Path(tmp)
        esp_img = work / "cemig-esp.img"
        disk_img = work / "cemig-disk.img"
        ovmf_vars = work / "OVMF_VARS_CEMIG.fd"
        tar_img = work / "cemig.tar"
        shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
        shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
        shutil.copyfile(ovmf_vars_src, ovmf_vars)
        _build_badram_ramdisk(build_dir / "ramdisk.tar", tar_img, INIT_SCRIPT_CE_MIGRATE, b"ce_migrate\n")
        subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(tar_img), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
        stdout = run_qemu_fn(esp_img, disk_img, ovmf_vars)
        return stdout is not None and _check_ce_migrate_output(stdout)
