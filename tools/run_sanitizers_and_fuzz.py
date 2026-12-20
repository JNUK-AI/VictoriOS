#!/usr/bin/env python3
"""Build and run ASan/UBSan host tests and libFuzzer parser smoke checks."""

import os
import pathlib
import subprocess
import sys


def run_step(label: str, cmd: list[str], env: dict[str, str] | None = None) -> None:
    proc = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if proc.returncode != 0:
        print(f"[FAIL] {label}", file=sys.stderr)
        sys.stderr.write(proc.stdout)
        sys.stderr.write(proc.stderr)
        raise SystemExit(1)
    print(f"[PASS] {label}")


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: run_sanitizers_and_fuzz.py <source_root> <build_dir>", file=sys.stderr)
        return 2

    src_root = pathlib.Path(sys.argv[1]).resolve()
    build_dir = pathlib.Path(sys.argv[2]).resolve()
    clangxx = "/usr/bin/clang++"
    inc_flag = f"-I{src_root / 'include'}"

    fuzz_bin = build_dir / "fuzz_parsers"
    run_step(
        "build libFuzzer parser harness (ASan+UBSan)",
        [
            clangxx,
            "-std=c++23",
            "-O1",
            "-g",
            "-fsanitize=fuzzer,address,undefined",
            inc_flag,
            str(src_root / "tests" / "fuzz" / "FuzzParsers.cpp"),
            "-o",
            str(fuzz_bin),
        ],
    )
    run_step(
        "run libFuzzer smoke (5000 iterations)",
        [str(fuzz_bin), "-runs=5000", "-max_len=512", "-close_fd_mask=3"],
    )

    asan_bin = build_dir / "sanitizer_host_tests"
    test_sources = [
        str(src_root / "tests" / "host" / "CapabilityTest.cpp"),
        str(src_root / "tests" / "host" / "SmpPrimitivesTest.cpp"),
        str(src_root / "tests" / "host" / "PosixCoreTest.cpp"),
        str(src_root / "tests" / "host" / "SignalTest.cpp"),
        str(src_root / "tests" / "host" / "LibcStringTest.cpp"),
        str(src_root / "tests" / "host" / "LibcAllocatorStdlibTest.cpp"),
    ]
    run_step(
        "build host unit tests under ASan+UBSan",
        [
            clangxx,
            "-std=c++23",
            "-O1",
            "-g",
            "-fsanitize=address,undefined",
            inc_flag,
            *test_sources,
            "-lgtest",
            "-lgtest_main",
            "-lpthread",
            "-o",
            str(asan_bin),
        ],
    )
    san_env = os.environ.copy()
    san_env["ASAN_OPTIONS"] = "detect_leaks=0"
    run_step("run host unit tests under ASan+UBSan", [str(asan_bin)], env=san_env)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
