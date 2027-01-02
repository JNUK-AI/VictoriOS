#!/usr/bin/env python3
"""CMake file-length and minimum-version compatibility audits for VictoriOS."""

from __future__ import annotations

import argparse
import os
import pathlib
import re
import sys

DEFAULT_MAX_CMAKE_LINES = 800
_CMAKE_MIN_RE = re.compile(
    r"^\s*cmake_minimum_required\s*\(\s*VERSION\s+(\d+)\.(\d+)",
    re.IGNORECASE | re.MULTILINE,
)
_SET_TEST_DIR_RE = re.compile(r"set_tests_properties\s*\([^)]*\bDIRECTORY\b", re.DOTALL)
_EXCLUDED_DIR_NAMES = frozenset({".git", ".cache", "CMakeFiles", "__pycache__"})
_BUILD_DIR_NAMES = frozenset({"build", ".build"})
_BUILD_DIR_PREFIXES = ("build-", "build_", "cmake-build-")
_EXCLUDED_REL_DIRS = frozenset({"external", "tools/vanguard"})


def _strip_cmake_line_comments(text: str) -> str:
    """Drop whole-line CMake comments before regex inspection."""
    return "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))


def _should_skip_dir(rel_dir: str, name: str, candidate: pathlib.Path) -> bool:
    """Return True when a directory lies outside project CMake sources."""
    if name in _EXCLUDED_DIR_NAMES or name in _BUILD_DIR_NAMES:
        return True
    if name.startswith(_BUILD_DIR_PREFIXES) or rel_dir in _EXCLUDED_REL_DIRS:
        return True
    return (candidate / "CMakeCache.txt").is_file()


def discover_project_cmake_files(source_root: pathlib.Path) -> list[pathlib.Path]:
    """Return sorted paths for all project CMakeLists.txt and .cmake files."""
    cmake_files: list[pathlib.Path] = []
    for dirpath, dirnames, filenames in os.walk(source_root):
        base = pathlib.Path(dirpath)
        rel_parent = "" if base == source_root else base.relative_to(source_root).as_posix()
        kept_dirs: list[str] = []
        for name in sorted(dirnames):
            rel_child = f"{rel_parent}/{name}" if rel_parent else name
            if not _should_skip_dir(rel_child, name, base / name):
                kept_dirs.append(name)
        dirnames[:] = kept_dirs
        for filename in sorted(filenames):
            if filename == "CMakeLists.txt" or filename.endswith(".cmake"):
                cmake_files.append(base / filename)
    return sorted(cmake_files)


def _fail_if_violations(violations: list[str], label: str, summary: str) -> None:
    """Print each violation to stderr and raise RuntimeError when non-empty."""
    if not violations:
        return
    for item in violations:
        print(f"[FAIL] {label}: {item}", file=sys.stderr)
    raise RuntimeError(f"{summary} ({len(violations)} violations)")


def audit_cmake_file_lengths(
    source_root: pathlib.Path,
    max_lines: int = DEFAULT_MAX_CMAKE_LINES,
) -> int:
    """Reject any project CMake file exceeding max_lines or containing clean-allow."""
    cmake_files = discover_project_cmake_files(source_root)
    if not cmake_files:
        raise RuntimeError("No project CMake files found")
    violations: list[str] = []
    for path in cmake_files:
        text = path.read_text(encoding="utf-8")
        line_count = len(text.splitlines())
        rel = path.relative_to(source_root).as_posix()
        if line_count > max_lines:
            violations.append(f"{rel}: {line_count} lines exceeds limit {max_lines}")
        if "clean-allow" in text:
            violations.append(f"{rel}: contains forbidden clean-allow suppression")
    _fail_if_violations(violations, "CMake CC-009 check", "CMake file length audit failed")
    print(f"[PASS] CMake file length audit verified ({len(cmake_files)} files, max {max_lines} lines)")
    return len(cmake_files)


def audit_cmake_min_version_compat(source_root: pathlib.Path) -> int:
    """Reject CMake 3.28 set_tests_properties DIRECTORY syntax below CMake 3.28."""
    root_cmake = source_root / "CMakeLists.txt"
    if not root_cmake.is_file():
        return 0
    root_text = _strip_cmake_line_comments(root_cmake.read_text(encoding="utf-8"))
    match = _CMAKE_MIN_RE.search(root_text)
    if match is None:
        raise RuntimeError("CMakeLists.txt: missing cmake_minimum_required(VERSION <major>.<minor>)")
    cmake_files = discover_project_cmake_files(source_root)
    if (int(match.group(1)), int(match.group(2))) >= (3, 28):
        print(f"[PASS] CMake minimum-version compatibility verified ({len(cmake_files)} files)")
        return len(cmake_files)
    violations = [
        f"{path.relative_to(source_root).as_posix()}: uses CMake 3.28 set_tests_properties(... DIRECTORY ...)"
        for path in cmake_files
        if _SET_TEST_DIR_RE.search(_strip_cmake_line_comments(path.read_text(encoding="utf-8")))
    ]
    _fail_if_violations(violations, "CMake minimum-version compatibility", "CMake compatibility audit failed")
    print(f"[PASS] CMake minimum-version compatibility verified ({len(cmake_files)} files)")
    return len(cmake_files)


def main(argv: list[str] | None = None) -> int:
    """Run CMake file-length and compatibility audits from the command line."""
    default_root = pathlib.Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description="Audit project CMake file lengths and compatibility.")
    parser.add_argument("--repo-root", type=pathlib.Path, default=default_root)
    parser.add_argument("--max-lines", type=int, default=DEFAULT_MAX_CMAKE_LINES)
    args = parser.parse_args(argv)
    source_root = args.repo_root.resolve()
    try:
        audit_cmake_file_lengths(source_root, max_lines=args.max_lines)
        audit_cmake_min_version_compat(source_root)
    except RuntimeError as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
