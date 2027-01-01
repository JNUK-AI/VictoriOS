#!/usr/bin/env python3
"""Verify posture, redundancy, firewall, and manifest bundles using Z3."""

from __future__ import annotations

import argparse
import json
import pathlib
import sys
from typing import Any

import z3

POSTURE_RAM_FLOORS_MB: dict[str, int] = {
    "custom": 512,
    "workstation": 512,
    "aging_homelab": 1536,
    "internet_service": 2048,
    "critical_infrastructure": 4096,
}


def _as_strict_int(value: Any) -> int | None:
    """Return value as int only when it is a real JSON integer (never bool or float)."""
    if isinstance(value, bool) or not isinstance(value, int):
        return None
    return value


def _compute_required_ram_mb(posture_name: str, redundancy: dict[str, Any]) -> tuple[int | None, list[str]]:
    """Compute required RAM floor in MB from posture and redundancy settings."""
    groups = redundancy.get("groups", [])
    if not isinstance(groups, list):
        return None, ["redundancy.groups must be a list"]
    redund_enabled = redundancy.get("enabled", False)
    if not isinstance(redund_enabled, bool):
        return None, ["redundancy.enabled must be a boolean"]
    strict_postures = ("aging_homelab", "internet_service", "critical_infrastructure")
    if posture_name in strict_postures and not redund_enabled:
        return None, [f"posture '{posture_name}' requires redundancy.enabled=true"]
    has_tmr = redund_enabled and any(
        (_as_strict_int(g.get("voters")) or 0) >= 3 for g in groups if isinstance(g, dict)
    )
    if posture_name == "critical_infrastructure" and not has_tmr:
        return None, ["posture 'critical_infrastructure' requires at least one TMR group (voters >= 3)"]
    edac_replica_mb = 512 if posture_name in strict_postures else 0
    tmr_overhead_mb = 1024 if has_tmr else 0
    return max(POSTURE_RAM_FLOORS_MB[posture_name], 512 + edac_replica_mb + tmr_overhead_mb), []


def check_ram_floor(posture: dict[str, Any], redundancy: dict[str, Any]) -> list[str]:
    """Reject host RAM values below the posture floor or TMR plus replica_crc budget."""
    posture_name = str(posture.get("posture", "custom"))
    if posture_name not in POSTURE_RAM_FLOORS_MB:
        return [f"unknown posture '{posture_name}'"]
    host_ram = _as_strict_int(posture.get("host_ram_mb"))
    if host_ram is None or host_ram < 0:
        return [f"host_ram_mb must be a non-negative integer, got {posture.get('host_ram_mb')!r}"]
    required_mb, errors = _compute_required_ram_mb(posture_name, redundancy)
    if errors or required_mb is None:
        return errors

    ram_var = z3.Int("host_ram_mb")
    solver = z3.Solver()
    solver.add(ram_var == host_ram)
    solver.add(ram_var >= required_mb)
    if solver.check() != z3.sat:
        return [f"host_ram_mb={host_ram} MB violates required floor {required_mb} MB for '{posture_name}'"]
    return []


def check_quorum_bounds(redundancy: dict[str, Any]) -> list[str]:
    """Reject redundancy group tuples violating 1 <= K <= V, 2K > V, or V + S <= 4."""
    errors: list[str] = []
    groups = redundancy.get("groups", [])
    if not isinstance(groups, list):
        return ["redundancy.groups must be a list"]
    if len(groups) > 8:
        return [f"group count {len(groups)} exceeds maximum 8"]
    for idx, group in enumerate(groups):
        if not isinstance(group, dict):
            errors.append(f"group index {idx} must be a JSON object")
            continue
        voters = _as_strict_int(group.get("voters"))
        quorum = _as_strict_int(group.get("quorum"))
        standbys = _as_strict_int(group.get("standbys"))
        if voters is None or quorum is None or standbys is None:
            errors.append(f"group '{group.get('name', idx)}' requires strict integer voters, quorum, and standbys")
            continue
        v_var, k_var, s_var = z3.Ints(f"v_{idx} k_{idx} s_{idx}")
        solver = z3.Solver()
        solver.add(
            v_var == voters,
            k_var == quorum,
            s_var == standbys,
            v_var >= 1,
            v_var <= 4,
            k_var >= 1,
            k_var <= v_var,
            2 * k_var > v_var,
            s_var >= 0,
            v_var + s_var <= 4,
        )
        if solver.check() != z3.sat:
            errors.append(
                f"group '{group.get('name', idx)}' violates quorum invariants "
                f"(V={voters}, K={quorum}, S={standbys})"
            )
    return errors


def _valid_port(value: Any) -> int | None:
    """Validate a strict TCP/UDP port integer within [1, 65535]."""
    port = _as_strict_int(value)
    if port is None or port < 1 or port > 65535:
        return None
    return port


def _rule_matches_ingress(rule: dict[str, Any], sock_proto: str, sock_port: int, sock_loopback: bool) -> bool:
    """Return True when one ingress firewall rule matches the socket tuple."""
    rule_proto = rule.get("protocol")
    rule_port = _valid_port(rule.get("port"))
    if rule_proto != sock_proto or rule_port != sock_port:
        return False
    if rule.get("direction") != "ingress":
        return False
    return not bool(rule.get("loopback_only", False)) or sock_loopback


