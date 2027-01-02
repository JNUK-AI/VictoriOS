#!/usr/bin/env python3
"""Build and run the VictoriOS Core OS microbenchmark suite in QEMU."""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import io
import json
import os
import pathlib
import re
import selectors
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
from typing import Any

from bench_core_os_assurance import (
    VALID_PROFILES,
    detect_ramdisk_profile,
    parse_telemetry_line,
    resolve_feature_mode,
    resolve_profile_overrides,
    run_host_codec_benchmarks,
    validate_profile_build_compat,
)
from bench_core_os_report import (
    BYTES_PER_MB,
    CLANG,
    INTERESTING_CPU_FLAGS,
    MEM_ANCHOR_BENCHMARKS,
    TRACKED_BINARIES,
    aggregate_runs,
    anchor_for_benchmark,
    check_compare_env,
    collect_binary_sizes,
    collect_host_env,
    compute_derived_ratios,
    get_first_line,
    print_table,
    read_mb_per_s,
)

def _resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora, Debian, local, or Homebrew OVMF firmware pair."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    candidates = (
        (pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"), pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")),
        (pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
        (
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_CODE.fd",
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_VARS.fd",
        ),
        (
            pathlib.Path("/opt/homebrew/share/qemu/edk2-x86_64-code.fd"),
            pathlib.Path("/opt/homebrew/share/qemu/edk2-i386-vars.fd"),
        ),
    )
    for code_path, vars_path in candidates:
        if code_path.exists() and vars_path.exists():
            return code_path, vars_path
    return candidates[0]


OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()
_LLD_FALLBACK_PATH = "/opt/homebrew/opt/lld/bin:/usr/local/opt/lld/bin"
LD_LLD = (
    shutil.which("ld.lld")
    or shutil.which("ld.lld-22")
    or shutil.which("ld.lld-19")
    or shutil.which("ld.lld", path=_LLD_FALLBACK_PATH)
    or "/usr/bin/ld.lld"
)
QEMU_SUCCESS_EXIT = (0x10 << 1) | 1

RESULT_RE = re.compile(
    r"\[BENCH\] RESULT (\S+) iters=(\d+) total_cycles=(\d+) cycles_per_op=(\d+) "
    r"bytes_per_op=(\d+) rc=(-?\d+)"
)
START_RE = re.compile(r"\[BENCH\] START (\S+)")
SUMMARY_RE = re.compile(r"\[BENCH\] SUMMARY passed=(\d+) failed=(\d+)")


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


BENCH_COMPILE_FLAGS: tuple[str, ...] = (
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
)
BENCH_LINK_FLAGS: tuple[str, ...] = (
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
)


@dataclass(frozen=True)
class BenchRunConfig:
    """Configuration for a benchmark run or revision comparison."""

    smp: int
    timeout_s: int
    kvm: bool = False
    runs: int = 1
    skip_selftests: bool = False
    reliability_profile: str = "build"
    effective_profile: str = "custom"
    include_assurance: bool = False
    run_host_codecs: bool = False


