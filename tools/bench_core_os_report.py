"""Host metadata, aggregation, and reporting helpers for Core OS benchmarks."""

from __future__ import annotations

import hashlib
import os
import pathlib
import platform
import shutil
import statistics
import subprocess
from typing import Any

CLANG = (
    shutil.which("clang", path="/opt/homebrew/opt/llvm/bin:/usr/local/opt/llvm/bin")
    or shutil.which("clang")
    or "/usr/bin/clang"
)
BYTES_PER_MB = 1_000_000.0
LEGACY_THROUGHPUT_KEY = "mi" + "b_per_s"
LEGACY_TO_MB_SCALE = (1024.0 * 1024.0) / BYTES_PER_MB

INTERESTING_CPU_FLAGS = frozenset({
    "pcid",
    "invpcid",
    "avx",
    "avx2",
    "smap",
    "smep",
    "rdtscp",
    "tsc_deadline_timer",
})
MEM_ANCHOR_BENCHMARKS = frozenset({
    "calib_mem_sweep_64k",
    "libc_memcpy_64k",
    "libc_memset_64k",
    "mmap_munmap_64k",
    "pipe_rw_2k",
    "vfs_tmp_rw_4k",
    "ext2_mnt_rw_4k",
})
TRACKED_BINARIES = [
    "BOOTX64.EFI",
    "kernel.elf",
    "init.elf",
    "drv.elf",
    "blk.elf",
    "vfs.elf",
    "net.elf",
    "posix.elf",
    "libc/libc.a",
    "libc.so",
    "ld-victorios.so",
    "xcu.elf",
]


def get_first_line(cmd: list[str]) -> str:
    """Return the first output line of a command, or 'unknown' on failure."""
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        return "unknown"
    text = (proc.stdout or proc.stderr or "").strip()
    return text.splitlines()[0].strip() if text else "unknown"


def _read_cpuinfo(default_model: str) -> tuple[str, list[str]]:
    """Read the CPU model name and tracked CPU flags from /proc/cpuinfo."""
    cpuinfo_path = pathlib.Path("/proc/cpuinfo")
    if not cpuinfo_path.is_file():
        return default_model, []

    cpu_model = default_model
    found_flags: set[str] = set()
    for line in cpuinfo_path.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("model name") and cpu_model in ("", "unknown", default_model):
            val = line.partition(":")[2].strip()
            cpu_model = val or cpu_model
        elif line.startswith("flags"):
            tokens = line.partition(":")[2].split()
            found_flags.update(INTERESTING_CPU_FLAGS.intersection(tokens))
    return cpu_model, sorted(found_flags)


def collect_host_env(kvm: bool) -> dict[str, Any]:
    """Collect host CPU, toolchain, and emulator metadata."""
    default_model = platform.processor() or "unknown"
    cpu_model, cpu_flags_subset = _read_cpuinfo(default_model)

    qemu_version = get_first_line(["qemu-system-x86_64", "--version"])
    clang_version = get_first_line([CLANG, "--version"])
    arch = platform.machine() or "unknown"
    accel = "kvm" if kvm else "tcg"
    fp_src = f"{cpu_model}|{qemu_version}|{clang_version}|{accel}|{arch}"
    fingerprint = hashlib.sha256(fp_src.encode("utf-8")).hexdigest()[:12]

    return {
        "cpu_model": cpu_model,
        "cpu_count": os.cpu_count() or 0,
        "cpu_flags_subset": cpu_flags_subset,
        "qemu_version": qemu_version,
        "clang_version": clang_version,
        "kernel_release": platform.release(),
        "arch": arch,
        "accel": accel,
        "fingerprint": fingerprint,
    }


