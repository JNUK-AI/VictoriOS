#!/usr/bin/env python3
"""Run a multi-minute `-smp 4` `extreme_assurance` soak test under `QEMU`/`KVM`."""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import io
import json
import math
import os
import pathlib
import re
import selectors
import shutil
import statistics
import subprocess
import sys
import tarfile
import tempfile
import time
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))
from bench_core_os_assurance import extract_safe_tar_member
sys.path.insert(0, str(REPO_ROOT / "tests" / "qemu"))

from bench_core_os import compile_benchmark  # noqa: E402
from bench_core_os_assurance import resolve_profile_overrides, validate_profile_build_compat  # noqa: E402
from qemu_kvm import apply_kvm_flags, check_kvm_available, resolve_ovmf_paths  # noqa: E402

OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()
QEMU_SUCCESS_EXIT = (0x10 << 1) | 1
SUMMARY_RE = re.compile(r"\[BENCH\] SUMMARY passed=(\d+) failed=(\d+)")
MEMFREE_RE = re.compile(r"^MemFree:\s+(\d+)\s+kB", re.MULTILINE)
FORBIDDEN_MARKERS: tuple[str, ...] = (
    "Unexpected interrupt",
    "M3 self-test FAIL",
    "Redundancy heartbeat timeout",
    "Redundancy inflight timeout",
    "[SOAK] FAIL",
    "quorum failure",
)


@dataclass(frozen=True)
class SoakConfig:
    """Configuration options for one soak execution."""

    build_dir: pathlib.Path
    duration_s: int
    smp: int
    kvm: bool
    profile: str
    json_out: pathlib.Path | None


@dataclass
class WaveRecord:
    """Telemetry snapshot recorded at the end of one guest soak wave."""

    wave: int
    guest_elapsed_s: int
    host_wall_s: float
    bench_rc: int
    bench_passed: int
    bench_failed: int
    edac: dict[str, int]
    redundancy: dict[str, int]
    active_procs: int
    mem_free_kb: int


@dataclass
class SoakStreamParser:
    """Incremental parser for guest soak serial output and wave snapshots."""

    t_start: float
    t_last_wave: float
    waves: list[WaveRecord] = field(default_factory=list)
    forbidden_hits: list[str] = field(default_factory=list)
    recent_lines: list[str] = field(default_factory=list)
    smp_online_line: str = ""
    complete_waves: int = 0
    complete_elapsed_s: int = 0
    completed: bool = False
    _last_passed: int = 0
    _last_failed: int = -1
    _start_uptime_s: int = 0
    _pending_meta: tuple[int, int, int, float] | None = None
    _section: str = ""
    _bufs: dict[str, list[str]] = field(default_factory=dict)

    def process_line(self, line: str, now: float) -> None:
        """Consume one complete serial line and update soak state."""
        self.recent_lines.append(line.rstrip())
        if len(self.recent_lines) > 60:
            self.recent_lines.pop(0)
        for token in FORBIDDEN_MARKERS:
            if token in line:
                self.forbidden_hits.append(line.strip())
        if "[VICTORIOS] SMP CPUs online:" in line:
            self.smp_online_line = line.strip()
        if m_sum := SUMMARY_RE.search(line):
            self._last_passed = int(m_sum.group(1))
            self._last_failed = int(m_sum.group(2))
            return
        if "[SOAK] COMPLETE" in line:
            self.completed = True
            self.complete_waves = len(self.waves)
            self.complete_elapsed_s = self.waves[-1].guest_elapsed_s if self.waves else 0
            return
        self._process_wave_line(line, now)

    def _process_wave_line(self, line: str, now: float) -> None:
        """Track wave header markers and section bodies."""
        stripped = line.strip()
        if stripped == "[SOAK] START_UPTIME":
            self._section = "start_uptime"
            return
        if self._section == "start_uptime":
            self._start_uptime_s = _parse_uptime_s(stripped)
            self._section = ""
            return
        if stripped == "[SOAK] WAVE_MARK":
            wall_s = now - self.t_last_wave
            self.t_last_wave = now
            self._pending_meta = (len(self.waves) + 1, 0, 0, wall_s)
            self._section = "wave_uptime"
            self._bufs = {"edac": [], "red": [], "load": [], "mem": []}
            return
        if self._pending_meta is None:
            return
        if self._section == "wave_uptime":
            uptime_s = _parse_uptime_s(stripped)
            elapsed_s = max(0, uptime_s - self._start_uptime_s)
            wave_num, _, bench_rc, wall_s = self._pending_meta
            self._pending_meta = (wave_num, elapsed_s, bench_rc, wall_s)
            self._section = ""
            return
        self._process_section_line(stripped)

    def _process_section_line(self, stripped: str) -> None:
        """Route one telemetry section header or payload line into buffers."""
        section_map = {
            "===SOAK_EDAC===": "edac",
            "===SOAK_RED===": "red",
            "===SOAK_LOAD===": "load",
            "===SOAK_MEM===": "mem",
        }
        if stripped in section_map:
            self._section = section_map[stripped]
        elif stripped == "===SOAK_END===":
            self._finalise_wave()
        elif self._section:
            self._bufs[self._section].append(stripped)

    def _finalise_wave(self) -> None:
        """Build and append one `WaveRecord` from buffered section text."""
        assert self._pending_meta is not None
        wave_num, guest_elapsed, bench_rc, wall_s = self._pending_meta
        rec = WaveRecord(
            wave=wave_num,
            guest_elapsed_s=guest_elapsed,
            host_wall_s=round(wall_s, 3),
            bench_rc=bench_rc,
            bench_passed=self._last_passed,
            bench_failed=self._last_failed,
            edac=_parse_kv("\n".join(self._bufs.get("edac", []))),
            redundancy=_parse_kv("\n".join(self._bufs.get("red", []))),
            active_procs=_parse_active_procs("\n".join(self._bufs.get("load", []))),
            mem_free_kb=_parse_mem_free("\n".join(self._bufs.get("mem", []))),
        )
        self.waves.append(rec)
        self._pending_meta = None
        self._section = ""
        self._last_passed = 0
        self._last_failed = -1
        print(
            f"[SOAK] wave={rec.wave} guest_s={rec.guest_elapsed_s}s host_s={rec.host_wall_s:.2f}s "
            f"passed={rec.bench_passed} failed={rec.bench_failed} "
            f"scrub={rec.edac.get('ScrubbedPages', -1)} voted={rec.redundancy.get('VotedCommits', -1)} "
            f"memfree_kb={rec.mem_free_kb} procs={rec.active_procs}",
            flush=True,
        )


