"""Unit tests for tools/ci_container.py image pinning and Podman isolation flags."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import ci_container


class CiContainerTests(unittest.TestCase):
    """Verify fail-closed image pinning and hardened offline Podman arguments."""

    def test_validate_pinned_image_rejects_mutable_tags(self) -> None:
        good = "ghcr.io/jnuk-ai/victorios-ci@sha256:" + "a" * 64
        self.assertEqual(ci_container.validate_pinned_image(good), good)
        for bad in ("", "ghcr.io/jnuk-ai/victorios-ci:latest", "fedora@sha256:1234"):
            with self.assertRaises(RuntimeError):
                ci_container.validate_pinned_image(bad)

    def test_load_pinned_image_fails_closed_when_unpinned(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pin = pathlib.Path(tmp) / "image.json"
            pin.write_text(
                json.dumps(
                    {
                        "schema_version": 1,
                        "image_name": "ghcr.io/jnuk-ai/victorios-ci",
                        "pinned_digest": "",
                    }
                ),
                encoding="utf-8",
            )
            with self.assertRaises(RuntimeError):
                ci_container.load_pinned_image(pin)

            digest = "sha256:" + "b" * 64
            pin.write_text(
                json.dumps(
                    {
                        "schema_version": 1,
                        "image_name": "ghcr.io/jnuk-ai/victorios-ci",
                        "pinned_digest": digest,
                    }
                ),
                encoding="utf-8",
            )
            self.assertEqual(
                ci_container.load_pinned_image(pin),
                f"ghcr.io/jnuk-ai/victorios-ci@{digest}",
            )

    def test_build_podman_cmd_enforces_offline_isolation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = pathlib.Path(tmp)
            src = base / "repo"
            bld = base / "build-ci"
            src.mkdir()
            bld.mkdir()
            img = "ghcr.io/jnuk-ai/victorios-ci@sha256:" + "c" * 64
            cmd = ci_container.build_podman_cmd(
                img,
                {"source": src, "build": bld},
                ["python3", "/work/tools/vanguard/vanguard.py", "dag", "/work"],
                {"cpus": 4, "memory_bytes": 8000000000, "pids_limit": 2048},
            )
            for flag in ("--rm", "--pull=never", "--network=none", "--read-only"):
                self.assertIn(flag, cmd)
            self.assertIn(f"{src.resolve()}:/work:ro", cmd)
            self.assertIn(f"{bld.resolve()}:/build:rw", cmd)
            self.assertIn("VANGUARD_TOOLS_DIR=/opt/vanguard-tools", cmd)
            self.assertIn("8000000000b", cmd)
            self.assertFalse(any("docker.sock" in arg for arg in cmd))
            self.assertFalse(any("podman.sock" in arg for arg in cmd))

    def test_build_podman_cmd_rejects_sensitive_mounts(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = pathlib.Path(tmp)
            bad = base / ".ssh"
            bld = base / "build"
            bad.mkdir()
            bld.mkdir()
            img = "ghcr.io/jnuk-ai/victorios-ci@sha256:" + "d" * 64
            with self.assertRaises(RuntimeError):
                ci_container.build_podman_cmd(img, {"source": bad, "build": bld}, ["true"])

    def test_run_podman_command_rejects_intree_build_dir(self) -> None:
        args = ci_container.build_parser().parse_args(
            [
                "ctest",
                "--image",
                "ghcr.io/jnuk-ai/victorios-ci@sha256:" + "e" * 64,
                "--build-dir",
                str(ci_container.REPO_ROOT / "build-ci"),
            ]
        )
        with self.assertRaises(RuntimeError):
            ci_container._run_podman_command(args, ["true"])

    def test_build_ctest_script_quotes_regex_metacharacters(self) -> None:
        args = ci_container.build_parser().parse_args(
            ["ctest", "--ctest-regex", "webkit_format_check|sysml_verify"]
        )
        script = ci_container._build_ctest_script(args)
        self.assertIn("-R 'webkit_format_check|sysml_verify'", script)

    def test_resolve_ctest_jobs_handles_auto_explicit_cap_and_invalid(self) -> None:
        auto_args = ci_container.build_parser().parse_args(["ctest"])
        auto_jobs = ci_container._resolve_ctest_jobs(auto_args)
        self.assertGreaterEqual(auto_jobs, 1)
        self.assertLessEqual(auto_jobs, 8)
        self.assertIn(f"-j {auto_jobs}", ci_container._build_ctest_script(auto_args))

        explicit_args = ci_container.build_parser().parse_args(["ctest", "--jobs", "2"])
        self.assertEqual(ci_container._resolve_ctest_jobs(explicit_args), 2)
        self.assertIn("-j 2", ci_container._build_ctest_script(explicit_args))

        capped4_args = ci_container.build_parser().parse_args(["ctest", "--jobs", "0", "--cpus", "4"])
        self.assertEqual(ci_container._resolve_ctest_jobs(capped4_args), 4)
        self.assertIn("-j 4", ci_container._build_ctest_script(capped4_args))

        capped8_args = ci_container.build_parser().parse_args(["ctest", "--jobs", "0", "--cpus", "8"])
        self.assertEqual(ci_container._resolve_ctest_jobs(capped8_args), 8)
        self.assertIn("-j 8", ci_container._build_ctest_script(capped8_args))

        bad_args = ci_container.build_parser().parse_args(["ctest", "--jobs", "-1"])
        with self.assertRaises(RuntimeError):
            ci_container._resolve_ctest_jobs(bad_args)

    def test_cmakelists_declares_parallel_ctest_dependencies_locks_and_processors(self) -> None:
        cmake_text = (ci_container.REPO_ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        expected_lines = (
            'set_tests_properties(host_coverage_check PROPERTIES PROCESSORS 4)',
            'set_tests_properties(doxygen_coverage_check PROPERTIES PROCESSORS 4)',
            'set_tests_properties(host_sanitisers_and_fuzz_check PROPERTIES PROCESSORS 4)',
            'set_tests_properties(code_standards_check PROPERTIES PROCESSORS 4)',
            'set_tests_properties(ste100_style_check PROPERTIES DEPENDS doxygen_coverage_check)',
            'set_tests_properties(test_matrix_check PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" DEPENDS host_coverage_check RESOURCE_LOCK qemu PROCESSORS 4)',
            'set_tests_properties(sysml_verify PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" DEPENDS "host_coverage_check;doxygen_coverage_check;test_matrix_check" RESOURCE_LOCK qemu PROCESSORS 4)',
        )
        for line in expected_lines:
            self.assertIn(line, cmake_text)


if __name__ == "__main__":
    unittest.main()