def _evaluate_firewall_first_match(sock: dict[str, Any], rules: list[dict[str, Any]], default_allow: bool) -> bool:
    """Evaluate firewall rules in strict first-match order."""
    sock_proto = sock.get("protocol")
    sock_port = _valid_port(sock.get("port"))
    if sock_proto not in ("tcp", "udp") or sock_port is None:
        return False
    sock_loopback = bool(sock.get("loopback_only", False))
    for rule in rules:
        if not isinstance(rule, dict) or not _rule_matches_ingress(rule, sock_proto, sock_port, sock_loopback):
            continue
        action = rule.get("action")
        if action in ("drop", "deny"):
            return False
        if action == "allow":
            return True
    return default_allow


def check_listener_firewall(
    posture: dict[str, Any],
    firewall: dict[str, Any],
    manifest: dict[str, Any],
) -> list[str]:
    """Reject public listeners prohibited by loopback-only, first-match drop, or default-deny firewall rules."""
    errors: list[str] = []
    fw_mode = str(posture.get("firewall_mode", "permissive"))
    default_action = str(firewall.get("default_action", "allow"))
    rules = firewall.get("rules", [])
    if not isinstance(rules, list):
        return ["firewall.rules must be a list"]
    for sock in manifest.get("sockets", []):
        if not isinstance(sock, dict):
            errors.append("manifest socket entry must be a JSON object")
            continue
        if sock.get("direction") != "inbound" or bool(sock.get("loopback_only", False)):
            continue
        sock_port = _valid_port(sock.get("port"))
        if sock.get("protocol") not in ("tcp", "udp") or sock_port is None:
            errors.append(f"invalid listener protocol/port: {sock.get('protocol')!r}:{sock.get('port')!r}")
            continue
        strict_deny = fw_mode == "manifest_default_deny" or default_action in ("drop", "deny")
        is_allowed = z3.Bool("listener_allowed")
        rule_ok = _evaluate_firewall_first_match(sock, rules, default_allow=not strict_deny)
        solver = z3.Solver()
        solver.add(is_allowed == z3.BoolVal(rule_ok))
        solver.add(is_allowed)
        if solver.check() != z3.sat:
            errors.append(
                f"public inbound listener {sock.get('protocol')}:{sock_port} "
                f"contradicts firewall mode '{fw_mode}' (default_action='{default_action}')"
            )
    return errors


def verify_posture_bundle(
    posture: dict[str, Any],
    redundancy: dict[str, Any],
    firewall: dict[str, Any],
    manifest: dict[str, Any],
) -> list[str]:
    """Validate one posture, redundancy, firewall, and manifest bundle via Z3."""
    errors: list[str] = []
    errors.extend(check_ram_floor(posture, redundancy))
    errors.extend(check_quorum_bounds(redundancy))
    errors.extend(check_listener_firewall(posture, firewall, manifest))
    return errors


def _load_json(path: pathlib.Path) -> dict[str, Any]:
    """Load one JSON object file from disk."""
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError(f"{path}: expected JSON object")
    return data


def _run_self_test() -> int:
    """Execute built-in positive and negative Z3 posture checks."""
    good_posture = {"posture": "critical_infrastructure", "host_ram_mb": 4096, "firewall_mode": "manifest_default_deny"}
    good_redund = {"enabled": True, "groups": [{"name": "net", "service_id": 3, "voters": 3, "quorum": 2, "standbys": 1}]}
    good_fw = {"default_action": "drop", "rules": [{"direction": "ingress", "protocol": "tcp", "port": 443, "loopback_only": False, "action": "allow"}]}
    good_manifest = {"name": "tlsd", "sockets": [{"protocol": "tcp", "direction": "inbound", "port": 443, "loopback_only": False}]}
    if verify_posture_bundle(good_posture, good_redund, good_fw, good_manifest):
        print("[FAIL] self-test rejected valid bundle", file=sys.stderr)
        return 1
    bad_posture = {"posture": "aging_homelab", "host_ram_mb": 1536, "firewall_mode": "manifest_default_deny"}
    bad_errors = verify_posture_bundle(bad_posture, good_redund, {"default_action": "drop", "rules": []}, good_manifest)
    if len(bad_errors) < 2:
        print(f"[FAIL] self-test missed expected contradictions: {bad_errors}", file=sys.stderr)
        return 1
    print("[PASS] verify_posture_z3 self-test passed")
    return 0


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for Z3 posture bundle verification."""
    parser = argparse.ArgumentParser(description="Reject contradictory VictoriOS postures via Z3.")
    parser.add_argument("--posture", type=pathlib.Path)
    parser.add_argument("--redundancy", type=pathlib.Path)
    parser.add_argument("--firewall", type=pathlib.Path)
    parser.add_argument("--manifest", type=pathlib.Path)
    parser.add_argument("--self-test", action="store_true")
    return parser.parse_args()


def main() -> int:
    """CLI entry point for posture contradiction checking."""
    args = _parse_args()
    if args.self_test:
        return _run_self_test()
    if not (args.posture and args.redundancy and args.firewall and args.manifest):
        print("[FAIL] specify --posture, --redundancy, --firewall, and --manifest (or --self-test)", file=sys.stderr)
        return 2
    errors = verify_posture_bundle(
        _load_json(args.posture),
        _load_json(args.redundancy),
        _load_json(args.firewall),
        _load_json(args.manifest),
    )
    if errors:
        for err in errors:
            print(f"[FAIL] {err}", file=sys.stderr)
        return 1
    print("[PASS] posture bundle satisfies all Z3 invariants")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
