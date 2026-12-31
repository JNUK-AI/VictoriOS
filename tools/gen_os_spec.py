#!/usr/bin/env python3
"""Validate restricted Draft-07 schemas and emit the embedded os_spec.json reference."""

from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import sys
from typing import Any

# Keep strictly aligned with Herald's 13-keyword JsonConstraint Draft-07 subset.
ALLOWED_SCHEMA_KEYWORDS: frozenset[str] = frozenset(
    {
        "type",
        "properties",
        "required",
        "additionalProperties",
        "items",
        "enum",
        "const",
        "minimum",
        "maximum",
        "minLength",
        "maxLength",
        "minItems",
        "maxItems",
    }
)

SCHEMA_FILENAMES: tuple[str, ...] = (
    "posture.schema.json",
    "redundancy.schema.json",
    "firewall.schema.json",
    "app_manifest.schema.json",
)

MAX_OS_SPEC_BYTES: int = 500_000


def _validate_schema_node(node: Any, path_label: str, errors: list[str]) -> None:
    """Recursively validate one schema object against ALLOWED_SCHEMA_KEYWORDS."""
    if not isinstance(node, dict):
        errors.append(f"{path_label}: schema node must be a JSON object")
        return
    for key, value in node.items():
        if key not in ALLOWED_SCHEMA_KEYWORDS:
            errors.append(f"{path_label}: forbidden schema keyword '{key}'")
            continue
        _validate_keyword_value(key, value, f"{path_label}.{key}", errors)


def _validate_keyword_value(key: str, value: Any, label: str, errors: list[str]) -> None:
    """Validate nested objects inside properties, items, and additionalProperties."""
    if key == "properties":
        if not isinstance(value, dict):
            errors.append(f"{label}: properties must be a JSON object")
            return
        for prop_name, prop_schema in value.items():
            _validate_schema_node(prop_schema, f"{label}.{prop_name}", errors)
    elif key == "items" and isinstance(value, dict):
        _validate_schema_node(value, label, errors)
    elif key == "additionalProperties" and isinstance(value, dict):
        _validate_schema_node(value, label, errors)


