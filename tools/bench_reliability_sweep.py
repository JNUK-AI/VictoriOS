#!/usr/bin/env python3
"""Run and compare VictoriOS benchmarks across performance, aging_ram, and extreme_assurance."""

from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import sys
from typing import Any

SWEEP_PROFILES: tuple[str, ...] = ("performance", "aging_ram", "extreme_assurance")


def _parse_smp_list(raw: str) -> list[int]:
    """Parse a comma-separated list of positive vCPU counts."""
    values: list[int] = []
    for token in raw.split(","):
        item = token.strip()
        if not item:
            continue
        if not item.isdigit() or int(item) < 1:
            raise ValueError(f"Invalid --smp-list entry: {item!r}")
        values.append(int(item))
    if not values:
        raise ValueError("--smp-list must contain at least one positive integer")
    return values


def _parse_args(repo_root: pathlib.Path) -> argparse.Namespace:
    """Parse command-line options for the reliability sweep."""
    parser = argparse.ArgumentParser(description="Run and compare all three VictoriOS reliability profiles.")
    parser.add_argument("--build-dir", default=str(repo_root / "build"), help="CMake build directory.")
    parser.add_argument("--smp-list", default="1,4", help="Comma-separated vCPU counts (default: 1,4).")
    parser.add_argument("--runs", type=int, default=3, help="Sequential runs per profile (median reported).")
    parser.add_argument("--timeout", type=int, default=180, help="Per-run QEMU timeout in seconds.")
    parser.add_argument("--skip-selftests", action="store_true", help="Skip boot self-tests during sweep runs.")
    parser.add_argument("--kvm", action="store_true", help="Enable KVM acceleration when /dev/kvm is accessible.")
    parser.add_argument(
        "--report-only",
        action="store_true",
        help="Read existing per-profile JSON files without executing QEMU.",
    )
    parser.add_argument("--save-summary", default="", help="Optional explicit path for the combined summary JSON.")
    return parser.parse_args()


def _report_path(build_dir: pathlib.Path, profile: str, smp: int) -> pathlib.Path:
    """Return the canonical JSON output path for one `(profile, smp)` pair."""
    return build_dir / "benchmarks" / f"{profile}_smp{smp}.json"


def _run_profile_bench(
    repo_root: pathlib.Path,
    args: argparse.Namespace,
    profile: str,
    smp: int,
) -> pathlib.Path:
    """Execute `bench_core_os.py` for one `(profile, smp)` pair."""
    out_path = _report_path(pathlib.Path(args.build_dir).resolve(), profile, smp)
    host_codecs = "off" if profile == "performance" else "on"
    cmd = [
        sys.executable,
        str(repo_root / "tools" / "bench_core_os.py"),
        "--build-dir",
        str(pathlib.Path(args.build_dir).resolve()),
        "--reliability-profile",
        profile,
        "--assurance",
        "on",
        "--host-codecs",
        host_codecs,
        "--smp",
        str(smp),
        "--runs",
        str(args.runs),
        "--timeout",
        str(args.timeout),
        "--save",
        str(out_path),
    ]
    if args.skip_selftests:
        cmd.append("--skip-selftests")
    if args.kvm:
        cmd.append("--kvm")
    print(f"=== Running reliability sweep: profile={profile}, smp={smp}, runs={args.runs} ===", flush=True)
    subprocess.run(cmd, check=True)
    return out_path


def _ratio(num: float, den: float) -> float | None:
    """Return `num / den` when both values are strictly positive."""
    if num > 0.0 and den > 0.0:
        return round(num / den, 3)
    return None


def _fmt_ratio(value: float | None) -> str:
    """Format an optional overhead multiplier."""
    return f"{value:.2f}x" if value is not None else "n/a"