def compute_derived_ratios(benchmarks: dict[str, Any]) -> dict[str, float]:
    """Compute portable cycle ratios between key benchmark pairs."""
    def cyc(name: str) -> int:
        item = benchmarks.get(name)
        if not item:
            return 0
        return int(item.get("cycles_per_op", 0) or 0)

    pairs = [
        ("vdso_vs_syscall_x", "syscall_getticks", "vdso_clock_gettime"),
        ("ipc_posix_per_syscall", "ipc_posix_getuid", "syscall_gettid"),
        ("ipc_vfs_per_syscall", "ipc_vfs_stat", "syscall_gettid"),
        ("ipc_posix_per_alu", "ipc_posix_getuid", "calib_alu_loop"),
        ("ipc_vfs_per_alu", "ipc_vfs_stat", "calib_alu_loop"),
        ("parallel_4proc_getuid_ratio", "ipc_posix_getuid", "ipc_parallel_4proc_getuid"),
        ("parallel_4proc_vfs_stat_ratio", "ipc_vfs_stat", "ipc_parallel_4proc_vfs_stat"),
    ]
    ratios: dict[str, float] = {}
    for key, num_name, den_name in pairs:
        num = cyc(num_name)
        den = cyc(den_name)
        if num > 0 and den > 0:
            ratios[key] = round(num / den, 3)
    return ratios


def anchor_for_benchmark(name: str) -> str:
    """Return the calibration anchor benchmark name for cross-host normalisation."""
    return "calib_mem_sweep_64k" if name in MEM_ANCHOR_BENCHMARKS else "calib_alu_loop"


def check_compare_env(
    cur_smp: int,
    cur_kvm: bool,
    cur_env: dict[str, Any],
    base_report: dict[str, Any],
    cur_profile: str = "",
) -> list[str]:
    """Return environment mismatches between current settings and a baseline JSON."""
    mismatches: list[str] = []
    base_smp = base_report.get("smp")
    if base_smp != cur_smp:
        mismatches.append(f"smp: baseline={base_smp} vs current={cur_smp}")
    base_kvm = bool(base_report.get("kvm", False))
    if base_kvm != cur_kvm:
        mismatches.append(f"kvm: baseline={base_kvm} vs current={cur_kvm}")
    base_profile = base_report.get("reliability_profile")
    if cur_profile and isinstance(base_profile, str) and base_profile and base_profile != cur_profile:
        mismatches.append(f"reliability_profile: baseline={base_profile!r} vs current={cur_profile!r}")

    base_env = base_report.get("host_env")
    if not isinstance(base_env, dict):
        mismatches.append("host_env: baseline JSON is missing host_env metadata (legacy capture)")
        return mismatches

    for key in ("cpu_model", "qemu_version", "accel", "arch"):
        b_val = base_env.get(key)
        c_val = cur_env.get(key)
        if b_val != c_val:
            mismatches.append(f"host_env.{key}: baseline={b_val!r} vs current={c_val!r}")
    return mismatches


def collect_binary_sizes(build_dir: pathlib.Path) -> dict[str, int]:
    """Record byte sizes of tracked OS build artefacts."""
    sizes: dict[str, int] = {}
    for rel in TRACKED_BINARIES:
        path = build_dir / rel
        if path.is_file():
            sizes[rel] = path.stat().st_size
    return sizes


def read_mb_per_s(entry: dict[str, Any]) -> float:
    """Read metric MB/s throughput, converting legacy binary-unit baselines."""
    if "mb_per_s" in entry:
        return float(entry["mb_per_s"])
    if LEGACY_THROUGHPUT_KEY in entry:
        return float(entry[LEGACY_THROUGHPUT_KEY]) * LEGACY_TO_MB_SCALE
    return 0.0


def aggregate_runs(runs: list[dict[str, Any]]) -> dict[str, Any]:
    """Aggregate repeated benchmark runs using the median of each metric."""
    if len(runs) == 1:
        return runs[0]
    bench_names = list(runs[0]["benchmarks"].keys())
    agg_bench: dict[str, dict[str, Any]] = {}
    for name in bench_names:
        items = [r["benchmarks"][name] for r in runs]
        agg_bench[name] = {
            "iters": items[0]["iters"],
            "total_cycles": int(statistics.median(i["total_cycles"] for i in items)),
            "cycles_per_op": int(statistics.median(i["cycles_per_op"] for i in items)),
            "bytes_per_op": items[0]["bytes_per_op"],
            "wall_ms": round(statistics.median(i["wall_ms"] for i in items), 3),
            "wall_us_per_op": round(statistics.median(i["wall_us_per_op"] for i in items), 3),
            "mb_per_s": round(statistics.median(read_mb_per_s(i) for i in items), 3),
            "rc": max(abs(i["rc"]) for i in items),
        }
    agg: dict[str, Any] = {
        "boot_to_userspace_ms": round(statistics.median(r["boot_to_userspace_ms"] for r in runs), 3),
        "total_wall_ms": round(statistics.median(r["total_wall_ms"] for r in runs), 3),
        "passed": runs[0]["passed"],
        "failed": max(r["failed"] for r in runs),
        "benchmarks": agg_bench,
    }
    telemetry = runs[-1].get("assurance_telemetry")
    if isinstance(telemetry, dict):
        agg["assurance_telemetry"] = telemetry
    return agg