def validate_restricted_schema(schema_path: pathlib.Path) -> list[str]:
    """Validate one Draft-07 JSON schema file against the thirteen Herald keywords."""
    if not schema_path.is_file():
        return [f"{schema_path}: missing schema file"]
    try:
        data = json.loads(schema_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        return [f"{schema_path}: invalid JSON ({exc})"]
    errors: list[str] = []
    _validate_schema_node(data, schema_path.name, errors)
    return errors


def _read_git_head(repo_root: pathlib.Path) -> str:
    """Return the current Git HEAD commit hash or 'unknown' when unavailable."""
    try:
        proc = subprocess.run(
            ["git", "rev-parse", "HEAD"],
            cwd=repo_root,
            capture_output=True,
            text=True,
            check=False,
            timeout=5,
        )
    except (OSError, subprocess.SubprocessError):
        return "unknown"
    head = proc.stdout.strip()
    return head if proc.returncode == 0 and head else "unknown"


def _load_xcu_utilities(repo_root: pathlib.Path) -> list[str]:
    """Import the canonical sovereign XCU utility list from tools/make_ramdisk.py."""
    tools_dir = str(repo_root / "tools")
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES

    return list(SOVEREIGN_XCU_UTILITIES)


def _posture_table() -> dict[str, dict[str, Any]]:
    """Return the canonical posture presets with metric SI budgets."""
    return {
        "custom": {
            "min_ram_mb": 512,
            "boot_budget_s": 2.0,
            "ipc_overhead_pct": 0,
            "security_profile": "baseline",
            "reliability_profile": "custom",
            "firewall_mode": "permissive",
            "advisor_model_tiers": {"none_below_mb": 3072, "qwen35_2b_mb": 3072, "qwen35_4b_mb": 4096},
        },
        "workstation": {
            "min_ram_mb": 512,
            "boot_budget_s": 2.0,
            "ipc_overhead_pct": 0,
            "security_profile": "baseline",
            "reliability_profile": "performance",
            "firewall_mode": "outbound_stateful",
            "advisor_model_tiers": {"none_below_mb": 3072, "qwen35_2b_mb": 3072, "qwen35_4b_mb": 4096},
        },
        "aging_homelab": {
            "min_ram_mb": 1536,
            "boot_budget_s": 2.5,
            "ipc_overhead_pct": 5,
            "security_profile": "hardened",
            "reliability_profile": "aging_ram",
            "firewall_mode": "outbound_stateful",
            "advisor_model_tiers": {"none_below_mb": 3072, "qwen35_2b_mb": 3072, "qwen35_4b_mb": 4096},
        },
        "internet_service": {
            "min_ram_mb": 2048,
            "boot_budget_s": 3.0,
            "ipc_overhead_pct": 8,
            "security_profile": "internet",
            "reliability_profile": "aging_ram",
            "firewall_mode": "manifest_default_deny",
            "advisor_model_tiers": {"none_below_mb": 3072, "qwen35_2b_mb": 3072, "qwen35_4b_mb": 4096},
        },
        "critical_infrastructure": {
            "min_ram_mb": 4096,
            "boot_budget_s": 3.5,
            "ipc_overhead_pct": 20,
            "security_profile": "high_assurance",
            "reliability_profile": "extreme_assurance",
            "firewall_mode": "manifest_default_deny",
            "advisor_model_tiers": {"none_below_mb": 3072, "qwen35_2b_mb": 3072, "qwen35_4b_mb": 4096},
        },
    }


def _schema_summaries(repo_root: pathlib.Path) -> dict[str, dict[str, Any]]:
    """Validate all four restricted schemas and return compact metadata summaries."""
    schemas_dir = repo_root / "models" / "schemas"
    summaries: dict[str, dict[str, Any]] = {}
    for filename in SCHEMA_FILENAMES:
        schema_path = schemas_dir / filename
        errors = validate_restricted_schema(schema_path)
        if errors:
            raise ValueError("; ".join(errors))
        raw = json.loads(schema_path.read_text(encoding="utf-8"))
        summaries[filename] = {
            "required": raw.get("required", []),
            "properties": sorted(raw.get("properties", {}).keys()),
        }
    return summaries


def collect_os_spec(repo_root: pathlib.Path) -> dict[str, Any]:
    """Assemble the complete embedded build specification dictionary."""
    return {
        "schema_version": 1,
        "git_head": _read_git_head(repo_root),
        "allowed_schema_keywords": sorted(ALLOWED_SCHEMA_KEYWORDS),
        "postures": _posture_table(),
        "redundancy_conf_keys": [
            "redundancy.enabled",
            "redundancy.default_heartbeat_ticks",
            "redundancy.default_inflight_ticks",
            "group.<name>.service_id",
            "group.<name>.voters",
            "group.<name>.quorum",
            "group.<name>.standbys",
            "group.<name>.heartbeat_ticks",
            "group.<name>.inflight_ticks",
            "group.<name>.cpu_mask",
            "group.<name>.simplex_fallback",
        ],
        "service_ids": {"drv": 1, "vfs": 2, "net": 3, "posix": 4, "blk": 5},
        "tick_timeouts": {"heartbeat_ticks": 500, "inflight_ticks": 50, "timer_hz": 100},
        "xcu_utilities": _load_xcu_utilities(repo_root),
        "core_hal_devices": [
            "AhciBlock",
            "E1000Nic",
            "FramebufferConsole",
            "SerialConsole",
            "CmosRtc",
            "IommuVtd",
            "Pci",
        ],
        "cpuid_mca_rules": {
            "require_avx2_for_fast_cpu_llm": True,
            "portable_x86_64_fallback": True,
            "probe_mca_ecc_msrs": True,
            "gate_cet_pku_on_cpuid": True,
        },
        "schemas": _schema_summaries(repo_root),
    }


def write_os_spec(repo_root: pathlib.Path, out_path: pathlib.Path) -> int:
    """Validate schemas, serialise os_spec.json within 500 kB, and write it to disk."""
    spec = collect_os_spec(repo_root)
    payload = json.dumps(spec, separators=(",", ":"), sort_keys=True).encode("utf-8") + b"\n"
    if len(payload) > MAX_OS_SPEC_BYTES:
        raise ValueError(f"os_spec.json exceeds {MAX_OS_SPEC_BYTES} bytes ({len(payload)} bytes)")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(payload)
    return len(payload)


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for os_spec.json generation."""
    parser = argparse.ArgumentParser(description="Generate embedded VictoriOS os_spec.json.")
    parser.add_argument("--repo-root", type=pathlib.Path, default=pathlib.Path("."))
    parser.add_argument("--output", type=pathlib.Path, default=pathlib.Path("build/os_spec.json"))
    parser.add_argument("--check-size", action="store_true")
    return parser.parse_args()


def main() -> int:
    """CLI entry point for os_spec.json generation and schema validation."""
    args = _parse_args()
    try:
        byte_count = write_os_spec(args.repo_root.resolve(), args.output.resolve())
    except ValueError as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1
    if args.check_size:
        print(f"[PASS] os_spec.json size {byte_count} bytes <= {MAX_OS_SPEC_BYTES} bytes")
    else:
        print(f"Wrote {args.output} ({byte_count} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