def _build_smp_summary(reports: dict[str, dict[str, Any]]) -> dict[str, Any]:
    """Build aggregate and per-benchmark overhead metrics for one vCPU setting."""
    perf = reports["performance"]
    aging = reports["aging_ram"]
    ext = reports["extreme_assurance"]

    aggregates: dict[str, dict[str, Any]] = {}
    for prof, rep in reports.items():
        boot = float(rep["boot_to_userspace_ms"])
        total = float(rep["total_wall_ms"])
        suite = round(total - boot, 3)
        aggregates[prof] = {
            "boot_to_userspace_ms": boot,
            "suite_wall_ms": suite,
            "total_wall_ms": total,
            "passed": rep["passed"],
            "failed": rep["failed"],
            "telemetry": rep.get("assurance_telemetry", {}),
        }

    benchmarks: dict[str, dict[str, Any]] = {}
    for name, p_cur in perf["benchmarks"].items():
        a_cur = aging["benchmarks"].get(name, {})
        e_cur = ext["benchmarks"].get(name, {})
        p_us = float(p_cur.get("wall_us_per_op", 0.0))
        a_us = float(a_cur.get("wall_us_per_op", 0.0))
        e_us = float(e_cur.get("wall_us_per_op", 0.0))
        p_cyc = float(p_cur.get("cycles_per_op", 0.0))
        a_cyc = float(a_cur.get("cycles_per_op", 0.0))
        e_cyc = float(e_cur.get("cycles_per_op", 0.0))
        benchmarks[name] = {
            "performance_us": p_us,
            "aging_ram_us": a_us,
            "extreme_assurance_us": e_us,
            "aging_wall_x": _ratio(a_us, p_us),
            "extreme_wall_x": _ratio(e_us, p_us),
            "aging_cyc_x": _ratio(a_cyc, p_cyc),
            "extreme_cyc_x": _ratio(e_cyc, p_cyc),
        }

    return {"aggregates": aggregates, "benchmarks": benchmarks}


def _print_smp_table(smp: int, ref: dict[str, Any], smp_summary: dict[str, Any]) -> None:
    """Print aggregate, per-benchmark, and telemetry comparisons for one vCPU setting."""
    env = ref.get("host_env", {})
    print(
        f"\nVictoriOS Reliability Overhead Sweep "
        f"(git={ref.get('git_head', 'unknown')}, smp={smp}, runs={ref.get('runs', 0)})"
    )
    print(
        f"Host: {env.get('cpu_model', 'unknown')} | {env.get('qemu_version', 'unknown')} | "
        f"accel={env.get('accel', 'unknown')} | fp={env.get('fingerprint', 'unknown')}"
    )
    aggs = smp_summary["aggregates"]
    p_agg = aggs["performance"]
    a_agg = aggs["aging_ram"]
    e_agg = aggs["extreme_assurance"]
    print("\nAggregate wall times (ms):")
    print(f"  {'Metric':<22} {'Performance':>12} {'Aging RAM':>12} {'Aging x':>9} {'Extreme':>12} {'Extreme x':>10}")
    for key, label in (
        ("boot_to_userspace_ms", "Boot to userspace"),
        ("suite_wall_ms", "Suite (excl. boot)"),
        ("total_wall_ms", "Total wall"),
    ):
        pv, av, ev = float(p_agg[key]), float(a_agg[key]), float(e_agg[key])
        print(
            f"  {label:<22} {pv:>12.1f} {av:>12.1f} {_fmt_ratio(_ratio(av, pv)):>9} "
            f"{ev:>12.1f} {_fmt_ratio(_ratio(ev, pv)):>10}"
        )

    header = (
        f"\n{'Benchmark':<28} {'Perf us':>9} {'Aging us':>9} {'Wall x':>7} {'Cyc x':>7} "
        f"{'Ext us':>9} {'Wall x':>7} {'Cyc x':>7}"
    )
    print(header)
    print("-" * (len(header) - 1))
    for name, row in smp_summary["benchmarks"].items():
        print(
            f"{name:<28} {row['performance_us']:>9.2f} {row['aging_ram_us']:>9.2f} "
            f"{_fmt_ratio(row['aging_wall_x']):>7} {_fmt_ratio(row['aging_cyc_x']):>7} "
            f"{row['extreme_assurance_us']:>9.2f} {_fmt_ratio(row['extreme_wall_x']):>7} "
            f"{_fmt_ratio(row['extreme_cyc_x']):>7}"
        )

    print("\nTelemetry summary:")
    for prof in SWEEP_PROFILES:
        tel = aggs[prof].get("telemetry", {})
        print(
            f"  {prof:<18} pass={aggs[prof]['passed']}/{aggs[prof]['passed'] + aggs[prof]['failed']} "
            f"edac_flags={tel.get('edac_flags', 'n/a')} tracked={tel.get('tracked_pages', 'n/a')} "
            f"scrubbed={tel.get('scrubbed_pages', 'n/a')} voted={tel.get('voted_commits', 'n/a')} "
            f"replicas={tel.get('active_replicas', 'n/a')}+{tel.get('standby_replicas', 'n/a')}"
        )


