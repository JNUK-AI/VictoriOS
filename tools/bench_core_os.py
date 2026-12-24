#!/usr/bin/env python3
"""Build and run the VictoriOS Core OS microbenchmark suite in QEMU."""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import pathlib
import platform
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

OVMF_CODE = pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd")
OVMF_VARS_SRC = pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")
CLANG = "/usr/bin/clang"
LD_LLD = "/usr/bin/ld.lld"
QEMU_SUCCESS_EXIT = (0x10 << 1) | 1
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

RESULT_RE = re.compile(
    r"\[BENCH\] RESULT (\S+) iters=(\d+) total_cycles=(\d+) cycles_per_op=(\d+) "
    r"bytes_per_op=(\d+) rc=(-?\d+)"
)
START_RE = re.compile(r"\[BENCH\] START (\S+)")
SUMMARY_RE = re.compile(r"\[BENCH\] SUMMARY passed=(\d+) failed=(\d+)")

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


def get_git_head(repo_root: pathlib.Path) -> str:
    proc = subprocess.run(
        ["git", "rev-parse", "--short", "HEAD"],
        cwd=repo_root,
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.stdout.strip() if proc.returncode == 0 else "unknown"


def get_clang_resource_dir() -> str:
    proc = subprocess.run(
        [CLANG, "-print-resource-dir"],
        capture_output=True,
        text=True,
        check=True,
    )
    return proc.stdout.strip()


def get_first_line(cmd: list[str]) -> str:
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        return "unknown"
    text = (proc.stdout or proc.stderr or "").strip()
    return text.splitlines()[0].strip() if text else "unknown"


def collect_host_env(kvm: bool) -> dict[str, Any]:
    cpu_model = platform.processor() or "unknown"
    cpu_flags_subset: list[str] = []
    cpuinfo_path = pathlib.Path("/proc/cpuinfo")
    if cpuinfo_path.is_file():
        found_flags: set[str] = set()
        for line in cpuinfo_path.read_text(encoding="utf-8", errors="replace").splitlines():
            if cpu_model in ("", "unknown") and line.startswith("model name"):
                _, _, val = line.partition(":")
                if val.strip():
                    cpu_model = val.strip()
            elif line.startswith("model name") and cpu_model == (platform.processor() or "unknown"):
                _, _, val = line.partition(":")
                if val.strip():
                    cpu_model = val.strip()
            elif line.startswith("flags"):
                _, _, val = line.partition(":")
                for tok in val.split():
                    if tok in INTERESTING_CPU_FLAGS:
                        found_flags.add(tok)
        cpu_flags_subset = sorted(found_flags)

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
    return "calib_mem_sweep_64k" if name in MEM_ANCHOR_BENCHMARKS else "calib_alu_loop"


def check_compare_env(cur_smp: int, cur_kvm: bool, cur_env: dict[str, Any], base_report: dict[str, Any]) -> list[str]:
    mismatches: list[str] = []
    base_smp = base_report.get("smp")
    if base_smp != cur_smp:
        mismatches.append(f"smp: baseline={base_smp} vs current={cur_smp}")
    base_kvm = bool(base_report.get("kvm", False))
    if base_kvm != cur_kvm:
        mismatches.append(f"kvm: baseline={base_kvm} vs current={cur_kvm}")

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
    sizes: dict[str, int] = {}
    for rel in TRACKED_BINARIES:
        path = build_dir / rel
        if path.is_file():
            sizes[rel] = path.stat().st_size
    return sizes


def compile_benchmark(repo_root: pathlib.Path, build_dir: pathlib.Path, bench_dir: pathlib.Path) -> pathlib.Path:
    bench_dir.mkdir(parents=True, exist_ok=True)
    src = repo_root / "tests" / "bench" / "core_os_bench.c"
    obj = bench_dir / "core_os_bench.o"
    elf = bench_dir / "core_os_bench.elf"
    clang_res = get_clang_resource_dir()
    libc_inc = repo_root / "libc" / "include"
    libc_dir = build_dir / "libc"

    compile_cmd = [
        CLANG,
        "--target=x86_64-unknown-none-elf",
        "-mno-red-zone",
        "-fPIE",
        "-fstack-protector-strong",
        "-O2",
        "-fno-builtin",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-nostdlibinc",
        "-isystem",
        str(libc_inc),
        "-isystem",
        f"{clang_res}/include",
        "-c",
        str(src),
        "-o",
        str(obj),
    ]
    subprocess.run(compile_cmd, check=True)

    link_cmd = [
        LD_LLD,
        "-nostdlib",
        "-pie",
        "--no-dynamic-linker",
        "-Bsymbolic",
        "-z",
        "max-page-size=0x1000",
        "-z",
        "separate-code",
        "-z",
        "relro",
        "-z",
        "now",
        "--gc-sections",
        "-s",
        "-o",
        str(elf),
        str(libc_dir / "crti.o"),
        str(libc_dir / "crt0_pic.o"),
        str(obj),
        str(libc_dir / "libc_pic.a"),
        str(libc_dir / "crtn.o"),
    ]
    subprocess.run(link_cmd, check=True)
    return elf


def build_bench_ramdisk(
    src_tar: pathlib.Path,
    bench_elf: pathlib.Path,
    dst_tar: pathlib.Path,
    skip_selftests: bool = False,
) -> None:
    init_script = b'/bin/core_os_bench || exit 1\necho "[BENCH] ALL_DONE"\n'
    bench_bytes = bench_elf.read_bytes()
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            norm = member.name.lstrip("./")
            if norm in ("etc/init.sh", "etc/interactive", "etc/skip_selftests", "bin/core_os_bench"):
                continue
            payload = zin.extractfile(member) if member.isfile() else None
            zout.addfile(member, payload)

        bench_info = tarfile.TarInfo(name="bin/core_os_bench")
        bench_info.size = len(bench_bytes)
        bench_info.mode = 0o755
        zout.addfile(bench_info, io.BytesIO(bench_bytes))

        init_info = tarfile.TarInfo(name="etc/init.sh")
        init_info.size = len(init_script)
        init_info.mode = 0o755
        zout.addfile(init_info, io.BytesIO(init_script))

        if skip_selftests:
            skip_info = tarfile.TarInfo(name="etc/skip_selftests")
            skip_info.size = 1
            skip_info.mode = 0o644
            zout.addfile(skip_info, io.BytesIO(b"\n"))

    dst_tar.write_bytes(buf.getvalue())


def run_once(
    build_dir: pathlib.Path,
    bench_dir: pathlib.Path,
    ramdisk_tar: pathlib.Path,
    smp: int,
    timeout_s: int,
    kvm: bool = False,
) -> dict[str, Any]:
    ovmf_vars = bench_dir / "bench-OVMF_VARS.fd"
    esp_img = bench_dir / "bench-esp.img"
    disk_img = bench_dir / "bench-disk.img"

    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)

    subprocess.run(
        ["mcopy", "-o", "-i", str(esp_img), str(ramdisk_tar), "::/EFI/VICTORIOS/ramdisk.tar"],
        check=True,
    )

    cmd = [
        "qemu-system-x86_64",
        "-machine",
        "q35",
    ]
    if kvm:
        cmd.extend(["-enable-kvm", "-cpu", "host"])
    cmd.extend([
        "-device",
        "intel-iommu,intremap=off",
        "-smp",
        str(smp),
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
    ])

    t_boot_start = time.monotonic()
    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )

    boot_to_userspace_ms: float | None = None
    start_times: dict[str, float] = {}
    results: dict[str, dict[str, Any]] = {}
    all_done = False
    passed_count = 0
    failed_count = -1
    recent_lines: list[str] = []

    def process_line(line: str, now: float) -> None:
        nonlocal boot_to_userspace_ms, passed_count, failed_count, all_done
        recent_lines.append(line)
        if len(recent_lines) > 80:
            recent_lines.pop(0)

        if "[BENCH] READY" in line and boot_to_userspace_ms is None:
            boot_to_userspace_ms = (now - t_boot_start) * 1000.0
            return

        m_start = START_RE.search(line)
        if m_start:
            start_times[m_start.group(1)] = now
            return

        m_res = RESULT_RE.search(line)
        if m_res:
            name = m_res.group(1)
            iters = int(m_res.group(2))
            total_cycles = int(m_res.group(3))
            cycles_per_op = int(m_res.group(4))
            bytes_per_op = int(m_res.group(5))
            rc = int(m_res.group(6))
            t_start = start_times.get(name, now)
            wall_ms = (now - t_start) * 1000.0
            wall_us_per_op = (wall_ms * 1000.0 / iters) if iters > 0 else 0.0
            mib_per_s = 0.0
            if bytes_per_op > 0 and wall_ms > 0.0:
                total_bytes = bytes_per_op * iters
                mib_per_s = (total_bytes / (1024.0 * 1024.0)) / (wall_ms / 1000.0)
            results[name] = {
                "iters": iters,
                "total_cycles": total_cycles,
                "cycles_per_op": cycles_per_op,
                "bytes_per_op": bytes_per_op,
                "wall_ms": round(wall_ms, 3),
                "wall_us_per_op": round(wall_us_per_op, 3),
                "mib_per_s": round(mib_per_s, 3),
                "rc": rc,
            }
            return

        m_sum = SUMMARY_RE.search(line)
        if m_sum:
            passed_count = int(m_sum.group(1))
            failed_count = int(m_sum.group(2))
            return

        if "[BENCH] ALL_DONE" in line:
            all_done = True

    assert proc.stdout is not None
    sel = selectors.DefaultSelector()
    fd = proc.stdout.fileno()
    os.set_blocking(fd, False)
    sel.register(fd, selectors.EVENT_READ)
    deadline = t_boot_start + timeout_s
    pending = bytearray()
    try:
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0.0:
                proc.kill()
                proc.wait(timeout=5)
                raise TimeoutError(f"QEMU benchmark timed out after {timeout_s}s")
            events = sel.select(timeout=min(1.0, remaining))
            if not events:
                if proc.poll() is not None:
                    break
                continue
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            now = time.monotonic()
            pending.extend(chunk)
            while True:
                nl = pending.find(b"\n")
                if nl < 0:
                    break
                raw = bytes(pending[:nl])
                del pending[: nl + 1]
                process_line(raw.decode("utf-8", errors="replace").rstrip("\r"), now)

        if pending:
            process_line(pending.decode("utf-8", errors="replace").rstrip("\r"), time.monotonic())
        remaining = max(1.0, deadline - time.monotonic())
        rc = proc.wait(timeout=min(15.0, remaining))
    except Exception:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)
        raise
    finally:
        sel.close()

    total_wall_ms = (time.monotonic() - t_boot_start) * 1000.0
    if not all_done or failed_count != 0 or rc != QEMU_SUCCESS_EXIT:
        tail = "\n".join(recent_lines[-40:])
        raise RuntimeError(
            f"Benchmark run failed: all_done={all_done}, passed={passed_count}, "
            f"failed={failed_count}, qemu_rc={rc} (expected {QEMU_SUCCESS_EXIT})\n"
            f"--- Serial tail ---\n{tail}"
        )

    return {
        "boot_to_userspace_ms": round(boot_to_userspace_ms or 0.0, 3),
        "total_wall_ms": round(total_wall_ms, 3),
        "passed": passed_count,
        "failed": failed_count,
        "benchmarks": results,
    }