@dataclass
class BenchStreamParser:
    """Parse benchmark markers and metrics from QEMU serial output."""

    t_boot_start: float
    boot_to_userspace_ms: float | None = None
    start_times: dict[str, float] = field(default_factory=dict)
    results: dict[str, dict[str, Any]] = field(default_factory=dict)
    all_done: bool = False
    passed_count: int = 0
    failed_count: int = -1
    telemetry: dict[str, int | str] | None = None
    recent_lines: list[str] = field(default_factory=list)

    def process_line(self, line: str, now: float) -> None:
        """Update parser state from one serial output line."""
        self.recent_lines.append(line)
        if len(self.recent_lines) > 80:
            self.recent_lines.pop(0)

        if "[BENCH] READY" in line and self.boot_to_userspace_ms is None:
            self.boot_to_userspace_ms = (now - self.t_boot_start) * 1000.0
            return

        if m_start := START_RE.search(line):
            self.start_times[m_start.group(1)] = now
            return

        if m_res := RESULT_RE.search(line):
            self._record_result(m_res, now)
            return

        if (telem := parse_telemetry_line(line)) is not None:
            self.telemetry = telem
            return

        if m_sum := SUMMARY_RE.search(line):
            self.passed_count = int(m_sum.group(1))
            self.failed_count = int(m_sum.group(2))
            return

        if "[BENCH] ALL_DONE" in line:
            self.all_done = True

    def _record_result(self, match: re.Match[str], now: float) -> None:
        """Compute timing metrics and store one benchmark result."""
        name = match.group(1)
        iters = int(match.group(2))
        total_cycles = int(match.group(3))
        cycles_per_op = int(match.group(4))
        bytes_per_op = int(match.group(5))
        rc = int(match.group(6))
        wall_ms = (now - self.start_times.get(name, now)) * 1000.0
        wall_us_per_op = (wall_ms * 1000.0 / iters) if iters > 0 else 0.0
        mb_per_s = 0.0
        if bytes_per_op > 0 and wall_ms > 0.0:
            total_bytes = bytes_per_op * iters
            mb_per_s = (total_bytes / BYTES_PER_MB) / (wall_ms / 1000.0)
        self.results[name] = {
            "iters": iters,
            "total_cycles": total_cycles,
            "cycles_per_op": cycles_per_op,
            "bytes_per_op": bytes_per_op,
            "wall_ms": round(wall_ms, 3),
            "wall_us_per_op": round(wall_us_per_op, 3),
            "mb_per_s": round(mb_per_s, 3),
            "rc": rc,
        }


def _compile_bench_object(src: pathlib.Path, obj: pathlib.Path, libc_inc: pathlib.Path, clang_res: str) -> None:
    """Compile one freestanding benchmark C source file into an object file."""
    compile_cmd = [
        CLANG,
        *BENCH_COMPILE_FLAGS,
        "-isystem", str(libc_inc),
        "-isystem", f"{clang_res}/include",
        "-c", str(src),
        "-o", str(obj),
    ]
    subprocess.run(compile_cmd, check=True)


def compile_benchmark(repo_root: pathlib.Path, build_dir: pathlib.Path, bench_dir: pathlib.Path) -> pathlib.Path:
    """Compile and link the freestanding Core OS benchmark binary."""
    bench_dir.mkdir(parents=True, exist_ok=True)
    bench_src_dir = repo_root / "tests" / "bench"
    core_obj = bench_dir / "core_os_bench.o"
    elf = bench_dir / "core_os_bench.elf"
    clang_res = get_clang_resource_dir()
    libc_inc = repo_root / "libc" / "include"
    libc_dir = build_dir / "libc"

    _compile_bench_object(bench_src_dir / "core_os_bench.c", core_obj, libc_inc, clang_res)
    objects = [str(core_obj)]
    assurance_src = bench_src_dir / "assurance_bench.c"
    if assurance_src.is_file():
        assurance_obj = bench_dir / "assurance_bench.o"
        _compile_bench_object(assurance_src, assurance_obj, libc_inc, clang_res)
        objects.append(str(assurance_obj))

    link_cmd = [
        LD_LLD,
        *BENCH_LINK_FLAGS,
        "-o", str(elf),
        str(libc_dir / "crti.o"),
        str(libc_dir / "crt0_pic.o"),
        *objects,
        str(libc_dir / "libc_pic.a"),
        str(libc_dir / "crtn.o"),
    ]
    subprocess.run(link_cmd, check=True)
    return elf


