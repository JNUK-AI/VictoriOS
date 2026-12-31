#!/usr/bin/env python3
"""Validate Tier B training dialogues against schemas, Z3 invariants, and XCU syntax."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import shlex
import sys
from typing import Any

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

FORBIDDEN_LINUX_COMMANDS: frozenset[str] = frozenset(
    {
        "systemctl",
        "apt",
        "apt-get",
        "dpkg",
        "iptables",
        "ip6tables",
        "ufw",
        "lsmod",
        "modprobe",
        "yum",
        "dnf",
        "pacman",
        "journalctl",
        "service",
        "snap",
        "flatpak",
    }
)

POSIX_SHELL_BUILTINS: frozenset[str] = frozenset(
    {
        ":",
        ".",
        "[",
        "break",
        "cd",
        "command",
        "continue",
        "echo",
        "eval",
        "exec",
        "exit",
        "export",
        "false",
        "local",
        "printf",
        "pwd",
        "read",
        "readonly",
        "return",
        "set",
        "shift",
        "test",
        "trap",
        "true",
        "umask",
        "unset",
        "wait",
    }
)

_JSON_BLOCK_RE = re.compile(r"```json\s*(.*?)\s*```", re.DOTALL | re.IGNORECASE)
_SHELL_BLOCK_RE = re.compile(r"```(?:sh|shell)\s*(.*?)\s*```", re.DOTALL | re.IGNORECASE)
_SEGMENT_SPLIT_RE = re.compile(r"\s*(?:\|\||&&|\||;)\s*")


def _matches_json_type(value: Any, expected: str) -> bool:
    """Return True when value satisfies one Draft-07 JSON type name."""
    if expected == "object":
        return isinstance(value, dict)
    if expected == "array":
        return isinstance(value, list)
    if expected == "string":
        return isinstance(value, str)
    if expected == "boolean":
        return isinstance(value, bool)
    if expected == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if expected == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    if expected == "null":
        return value is None
    return False


def _validate_object_node(
    value: dict[str, Any],
    schema: dict[str, Any],
    label: str,
    errors: list[str],
) -> None:
    """Validate object required keys, known properties, and additionalProperties."""
    for req in schema.get("required", []):
        if req not in value:
            errors.append(f"{label}: missing required key '{req}'")
    props = schema.get("properties", {})
    addl = schema.get("additionalProperties", True)
    for key, item in value.items():
        if key in props:
            _validate_value(item, props[key], f"{label}.{key}", errors)
        elif addl is False:
            errors.append(f"{label}: unexpected property '{key}'")
        elif isinstance(addl, dict):
            _validate_value(item, addl, f"{label}.{key}", errors)


def _check_numeric_bounds(
    value: int | float,
    schema: dict[str, Any],
    label: str,
    errors: list[str],
) -> None:
    """Validate minimum and maximum numeric bounds."""
    if "minimum" in schema and value < schema["minimum"]:
        errors.append(f"{label}: {value} below minimum {schema['minimum']}")
    if "maximum" in schema and value > schema["maximum"]:
        errors.append(f"{label}: {value} above maximum {schema['maximum']}")


def _check_length_bounds(
    length: int,
    bounds: tuple[str, str],
    schema: dict[str, Any],
    label: str,
    errors: list[str],
) -> None:
    """Validate string or array minimum and maximum length keywords."""
    min_key, max_key = bounds
    if min_key in schema and length < schema[min_key]:
        errors.append(f"{label}: length below {schema[min_key]}")
    if max_key in schema and length > schema[max_key]:
        errors.append(f"{label}: length above {schema[max_key]}")


def _validate_scalar_bounds(
    value: Any,
    schema: dict[str, Any],
    label: str,
    errors: list[str],
) -> None:
    """Validate enum, const, numeric, string, and array bound keywords."""
    if "enum" in schema and value not in schema["enum"]:
        errors.append(f"{label}: value {value!r} not in enum")
    if "const" in schema and value != schema["const"]:
        errors.append(f"{label}: value {value!r} differs from const")
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        _check_numeric_bounds(value, schema, label, errors)
    elif isinstance(value, str):
        _check_length_bounds(len(value), ("minLength", "maxLength"), schema, label, errors)
    elif isinstance(value, list):
        _check_length_bounds(len(value), ("minItems", "maxItems"), schema, label, errors)


def _validate_value(
    value: Any,
    schema: dict[str, Any],
    label: str,
    errors: list[str],
) -> None:
    """Validate one value against a 13-keyword Draft-07 schema node."""
    for key in schema:
        if key not in ALLOWED_SCHEMA_KEYWORDS:
            errors.append(f"{label}: forbidden schema keyword '{key}'")
            return
    if "type" in schema and not _matches_json_type(value, str(schema["type"])):
        errors.append(f"{label}: expected type '{schema['type']}'")
        return
    _validate_scalar_bounds(value, schema, label, errors)
    if isinstance(value, dict):
        _validate_object_node(value, schema, label, errors)
    elif isinstance(value, list) and isinstance(schema.get("items"), dict):
        for idx, elem in enumerate(value):
            _validate_value(elem, schema["items"], f"{label}[{idx}]", errors)


def check_schema_turn(
    payload: dict[str, Any],
    schema_name: str,
    schemas_dir: pathlib.Path,
) -> list[str]:
    """Validate one JSON object against a restricted Phase 001 schema file."""
    schema_path = schemas_dir / f"{schema_name}.schema.json"
    if not schema_path.is_file():
        return [f"unknown schema '{schema_name}'"]
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    errors: list[str] = []
    _validate_value(payload, schema, schema_name, errors)
    return errors


def _import_posture_z3() -> Any:
    """Import verify_posture_z3 from the sibling tools directory."""
    tools_dir = str(pathlib.Path(__file__).resolve().parent.parent)
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    import verify_posture_z3

    return verify_posture_z3


def check_z3_turn(bundle: dict[str, Any]) -> list[str]:
    """Validate full or partial posture bundles using verify_posture_z3."""
    z3_mod = _import_posture_z3()
    posture = bundle.get("posture")
    redundancy = bundle.get("redundancy")
    firewall = bundle.get("firewall")
    manifest = bundle.get("manifest")
    if all(isinstance(part, dict) for part in (posture, redundancy, firewall, manifest)):
        return list(z3_mod.verify_posture_bundle(posture, redundancy, firewall, manifest))
    errors: list[str] = []
    if isinstance(redundancy, dict):
        errors.extend(z3_mod.check_quorum_bounds(redundancy))
    if isinstance(posture, dict) and isinstance(redundancy, dict):
        errors.extend(z3_mod.check_ram_floor(posture, redundancy))
    if isinstance(posture, dict) and isinstance(firewall, dict) and isinstance(manifest, dict):
        errors.extend(z3_mod.check_listener_firewall(posture, firewall, manifest))
    return errors


def _check_segment_command(segment: str, allowed: frozenset[str]) -> list[str]:
    """Check the leading command token of one shell pipeline segment."""
    text = segment.strip()
    if not text or text.startswith("#"):
        return []
    try:
        tokens = shlex.split(text)
    except ValueError as exc:
        return [f"invalid shell quoting: {exc}"]
    if not tokens:
        return []
    idx = 0
    while idx < len(tokens) and "=" in tokens[idx] and not tokens[idx].startswith("="):
        idx += 1
    if idx >= len(tokens):
        return []
    cmd = pathlib.PurePosixPath(tokens[idx]).name
    if cmd in FORBIDDEN_LINUX_COMMANDS:
        return [f"forbidden Linux command '{cmd}'"]
    if cmd not in allowed:
        return [f"unknown command '{cmd}' outside VictoriOS XCU set"]
    return []


def check_xcu_syntax(command_text: str, allowed_utilities: set[str] | frozenset[str]) -> list[str]:
    """Verify shell commands use only POSIX builtins, bosun, herald, and allowed XCU tools."""
    allowed = frozenset(allowed_utilities) | POSIX_SHELL_BUILTINS | frozenset({"bosun", "herald"})
    errors: list[str] = []
    for raw_line in command_text.splitlines():
        stripped = raw_line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        for segment in _SEGMENT_SPLIT_RE.split(stripped):
            errors.extend(_check_segment_command(segment, allowed))
    return errors


def _is_refusal_text(text: str) -> bool:
    """Return True when an assistant turn explicitly refuses an unsupported command."""
    lowered = text.lower()
    markers = ("does not exist", "do not exist", "not available", "unavailable on victorios")
    return any(marker in lowered for marker in markers)


def _check_json_blocks(
    content: str,
    record: dict[str, Any],
    schemas_dir: pathlib.Path,
) -> list[str]:
    """Validate structured config_bundle fields and fenced JSON blocks."""
    errors: list[str] = []
    bundle = record.get("config_bundle")
    if isinstance(bundle, dict):
        for name in ("posture", "redundancy", "firewall", "app_manifest"):
            key = "manifest" if name == "app_manifest" else name
            if isinstance(bundle.get(key), dict):
                errors.extend(check_schema_turn(bundle[key], name, schemas_dir))
        errors.extend(check_z3_turn(bundle))
    schema_hint = record.get("schema_name")
    for block in _JSON_BLOCK_RE.findall(content):
        try:
            parsed = json.loads(block)
        except json.JSONDecodeError as exc:
            errors.append(f"invalid JSON block: {exc}")
            continue
        if isinstance(parsed, dict) and isinstance(schema_hint, str):
            errors.extend(check_schema_turn(parsed, schema_hint, schemas_dir))
    return errors


def _check_shell_and_linux_mentions(
    content: str,
    allowed_utilities: set[str],
) -> list[str]:
    """Reject fenced shell commands or unrefused Linux commands in assistant text."""
    errors: list[str] = []
    is_refusal = _is_refusal_text(content)
    for block in _SHELL_BLOCK_RE.findall(content):
        if is_refusal:
            continue
        errors.extend(check_xcu_syntax(block, allowed_utilities))
    if not is_refusal:
        lowered = content.lower()
        for cmd in sorted(FORBIDDEN_LINUX_COMMANDS):
            if re.search(rf"(?:^|\s|`|'|\"){re.escape(cmd)}(?:\s|`|'|\"|$)", lowered):
                errors.append(f"unrefused Linux command '{cmd}' in assistant reply")
    return errors


def filter_dialogue_shard(
    records: list[dict[str, Any]],
    os_spec: dict[str, Any],
    schemas_dir: pathlib.Path,
) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    """Filter dialogue records, returning accepted rows and structured rejections."""
    allowed_utils = {str(name) for name in os_spec.get("xcu_utilities", [])}
    accepted: list[dict[str, Any]] = []
    rejections: list[dict[str, Any]] = []
    for record in records:
        rec_errors: list[str] = []
        messages = record.get("messages", [])
        assistant_texts = [
            str(msg.get("content", ""))
            for msg in messages
            if isinstance(msg, dict) and msg.get("role") == "assistant"
        ]
        if not assistant_texts:
            rec_errors.append("missing assistant message")
        joined = "\n".join(assistant_texts)
        rec_errors.extend(_check_json_blocks(joined, record, schemas_dir))
        rec_errors.extend(_check_shell_and_linux_mentions(joined, allowed_utils))
        if rec_errors:
            rejections.append({"id": record.get("id", "unknown"), "reasons": rec_errors})
        else:
            accepted.append(record)
    return accepted, rejections


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for standalone Tier B oracle filtering."""
    parser = argparse.ArgumentParser(description="Filter Tier B dialogues with deterministic oracles.")
    parser.add_argument("--input", type=pathlib.Path, required=True)
    parser.add_argument("--output", type=pathlib.Path, required=True)
    parser.add_argument("--os-spec", type=pathlib.Path, default=pathlib.Path("build/os_spec.json"))
    parser.add_argument("--schemas-dir", type=pathlib.Path, default=pathlib.Path("models/schemas"))
    return parser.parse_args()


def main() -> int:
    """CLI entry point filtering a JSONL dialogue shard."""
    args = _parse_args()
    records = [
        json.loads(line)
        for line in args.input.read_text(encoding="utf-8").splitlines()
        if line.strip()
    ]
    os_spec = json.loads(args.os_spec.read_text(encoding="utf-8"))
    accepted, rejections = filter_dialogue_shard(records, os_spec, args.schemas_dir)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    lines = [json.dumps(item, separators=(",", ":"), sort_keys=True) for item in accepted]
    args.output.write_text("\n".join(lines) + ("\n" if lines else ""), encoding="utf-8")
    print(f"Oracle accepted {len(accepted)} and rejected {len(rejections)} records")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
