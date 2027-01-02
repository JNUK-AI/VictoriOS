#!/usr/bin/env python3
"""Unit tests for CMakeLists.txt unified posture preset resolution."""

from __future__ import annotations

import pathlib
import subprocess
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]


class PostureBuildTest(unittest.TestCase):
    """Verify posture cache definitions and fail-closed validation in CMakeLists.txt."""

    def test_cmake_declares_all_posture_and_security_presets(self) -> None:
        options_text = (REPO_ROOT / "cmake" / "OptionsAndPostures.cmake").read_text(encoding="utf-8")
        images_text = (REPO_ROOT / "cmake" / "ImagesAndSpecs.cmake").read_text(encoding="utf-8")
        for token in (
            'set(VICTORIOS_POSTURE "custom"',
            'set(VICTORIOS_SECURITY_PROFILE "baseline"',
            'elseif(VICTORIOS_POSTURE STREQUAL "workstation")',
            'elseif(VICTORIOS_POSTURE STREQUAL "aging_homelab")',
            'elseif(VICTORIOS_POSTURE STREQUAL "internet_service")',
            'elseif(VICTORIOS_POSTURE STREQUAL "critical_infrastructure")',
            "POSTURE_COMPILE_DEFS",
        ):
            self.assertIn(token, options_text)
        self.assertIn("--os-spec", images_text)

    def test_cmake_rejects_unknown_posture_preset(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            proc = subprocess.run(
                [
                    "cmake",
                    "-S",
                    str(REPO_ROOT),
                    "-B",
                    tmpdir,
                    "-G",
                    "Ninja",
                    "-DVICTORIOS_SKIP_ENV_CHECK=ON",
                    "-DVICTORIOS_POSTURE=bogus_preset",
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("Unknown VICTORIOS_POSTURE", proc.stderr)


if __name__ == "__main__":
    unittest.main()