def aggregate_runs(runs: list[dict[str, Any]]) -> dict[str, Any]:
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
            "mib_per_s": round(statistics.median(i["mib_per_s"] for i in items), 3),
            "rc": max(abs(i["rc"]) for i in items),
        }
    return {
        "boot_to_userspace_ms": round(statistics.median(r["boot_to_userspace_ms"] for r in runs), 3),
        "total_wall_ms": round(statistics.median(r["total_wall_ms"] for r in runs), 3),
        "passed": runs[0]["passed"],
        "failed": max(r["failed"] for r in runs),
        "benchmarks": agg_bench,
    }


def print_table(
    report: dict[str, Any],
    compare: dict[str, Any] | None = None,
    cross_host_mismatches: list[str] | None = None,
) -> None:
    print(f"VictoriOS Core OS Benchmark Report (git={report['git_head']}, smp={report['smp']}, runs={report['runs']})")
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

    if compare:
        show_norm = bool(cross_host_mismatches)
        if show_norm:
            header = (
                f"{'Benchmark':<28} {'Iters':>7} {'Base cyc/op':>12} {'New cyc/op':>12} {'Cyc x':>7} "
                f"{'Norm x':>7} {'Base us/op':>11} {'New us/op':>11} {'Wall x':>7} {'MiB/s':>8}"
            )
        else:
            header = (
                f"{'Benchmark':<28} {'Iters':>7} {'Base cyc/op':>12} {'New cyc/op':>12} {'Cyc x':>7} "
                f"{'Base us/op':>11} {'New us/op':>11} {'Wall x':>7} {'MiB/s':>8}"
            )
        print(header)
        print("-" * len(header))
        base_b = compare.get("benchmarks", {})
        cur_b = report["benchmarks"]
        for name, cur in cur_b.items():
            old = base_b.get(name)
            if old and cur["cycles_per_op"] > 0 and cur["wall_us_per_op"] > 0:
                cyc_x = f"{old['cycles_per_op'] / cur['cycles_per_op']:.2f}x"
                wall_x = f"{old['wall_us_per_op'] / cur['wall_us_per_op']:.2f}x"
                old_c = str(old["cycles_per_op"])
                old_u = f"{old['wall_us_per_op']:.2f}"
            else:
                cyc_x = "n/a"
                wall_x = "n/a"
                old_c = "n/a"
                old_u = "n/a"
            mib = f"{cur['mib_per_s']:.2f}" if cur["bytes_per_op"] > 0 else "-"
            if show_norm:
                anchor_name = anchor_for_benchmark(name)
                old_anchor = base_b.get(anchor_name, {}).get("cycles_per_op", 0)
                cur_anchor = cur_b.get(anchor_name, {}).get("cycles_per_op", 0)
                if old and old_anchor > 0 and cur_anchor > 0 and cur["cycles_per_op"] > 0:
                    old_norm = old["cycles_per_op"] / old_anchor
                    cur_norm = cur["cycles_per_op"] / cur_anchor
                    norm_x = f"{old_norm / cur_norm:.2f}x"
                else:
                    norm_x = "n/a"
                print(
                    f"{name:<28} {cur['iters']:>7} {old_c:>12} {cur['cycles_per_op']:>12} {cyc_x:>7} "
                    f"{norm_x:>7} {old_u:>11} {cur['wall_us_per_op']:>11.2f} {wall_x:>7} {mib:>8}"
                )
            else:
                print(
                    f"{name:<28} {cur['iters']:>7} {old_c:>12} {cur['cycles_per_op']:>12} {cyc_x:>7} "
                    f"{old_u:>11} {cur['wall_us_per_op']:>11.2f} {wall_x:>7} {mib:>8}"
                )
    else:
        header = (
            f"{'Benchmark':<28} {'Iters':>7} {'Cycles/op':>12} {'Wall ms':>10} "
            f"{'Wall us/op':>11} {'MiB/s':>8} {'RC':>4}"
        )
        print(header)
        print("-" * len(header))
        for name, cur in report["benchmarks"].items():
            mib = f"{cur['mib_per_s']:.2f}" if cur["bytes_per_op"] > 0 else "-"
            print(
                f"{name:<28} {cur['iters']:>7} {cur['cycles_per_op']:>12} {cur['wall_ms']:>10.2f} "
                f"{cur['wall_us_per_op']:>11.2f} {mib:>8} {cur['rc']:>4}"
            )

    ratios = report.get("derived_ratios")
    if isinstance(ratios, dict) and ratios:
        parts = [f"{k}={v:.2f}" for k, v in ratios.items()]
        print("\nDerived portable ratios: " + ", ".join(parts))


