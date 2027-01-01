#!/usr/bin/env python3
"""Unit tests for restricted schemas, os_spec.json generation, and Z3 posture verification."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import gen_os_spec  # noqa: E402
import verify_posture_z3  # noqa: E402


class OsSpecAndPostureZ3Test(unittest.TestCase):
    """Validate schema restrictions, os_spec.json size/metadata, and Z3 contradiction checks."""

    def test_all_four_schemas_use_only_thirteen_keywords(self) -> None:
        schemas_dir = REPO_ROOT / "models" / "schemas"
        self.assertEqual(len(gen_os_spec.ALLOWED_SCHEMA_KEYWORDS), 13)
        for filename in gen_os_spec.SCHEMA_FILENAMES:
            errors = gen_os_spec.validate_restricted_schema(schemas_dir / filename)
            self.assertEqual(errors, [], f"Schema errors in {filename}: {errors}")

    def test_rejects_disallowed_schema_keyword(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            bad_path = pathlib.Path(tmpdir) / "bad.schema.json"
            bad_path.write_text(json.dumps({"$schema": "draft-07", "type": "object"}), encoding="utf-8")
            errors = gen_os_spec.validate_restricted_schema(bad_path)
            self.assertTrue(any("$schema" in err for err in errors))

    def test_emits_os_spec_within_500_kb_with_89_xcu_utilities(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            out_path = pathlib.Path(tmpdir) / "os_spec.json"
            size = gen_os_spec.write_os_spec(REPO_ROOT, out_path)
            self.assertGreater(size, 0)
            self.assertLessEqual(size, gen_os_spec.MAX_OS_SPEC_BYTES)
            spec = json.loads(out_path.read_text(encoding="utf-8"))
            self.assertIn("git_head", spec)
            self.assertNotEqual(spec["git_head"], "")
            self.assertEqual(len(spec["xcu_utilities"]), 89)
            self.assertIn("critical_infrastructure", spec["postures"])

    def test_z3_posture_solver_accepts_valid_and_rejects_contradictions(self) -> None:
        self.assertEqual(verify_posture_z3._run_self_test(), 0)
        good_posture = {"posture": "internet_service", "host_ram_mb": 2048, "firewall_mode": "manifest_default_deny"}
        bad_redund = {"enabled": True, "groups": [{"name": "x", "service_id": 1, "voters": 3, "quorum": 1, "standbys": 1}]}
        errors = verify_posture_z3.verify_posture_bundle(good_posture, bad_redund, {"default_action": "drop", "rules": []}, {"sockets": []})
        self.assertTrue(any("quorum" in err for err in errors))

    def test_z3_posture_rejects_bool_ports_shadowed_drop_and_missing_redundancy(self) -> None:
        bool_posture = {"posture": "custom", "host_ram_mb": True, "firewall_mode": "permissive"}
        errs = verify_posture_z3.verify_posture_bundle(bool_posture, {"enabled": False, "groups": []}, {}, {"sockets": []})
        self.assertTrue(any("non-negative integer" in e for e in errs))

        crit_no_redund = {"posture": "critical_infrastructure", "host_ram_mb": 4096, "firewall_mode": "manifest_default_deny"}
        errs = verify_posture_z3.verify_posture_bundle(crit_no_redund, {"enabled": False, "groups": []}, {"default_action": "drop", "rules": []}, {"sockets": []})
        self.assertTrue(any("redundancy.enabled=true" in e for e in errs))

        is_posture = {"posture": "internet_service", "host_ram_mb": 2048, "firewall_mode": "manifest_default_deny"}
        is_redund = {"enabled": True, "groups": [{"name": "net", "service_id": 1, "voters": 1, "quorum": 1, "standbys": 0}]}
        fw_shadow = {
            "default_action": "drop",
            "rules": [
                {"action": "drop", "direction": "ingress", "protocol": "tcp", "port": 443},
                {"action": "allow", "direction": "ingress", "protocol": "tcp", "port": 443},
            ],
        }
        manifest = {"sockets": [{"direction": "inbound", "protocol": "tcp", "port": 443, "loopback_only": False}]}
        errs = verify_posture_z3.verify_posture_bundle(is_posture, is_redund, fw_shadow, manifest)
        self.assertTrue(any("443" in e for e in errs))

        bad_port = {"sockets": [{"direction": "inbound", "protocol": None, "port": 0, "loopback_only": False}]}
        errs = verify_posture_z3.verify_posture_bundle(is_posture, is_redund, {"default_action": "drop", "rules": []}, bad_port)
        self.assertTrue(any("invalid listener" in e for e in errs))


if __name__ == "__main__":
    unittest.main()
