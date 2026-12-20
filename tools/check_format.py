#!/usr/bin/env python3
import pathlib
import subprocess
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: check_format.py <source_root>", file=sys.stderr)
        return 2

    root = pathlib.Path(sys.argv[1]).resolve()
    files: list[str] = []
    for folder in ("include", "boot", "kernel", "userspace", "tests", "libc"):
        base = root / folder
        if not base.exists():
            continue
        exts = ("*.hpp", "*.cpp", "*.h", "*.c") if folder == "libc" else ("*.hpp", "*.cpp")
        for ext in exts:
            files.extend(str(p) for p in sorted(base.rglob(ext)))

    if not files:
        print("No C++ source files found to format-check.", file=sys.stderr)
        return 1

    cmd = ["clang-format", "--dry-run", "--Werror", *files]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        sys.stderr.write(proc.stdout)
        return proc.returncode

    print(f"WebKit format check passed ({len(files)} files).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
