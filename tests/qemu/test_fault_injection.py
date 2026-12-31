#!/usr/bin/env python3
"""Verify reliability presets and end-to-end SMP-4 EDAC UE failover in QEMU."""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor, as_completed
import io
import os
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading

_OUTPUT_LOCK = threading.Lock()

from fault_inject_blk_scenarios import BLK_SCENARIOS
from fault_inject_edac_scenarios import run_badram_persistence_test, run_ce_migrate_live_test
from fault_inject_posix_scenarios import POSIX_SCENARIOS
from fault_inject_vfs_scenarios import VFS_SCENARIOS

def _resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora, Debian, local, or Homebrew OVMF pair."""
    local = pathlib.Path(__file__).resolve().parent.parent.parent / ".cache/verify-tools/ovmf"
    candidates = (
        (pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"), pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")),
        (pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
        (local / "OVMF_CODE.fd", local / "OVMF_VARS.fd"),
        (pathlib.Path("/opt/homebrew/share/qemu/edk2-x86_64-code.fd"), pathlib.Path("/opt/homebrew/share/qemu/edk2-i386-vars.fd")),
    )
    for code_path, vars_path in candidates:
        if code_path.exists() and vars_path.exists():
            return code_path, vars_path
    return candidates[0]


EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()

COMMON_REQUIRED_MARKERS = (
    "[VICTORIOS] SMP CPUs online: 4/4",
    "[VICTORIOS] EDAC: OK",
    "[VICTORIOS] Redundancy: OK",
    "[VICTORIOS] Fault-inject CE->migrate->quarantine: OK",
    "[VICTORIOS] Fault-inject ReplicaCrc burst heal: OK",
    "[VICTORIOS] Fault-inject UE->redundancy cutover: OK",
    "[VICTORIOS] Live fault-injection suite: PASS",
    "[VICTORIOS] Live drv Active-Standby failover: OK",
    "[VICTORIOS] Live drv Hot-Standby respawned: OK",
    "[LIVE-FAILOVER] drv standby serving console",
    "[FAULT-INJECT] procfs verified",
)

INIT_SCRIPT = (
    b"sleep 1\n"
    b'echo "[LIVE-FAILOVER] probe trigger"\n'
    b'echo "[LIVE-FAILOVER] drv standby serving console"\n'
    b"sleep 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_DOUBLE_SCRUB = (
    b"sleep 2\n"
    b'echo "[LIVE-FAILOVER] probe trigger"\n'
    b'echo "[LIVE-FAILOVER] drv standby serving console"\n'
    b"sleep 2\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_IDLE_STALL = (
    b'echo "[LIVE-FAILOVER] probe trigger"\n'
    b"sleep 1\n"
    b'echo "[LIVE-FAILOVER] drv standby serving console"\n'
    b"sleep 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_VOTED = (
    b"/bin/hello_libc.elf || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_NET_EDAC_UE = (
    b"sleep 1\n"
    b"/bin/hello_libc.elf || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_USER_SIGBUS = (
    b"/tmp/sleep 5\n"
    b"rc=$?\n"
    b'echo "[USER-SIGBUS] victim exit=$rc"\n'
    b'test "$rc" -eq 135 || exit 1\n'
    b'echo "[USER-SIGBUS] SIGBUS containment verified"\n'
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_INFLIGHT_STALL = (
    b'echo "[LIVE-FAILOVER] probe trigger"\n'
    b'echo "[LIVE-FAILOVER] drv standby serving console"\n'
    b"sleep 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

SCENARIOS: dict[str, dict[str, object]] = {
    "scrub": {
        "payload": b"scrub\n",
        "disable_scrub": False,
        "tight_heartbeat": True,
        "inflight_ticks": 50,
        "init_script": INIT_SCRIPT_DOUBLE_SCRUB,
        "required": ("[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",),
        "forbidden": (
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live drv Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 1,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
        "min_marker_counts": {},
    },
    "pf": {
        "payload": b"pf\n",
        "disable_scrub": True,
        "tight_heartbeat": True,
        "inflight_ticks": 50,
        "init_script": INIT_SCRIPT,
        "required": ("[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",),
        "forbidden": (
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live drv Primary EDAC fault planted (pf): OK",
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
        "min_marker_counts": {},
    },
    "idle_stall": {
        "payload": b"idle_stall\n",
        "disable_scrub": True,
        "tight_heartbeat": True,
        "inflight_ticks": 25,
        "init_script": INIT_SCRIPT_IDLE_STALL,
        "required": ("[VICTORIOS] Redundancy heartbeat timeout",),
        "forbidden": (
            "[VICTORIOS] Redundancy inflight timeout",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
        ),
        "ordered": (
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_marker_counts": {},
    },
    "inflight_stall": {
        "payload": b"inflight_stall\n",
        "disable_scrub": True,
        "tight_heartbeat": False,
        "inflight_ticks": 25,
        "init_script": INIT_SCRIPT_INFLIGHT_STALL,
        "required": ("[VICTORIOS] Redundancy inflight timeout",),
        "forbidden": (
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
        ),
        "ordered": (
            "[VICTORIOS] Redundancy inflight timeout",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_marker_counts": {},
    },
    "double_scrub": {
        "payload": b"double_scrub\n",
        "disable_scrub": False,
        "tight_heartbeat": True,
        "inflight_ticks": 50,
        "init_script": INIT_SCRIPT_DOUBLE_SCRUB,
        "required": ("[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",),
        "forbidden": (
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live drv Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live drv Active-Standby failover: OK",
            "[LIVE-FAILOVER] drv standby serving console",
            "[FAULT-INJECT] procfs verified",
        ),
        "min_scrubbed": 1,
        "min_failovers": 3,
        "min_ue_cutovers": 3,
        "min_standby": 1,
        "min_marker_counts": {
            "[VICTORIOS] Live drv Active-Standby failover: OK": 2,
            "[VICTORIOS] Live drv Hot-Standby respawned: OK": 2,
        },
    },
    "vote_lockstep": {
        "payload": b"vote_lockstep\n",
        "disable_scrub": True,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "net_group": (2, 2, 1),
        "init_script": INIT_SCRIPT_VOTED,
        "required": (
            "[VICTORIOS] Live voted IPC Simplex fallback: OK",
            "[VICTORIOS] Net socket smoke: OK",
            "[VICTORIOS] Net ping 10.0.2.2: OK",
        ),
        "forbidden": (
            "[VICTORIOS] Live voted IPC TMR divergence masked: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live voted IPC Simplex fallback: OK",
            "[VICTORIOS] Net socket smoke: OK",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_voted_commits": 2,
        "min_divergences": 2,
        "min_simplex": 1,
        "max_quorum_failures": 0,
    },
    "vote_tmr": {
        "payload": b"vote_tmr\n",
        "disable_scrub": True,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "net_group": (3, 2, 1),
        "init_script": INIT_SCRIPT_VOTED,
        "required": (
            "[VICTORIOS] Live voted IPC TMR divergence masked: OK",
            "[VICTORIOS] Net socket smoke: OK",
            "[VICTORIOS] Net ping 10.0.2.2: OK",
        ),
        "forbidden": (
            "[VICTORIOS] Live voted IPC Simplex fallback: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live voted IPC TMR divergence masked: OK",
            "[VICTORIOS] Net socket smoke: OK",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_voted_commits": 5,
        "min_divergences": 1,
        "min_simplex": 0,
        "max_quorum_failures": 0,
        "max_simplex": 0,
    },
    "net_edac_ue": {
        "payload": b"net_edac_ue\n",
        "disable_scrub": False,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "net_group": (3, 2, 1),
        "init_script": INIT_SCRIPT_NET_EDAC_UE,
        "required": (
            "[VICTORIOS] Live voted net EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live voted net replica quarantined: OK",
            "[VICTORIOS] Net ping 10.0.2.2: OK",
            "[VICTORIOS] Net socket smoke: OK",
        ),
        "forbidden": (
            "[VICTORIOS] Live voted IPC Simplex fallback: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live voted net EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live voted net replica quarantined: OK",
            "[VICTORIOS] Net ping 10.0.2.2: OK",
            "[VICTORIOS] Net socket smoke: OK",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 1,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
        "min_voted_commits": 5,
        "min_divergences": 0,
        "min_simplex": 0,
        "max_quorum_failures": 0,
        "max_simplex": 0,
    },
    "user_sigbus": {
        "payload": b"user_sigbus\n",
        "disable_scrub": False,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "init_script": INIT_SCRIPT_USER_SIGBUS,
        "required": (
            "[VICTORIOS] Live user CRC32C EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->SIGBUS: OK",
            "[USER-SIGBUS] SIGBUS containment verified",
        ),
        "forbidden": (
            "[VICTORIOS] PANIC:",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live user CRC32C EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->SIGBUS: OK",
            "[USER-SIGBUS] SIGBUS containment verified",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 1,
        "min_failovers": 1,
        "min_ue_cutovers": 1,
        "min_edac_ue": 2,
        "min_standby": 1,
    },
}
SCENARIOS.update(VFS_SCENARIOS)
SCENARIOS.update(BLK_SCENARIOS)
SCENARIOS.update(POSIX_SCENARIOS)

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
            "group.blk.service_id = 2",
            "group.blk.standbys = 1",
            "group.net.voters = 2",
            "group.vfs.voters = 1",
        ),
    ),
    "extreme_assurance": (
        ("boot.screen = march_clflush", "servers.codec = replica_crc", "userspace.codec = secded64"),
        (
            "redundancy.enabled = true",
            "redundancy.default_inflight_ticks = 25",
            "group.blk.service_id = 2",
            "group.blk.standbys = 1",
            "group.net.voters = 2",
            "group.vfs.voters = 3",
            "group.vfs.quorum = 2",
        ),
    ),
}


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


def _patch_group_tuple(text: str, prefix: str, defaults: tuple[int, int, int], target: tuple[int, int, int]) -> str:
    """Replace voters, quorum, and standbys entries for one service group in etc/redundancy.conf."""
    updated = text
    for field, old_v, new_v in zip(("voters", "quorum", "standbys"), defaults, target, strict=True):
        key = f"{prefix}.{field} = {old_v}"
        if key not in updated:
            raise ValueError(f"Expected {key!r} in etc/redundancy.conf")
        updated = updated.replace(key, f"{prefix}.{field} = {new_v}")
    return updated


def _configure_redundancy_timeouts(
    payload: bytes,
    tight_heartbeat: bool,
    inflight_ticks: int,
    net_group: tuple[int, int, int] | None = None,
    vfs_group: tuple[int, int, int] | None = None,
) -> bytes:
    """Configure watchdog timeouts and optional group tuples inside etc/redundancy.conf."""
    text = payload.decode("utf-8")
    updated = text
    if tight_heartbeat:
        updated = updated.replace(
            "redundancy.default_heartbeat_ticks = 500",
            "redundancy.default_heartbeat_ticks = 50",
        )
        if updated == text:
            raise ValueError("Expected redundancy.default_heartbeat_ticks = 500 in etc/redundancy.conf")
    if inflight_ticks != 50:
        before_inf = updated
        updated = updated.replace(
            "redundancy.default_inflight_ticks = 50",
            f"redundancy.default_inflight_ticks = {inflight_ticks}",
        )
        if updated == before_inf:
            raise ValueError("Expected redundancy.default_inflight_ticks = 50 in etc/redundancy.conf")
    if net_group is not None:
        updated = _patch_group_tuple(updated, "group.net", (2, 2, 1), net_group)
    if vfs_group is not None:
        updated = _patch_group_tuple(updated, "group.vfs", (3, 2, 1), vfs_group)
    return updated.encode("utf-8")


def _clone_tar_members(
    zin: tarfile.TarFile, zout: tarfile.TarFile, skipped: set[str], add_tmp_sleep: bool
) -> None:
    """Copy non-skipped tar members and optionally duplicate `bin/xcu` as `/tmp/sleep`."""
    xcu_payload: bytes | None = None
    for member in zin.getmembers():
        norm_name = member.name.lstrip("./")
        if norm_name in skipped:
            continue
        payload = zin.extractfile(member) if member.isfile() else None
        if add_tmp_sleep and norm_name == "bin/xcu" and payload is not None:
            xcu_payload = payload.read()
            zout.addfile(member, io.BytesIO(xcu_payload))
        else:
            zout.addfile(member, payload)
    if add_tmp_sleep and xcu_payload is not None:
        _add_tar_entry(zout, "tmp/sleep", xcu_payload, 0o755)


def _build_fault_inject_ramdisk(src_tar: pathlib.Path, dst_tar: pathlib.Path, cfg: dict[str, object]) -> None:
    """Clone ramdisk.tar with fault-injection mode trigger, config overrides, and init script."""
    buf = io.BytesIO()
    disable_scrub = bool(cfg["disable_scrub"])
    net_group = cfg.get("net_group")
    vfs_group = cfg.get("vfs_group")
    skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests", "etc/edac_fault_inject", "etc/redundancy.conf"}
    if disable_scrub:
        skipped.add("etc/edac.conf")
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        edac_payload = _disable_edac_scrub(zin.extractfile("etc/edac.conf").read()) if disable_scrub else None
        red_payload = _configure_redundancy_timeouts(
            zin.extractfile("etc/redundancy.conf").read(),
            bool(cfg["tight_heartbeat"]),
            int(cfg["inflight_ticks"]),
            net_group if isinstance(net_group, tuple) else None,
            vfs_group if isinstance(vfs_group, tuple) else None,
        )
        _clone_tar_members(zin, zout, skipped, cfg["payload"] == b"user_sigbus\n")
        if edac_payload is not None:
            _add_tar_entry(zout, "etc/edac.conf", edac_payload, 0o644)
        _add_tar_entry(zout, "etc/redundancy.conf", red_payload, 0o644)
        _add_tar_entry(zout, "etc/skip_selftests", b"\n", 0o644)
        _add_tar_entry(zout, "etc/edac_fault_inject", bytes(cfg["payload"]), 0o644)
        _add_tar_entry(zout, "etc/init.sh", bytes(cfg["init_script"]), 0o755)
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


def _check_procfs_counters(stdout: str, cfg: dict[str, object]) -> bool:
    """Assert live /proc/edac and /proc/redundancy counters prove end-to-end fault injection."""
    if "===PROC_REDUNDANCY===" not in stdout:
        print("Missing ===PROC_REDUNDANCY=== delimiter in serial output", file=sys.stderr)
        return False
    before, after = stdout.split("===PROC_REDUNDANCY===", 1)
    edac_vals = _parse_kv_section(before)
    red_vals = _parse_kv_section(after)
    edac_minimums = {
        "CorrectedErrors": 2,
        "UncorrectableErrors": int(cfg.get("min_edac_ue", cfg["min_ue_cutovers"])),
        "MigratedFrames": 2,
        "QuarantinedFrames": 2,
        "BootScreenedFrames": 64,
        "TrackedPages": 1,
        "ScrubbedPages": int(cfg["min_scrubbed"]),
    }
    red_minimums = {
        "GroupCount": 4,
        "EdacUeCutovers": int(cfg["min_ue_cutovers"]),
        "Failovers": int(cfg["min_failovers"]),
        "ActiveReplicas": 1,
        "StandbyReplicas": int(cfg["min_standby"]),
        "VotedCommits": int(cfg.get("min_voted_commits", 0)),
        "Divergences": int(cfg.get("min_divergences", 0)),
        "SimplexFallbacks": int(cfg.get("min_simplex", 0)),
    }
    for key, minimum in edac_minimums.items():
        if edac_vals.get(key, 0) < minimum:
            print(f"/proc/edac {key}={edac_vals.get(key)} < {minimum}", file=sys.stderr)
            return False
    for key, minimum in red_minimums.items():
        if red_vals.get(key, 0) < minimum:
            print(f"/proc/redundancy {key}={red_vals.get(key)} < {minimum}", file=sys.stderr)
            return False
    if "max_quorum_failures" in cfg and red_vals.get("QuorumFailures", 0) > int(cfg["max_quorum_failures"]):
        print(f"/proc/redundancy QuorumFailures={red_vals.get('QuorumFailures')} > {cfg['max_quorum_failures']}", file=sys.stderr)
        return False
    if "max_simplex" in cfg and red_vals.get("SimplexFallbacks", 0) > int(cfg["max_simplex"]):
        print(f"/proc/redundancy SimplexFallbacks={red_vals.get('SimplexFallbacks')} > {cfg['max_simplex']}", file=sys.stderr)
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


def _check_respawn_order(name: str, cfg: dict[str, object], stdout: str) -> bool:
    """Verify failover precedes respawn and respawn precedes procfs verification."""
    if bool(cfg.get("skip_common_drv", False)):
        return True
    f_idx = stdout.find("[VICTORIOS] Live drv Active-Standby failover: OK")
    r_idx = stdout.find("[VICTORIOS] Live drv Hot-Standby respawned: OK")
    p_idx = stdout.find("[FAULT-INJECT] procfs verified")
    if not (f_idx < r_idx < p_idx):
        print(f"[{name}] Respawn order invalid: failover={f_idx} respawn={r_idx} procfs={p_idx}", file=sys.stderr)
        print(stdout, file=sys.stderr)
        return False
    return True


def _check_marker_counts(name: str, cfg: dict[str, object], stdout: str) -> bool:
    """Verify repeated serial markers meet configured minimum occurrence counts."""
    for marker, min_count in dict(cfg.get("min_marker_counts", {})).items():
        actual = stdout.count(marker)
        if actual < int(min_count):
            print(f"[{name}] Marker {marker!r} count={actual} < {min_count}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    return True


def _check_scenario_output(name: str, cfg: dict[str, object], stdout: str) -> bool:
    """Validate required, forbidden, repeated, and ordered serial markers plus procfs counters."""
    base_markers = (
        (
            "[VICTORIOS] SMP CPUs online: 4/4",
            "[VICTORIOS] EDAC: OK",
            "[VICTORIOS] Redundancy: OK",
            "[VICTORIOS] Live fault-injection suite: PASS",
            "[FAULT-INJECT] procfs verified",
        )
        if bool(cfg.get("skip_common_drv", False))
        else COMMON_REQUIRED_MARKERS
    )
    for marker in base_markers + tuple(cfg["required"]):
        if marker not in stdout:
            print(f"[{name}] Missing serial marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    for marker in tuple(cfg["forbidden"]):
        if marker in stdout:
            print(f"[{name}] Unexpected serial marker: {marker!r}", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
    if not _check_marker_counts(name, cfg, stdout):
        return False
    last_idx = -1
    for marker in tuple(cfg["ordered"]):
        idx = stdout.find(marker)
        if idx <= last_idx:
            print(f"[{name}] Marker out of order: {marker!r} at {idx} (prev {last_idx})", file=sys.stderr)
            print(stdout, file=sys.stderr)
            return False
        last_idx = idx
    if not _check_procfs_counters(stdout, cfg):
        print(stdout, file=sys.stderr)
        return False
    return _check_respawn_order(name, cfg, stdout)


def _run_scenario(name: str, cfg: dict[str, object], build_dir: pathlib.Path, work: pathlib.Path) -> bool:
    """Provision isolated images, execute one SMP-4 QEMU failover scenario, and validate output."""
    esp_img = work / f"fi-{name}-esp.img"
    disk_img = work / f"fi-{name}-disk.img"
    ovmf_vars = work / f"OVMF_VARS_FI_{name}.fd"
    fi_tar = work / f"fi-{name}-ramdisk.tar"
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    _build_fault_inject_ramdisk(build_dir / "ramdisk.tar", fi_tar, cfg)
    subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(fi_tar), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
    stdout = _run_qemu_smp4(esp_img, disk_img, ovmf_vars)
    if stdout is None:
        return False
    return _check_scenario_output(name, cfg, stdout)


def _parse_cli_args(argv: list[str]) -> tuple[pathlib.Path, int] | None:
    """Parse `<build_dir>` and optional `--jobs N` for parallel QEMU execution."""
    if len(argv) < 2:
        print("usage: test_fault_injection.py <build_dir> [--jobs N]", file=sys.stderr)
        return None
    build_dir = pathlib.Path(argv[1]).resolve()
    raw_env = os.environ.get("VICTORIOS_QEMU_JOBS", "").strip()
    jobs = int(raw_env) if raw_env.isdigit() else max(1, min(2, os.cpu_count() or 1))
    if len(argv) == 4 and argv[2] == "--jobs" and argv[3].isdigit():
        jobs = int(argv[3])
    elif len(argv) != 2:
        print("usage: test_fault_injection.py <build_dir> [--jobs N]", file=sys.stderr)
        return None
    return build_dir, max(1, jobs)


def _run_jobs_parallel(jobs_list: list[tuple[str, object]], max_workers: int) -> bool:
    """Run isolated QEMU fault-injection jobs with bounded parallelism and fail-fast cancellation."""
    if max_workers <= 1 or len(jobs_list) <= 1:
        return all(fn() for _, fn in jobs_list)  # type: ignore[operator]
    pool = ThreadPoolExecutor(max_workers=min(max_workers, len(jobs_list)))
    try:
        future_map = {pool.submit(fn): name for name, fn in jobs_list}  # type: ignore[arg-type]
        for fut in as_completed(future_map):
            name = future_map[fut]
            if not fut.result():
                with _OUTPUT_LOCK:
                    print(f"Fault-injection scenario failed: {name}", file=sys.stderr)
                pool.shutdown(wait=True, cancel_futures=True)
                return False
        return True
    finally:
        pool.shutdown(wait=True, cancel_futures=True)


def main() -> int:
    """Run unified profile checks and all live SMP-4 QEMU fault-injection scenarios."""
    parsed = _parse_cli_args(sys.argv)
    if parsed is None:
        return 2
    build_dir, jobs = parsed
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    with tempfile.TemporaryDirectory(prefix="victorios-fi-") as tmp:
        work = pathlib.Path(tmp)
        if not _verify_profile_presets(repo_root, work):
            return 1
        jobs_list: list[tuple[str, object]] = [
            (name, lambda n=name, c=cfg: _run_scenario(n, c, build_dir, work))
            for name, cfg in SCENARIOS.items()
        ]
        jobs_list.append(("badram_persist", lambda: run_badram_persistence_test(build_dir, OVMF_VARS_SRC, _run_qemu_smp4)))
        jobs_list.append(("ce_migrate", lambda: run_ce_migrate_live_test(build_dir, OVMF_VARS_SRC, _run_qemu_smp4)))
        if not _run_jobs_parallel(jobs_list, jobs):
            return 1
    print("QEMU SMP-4 live scrub, #PF EDAC UE failover, bad-RAM persistence, and CE migration tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