def benchmark_revision(
    repo_root: pathlib.Path,
    rev: str,
    smp: int,
    runs: int,
    timeout_s: int,
    kvm: bool,
    skip_selftests: bool,
    host_env: dict[str, Any],
) -> dict[str, Any]:
    wt_root = pathlib.Path(tempfile.mkdtemp(prefix="victorios-bench-rev-"))
    try:
        subprocess.run(
            ["git", "worktree", "add", "--detach", str(wt_root), rev],
            cwd=repo_root,
            check=True,
        )
        wt_build = wt_root / "build"
        subprocess.run(
            [
                "cmake",
                "-B",
                str(wt_build),
                "-G",
                "Ninja",
                "-DCMAKE_CXX_COMPILER=/usr/bin/clang++",
                "-DCMAKE_C_COMPILER=/usr/bin/clang",
            ],
            cwd=wt_root,
            check=True,
        )
        subprocess.run(["cmake", "--build", str(wt_build)], cwd=wt_root, check=True)
        wt_bench_dir = wt_build / "benchmarks"
        try:
            wt_bench_elf = compile_benchmark(repo_root, wt_build, wt_bench_dir)
        except subprocess.CalledProcessError:
            wt_bench_elf = compile_benchmark(wt_root, wt_build, wt_bench_dir)
        wt_ramdisk = wt_bench_dir / "bench-ramdisk.tar"
        build_bench_ramdisk(
            wt_build / "ramdisk.tar",
            wt_bench_elf,
            wt_ramdisk,
            skip_selftests=skip_selftests,
        )
        wt_runs: list[dict[str, Any]] = []
        for idx in range(runs):
            if runs > 1:
                print(f"Running baseline rev={rev} pass {idx + 1}/{runs} (smp={smp})...", flush=True)
            wt_runs.append(run_once(wt_build, wt_bench_dir, wt_ramdisk, smp, timeout_s, kvm=kvm))
        agg = aggregate_runs(wt_runs)
        return {
            "git_head": get_git_head(wt_root),
            "smp": smp,
            "kvm": kvm,
            "runs": runs,
            "host_env": host_env,
            "derived_ratios": compute_derived_ratios(agg["benchmarks"]),
            "binary_sizes_bytes": collect_binary_sizes(wt_build),
            **agg,
        }
    finally:
        subprocess.run(
            ["git", "worktree", "remove", "--force", str(wt_root)],
            cwd=repo_root,
            check=False,
        )
        shutil.rmtree(wt_root, ignore_errors=True)