def _load_smp_reports(build_dir: pathlib.Path, smp: int) -> dict[str, dict[str, Any]]:
    """Load saved JSON reports for all three profiles at one vCPU count."""
    reports: dict[str, dict[str, Any]] = {}
    for prof in SWEEP_PROFILES:
        path = _report_path(build_dir, prof, smp)
        if not path.is_file():
            raise FileNotFoundError(f"Missing sweep report: {path}")
        reports[prof] = json.loads(path.read_text(encoding="utf-8"))
    ref = reports[SWEEP_PROFILES[0]]
    ref_env = ref.get("host_env", {})
    ref_fp = ref_env.get("fingerprint", "")
    ref_accel = ref_env.get("accel", "")
    ref_runs = ref.get("runs", 0)
    for prof in SWEEP_PROFILES[1:]:
        cur = reports[prof]
        cur_env = cur.get("host_env", {})
        if (
            cur_env.get("fingerprint", "") != ref_fp
            or cur_env.get("accel", "") != ref_accel
            or cur.get("runs", 0) != ref_runs
        ):
            raise ValueError(
                f"Mismatched sweep report metadata for smp={smp}: "
                f"{SWEEP_PROFILES[0]}=(fp={ref_fp}, accel={ref_accel}, runs={ref_runs}) vs "
                f"{prof}=(fp={cur_env.get('fingerprint', '')}, accel={cur_env.get('accel', '')}, "
                f"runs={cur.get('runs', 0)})"
            )
    return reports


def main() -> int:
    """Execute or summarise the three-profile reliability overhead sweep."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    args = _parse_args(repo_root)
    build_dir = pathlib.Path(args.build_dir).resolve()
    smp_list = _parse_smp_list(args.smp_list)

    if not args.report_only:
        for smp in smp_list:
            for profile in SWEEP_PROFILES:
                _run_profile_bench(repo_root, args, profile, smp)

    summary_smp: dict[str, Any] = {}
    ref_report: dict[str, Any] = {}
    for smp in smp_list:
        reports = _load_smp_reports(build_dir, smp)
        ref_report = reports["performance"]
        smp_summary = _build_smp_summary(reports)
        summary_smp[str(smp)] = smp_summary
        _print_smp_table(smp, ref_report, smp_summary)

    summary_path = (
        pathlib.Path(args.save_summary)
        if args.save_summary
        else (build_dir / "benchmarks" / "reliability_sweep_summary.json")
    )
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    summary_doc = {
        "git_head": ref_report.get("git_head", "unknown"),
        "host_env": ref_report.get("host_env", {}),
        "runs": ref_report.get("runs", args.runs),
        "profiles": list(SWEEP_PROFILES),
        "smp": summary_smp,
    }
    summary_path.write_text(json.dumps(summary_doc, indent=2) + "\n", encoding="utf-8")
    print(f"\nSaved sweep summary to {summary_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
