#!/usr/bin/env python3
"""Unit tests for tools/cmake_audits.py."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS_DIR = str(REPO_ROOT / "tools")
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import cmake_audits  # noqa: E402


class CmakeAuditsTest(unittest.TestCase):
    """Verify CMake file-length, suppression, and compatibility audits."""

    def test_repo_passes_all_cmake_audits(self) -> None:
        checked_len = cmake_audits.audit_cmake_file_lengths(REPO_ROOT)
        checked_compat = cmake_audits.audit_cmake_min_version_compat(REPO_ROOT)
        self.assertGreater(checked_len, 10)
        self.assertEqual(checked_len, checked_compat)
        self.assertEqual(cmake_audits.main(["--repo-root", str(REPO_ROOT)]), 0)

    def test_rejects_oversized_root_cmakelists(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("# line\n" * 801, encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "CMake file length audit failed"):
                cmake_audits.audit_cmake_file_lengths(root)
            self.assertEqual(cmake_audits.main(["--repo-root", str(root)]), 1)

    def test_rejects_oversized_cmake_module(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\n", encoding="utf-8")
            cmake_dir = root / "cmake"
            cmake_dir.mkdir()
            (cmake_dir / "oversized.cmake").write_text("# line\n" * 801, encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "CMake file length audit failed"):
                cmake_audits.audit_cmake_file_lengths(root)

    def test_rejects_clean_allow_suppression(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("# clean-allow: CC-009\n", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "CMake file length audit failed"):
                cmake_audits.audit_cmake_file_lengths(root)

    def test_rejects_set_tests_properties_directory_in_cmake_module(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\n", encoding="utf-8")
            cmake_dir = root / "cmake"
            cmake_dir.mkdir()
            (cmake_dir / "TestingAndGates.cmake").write_text(
                'set_tests_properties(foo DIRECTORY bar PROPERTIES LABELS "unit")\n',
                encoding="utf-8",
            )
            with self.assertRaisesRegex(RuntimeError, "CMake compatibility audit failed"):
                cmake_audits.audit_cmake_min_version_compat(root)

    def test_ignores_commented_cmake_minimum_required_328(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text(
                "# cmake_minimum_required(VERSION 3.28)\ncmake_minimum_required(VERSION 3.25)\n",
                encoding="utf-8",
            )
            cmake_dir = root / "cmake"
            cmake_dir.mkdir()
            (cmake_dir / "TestingAndGates.cmake").write_text(
                'set_tests_properties(foo DIRECTORY bar PROPERTIES LABELS "unit")\n',
                encoding="utf-8",
            )
            with self.assertRaisesRegex(RuntimeError, "CMake compatibility audit failed"):
                cmake_audits.audit_cmake_min_version_compat(root)

    def test_fails_closed_when_cmake_minimum_required_missing(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("project(demo LANGUAGES CXX)\n", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "missing cmake_minimum_required"):
                cmake_audits.audit_cmake_min_version_compat(root)

    def test_cmake_328_allows_directory_and_returns_discovered_count(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.28)\n", encoding="utf-8")
            cmake_dir = root / "cmake"
            cmake_dir.mkdir()
            (cmake_dir / "TestingAndGates.cmake").write_text(
                'set_tests_properties(foo DIRECTORY bar PROPERTIES LABELS "unit")\n',
                encoding="utf-8",
            )
            checked_len = cmake_audits.audit_cmake_file_lengths(root)
            checked_compat = cmake_audits.audit_cmake_min_version_compat(root)
            self.assertEqual(checked_len, 2)
            self.assertEqual(checked_compat, checked_len)

    def test_depth_aware_exclusions_and_build_dir_detection(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            root = pathlib.Path(tmpdir)
            (root / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\n", encoding="utf-8")
            nested_tools = root / "userspace" / "programs" / "demo" / "tools"
            nested_tools.mkdir(parents=True)
            (nested_tools / "CMakeLists.txt").write_text("# ok\n", encoding="utf-8")
            cmake_tools = root / "cmake" / "tools"
            cmake_tools.mkdir(parents=True)
            (cmake_tools / "helper.cmake").write_text("# ok\n", encoding="utf-8")
            for ignored in (
                "build",
                ".build",
                "build-asan",
                "cmake-build-debug",
                ".cache",
                "external/dep",
                "tools/vanguard",
            ):
                folder = root / ignored
                folder.mkdir(parents=True)
                (folder / "CMakeLists.txt").write_text("# line\n" * 900, encoding="utf-8")
            cache_build = root / "out"
            cache_build.mkdir()
            (cache_build / "CMakeCache.txt").write_text("# cache\n", encoding="utf-8")
            (cache_build / "CMakeLists.txt").write_text("# line\n" * 900, encoding="utf-8")
            files = cmake_audits.discover_project_cmake_files(root)
            self.assertEqual(
                [p.relative_to(root).as_posix() for p in files],
                [
                    "CMakeLists.txt",
                    "cmake/tools/helper.cmake",
                    "userspace/programs/demo/tools/CMakeLists.txt",
                ],
            )
            self.assertEqual(cmake_audits.audit_cmake_file_lengths(root), 3)


if __name__ == "__main__":
    unittest.main()