def main() -> int:
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Run VictoriOS Core OS microbenchmarks in QEMU.")
    parser.add_argument("--build-dir", default=str(repo_root / "build"), help="CMake build directory.")
    parser.add_argument("--build", action="store_true", help="Run cmake --build before benchmarking.")
    parser.add_argument("--smp", type=int, default=1, help="Number of QEMU vCPUs (-smp).")
    parser.add_argument("--runs", type=int, default=1, help="Sequential runs (median reported).")
    parser.add_argument("--timeout", type=int, default=180, help="Per-run QEMU timeout in seconds.")
    parser.add_argument("--save", default="", help="Write JSON report to this path.")
    compare_group = parser.add_mutually_exclusive_group()
    compare_group.add_argument("--compare", default="", help="Compare against a baseline JSON report.")
    compare_group.add_argument(
        "--compare-rev",
        default="",
        help="Build and benchmark <git-ref> in a temporary worktree for same-host comparison.",
    )
    parser.add_argument(
        "--allow-cross-host",
        action="store_true",
        help="Allow comparing against a JSON captured on a different host/QEMU/accel or missing host_env.",
    )
    parser.add_argument(
        "--skip-selftests",
        action="store_true",
        help="Add etc/skip_selftests to boot straight into the benchmark.",
    )
    parser.add_argument(
        "--kvm",
        action="store_true",
        help="Enable hardware KVM acceleration (-enable-kvm -cpu host) when /dev/kvm is accessible.",
    )
    args = parser.parse_args()

    if args.kvm:
        kvm_dev = pathlib.Path("/dev/kvm")
        if not kvm_dev.exists() or not os.access(kvm_dev, os.R_OK | os.W_OK):
            print("--kvm requested, but /dev/kvm is missing or not read/write accessible", file=sys.stderr)
            return 1

    if args.runs < 1:
        print("--runs must be >= 1", file=sys.stderr)
        return 2

    build_dir = pathlib.Path(args.build_dir).resolve()
    if args.build:
        subprocess.run(["cmake", "--build", str(build_dir)], check=True)

    required = [
        build_dir / "victorios-esp.img",
        build_dir / "victorios-disk.img",
        build_dir / "ramdisk.tar",
        build_dir / "libc" / "libc_pic.a",
        build_dir / "libc" / "crti.o",
        build_dir / "libc" / "crt0_pic.o",
        build_dir / "libc" / "crtn.o",
        OVMF_CODE,
        OVMF_VARS_SRC,
    ]
    for path in required:
        if not path.exists():
            print(f"Missing required artifact: {path}", file=sys.stderr)
            return 1

    host_env = collect_host_env(kvm=args.kvm)
    compare_data: dict[str, Any] | None = None
    cross_host_mismatches: list[str] = []
    if args.compare:
        compare_data = json.loads(pathlib.Path(args.compare).read_text(encoding="utf-8"))
        cross_host_mismatches = check_compare_env(args.smp, args.kvm, host_env, compare_data)
        if cross_host_mismatches and not args.allow_cross_host:
            print("Refusing cross-host or mismatched benchmark comparison:", file=sys.stderr)
            for reason in cross_host_mismatches:
                print(f"  - {reason}", file=sys.stderr)
            print(
                "Use --compare-rev <git-ref> for an apples-to-apples same-host run, "
                "or pass --allow-cross-host to compare with anchor normalisation.",
                file=sys.stderr,
            )
            return 3

    bench_dir = build_dir / "benchmarks"
    if args.compare_rev:
        compare_data = benchmark_revision(
            repo_root,
            args.compare_rev,
            args.smp,
            args.runs,
            args.timeout,
            args.kvm,
            args.skip_selftests,
            host_env,
        )

    bench_elf = compile_benchmark(repo_root, build_dir, bench_dir)
    bench_ramdisk = bench_dir / "bench-ramdisk.tar"
    build_bench_ramdisk(
        build_dir / "ramdisk.tar",
        bench_elf,
        bench_ramdisk,
        skip_selftests=args.skip_selftests,
    )

    runs_data: list[dict[str, Any]] = []
    for idx in range(args.runs):
        if args.runs > 1:
            print(f"Running benchmark pass {idx + 1}/{args.runs} (smp={args.smp})...", flush=True)
        runs_data.append(
            run_once(build_dir, bench_dir, bench_ramdisk, args.smp, args.timeout, kvm=args.kvm)
        )

    agg = aggregate_runs(runs_data)
    report: dict[str, Any] = {
        "git_head": get_git_head(repo_root),
        "smp": args.smp,
        "kvm": args.kvm,
        "runs": args.runs,
        "host_env": host_env,
        "derived_ratios": compute_derived_ratios(agg["benchmarks"]),
        "binary_sizes_bytes": collect_binary_sizes(build_dir),
        **agg,
    }

    if args.save:
        save_path = pathlib.Path(args.save)
        save_path.parent.mkdir(parents=True, exist_ok=True)
        save_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    print_table(report, compare_data, cross_host_mismatches=cross_host_mismatches)
    if args.save:
        print(f"\nSaved JSON report to {args.save}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
