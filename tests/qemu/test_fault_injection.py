#!/usr/bin/env python3
"""Verify reliability presets and end-to-end SMP-4 EDAC UE failover in QEMU."""

from __future__ import annotations

import io
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile

EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE = pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd")
OVMF_VARS_SRC = pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")

COMMON_REQUIRED_MARKERS = (
    "[VICTORIOS] SMP CPUs online: 4/4",
    "[VICTORIOS] EDAC: OK",
    "[VICTORIOS] Redundancy: OK",
    "[VICTORIOS] Fault-inject CE->migrate->quarantine: OK",
    "[VICTORIOS] Fault-inject ReplicaCrc burst heal: OK",
    "[VICTORIOS] Fault-inject UE->redundancy cutover: OK",
    "[VICTORIOS] Live fault-injection suite: PASS",
    "[VICTORIOS] Live drv Active-Standby failover: OK",
    "[LIVE-FAILOVER] drv standby serving console",
    "[FAULT-INJECT] procfs verified",
)

SCENARIOS: dict[str, dict[str, object]] = {
    "scrub": {
        "payload": b"scrub\n",
        "disable_scrub": False,
        "required": ("[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",),
        "forbidden": (
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live drv Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 1,
    },
    "pf": {
        "payload": b"pf\n",
        "disable_scrub": True,
        "required": ("[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",),
        "forbidden": (
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live drv Primary EDAC fault planted (pf): OK",
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 0,
    },
}

PROFILE_EXPECTATIONS: dict[str, tuple[tuple[str, ...], tuple[str, ...]]] = {
    "performance": (
        ("boot.screen = off", "kernel.codec = off", "servers.codec = off", "userspace.codec = off"),
        ("redundancy.enabled = false",),
    ),
    "aging_ram": (
        ("boot.screen = quick", "kernel.codec = secded64", "servers.codec = secded64", "userspace.codec = crc32c"),
        (
            "redundancy.enabled = true",
            "redundancy.default_inflight_ticks = 50",
            "group.net.voters = 2",
            "group.vfs.voters = 1",
        ),
    ),
    "extreme_assurance": (
        ("boot.screen = march_clflush", "servers.codec = replica_crc", "userspace.codec = secded64"),
        (
            "redundancy.enabled = true",
            "redundancy.default_inflight_ticks = 25",
            "group.net.voters = 2",
            "group.vfs.voters = 3",
            "group.vfs.quorum = 2",
        ),
    ),
}

INIT_SCRIPT = (
    b"sleep 1\n"
    b'echo "[LIVE-FAILOVER] probe trigger"\n'
    b'echo "[LIVE-FAILOVER] drv standby serving console"\n'
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)


def _add_tar_entry(archive: tarfile.TarFile, name: str, payload: bytes, mode: int) -> None:
    """Append an in-memory file entry to a USTAR archive."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    info.mtime = 0
    archive.addfile(info, io.BytesIO(payload))


def _verify_profile_presets(repo_root: pathlib.Path, work_dir: pathlib.Path) -> bool:
    """Verify make_ramdisk.py emits expected configs for all three unified profiles."""
    maker = repo_root / "tools" / "make_ramdisk.py"
    for profile, (edac_tokens, red_tokens) in PROFILE_EXPECTATIONS.items():
        tar_path = work_dir / f"profile-{profile}.tar"
        proc = subprocess.run(
            [sys.executable, str(maker), str(tar_path), "--reliability-profile", profile],
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode != 0:
            print(f"make_ramdisk.py failed for profile {profile}: {proc.stderr}", file=sys.stderr)
            return False
        if not _check_profile_tar(tar_path, profile, edac_tokens, red_tokens):
            return False
    return True


def _check_profile_tar(
    tar_path: pathlib.Path,
    profile: str,
    edac_tokens: tuple[str, ...],
    red_tokens: tuple[str, ...],
) -> bool:
    """Check etc/edac.conf and etc/redundancy.conf entries inside a profile tarball."""
    with tarfile.open(tar_path, "r:*") as tar:
        edac_text = tar.extractfile("etc/edac.conf").read().decode("utf-8")
        red_text = tar.extractfile("etc/redundancy.conf").read().decode("utf-8")
    for token in edac_tokens:
        if token not in edac_text:
            print(f"Profile {profile} missing {token!r} in etc/edac.conf", file=sys.stderr)
            return False
    for token in red_tokens:
        if token not in red_text:
            print(f"Profile {profile} missing {token!r} in etc/redundancy.conf", file=sys.stderr)
            return False
    return True


def _disable_edac_scrub(payload: bytes) -> bytes:
    """Patch etc/edac.conf so periodic background scrubbing is disabled."""
    text = payload.decode("utf-8")
    updated = text.replace("scrub.pages_per_tick = 16", "scrub.pages_per_tick = 0")
    if updated == text:
        raise ValueError("Expected scrub.pages_per_tick = 16 in etc/edac.conf")
    return updated.encode("utf-8")


def _set_tight_heartbeat_timeout(payload: bytes) -> bytes:
    """Set heartbeat_ticks to 50 (0.5 s) so sleep 1 (1.0 s) proves live periodic heartbeats."""
    text = payload.decode("utf-8")
    updated = text.replace("redundancy.default_heartbeat_ticks = 500", "redundancy.default_heartbeat_ticks = 50")
    if updated == text:
        raise ValueError("Expected redundancy.default_heartbeat_ticks = 500 in etc/redundancy.conf")
    return updated.encode("utf-8")


def _build_fault_inject_ramdisk(
    src_tar: pathlib.Path,
    dst_tar: pathlib.Path,
    mode_payload: bytes,
    disable_scrub: bool,
) -> None:
    """Clone ramdisk.tar with fault-injection mode trigger, config overrides, and init script."""
    buf = io.BytesIO()
    skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests", "etc/edac_fault_inject", "etc/redundancy.conf"}
    if disable_scrub:
        skipped.add("etc/edac.conf")
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        edac_payload = _disable_edac_scrub(zin.extractfile("etc/edac.conf").read()) if disable_scrub else None
        red_payload = _set_tight_heartbeat_timeout(zin.extractfile("etc/redundancy.conf").read())
        for member in zin.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            payload = zin.extractfile(member) if member.isfile() else None
            zout.addfile(member, payload)
        if edac_payload is not None:
            _add_tar_entry(zout, "etc/edac.conf", edac_payload, 0o644)
        _add_tar_entry(zout, "etc/redundancy.conf", red_payload, 0o644)
        _add_tar_entry(zout, "etc/skip_selftests", b"\n", 0o644)
        _add_tar_entry(zout, "etc/edac_fault_inject", mode_payload, 0o644)
        _add_tar_entry(zout, "etc/init.sh", INIT_SCRIPT, 0o755)
    dst_tar.write_bytes(buf.getvalue())


def _parse_kv_section(text: str) -> dict[str, int]:
    """Parse decimal integer counters from procfs key-value output lines."""
    values: dict[str, int] = {}
    for line in text.splitlines():
        if ":" not in line:
            continue
        key, raw = line.split(":", 1)
        token = raw.strip()
        if token.isdigit():
            values[key.strip()] = int(token)
    return values


def _check_procfs_counters(stdout: str, min_scrubbed: int) -> bool:
    """Assert live /proc/edac and /proc/redundancy counters prove end-to-end fault injection."""
    if "===PROC_REDUNDANCY===" not in stdout:
        print("Missing ===PROC_REDUNDANCY=== delimiter in serial output", file=sys.stderr)
        return False
    before, after = stdout.split("===PROC_REDUNDANCY===", 1)
    edac_vals = _parse_kv_section(before)
    red_vals = _parse_kv_section(after)
    edac_minimums = {
        "CorrectedErrors": 2,
        "UncorrectableErrors": 2,
        "MigratedFrames": 2,
        "QuarantinedFrames": 2,
        "BootScreenedFrames": 64,
        "TrackedPages": 1,
        "ScrubbedPages": min_scrubbed,
    }
    red_minimums = {
        "GroupCount": 3,
        "EdacUeCutovers": 2,
        "Failovers": 2,
        "ActiveReplicas": 1,
    }
    for key, minimum in edac_minimums.items():
        if edac_vals.get(key, 0) < minimum:
            print(f"/proc/edac {key}={edac_vals.get(key)} < {minimum}", file=sys.stderr)
            return False
    for key, minimum in red_minimums.items():
        if red_vals.get(key, 0) < minimum:
            print(f"/proc/redundancy {key}={red_vals.get(key)} < {minimum}", file=sys.stderr)
            return False
    return True


def _run_qemu_smp4(esp_img: pathlib.Path, disk_img: pathlib.Path, ovmf_vars: pathlib.Path) -> str | None:
    """Run QEMU with four CPUs and return serial stdout on expected exit."""
    cmd = [
        "qemu-system-x86_64", "-machine", "q35", "-device", "intel-iommu,intremap=off",
        "-smp", "4", "-m", "256M", "-nographic", "-no-reboot",
        "-netdev", "user,id=net0", "-device", "e1000,netdev=net0",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_img}",
        "-drive", f"if=none,id=disk0,format=raw,file={disk_img}",
        "-device", "ide-hd,drive=disk0,bus=ide.1",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60, check=False)
    if proc.returncode != EXPECTED_EXIT:
        print(f"Unexpected QEMU exit code: {proc.returncode} (expected {EXPECTED_EXIT})", file=sys.stderr)
        print(proc.stdout, file=sys.stderr)
        print(proc.stderr, file=sys.stderr)
        return None
    return proc.stdout


def _check_scenario_output(name: str, cfg: dict[str, object], stdout: str) -> bool:
    """Validate required, forbidden, and ordered serial markers plus procfs counters."""
    required = COMMON_REQUIRED_MARKERS + tuple(cfg["required"])
    for marker in required:
        if marker not in stdout:
            print(f"[{name}] Missing serial marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    for marker in tuple(cfg["forbidden"]):
        if marker in stdout:
            print(f"[{name}] Unexpected serial marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    last_idx = -1
    for marker in tuple(cfg["ordered"]):
        idx = stdout.find(marker)
        if idx <= last_idx:
            print(f"[{name}] Marker out of order: {marker!r} at {idx} (prev {last_idx})", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
        last_idx = idx
    if not _check_procfs_counters(stdout, int(cfg["min_scrubbed"])):
        print(stdout, file=sys.stderr)
        return False
    return True


def _run_scenario(name: str, cfg: dict[str, object], build_dir: pathlib.Path, work: pathlib.Path) -> bool:
    """Provision isolated images, execute one SMP-4 QEMU failover scenario, and validate output."""
    esp_img = work / f"fi-{name}-esp.img"
    disk_img = work / f"fi-{name}-disk.img"
    ovmf_vars = work / f"OVMF_VARS_FI_{name}.fd"
    fi_tar = work / f"fi-{name}-ramdisk.tar"
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    _build_fault_inject_ramdisk(
        build_dir / "ramdisk.tar",
        fi_tar,
        bytes(cfg["payload"]),
        bool(cfg["disable_scrub"]),
    )
    subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(fi_tar), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
    stdout = _run_qemu_smp4(esp_img, disk_img, ovmf_vars)
    if stdout is None:
        return False
    return _check_scenario_output(name, cfg, stdout)


def main() -> int:
    """Run unified profile checks and both live SMP-4 QEMU EDAC UE failover scenarios."""
    if len(sys.argv) != 2:
        print("usage: test_fault_injection.py <build_dir>", file=sys.stderr)
        return 2
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    build_dir = pathlib.Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="victorios-fi-") as tmp:
        work = pathlib.Path(tmp)
        if not _verify_profile_presets(repo_root, work):
            return 1
        for name, cfg in SCENARIOS.items():
            if not _run_scenario(name, cfg, build_dir, work):
                return 1
    print("QEMU SMP-4 live scrub and #PF EDAC UE failover tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
