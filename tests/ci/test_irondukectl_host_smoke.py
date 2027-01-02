#!/usr/bin/env python3
"""Smoke test verifying host irondukectl-host CLI flags and accessible output."""

from __future__ import annotations

import pathlib
import subprocess
import sys


def _run_flag(exe: pathlib.Path, args: list[str]) -> str:
    """Execute irondukectl-host and assert exit code 0 with zero ANSI escapes."""
    proc = subprocess.run([str(exe), *args], capture_output=True, text=True, timeout=30)
    if proc.returncode != 0:
        raise AssertionError(f"irondukectl-host {' '.join(args)} failed (rc={proc.returncode}): {proc.stderr}")
    if "\x1b" in proc.stdout or "\x1b" in proc.stderr:
        raise AssertionError(f"Unexpected ANSI escape sequence in irondukectl-host {' '.join(args)} output")
    return proc.stdout


def main() -> int:
    """Verify --help, --version, and --no-colour --json conformance on irondukectl-host."""
    if len(sys.argv) != 2:
        print("Usage: test_irondukectl_host_smoke.py <irondukectl-host>", file=sys.stderr)
        return 2
    exe = pathlib.Path(sys.argv[1])
    if not exe.is_file():
        print(f"Missing irondukectl-host binary: {exe}", file=sys.stderr)
        return 1
    help_out = _run_flag(exe, ["--help"])
    if "Usage: irondukectl" not in help_out:
        print(f"Unexpected --help output: {help_out!r}", file=sys.stderr)
        return 1
    ver_out = _run_flag(exe, ["--version"])
    if "Iron Duke" not in ver_out:
        print(f"Unexpected --version output: {ver_out!r}", file=sys.stderr)
        return 1
    conf_out = _run_flag(exe, ["--no-colour", "--json", "conformance"])
    if '"code":0' not in conf_out:
        print(f"Unexpected conformance output: {conf_out!r}", file=sys.stderr)
        return 1
    print("irondukectl-host smoke test passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
