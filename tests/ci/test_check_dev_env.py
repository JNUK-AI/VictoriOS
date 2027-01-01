"""Unit tests for tools/check_dev_env.py toolchain lock expansion and remediation hints."""

from __future__ import annotations

import json
import os
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import check_dev_env


class CheckDevEnvTests(unittest.TestCase):
    """Verify VANGUARD_TOOLS_DIR fallback expansion and preflight remediation output."""

    def test_resolve_lock_path_defaults_to_repo_cache(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo_root = pathlib.Path(tmp)
            resolved = check_dev_env._resolve_lock_path(
                repo_root,
                "${VANGUARD_TOOLS_DIR}/bin/syster",
                "VANGUARD_TOOLS_DIR",
                "",
            )
            self.assertEqual(resolved, repo_root / ".cache" / "verify-tools" / "bin" / "syster")

    def test_resolve_lock_path_expands_explicit_tools_dir(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo_root = pathlib.Path(tmp) / "repo"
            tools_dir = pathlib.Path(tmp) / "custom-tools"
            resolved = check_dev_env._resolve_lock_path(
                repo_root,
                "${VANGUARD_TOOLS_DIR}/tlc/tla2tools.jar",
                "VANGUARD_TOOLS_DIR",
                str(tools_dir),
            )
            self.assertEqual(resolved, tools_dir / "tlc" / "tla2tools.jar")

    def test_check_toolchain_lock_passes_with_default_cache_and_unset_env(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo_root = pathlib.Path(tmp)
            syster = repo_root / ".cache" / "verify-tools" / "bin" / "syster"
            clang_format = repo_root / ".cache" / "verify-tools" / "bin" / "clang-format"
            syster.parent.mkdir(parents=True)
            syster.write_text("", encoding="utf-8")
            clang_format.write_text("", encoding="utf-8")
            lock_path = repo_root / "verification" / "toolchain.lock"
            lock_path.parent.mkdir(parents=True)
            lock_path.write_text(
                json.dumps(
                    {
                        "schema_version": 1,
                        "tools_dir_env": "VANGUARD_TOOLS_DIR",
                        "tools": {
                            "sysml_validator": {"executable": "${VANGUARD_TOOLS_DIR}/bin/syster"},
                        },
                    }
                ),
                encoding="utf-8",
            )
            env = {k: v for k, v in os.environ.items() if k != "VANGUARD_TOOLS_DIR"}
            with mock.patch.dict(os.environ, env, clear=True):
                issues = check_dev_env._check_toolchain_lock(repo_root)
            self.assertEqual(issues, [])

    def test_check_toolchain_lock_reports_resolved_missing_path(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repo_root = pathlib.Path(tmp)
            lock_path = repo_root / "verification" / "toolchain.lock"
            lock_path.parent.mkdir(parents=True)
            lock_path.write_text(
                json.dumps(
                    {
                        "schema_version": 1,
                        "tools_dir_env": "VANGUARD_TOOLS_DIR",
                        "tools": {
                            "sysml_validator": {"executable": "${VANGUARD_TOOLS_DIR}/bin/syster"},
                        },
                    }
                ),
                encoding="utf-8",
            )
            env = {k: v for k, v in os.environ.items() if k != "VANGUARD_TOOLS_DIR"}
            with mock.patch.dict(os.environ, env, clear=True):
                issues = check_dev_env._check_toolchain_lock(repo_root)
            expected = repo_root / ".cache" / "verify-tools" / "bin" / "syster"
            self.assertIn(f"toolchain.lock 'sysml_validator.executable' missing: {expected}", issues)
            self.assertFalse(any("${VANGUARD_TOOLS_DIR}" in item for item in issues))

    def test_format_summary_includes_remediation_for_lock_issues(self) -> None:
        lock_report = {
            "hooks_auto_installed": False,
            "hook_issues": [],
            "required_issues": ["toolchain.lock 'sysml_validator.executable' missing: /tmp/syster"],
            "missing_packages": [],
        }
        summary = check_dev_env._format_summary(lock_report)
        self.assertIn("tools/ci_container.py", summary)
        self.assertIn("VANGUARD_TOOLS_DIR", summary)
        self.assertIn("-DVICTORIOS_SKIP_ENV_CHECK=ON", summary)

        other_report = {
            "hooks_auto_installed": False,
            "hook_issues": [],
            "required_issues": ["missing host binary: ninja"],
            "missing_packages": ["ninja-build"],
        }
        other_summary = check_dev_env._format_summary(other_report)
        self.assertNotIn("tools/ci_container.py", other_summary)
        self.assertNotIn("VANGUARD_TOOLS_DIR", other_summary)
        self.assertNotIn("-DVICTORIOS_SKIP_ENV_CHECK=ON", other_summary)


if __name__ == "__main__":
    unittest.main()
