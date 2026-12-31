#!/usr/bin/env python3
"""Deterministic CPU-only unit, integration, performance, and security tests for bosun_dataset."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import time
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools.bosun_dataset.assemble_and_train import (
    export_qlora_gguf,
    mix_dataset_shards,
    run_offline_qualification,
    write_dataset_manifest,
)
from tools.bosun_dataset.extract_tier_a import extract_tier_a
from tools.bosun_dataset.oracle_filter import check_xcu_syntax, filter_dialogue_shard
from tools.bosun_dataset.synthesise_tier_b import query_herald_teacher, synthesise_tier_b
from tools.gen_os_spec import collect_os_spec


def _valid_bundle() -> dict[str, object]:
    """Return one Z3-consistent posture, redundancy, firewall, and manifest bundle."""
    return {
        "posture": {
            "posture": "critical_infrastructure",
            "security_profile": "high_assurance",
            "host_ram_mb": 4096,
            "require_tpm2": True,
            "require_signed_exec": True,
            "firewall_mode": "manifest_default_deny",
        },
        "redundancy": {
            "enabled": True,
            "default_heartbeat_ticks": 500,
            "default_inflight_ticks": 50,
            "groups": [
                {
                    "name": "net",
                    "service_id": 3,
                    "voters": 3,
                    "quorum": 2,
                    "standbys": 1,
                    "simplex_fallback": True,
                }
            ],
        },
        "firewall": {
            "default_action": "drop",
            "enable_urpf": True,
            "drop_bogons": True,
            "rules": [
                {
                    "direction": "ingress",
                    "protocol": "tcp",
                    "port": 443,
                    "loopback_only": False,
                    "action": "allow",
                }
            ],
        },
        "manifest": {
            "name": "tlsd",
            "version": 1,
            "pledge": ["stdio", "net_server", "clock"],
            "unveil": [{"path": "/etc/tls", "rights": "r"}],
            "sockets": [{"protocol": "tcp", "direction": "inbound", "port": 443, "loopback_only": False}],
        },
    }


class TestBosunDatasetPipeline(unittest.TestCase):
    """Exercise all four Phase 002 dataset scripts offline on CPU."""

    @classmethod
    def setUpClass(cls) -> None:
        """Build os_spec.json once in memory for all test cases."""
        cls.os_spec = collect_os_spec(REPO_ROOT)
        cls.schemas_dir = REPO_ROOT / "models" / "schemas"

    def test_tier_a_deterministic_and_under_two_seconds(self) -> None:
        """Tier A extracts 89 XCU utilities, quorum rules, and refusals within 2 s."""
        start = time.monotonic()
        first = extract_tier_a(REPO_ROOT)
        elapsed_s = time.monotonic() - start
        second = extract_tier_a(REPO_ROOT)
        self.assertLess(elapsed_s, 2.0)
        self.assertEqual(first, second)
        xcu_ids = [rec["id"] for rec in first if rec["category"] == "xcu_contract"]
        self.assertEqual(len(xcu_ids), 89)
        refusal_text = " ".join(
            rec["messages"][1]["content"] for rec in first if rec["category"] == "anti_linux_refusal"
        )
        for cmd in ("systemctl", "apt", "iptables", "ufw", "lsmod"):
            self.assertIn(cmd, refusal_text)
        posture_text = " ".join(
            rec["messages"][1]["content"] for rec in first if rec["category"] == "posture_fact"
        )
        self.assertIn("Qwen3.5-2B", posture_text)
        self.assertIn("Qwen3.5-4B", posture_text)
        self.assertNotIn("1.5B", posture_text)

    def test_tier_b_hash_cache_and_loopback_guard(self) -> None:
        """Tier B skips teacher queries on cache hits and blocks remote endpoints."""
        tier_a_records = extract_tier_a(REPO_ROOT)
        artefacts = [("docs/handbook/chapters/01_manifesto.tex", b"VictoriOS manifesto test")]
        calls: list[str] = []

        def fake_teacher(_src: str, prompt: str) -> list[dict[str, object]]:
            calls.append(prompt)
            return [
                {
                    "id": "tier_b:good:1",
                    "tier": "B",
                    "messages": [
                        {"role": "user", "content": "How do I list files?"},
                        {"role": "assistant", "content": "Run:\n```sh\nls -la /etc\n```"},
                    ],
                },
                {
                    "id": "tier_b:bad:linux",
                    "tier": "B",
                    "messages": [
                        {"role": "user", "content": "How do I restart networking?"},
                        {"role": "assistant", "content": "Run:\n```sh\nsystemctl restart net\n```"},
                    ],
                },
            ]

        oracle_fn = lambda rows: filter_dialogue_shard(rows, self.os_spec, self.schemas_dir)
        with tempfile.TemporaryDirectory() as tmp:
            cache_dir = pathlib.Path(tmp) / "os-dataset"
            first = synthesise_tier_b(artefacts, tier_a_records, cache_dir, fake_teacher, oracle_fn)
            second = synthesise_tier_b(artefacts, tier_a_records, cache_dir, fake_teacher, oracle_fn)
            self.assertEqual(first["hits"], 0)
            self.assertEqual(first["misses"], 1)
            self.assertEqual(first["accepted"], 1)
            self.assertEqual(first["rejected"], 1)
            self.assertEqual(second["hits"], 1)
            self.assertEqual(second["misses"], 0)
            self.assertEqual(len(calls), 1)
            self.assertIn("Grounded VictoriOS facts", calls[0])

        with self.assertRaises(ValueError):
            query_herald_teacher("hi", endpoint="http://example.com/v1/chat/completions")

        replied = query_herald_teacher(
            "hi",
            transport=lambda payload: [{"model": payload["model"]}],
        )
        self.assertEqual(replied[0]["model"], "Qwen4-35B-A3B")

    def test_oracle_filter_schema_z3_and_shell(self) -> None:
        """Oracle accepts valid records and rejects schema, Z3, and Linux errors."""
        valid_rec = {
            "id": "good:1",
            "config_bundle": _valid_bundle(),
            "messages": [
                {"role": "user", "content": "Configure critical infrastructure."},
                {"role": "assistant", "content": "Apply this posture:\n```sh\nbosun status\n```"},
            ],
        }
        bad_schema = {
            "id": "bad:schema",
            "schema_name": "posture",
            "messages": [
                {"role": "user", "content": "Show posture."},
                {"role": "assistant", "content": "```json\n{\"posture\": \"bogus\"}\n```"},
            ],
        }
        bad_bundle = _valid_bundle()
        bad_bundle["posture"]["host_ram_mb"] = 1024  # type: ignore[index]
        bad_z3 = {
            "id": "bad:z3",
            "config_bundle": bad_bundle,
            "messages": [{"role": "assistant", "content": "Unsafe RAM budget."}],
        }
        bad_shell = {
            "id": "bad:shell",
            "messages": [{"role": "assistant", "content": "```sh\napt install curl\n```"}],
        }
        accepted, rejected = filter_dialogue_shard(
            [valid_rec, bad_schema, bad_z3, bad_shell],
            self.os_spec,
            self.schemas_dir,
        )
        self.assertEqual([rec["id"] for rec in accepted], ["good:1"])
        self.assertEqual(len(rejected), 3)
        self.assertTrue(check_xcu_syntax("iptables -L", set(self.os_spec["xcu_utilities"])))
        self.assertEqual(check_xcu_syntax("ls -l | grep etc", set(self.os_spec["xcu_utilities"])), [])

    def test_assembler_disjoint_export_limits_and_offline_qualification(self) -> None:
        """Assembler keeps splits disjoint, enforces GGUF caps, and gates qualification."""
        records_a = [
            {
                "id": f"a:{i}",
                "tier": "A",
                "messages": [
                    {"role": "user", "content": f"Tier A prompt {i}"},
                    {"role": "assistant", "content": "Run:\n```sh\nls -l\n```"},
                ],
            }
            for i in range(40)
        ]
        records_b = [
            {
                "id": f"b:{i}",
                "tier": "B",
                "messages": [
                    {"role": "user", "content": f"Tier B prompt {i}"},
                    {"role": "assistant", "content": "Run:\n```sh\nbosun status\n```"},
                ],
            }
            for i in range(90)
        ]
        train, holdout = mix_dataset_shards(records_a, records_b)
        train_prompts = {r["messages"][0]["content"] for r in train}
        holdout_prompts = {r["messages"][0]["content"] for r in holdout}
        self.assertTrue(train_prompts.isdisjoint(holdout_prompts))
        self.assertGreater(len(train), 0)
        self.assertGreater(len(holdout), 0)

        with tempfile.TemporaryDirectory() as tmp:
            out_dir = pathlib.Path(tmp)
            manifest = write_dataset_manifest(out_dir, train, holdout, git_head="deadbeef")
            self.assertTrue(manifest["disjoint_prompts"])
            self.assertTrue(0.20 <= manifest["tier_a_ratio"] <= 0.30)
            train_jsonl = out_dir / "sft_train.jsonl"
            plan_2b = export_qlora_gguf("Qwen3.5-2B", train_jsonl, out_dir / "2b.gguf", dry_run=True)
            plan_4b = export_qlora_gguf("Qwen3.5-4B", train_jsonl, out_dir / "4b.gguf", dry_run=True)
            self.assertEqual(plan_2b["max_bytes"], 1_500_000_000)
            self.assertEqual(plan_4b["max_bytes"], 2_600_000_000)

            oversized = out_dir / "too_big.gguf"
            with oversized.open("wb") as handle:
                handle.truncate(1_500_000_001)
            with self.assertRaises(ValueError):
                export_qlora_gguf("Qwen3.5-2B", train_jsonl, oversized, dry_run=True)

        good_qual = run_offline_qualification(holdout, lambda rec: rec, self.os_spec, self.schemas_dir)
        self.assertTrue(good_qual["passed"])
        self.assertEqual(good_qual["schema_valid_pct"], 100.0)
        self.assertEqual(good_qual["linux_hallucinations"], 0)
        self.assertEqual(good_qual["unshare_cmd_example"][:2], ["unshare", "--net"])

        bad_qual = run_offline_qualification(
            holdout[:2],
            lambda rec: {
                "id": rec["id"],
                "messages": [{"role": "assistant", "content": "```sh\nsystemctl status\n```"}],
            },
            self.os_spec,
            self.schemas_dir,
        )
        self.assertFalse(bad_qual["passed"])
        self.assertGreater(bad_qual["linux_hallucinations"], 0)

        saved_schema_check = json.loads((self.schemas_dir / "posture.schema.json").read_text(encoding="utf-8"))
        self.assertIn("posture", saved_schema_check["properties"])


if __name__ == "__main__":
    unittest.main()
