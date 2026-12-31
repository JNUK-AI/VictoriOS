#!/usr/bin/env python3
"""Unit and negative-fixture security tests for tools/check_constant_time_ast.py."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools.check_constant_time_ast import scan_crypto_header


class TestConstantTimeAstChecker(unittest.TestCase):
    """Verify real crypto headers pass and synthetic leaks are rejected."""

    def test_synthetic_secret_branch_division_and_lookup_rejected(self) -> None:
        """Negative fixtures triggering each constant-time rule must fail."""
        cases = (
            ("branch.hpp", "int f(int secret) { if (secret > 3) return 1; return 0; }\n", "secret-branch"),
            ("div.hpp", "int f(int secret, int q) { return secret / q; }\n", "secret-division"),
            ("lut.hpp", "int f(int secret, const int tbl[16]) { return tbl[secret & 15]; }\n", "secret-index"),
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            for filename, code, expected in cases:
                hdr = root / filename
                hdr.write_text(code, encoding="utf-8")
                findings = scan_crypto_header(hdr, REPO_ROOT / "include")
                self.assertTrue(any(expected in item for item in findings), f"{filename}: {findings}")

    def test_crypto_headers_clean(self) -> None:
        """All headers under include/victorios/crypto/ pass constant-time AST checks."""
        crypto_dir = REPO_ROOT / "include" / "victorios" / "crypto"
        headers = sorted(crypto_dir.glob("*.hpp"))
        self.assertGreaterEqual(len(headers), 8)
        for hdr in headers:
            findings = scan_crypto_header(hdr, REPO_ROOT / "include")
            self.assertEqual(findings, [], f"{hdr.name}: {findings}")


if __name__ == "__main__":
    unittest.main()