def _add_tar_bytes(tar: tarfile.TarFile, name: str, payload: bytes, mode: int) -> None:
    """Append one in-memory file entry to a USTAR archive."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    tar.addfile(info, io.BytesIO(payload))


def build_bench_ramdisk(
    src_tar: pathlib.Path,
    bench_elf: pathlib.Path,
    dst_tar: pathlib.Path,
    config: BenchRunConfig,
) -> None:
    """Clone `src_tar` with `/bin/core_os_bench`, init script, and optional profile configs."""
    bench_cmd = "/bin/core_os_bench --assurance" if config.include_assurance else "/bin/core_os_bench"
    init_script = f'{bench_cmd} || exit 1\necho "[BENCH] ALL_DONE"\n'.encode("utf-8")
    overrides = resolve_profile_overrides(config.reliability_profile)
    skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests", "bin/core_os_bench"}
    if overrides is not None:
        skipped.update({"etc/edac.conf", "etc/redundancy.conf"})

    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            payload = zin.extractfile(member) if member.isfile() else None  # clean-allow: PY_ARCHIVE_PATH_TRAVERSAL
            zout.addfile(member, payload)

        if overrides is not None:
            _add_tar_bytes(zout, "etc/edac.conf", overrides[0], 0o644)
            _add_tar_bytes(zout, "etc/redundancy.conf", overrides[1], 0o644)
        _add_tar_bytes(zout, "bin/core_os_bench", bench_elf.read_bytes(), 0o755)
        _add_tar_bytes(zout, "etc/init.sh", init_script, 0o755)
        if config.skip_selftests:
            _add_tar_bytes(zout, "etc/skip_selftests", b"\n", 0o644)

    dst_tar.write_bytes(buf.getvalue())


def _prepare_bench_images(
    build_dir: pathlib.Path,
    bench_dir: pathlib.Path,
    ramdisk_tar: pathlib.Path,
) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path]:
    """Copy firmware and disk images and install the benchmark ramdisk."""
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
    return ovmf_vars, esp_img, disk_img


def _build_qemu_cmd(
    config: BenchRunConfig,
    ovmf_vars: pathlib.Path,
    esp_img: pathlib.Path,
    disk_img: pathlib.Path,
) -> list[str]:
    """Build the QEMU command line for one benchmark run."""
    cmd = ["qemu-system-x86_64", "-machine", "q35"]
    if config.kvm:
        cmd.extend(["-enable-kvm", "-cpu", "host"])
    cmd.extend([
        "-device", "intel-iommu,intremap=off",
        "-smp", str(config.smp),
        "-m", "256M",
        "-nographic",
        "-no-reboot",
        "-netdev", "user,id=net0",
        "-device", "e1000,netdev=net0",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_img}",
        "-drive", f"if=none,id=disk0,format=raw,file={disk_img}",
        "-device", "ide-hd,drive=disk0,bus=ide.1",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ])
    return cmd


def _drain_pending_lines(pending: bytearray, parser: BenchStreamParser, now: float) -> None:
    """Split complete lines from the byte buffer and feed them to the parser."""
    while (nl := pending.find(b"\n")) >= 0:
        raw = bytes(pending[:nl])
        del pending[: nl + 1]
        parser.process_line(raw.decode("utf-8", errors="replace").rstrip("\r"), now)


def _stream_qemu_output(
    proc: subprocess.Popen[bytes],
    parser: BenchStreamParser,
    deadline: float,
    timeout_s: int,
) -> int:
    """Read QEMU stdout until exit or timeout and return the exit code."""
    assert proc.stdout is not None
    sel = selectors.DefaultSelector()
    fd = proc.stdout.fileno()
    os.set_blocking(fd, False)
    sel.register(fd, selectors.EVENT_READ)
    pending = bytearray()
    try:
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0.0:
                proc.kill()
                proc.wait(timeout=5)
                raise TimeoutError(f"QEMU benchmark timed out after {timeout_s} s")
            if not sel.select(timeout=min(1.0, remaining)):
                if proc.poll() is not None:
                    break
                continue
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            pending.extend(chunk)
            _drain_pending_lines(pending, parser, time.monotonic())

        if pending:
            parser.process_line(pending.decode("utf-8", errors="replace").rstrip("\r"), time.monotonic())
        remaining = max(1.0, deadline - time.monotonic())
        return proc.wait(timeout=min(15.0, remaining))
    except Exception:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)
        raise
    finally:
        sel.close()


def run_once(
    build_dir: pathlib.Path,
    bench_dir: pathlib.Path,
    ramdisk_tar: pathlib.Path,
    config: BenchRunConfig,
) -> dict[str, Any]:
    """Execute one QEMU benchmark pass and return parsed metrics."""
    ovmf_vars, esp_img, disk_img = _prepare_bench_images(build_dir, bench_dir, ramdisk_tar)
    cmd = _build_qemu_cmd(config, ovmf_vars, esp_img, disk_img)

    t_boot_start = time.monotonic()
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
    parser = BenchStreamParser(t_boot_start=t_boot_start)
    rc = _stream_qemu_output(proc, parser, t_boot_start + config.timeout_s, config.timeout_s)

    total_wall_ms = (time.monotonic() - t_boot_start) * 1000.0
    if not parser.all_done or parser.failed_count != 0 or rc != QEMU_SUCCESS_EXIT:
        tail = "\n".join(parser.recent_lines[-40:])
        raise RuntimeError(
            f"Benchmark run failed: all_done={parser.all_done}, passed={parser.passed_count}, "
            f"failed={parser.failed_count}, qemu_rc={rc} (expected {QEMU_SUCCESS_EXIT})\n"
            f"--- Serial tail ---\n{tail}"
        )

    result: dict[str, Any] = {
        "boot_to_userspace_ms": round(parser.boot_to_userspace_ms or 0.0, 3),
        "total_wall_ms": round(total_wall_ms, 3),
        "passed": parser.passed_count,
        "failed": parser.failed_count,
        "benchmarks": parser.results,
    }
    if parser.telemetry is not None:
        result["assurance_telemetry"] = parser.telemetry
    return result


def _link_vanguard_submodule(repo_root: pathlib.Path, wt_root: pathlib.Path) -> None:
    """Symlink the host tools/vanguard checkout into a detached benchmark worktree."""
    src_vanguard = repo_root / "tools" / "vanguard"
    wt_vanguard = wt_root / "tools" / "vanguard"
    if not src_vanguard.is_dir() or (wt_vanguard / "cmake" / "VanguardGates.cmake").is_file():
        return
    if wt_vanguard.is_symlink():
        return
    if wt_vanguard.is_dir():
        shutil.rmtree(wt_vanguard)
    wt_vanguard.parent.mkdir(parents=True, exist_ok=True)
    wt_vanguard.symlink_to(src_vanguard)


def _patch_worktree_linker_paths(wt_root: pathlib.Path) -> None:
    """Rewrite legacy hardcoded linker paths in a temporary benchmark worktree."""
    cmake_file = wt_root / "CMakeLists.txt"
    if not cmake_file.is_file():
        return
    text = cmake_file.read_text(encoding="utf-8")
    lld_link = shutil.which("lld-link") or shutil.which("lld-link-22") or shutil.which("lld-link-19")
    updated = text
    if not pathlib.Path("/usr/bin/ld.lld").exists() and LD_LLD:
        updated = updated.replace('set(LD_LLD "/usr/bin/ld.lld")', f'set(LD_LLD "{LD_LLD}")')
    if not pathlib.Path("/usr/bin/lld-link").exists() and lld_link:
        updated = updated.replace('set(LLD_LINK "/usr/bin/lld-link")', f'set(LLD_LINK "{lld_link}")')
    if updated != text:
        cmake_file.write_text(updated, encoding="utf-8")


def _build_worktree(repo_root: pathlib.Path, wt_root: pathlib.Path, rev: str, profile: str = "build") -> pathlib.Path:
    """Create a detached Git worktree and build it with CMake and Ninja."""
    subprocess.run(["git", "worktree", "add", "--detach", str(wt_root), rev], cwd=repo_root, check=True)
    _link_vanguard_submodule(repo_root, wt_root)
    _patch_worktree_linker_paths(wt_root)
    wt_build = wt_root / "build"
    llvm_hint = "/opt/homebrew/opt/llvm/bin:/usr/local/opt/llvm/bin"
    clang_cxx = shutil.which("clang++", path=llvm_hint) or shutil.which("clang++") or "/usr/bin/clang++"
    clang_c = shutil.which("clang", path=llvm_hint) or shutil.which("clang") or "/usr/bin/clang"
    cmake_cmd = [
        "cmake", "-B", str(wt_build), "-G", "Ninja",
        f"-DCMAKE_CXX_COMPILER={clang_cxx}",
        f"-DCMAKE_C_COMPILER={clang_c}",
    ]
    if profile in ("performance", "aging_ram", "extreme_assurance"):
        cmake_cmd.append(f"-DVICTORIOS_RELIABILITY_PROFILE={profile}")
    subprocess.run(cmake_cmd, cwd=wt_root, check=True)
    build_env = os.environ.copy()
    if "/usr/sbin" not in build_env.get("PATH", "").split(os.pathsep):
        build_env["PATH"] = f"{build_env.get('PATH', '')}{os.pathsep}/usr/sbin"
    subprocess.run(["cmake", "--build", str(wt_build)], cwd=wt_root, env=build_env, check=True)
    return wt_build


def _run_passes(
    build_dir: pathlib.Path,
    bench_dir: pathlib.Path,
    ramdisk: pathlib.Path,
    config: BenchRunConfig,
    label: str,
) -> list[dict[str, Any]]:
    """Run one or more sequential benchmark passes."""
    runs_data: list[dict[str, Any]] = []
    for idx in range(config.runs):
        if config.runs > 1:
            print(f"Running {label} pass {idx + 1}/{config.runs} (smp={config.smp})...", flush=True)
        runs_data.append(run_once(build_dir, bench_dir, ramdisk, config))
    return runs_data


def _assemble_report(
    git_head: str,
    build_dir: pathlib.Path,
    config: BenchRunConfig,
    host_env: dict[str, Any],
    agg: dict[str, Any],
) -> dict[str, Any]:
    """Combine run metrics with host metadata, profile state, and binary sizes."""
    return {
        "git_head": git_head,
        "smp": config.smp,
        "kvm": config.kvm,
        "runs": config.runs,
        "reliability_profile": config.effective_profile,
        "assurance_enabled": config.include_assurance,
        "host_env": host_env,
        "derived_ratios": compute_derived_ratios(agg["benchmarks"]),
        "binary_sizes_bytes": collect_binary_sizes(build_dir),
        **agg,
    }


def benchmark_revision(
    repo_root: pathlib.Path,
    rev: str,
    config: BenchRunConfig,
    host_env: dict[str, Any],
) -> dict[str, Any]:
    """Build and benchmark a Git revision in a temporary worktree."""
    wt_root = pathlib.Path(tempfile.mkdtemp(prefix="victorios-bench-rev-"))
    try:
        wt_build = _build_worktree(repo_root, wt_root, rev, config.reliability_profile)
        wt_bench_dir = wt_build / "benchmarks"
        try:
            wt_bench_elf = compile_benchmark(repo_root, wt_build, wt_bench_dir)
        except subprocess.CalledProcessError:
            wt_bench_elf = compile_benchmark(wt_root, wt_build, wt_bench_dir)
        wt_ramdisk = wt_bench_dir / "bench-ramdisk.tar"
        build_bench_ramdisk(wt_build / "ramdisk.tar", wt_bench_elf, wt_ramdisk, config)
        wt_runs = _run_passes(wt_build, wt_bench_dir, wt_ramdisk, config, f"baseline rev={rev}")
        agg = aggregate_runs(wt_runs)
        return _assemble_report(get_git_head(wt_root), wt_build, config, host_env, agg)
    finally:
        wt_vanguard = wt_root / "tools" / "vanguard"
        if wt_vanguard.is_symlink():
            wt_vanguard.unlink()
        subprocess.run(["git", "worktree", "remove", "--force", str(wt_root)], cwd=repo_root, check=False)
        shutil.rmtree(wt_root, ignore_errors=True)


def _add_profile_args(parser: argparse.ArgumentParser) -> None:
    """Register reliability profile and optional suite flags on the argument parser."""
    parser.add_argument(
        "--allow-cross-profile",
        action="store_true",
        help="Allow comparing JSON reports captured under different reliability profiles.",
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
    parser.add_argument(
        "--reliability-profile",
        choices=VALID_PROFILES,
        default="build",
        help="Override ramdisk reliability preset (default: use profile inside build/ramdisk.tar).",
    )
    parser.add_argument(
        "--assurance",
        choices=("auto", "on", "off"),
        default="auto",
        help="Include Ring-3 EDAC and redundancy microbenchmarks (auto: on for aging_ram/extreme_assurance).",
    )
    parser.add_argument(
        "--host-codecs",
        choices=("auto", "on", "off"),
        default="auto",
        help="Run native host EDAC codec and IPC slicing benchmarks (auto: on for aging_ram/extreme_assurance).",
    )


def _parse_args(repo_root: pathlib.Path) -> argparse.Namespace:
    """Parse command-line options for the benchmark suite."""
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
    _add_profile_args(parser)
    return parser.parse_args()


def _validate_inputs(args: argparse.Namespace, build_dir: pathlib.Path) -> int | None:
    """Validate CLI flags, optional build step, and required build artefacts."""
    if args.kvm:
        kvm_dev = pathlib.Path("/dev/kvm")
        if not kvm_dev.exists() or not os.access(kvm_dev, os.R_OK | os.W_OK):
            print("--kvm requested, but /dev/kvm is missing or not read/write accessible", file=sys.stderr)
            return 1
    if args.runs < 1:
        print("--runs must be >= 1", file=sys.stderr)
        return 2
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
    return None


def _load_compare_data(
    args: argparse.Namespace,
    host_env: dict[str, Any],
    effective_profile: str,
) -> tuple[dict[str, Any] | None, list[str], int | None]:
    """Load baseline JSON and check host and profile compatibility when --compare is set."""
    if not args.compare:
        return None, [], None
    compare_data = json.loads(pathlib.Path(args.compare).read_text(encoding="utf-8"))
    compare_profile = "" if args.allow_cross_profile else effective_profile
    mismatches = check_compare_env(args.smp, args.kvm, host_env, compare_data, cur_profile=compare_profile)
    if mismatches and not args.allow_cross_host:
        print("Refusing cross-host or mismatched benchmark comparison:", file=sys.stderr)
        for reason in mismatches:
            print(f"  - {reason}", file=sys.stderr)
        print(
            "Use --compare-rev <git-ref> for an apples-to-apples same-host run, "
            "or pass --allow-cross-host to compare with anchor normalisation.",
            file=sys.stderr,
        )
        return None, mismatches, 3
    return compare_data, mismatches, None


def _build_run_config(args: argparse.Namespace, build_dir: pathlib.Path) -> BenchRunConfig:
    """Validate profile compatibility and construct the active run configuration."""
    validate_profile_build_compat(build_dir, args.reliability_profile)
    effective_profile = (
        detect_ramdisk_profile(build_dir / "ramdisk.tar")
        if args.reliability_profile == "build"
        else args.reliability_profile
    )
    return BenchRunConfig(
        smp=args.smp,
        timeout_s=args.timeout,
        kvm=args.kvm,
        runs=args.runs,
        skip_selftests=args.skip_selftests,
        reliability_profile=args.reliability_profile,
        effective_profile=effective_profile,
        include_assurance=resolve_feature_mode(args.assurance, effective_profile),
        run_host_codecs=resolve_feature_mode(args.host_codecs, effective_profile),
    )


def _save_report(report: dict[str, Any], save_target: str) -> None:
    """Write the JSON benchmark report to disk when `--save` is specified."""
    if not save_target:
        return
    save_path = pathlib.Path(save_target)
    save_path.parent.mkdir(parents=True, exist_ok=True)
    save_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


def main() -> int:
    """Compile, execute, compare, and report Core OS microbenchmarks."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    args = _parse_args(repo_root)
    build_dir = pathlib.Path(args.build_dir).resolve()

    if (err_rc := _validate_inputs(args, build_dir)) is not None:
        return err_rc

    try:
        config = _build_run_config(args, build_dir)
    except ValueError as exc:
        print(str(exc), file=sys.stderr)
        return 2

    host_env = collect_host_env(kvm=args.kvm)
    compare_data, cross_host_mismatches, err_rc = _load_compare_data(args, host_env, config.effective_profile)
    if err_rc is not None:
        return err_rc

    if args.compare_rev:
        compare_data = benchmark_revision(repo_root, args.compare_rev, config, host_env)

    bench_dir = build_dir / "benchmarks"
    bench_elf = compile_benchmark(repo_root, build_dir, bench_dir)
    bench_ramdisk = bench_dir / "bench-ramdisk.tar"
    build_bench_ramdisk(build_dir / "ramdisk.tar", bench_elf, bench_ramdisk, config)

    runs_data = _run_passes(build_dir, bench_dir, bench_ramdisk, config, "benchmark")
    agg = aggregate_runs(runs_data)
    report = _assemble_report(get_git_head(repo_root), build_dir, config, host_env, agg)
    if config.run_host_codecs:
        report["host_codecs"] = run_host_codec_benchmarks(repo_root, build_dir)

    _save_report(report, args.save)
    print_table(report, compare_data, cross_host_mismatches=cross_host_mismatches)
    if args.save:
        print(f"\nSaved JSON report to {args.save}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