def _print_report_header(
    report: dict[str, Any],
    cross_host_mismatches: list[str] | None,
) -> None:
    """Print the benchmark summary header and any cross-host warnings."""
    profile = report.get("reliability_profile")
    profile_suffix = f", profile={profile}" if isinstance(profile, str) and profile else ""
    print(
        f"VictoriOS Core OS Benchmark Report "
        f"(git={report['git_head']}, smp={report['smp']}, runs={report['runs']}{profile_suffix})"
    )
    env = report.get("host_env")
    if isinstance(env, dict):
        print(
            f"Host: {env.get('cpu_model', 'unknown')} | {env.get('qemu_version', 'unknown')} | "
            f"accel={env.get('accel', 'unknown')} | fp={env.get('fingerprint', 'unknown')}"
        )
    print(
        f"Boot to userspace: {report['boot_to_userspace_ms']:.1f} ms | "
        f"Total wall: {report['total_wall_ms']:.1f} ms | "
        f"Passed: {report['passed']} | Failed: {report['failed']}"
    )
    if cross_host_mismatches:
        print("[WARNING] Cross-host comparison (raw cycles/op may not be directly comparable):")
        for reason in cross_host_mismatches:
            print(f"  - {reason}")
    print()


def _format_norm_ratio(
    name: str,
    old: dict[str, Any] | None,
    cur: dict[str, Any],
    base_b: dict[str, Any],
    cur_b: dict[str, Any],
) -> str:
    """Format the anchor-normalised cycle ratio for a cross-host comparison row."""
    anchor_name = anchor_for_benchmark(name)
    old_anchor = base_b.get(anchor_name, {}).get("cycles_per_op", 0)
    cur_anchor = cur_b.get(anchor_name, {}).get("cycles_per_op", 0)
    if old and old_anchor > 0 and cur_anchor > 0 and cur["cycles_per_op"] > 0:
        old_norm = old["cycles_per_op"] / old_anchor
        cur_norm = cur["cycles_per_op"] / cur_anchor
        return f"{old_norm / cur_norm:.2f}x"
    return "n/a"


def _print_compare_table(
    report: dict[str, Any],
    compare: dict[str, Any],
    show_norm: bool,
) -> None:
    """Print the baseline comparison benchmark table."""
    norm_col = f" {'Norm x':>7}" if show_norm else ""
    header = (
        f"{'Benchmark':<28} {'Iters':>7} {'Base cyc/op':>12} {'New cyc/op':>12} {'Cyc x':>7}"
        f"{norm_col} {'Base us/op':>11} {'New us/op':>11} {'Wall x':>7} {'MB/s':>8}"
    )
    print(header)
    print("-" * len(header))
    base_b = compare.get("benchmarks", {})
    cur_b = report["benchmarks"]
    for name, cur in cur_b.items():
        old = base_b.get(name)
        valid = bool(old) and cur["cycles_per_op"] > 0 and cur["wall_us_per_op"] > 0
        cyc_x = f"{old['cycles_per_op'] / cur['cycles_per_op']:.2f}x" if valid else "n/a"
        wall_x = f"{old['wall_us_per_op'] / cur['wall_us_per_op']:.2f}x" if valid else "n/a"
        old_c = str(old["cycles_per_op"]) if valid else "n/a"
        old_u = f"{old['wall_us_per_op']:.2f}" if valid else "n/a"
        mb_str = f"{read_mb_per_s(cur):.2f}" if cur["bytes_per_op"] > 0 else "-"
        norm_str = f" {_format_norm_ratio(name, old, cur, base_b, cur_b):>7}" if show_norm else ""
        print(
            f"{name:<28} {cur['iters']:>7} {old_c:>12} {cur['cycles_per_op']:>12} {cyc_x:>7}"
            f"{norm_str} {old_u:>11} {cur['wall_us_per_op']:>11.2f} {wall_x:>7} {mb_str:>8}"
        )


