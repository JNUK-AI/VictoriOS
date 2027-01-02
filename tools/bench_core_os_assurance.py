"""Reliability profile, assurance telemetry, and native host codec helpers."""

from __future__ import annotations

import pathlib
import posixpath
import re
import subprocess
import sys
import tarfile
from typing import Any, IO

CLANG_CXX = "/usr/bin/clang++"
VALID_PROFILES: tuple[str, ...] = ("build", "custom", "performance", "aging_ram", "extreme_assurance")
ASSURANCE_AUTO_PROFILES: frozenset[str] = frozenset({"aging_ram", "extreme_assurance"})
TELEMETRY_PREFIX = "[BENCH] TELEMETRY "

_PROFILE_HEADER_RE = re.compile(r"^#\s*VictoriOS profile:\s*([a-z0-9_]+)")
HOST_BENCH_RESULT_RE = re.compile(
    r"\[HOST_BENCH\] RESULT (\S+) iters=(\d+) wall_ms=([0-9.]+) "
    r"ns_per_op=([0-9.]+) bytes_per_op=(\d+) mb_per_s=([0-9.]+)"
)


def _import_make_ramdisk() -> Any:
    """Import sibling `make_ramdisk` module lazily."""
    tools_dir = str(pathlib.Path(__file__).resolve().parent)
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    import make_ramdisk  # noqa: PLC0415

    return make_ramdisk


def extract_safe_tar_member(
    archive: tarfile.TarFile,
    member: tarfile.TarInfo,
) -> IO[bytes] | None:
    """Return a file handle for a regular member inside the archive root."""
    if not member.isfile():
        return None
    root = pathlib.PurePosixPath("/ramdisk")
    norm = pathlib.PurePosixPath(posixpath.normpath(f"/ramdisk/{member.name}"))
    if not norm.is_relative_to(root):
        raise ValueError(f"Unsafe tar member path: {member.name!r}")
    return archive.extractfile(member)


def detect_ramdisk_profile(ramdisk_tar: pathlib.Path) -> str:
    """Detect the active reliability profile from `etc/edac.conf` inside `ramdisk_tar`."""
    if not ramdisk_tar.is_file():
        return "custom"
    with tarfile.open(ramdisk_tar, "r:*") as tar:
        try:
            info = tar.getmember("etc/edac.conf")
        except KeyError:
            return "custom"
        member = extract_safe_tar_member(tar, info)
        if member is None:
            return "custom"
        first_line = member.read().decode("utf-8", errors="replace").splitlines()[:1]
    if not first_line:
        return "custom"
    if match := _PROFILE_HEADER_RE.match(first_line[0].strip()):
        name = match.group(1)
        if name in VALID_PROFILES:
            return name
    return "custom"


def _read_cmake_cache_entries(cache_path: pathlib.Path) -> dict[str, str]:
    """Read key-value entries from a CMake cache file."""
    entries: dict[str, str] = {}
    if not cache_path.is_file():
        return entries
    for line in cache_path.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("#") or line.startswith("//") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        entries[key.strip()] = value.strip()
    return entries


def validate_profile_build_compat(build_dir: pathlib.Path, requested_profile: str) -> None:
    """Reject assurance profile overrides against builds compiled without EDAC or redundancy."""
    if requested_profile not in ASSURANCE_AUTO_PROFILES:
        return
    entries = _read_cmake_cache_entries(build_dir / "CMakeCache.txt")
    if not entries:
        return
    compiled_profile = entries.get("VICTORIOS_RELIABILITY_PROFILE:STRING", "")
    edac_enabled = entries.get("VICTORIOS_EDAC_ENABLE:BOOL", "ON")
    red_enabled = entries.get("VICTORIOS_REDUNDANCY_ENABLE:BOOL", "ON")
    if compiled_profile == "performance" or edac_enabled == "OFF" or red_enabled == "OFF":
        raise ValueError(
            f"Cannot run --reliability-profile {requested_profile} against {build_dir}: "
            "build lacks EDAC or redundancy support. Use a custom or extreme_assurance build directory."
        )


def resolve_profile_overrides(requested_profile: str) -> tuple[bytes, bytes] | None:
    """Return `(edac_conf, redundancy_conf)` bytes for an explicit profile, or `None` for `build`."""
    if requested_profile == "build":
        return None
    maker = _import_make_ramdisk()
    if requested_profile in maker.RELIABILITY_PROFILES:
        return maker.RELIABILITY_PROFILES[requested_profile]
    edac_bytes = b""
    red_bytes = b""
    for name, payload, _mode in maker.STATIC_RAMDISK_ENTRIES:
        if name == "etc/edac.conf":
            edac_bytes = payload
        elif name == "etc/redundancy.conf":
            red_bytes = payload
    return edac_bytes, red_bytes


def resolve_feature_mode(mode: str, effective_profile: str) -> bool:
    """Resolve an `auto`/`on`/`off` switch against the effective reliability profile."""
    if mode == "on":
        return True
    if mode == "off":
        return False
    return effective_profile in ASSURANCE_AUTO_PROFILES


def parse_telemetry_line(line: str) -> dict[str, int | str] | None:
    """Parse key-value assurance telemetry emitted by `/bin/core_os_bench --assurance`."""
    if TELEMETRY_PREFIX not in line:
        return None
    payload = line.split(TELEMETRY_PREFIX, 1)[1].strip()
    if not payload:
        return None
    values: dict[str, int | str] = {}
    for token in payload.split():
        if "=" not in token:
            continue
        key, raw = token.split("=", 1)
        if raw.startswith("0x"):
            values[key] = raw
        elif raw.isdigit():
            values[key] = int(raw)
        else:
            values[key] = raw
    return values or None


def run_host_codec_benchmarks(repo_root: pathlib.Path, build_dir: pathlib.Path) -> dict[str, dict[str, Any]]:
    """Compile and run native host microbenchmarks for EDAC codecs and voted IPC slicing."""
    bench_dir = build_dir / "benchmarks"
    bench_dir.mkdir(parents=True, exist_ok=True)
    src = repo_root / "tests" / "bench" / "edac_host_bench.cpp"
    exe = bench_dir / "edac_host_bench"
    compile_cmd = [
        CLANG_CXX,
        "-std=c++23",
        "-O2",
        "-Wall",
        "-Wextra",
        "-Werror",
        f"-I{repo_root / 'include'}",
        str(src),
        "-o",
        str(exe),
    ]
    subprocess.run(compile_cmd, check=True)
    proc = subprocess.run([str(exe)], capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"Host codec benchmark failed (rc={proc.returncode}):\n{proc.stdout}\n{proc.stderr}")

    results: dict[str, dict[str, Any]] = {}
    for line in proc.stdout.splitlines():
        if match := HOST_BENCH_RESULT_RE.search(line):
            results[match.group(1)] = {
                "iters": int(match.group(2)),
                "wall_ms": float(match.group(3)),
                "ns_per_op": float(match.group(4)),
                "bytes_per_op": int(match.group(5)),
                "mb_per_s": float(match.group(6)),
            }
    if not results:
        raise RuntimeError(f"Host codec benchmark produced no results:\n{proc.stdout}")
    return results