def _parse_kv(section: str) -> dict[str, int]:
    """Parse `Key: decimal` lines from procfs telemetry output."""
    out: dict[str, int] = {}
    for line in section.splitlines():
        if ":" not in line:
            continue
        key, raw = line.split(":", 1)
        val = raw.strip()
        if val.isdigit():
            out[key.strip()] = int(val)
    return out


def _parse_active_procs(section: str) -> int:
    """Extract the denominator from `/proc/loadavg` `runnable/total` field."""
    parts = section.split()
    if len(parts) < 4 or "/" not in parts[3]:
        return -1
    total = parts[3].split("/", 1)[1]
    return int(total) if total.isdigit() else -1


def _parse_mem_free(section: str) -> int:
    """Extract `MemFree` in kilobytes from `/proc/meminfo`."""
    match = MEMFREE_RE.search(section)
    return int(match.group(1)) if match else -1


def _add_tar_bytes(tar: tarfile.TarFile, name: str, payload: bytes, mode: int) -> None:
    """Append one deterministic `USTAR` file entry to `tar`."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    info.mtime = 0
    tar.addfile(info, io.BytesIO(payload))


def _parse_uptime_s(line: str) -> int:
    """Parse integer seconds from the first `/proc/uptime` field."""
    first = line.split(None, 1)[0] if line.strip() else "0"
    secs = first.split(".", 1)[0]
    return int(secs) if secs.isdigit() else 0


def _build_wave_script() -> bytes:
    """Generate one flat `POSIX` shell wave script compatible with `xcu_sh`."""
    lines = [
        "/bin/core_os_bench --assurance || exit 1",
        "rm -rf /tmp/soak_work /mnt/soak_probe.txt",
        "mkdir -p /tmp/soak_work || exit 1",
        'echo "soak-probe" > /tmp/soak_work/a.txt || exit 1',
        "cp /tmp/soak_work/a.txt /tmp/soak_work/b.txt || exit 1",
        'grep -q "soak-probe" /tmp/soak_work/b.txt || exit 1',
        "wc -l < /tmp/soak_work/b.txt > /dev/null || exit 1",
        "rm -rf /tmp/soak_work || exit 1",
        'echo "ext2-probe" > /mnt/soak_probe.txt || exit 1',
        "cat /mnt/soak_probe.txt > /dev/null || exit 1",
        "rm -f /mnt/soak_probe.txt || exit 1",
        'echo "[SOAK] WAVE_MARK"',
        "cat /proc/uptime || exit 1",
        'echo "===SOAK_EDAC==="',
        "cat /proc/edac || exit 1",
        'echo "===SOAK_RED==="',
        "cat /proc/redundancy || exit 1",
        'echo "===SOAK_LOAD==="',
        "cat /proc/loadavg || exit 1",
        'echo "===SOAK_MEM==="',
        "cat /proc/meminfo || exit 1",
        'echo "===SOAK_END==="',
    ]
    return ("\n".join(lines) + "\n").encode("utf-8")


def _build_batch_script() -> bytes:
    """Generate a 10-wave batch script well within `xcu_sh` buffer limits."""
    return ("".join("/bin/sh /bin/soak_wave.sh || exit 1\n" for _ in range(10))).encode("utf-8")


def _build_guest_init(duration_s: int) -> bytes:
    """Generate a compact two-level `etc/init.sh` for repeated soak waves."""
    target_waves = max(4, math.ceil(duration_s / 0.32))
    batches, remainder = divmod(target_waves, 10)
    lines = ['echo "[SOAK] START_UPTIME"', "cat /proc/uptime || exit 1"]
    lines.extend("/bin/sh /bin/soak_batch.sh || exit 1" for _ in range(batches))
    lines.extend("/bin/sh /bin/soak_wave.sh || exit 1" for _ in range(remainder))
    lines.append('echo "[SOAK] COMPLETE"')
    return ("\n".join(lines) + "\n").encode("utf-8")


def _build_soak_ramdisk(src_tar: pathlib.Path, bench_elf: pathlib.Path, dst_tar: pathlib.Path, cfg: SoakConfig) -> None:
    """Create the soak ramdisk with profile configs, benchmark binary, and init loop."""
    overrides = resolve_profile_overrides(cfg.profile)
    skipped = {
        "etc/init.sh",
        "etc/interactive",
        "etc/skip_selftests",
        "bin/core_os_bench",
        "bin/soak_wave.sh",
        "bin/soak_batch.sh",
    }
    if overrides is not None:
        skipped.update({"etc/edac.conf", "etc/redundancy.conf"})
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            handle = extract_safe_tar_member(zin, member)
            zout.addfile(member, handle)
        if overrides is not None:
            _add_tar_bytes(zout, "etc/edac.conf", overrides[0], 0o644)
            _add_tar_bytes(zout, "etc/redundancy.conf", overrides[1], 0o644)
        _add_tar_bytes(zout, "bin/core_os_bench", bench_elf.read_bytes(), 0o755)
        _add_tar_bytes(zout, "bin/soak_wave.sh", _build_wave_script(), 0o755)
        _add_tar_bytes(zout, "bin/soak_batch.sh", _build_batch_script(), 0o755)
        _add_tar_bytes(zout, "etc/skip_selftests", b"\n", 0o644)
        _add_tar_bytes(zout, "etc/init.sh", _build_guest_init(cfg.duration_s), 0o755)
    dst_tar.write_bytes(buf.getvalue())


def _build_qemu_cmd(cfg: SoakConfig, esp: pathlib.Path, disk: pathlib.Path, ovmf_vars: pathlib.Path) -> list[str]:
    """Build the `QEMU` command line for the soak run."""
    cmd = [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-device",
        "intel-iommu,intremap=off",
        "-smp",
        str(cfg.smp),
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
        f"format=raw,file={esp}",
        "-drive",
        f"if=none,id=disk0,format=raw,file={disk}",
        "-device",
        "ide-hd,drive=disk0,bus=ide.1",
        "-device",
        "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    return apply_kvm_flags(cmd, cfg.kvm)


def _stream_soak(proc: subprocess.Popen[bytes], parser: SoakStreamParser, timeout_s: int) -> int:
    """Read `QEMU` stdout incrementally until exit or watchdog timeout."""
    assert proc.stdout is not None
    sel = selectors.DefaultSelector()
    fd = proc.stdout.fileno()
    os.set_blocking(fd, False)
    sel.register(fd, selectors.EVENT_READ)
    deadline = parser.t_start + timeout_s
    pending = bytearray()
    try:
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0.0:
                proc.kill()
                proc.wait(timeout=5)
                raise TimeoutError(f"Soak timed out after {timeout_s} s")
            if not sel.select(timeout=min(1.0, remaining)):
                if proc.poll() is not None:
                    break
                continue
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            pending.extend(chunk)
            while (nl := pending.find(b"\n")) >= 0:
                raw = bytes(pending[:nl])
                del pending[: nl + 1]
                parser.process_line(raw.decode("utf-8", errors="replace").rstrip("\r"), time.monotonic())
        if pending:
            parser.process_line(pending.decode("utf-8", errors="replace").rstrip("\r"), time.monotonic())
        return proc.wait(timeout=15.0)
    finally:
        sel.close()


def _check_edac_and_redundancy(waves: list[WaveRecord], errors: list[str]) -> None:
    """Verify monotonic health counters and zero faults across all waves."""
    first, last = waves[0], waves[-1]
    zero_red_keys = ("QuorumFailures", "Divergences", "Failovers", "EdacUeCutovers", "SimplexFallbacks")
    for w in waves:
        if w.edac.get("UncorrectableErrors", -1) != 0:
            errors.append(f"Wave {w.wave}: UncorrectableErrors={w.edac.get('UncorrectableErrors')}")
        for key in zero_red_keys:
            if w.redundancy.get(key, -1) != 0:
                errors.append(f"Wave {w.wave}: {key}={w.redundancy.get(key)}")
        if w.redundancy.get("ActiveReplicas") != first.redundancy.get("ActiveReplicas"):
            errors.append(f"Wave {w.wave}: ActiveReplicas drifted")
        if w.redundancy.get("StandbyReplicas") != first.redundancy.get("StandbyReplicas"):
            errors.append(f"Wave {w.wave}: StandbyReplicas drifted")
    if last.edac.get("ScrubbedPages", 0) <= first.edac.get("ScrubbedPages", 0):
        errors.append("ScrubbedPages did not strictly increase")
    if last.edac.get("TrackedPages", 0) - first.edac.get("TrackedPages", 0) > 256:
        errors.append(f"TrackedPages grew by >256: {first.edac.get('TrackedPages')} -> {last.edac.get('TrackedPages')}")
    if last.redundancy.get("VotedCommits", 0) <= first.redundancy.get("VotedCommits", 0):
        errors.append("VotedCommits did not strictly increase")


def _check_wave_metrics(waves: list[WaveRecord], errors: list[str]) -> None:
    """Validate per-wave benchmark outcomes, latency stability, and leak bounds."""
    for w in waves:
        if w.bench_rc != 0 or w.bench_failed != 0 or w.bench_passed < 34:
            errors.append(
                f"Wave {w.wave} benchmark invalid: rc={w.bench_rc} passed={w.bench_passed} failed={w.bench_failed}"
            )
    wave_times = [w.host_wall_s for w in waves]
    median_s = statistics.median(wave_times)
    if max(wave_times) > max(15.0, 3.0 * median_s):
        errors.append(f"Wave latency spike: max={max(wave_times):.2f}s median={median_s:.2f}s")
    _check_edac_and_redundancy(waves, errors)
    first, last = waves[0], waves[-1]
    if last.active_procs - first.active_procs > 4:
        errors.append(f"Active process leak: {first.active_procs} -> {last.active_procs}")
    if first.mem_free_kb - last.mem_free_kb > 8192:
        errors.append(f"MemFree drop > 8192 kB: {first.mem_free_kb} -> {last.mem_free_kb}")


def _evaluate_soak(cfg: SoakConfig, parser: SoakStreamParser, qemu_rc: int) -> list[str]:
    """Validate all soak invariants and return any failure descriptions."""
    errors: list[str] = []
    expected_online = f"[VICTORIOS] SMP CPUs online: {cfg.smp}/{cfg.smp}"
    if qemu_rc != QEMU_SUCCESS_EXIT:
        errors.append(f"Unexpected QEMU exit code {qemu_rc} (expected {QEMU_SUCCESS_EXIT})")
    if expected_online not in parser.smp_online_line:
        errors.append(f"Missing {expected_online!r} (got {parser.smp_online_line!r})")
    if not parser.completed:
        errors.append("Missing [SOAK] COMPLETE marker")
    if parser.complete_elapsed_s < int(cfg.duration_s * 0.9):
        errors.append(
            f"Guest elapsed {parser.complete_elapsed_s}s < required {int(cfg.duration_s * 0.9)}s"
        )
    if parser.forbidden_hits:
        errors.append(f"Forbidden serial lines detected: {parser.forbidden_hits[:3]}")
    min_waves = max(2, cfg.duration_s // 20)
    if len(parser.waves) < min_waves:
        errors.append(f"Too few waves: {len(parser.waves)} < {min_waves}")
        return errors
    _check_wave_metrics(parser.waves, errors)
    return errors


def _build_report(cfg: SoakConfig, parser: SoakStreamParser, qemu_rc: int, errors: list[str]) -> dict[str, Any]:
    """Assemble a JSON-serialisable summary report for the soak run."""
    wave_times = [w.host_wall_s for w in parser.waves]
    return {
        "profile": cfg.profile,
        "smp": cfg.smp,
        "kvm": cfg.kvm,
        "duration_s": cfg.duration_s,
        "qemu_rc": qemu_rc,
        "completed": parser.completed,
        "waves_completed": len(parser.waves),
        "guest_elapsed_s": parser.complete_elapsed_s,
        "median_wave_s": round(statistics.median(wave_times), 3) if wave_times else 0.0,
        "max_wave_s": round(max(wave_times), 3) if wave_times else 0.0,
        "passed": not errors,
        "errors": errors,
        "waves": [w.__dict__ for w in parser.waves],
    }


def _parse_args() -> SoakConfig:
    """Parse CLI options into a validated `SoakConfig`."""
    parser = argparse.ArgumentParser(description="Multi-minute KVM extreme_assurance soak test.")
    parser.add_argument("build_dir", nargs="?", default="build")
    parser.add_argument("--duration-s", type=int, default=180)
    parser.add_argument("--smp", type=int, default=4)
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument(
        "--profile",
        choices=("performance", "aging_ram", "extreme_assurance"),
        default="extreme_assurance",
    )
    parser.add_argument("--json-out", default=None)
    ns = parser.parse_args()
    if ns.duration_s < 10:
        parser.error("--duration-s must be >= 10")
    if ns.smp < 1:
        parser.error("--smp must be >= 1")
    return SoakConfig(
        build_dir=pathlib.Path(ns.build_dir).resolve(),
        duration_s=ns.duration_s,
        smp=ns.smp,
        kvm=bool(ns.kvm),
        profile=ns.profile,
        json_out=pathlib.Path(ns.json_out).resolve() if ns.json_out else None,
    )


def main() -> int:
    """Build the soak ramdisk, run `QEMU`, evaluate invariants, and save telemetry."""
    cfg = _parse_args()
    if cfg.kvm and not check_kvm_available():
        return 1
    validate_profile_build_compat(cfg.build_dir, cfg.profile)
    with tempfile.TemporaryDirectory(prefix="victorios-soak-") as tmp:
        work = pathlib.Path(tmp)
        bench_elf = compile_benchmark(REPO_ROOT, cfg.build_dir, work / "bench")
        ramdisk = work / "soak-ramdisk.tar"
        esp = work / "soak-esp.img"
        disk = work / "soak-disk.img"
        ovmf_vars = work / "OVMF_VARS_SOAK.fd"
        _build_soak_ramdisk(cfg.build_dir / "ramdisk.tar", bench_elf, ramdisk, cfg)
        shutil.copyfile(cfg.build_dir / "victorios-esp.img", esp)
        shutil.copyfile(cfg.build_dir / "victorios-disk.img", disk)
        shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
        subprocess.run(["mcopy", "-o", "-i", str(esp), str(ramdisk), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)
        cmd = _build_qemu_cmd(cfg, esp, disk, ovmf_vars)
        now = time.monotonic()
        parser = SoakStreamParser(t_start=now, t_last_wave=now)
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
        qemu_rc = _stream_soak(proc, parser, max(cfg.duration_s * 2 + 120, 300))
    errors = _evaluate_soak(cfg, parser, qemu_rc)
    report = _build_report(cfg, parser, qemu_rc, errors)
    if cfg.json_out is not None:
        cfg.json_out.parent.mkdir(parents=True, exist_ok=True)
        cfg.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if errors:
        print("[SOAK] FAILED:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        if parser.recent_lines:
            print("[SOAK] Serial tail (last 30 lines):", file=sys.stderr)
            for tail_line in parser.recent_lines[-30:]:
                print(f"  {tail_line}", file=sys.stderr)
        return 1
    print(f"[SOAK] PASSED waves={len(parser.waves)} guest_s={parser.complete_elapsed_s}s profile={cfg.profile}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