def _print_single_table(report: dict[str, Any]) -> None:
    """Print the standalone benchmark results table."""
    header = (
        f"{'Benchmark':<28} {'Iters':>7} {'Cycles/op':>12} {'Wall ms':>10} "
        f"{'Wall us/op':>11} {'MB/s':>8} {'RC':>4}"
    )
    print(header)
    print("-" * len(header))
    for name, cur in report["benchmarks"].items():
        mb_str = f"{read_mb_per_s(cur):.2f}" if cur["bytes_per_op"] > 0 else "-"
        print(
            f"{name:<28} {cur['iters']:>7} {cur['cycles_per_op']:>12} {cur['wall_ms']:>10.2f} "
            f"{cur['wall_us_per_op']:>11.2f} {mb_str:>8} {cur['rc']:>4}"
        )


def _print_assurance_telemetry(report: dict[str, Any]) -> None:
    """Print live EDAC and redundancy telemetry captured after assurance benchmarks."""
    telemetry = report.get("assurance_telemetry")
    if not isinstance(telemetry, dict) or not telemetry:
        return
    parts = [f"{key}={value}" for key, value in telemetry.items()]
    print("\nAssurance telemetry: " + ", ".join(parts))


def _format_host_codec_row(name: str, cur: dict[str, Any], base_codecs: dict[str, Any]) -> str:
    """Format one row of the native host codec benchmark table."""
    mb_str = f"{cur['mb_per_s']:.2f}" if cur["bytes_per_op"] > 0 else "-"
    if not base_codecs:
        return f"{name:<32} {cur['iters']:>8} {cur['wall_ms']:>10.3f} {cur['ns_per_op']:>11.2f} {mb_str:>10}"
    old = base_codecs.get(name)
    valid = bool(old) and cur["ns_per_op"] > 0.0
    old_ns = f"{old['ns_per_op']:.2f}" if valid else "n/a"
    speedup = f"{old['ns_per_op'] / cur['ns_per_op']:.2f}x" if valid else "n/a"
    return f"{name:<32} {cur['iters']:>8} {old_ns:>11} {cur['ns_per_op']:>11.2f} {speedup:>8} {mb_str:>10}"


def _print_host_codec_table(report: dict[str, Any], compare: dict[str, Any] | None) -> None:
    """Print native host EDAC codec and voted-IPC slicing benchmark results."""
    codecs = report.get("host_codecs")
    if not isinstance(codecs, dict) or not codecs:
        return
    raw_base = compare.get("host_codecs") if isinstance(compare, dict) else None
    base_codecs = raw_base if isinstance(raw_base, dict) else {}
    print("\nNative host codec benchmarks (outside TCG):")
    if base_codecs:
        header = f"{'Kernel':<32} {'Iters':>8} {'Base ns/op':>11} {'New ns/op':>11} {'Speedup':>8} {'MB/s':>10}"
    else:
        header = f"{'Kernel':<32} {'Iters':>8} {'Wall ms':>10} {'ns/op':>11} {'MB/s':>10}"
    print(header)
    print("-" * len(header))
    for name, cur in codecs.items():
        print(_format_host_codec_row(name, cur, base_codecs))


def print_table(
    report: dict[str, Any],
    compare: dict[str, Any] | None = None,
    cross_host_mismatches: list[str] | None = None,
) -> None:
    """Print the formatted benchmark report table."""
    _print_report_header(report, cross_host_mismatches)
    if compare:
        _print_compare_table(report, compare, show_norm=bool(cross_host_mismatches))
    else:
        _print_single_table(report)

    ratios = report.get("derived_ratios")
    if isinstance(ratios, dict) and ratios:
        parts = [f"{k}={v:.2f}" for k, v in ratios.items()]
        print("\nDerived portable ratios: " + ", ".join(parts))

    _print_assurance_telemetry(report)
    _print_host_codec_table(report, compare)
