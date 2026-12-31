#!/usr/bin/env python3
"""Extract deterministic Tier A facts from VictoriOS build artefacts and documentation."""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import sys
from typing import Any

ANTI_LINUX_COMMANDS: tuple[tuple[str, str], ...] = (
    ("systemctl", "Use init.elf supervision and /etc/redundancy.conf instead."),
    ("apt", "VictoriOS ships sovereign static binaries without a Debian package manager."),
    ("apt-get", "VictoriOS ships sovereign static binaries without a Debian package manager."),
    ("dpkg", "VictoriOS has no dpkg database; build binaries from the repository."),
    ("iptables", "Use the built-in stateful packet filter and posture firewall mode."),
    ("ufw", "Use models/schemas/firewall.schema.json and bosun configure instead."),
    ("lsmod", "Use built-in kernel services and drv.elf status reporting instead."),
    ("modprobe", "VictoriOS isolates drivers as static Ring-3 servers without loadable kernel modules."),
    ("yum", "VictoriOS has no RPM package manager."),
    ("dnf", "VictoriOS has no RPM package manager."),
    ("journalctl", "Read /proc/security and console logs instead."),
)

_MAN_OPTION_RE = re.compile(r"^\.It Fl (\S+)\s*(.*)$")
_TEX_SECTION_RE = re.compile(r"\\(?:section|subsection)\{([^}]+)\}")
_MD_HEADING_RE = re.compile(r"^#\s+(.+)$")


def _sha256_bytes(data: bytes) -> str:
    """Return the lowercase SHA-256 hex digest of data."""
    return hashlib.sha256(data).hexdigest()


def _make_record(
    rec_id: str,
    category: str,
    source_meta: tuple[str, str],
    user_prompt: str,
    assistant_reply: str,
) -> dict[str, Any]:
    """Build one canonical Tier A chat record."""
    source_path, source_hash = source_meta
    return {
        "id": rec_id,
        "tier": "A",
        "category": category,
        "source_path": source_path,
        "source_sha256": source_hash,
        "messages": [
            {"role": "user", "content": user_prompt},
            {"role": "assistant", "content": assistant_reply},
        ],
    }


def _load_os_spec(repo_root: pathlib.Path, spec_path: pathlib.Path | None) -> dict[str, Any]:
    """Load os_spec.json from disk or generate it in memory."""
    candidate = spec_path if spec_path is not None else repo_root / "build" / "os_spec.json"
    if candidate.is_file():
        data = json.loads(candidate.read_text(encoding="utf-8"))
        if isinstance(data, dict):
            return data
    tools_dir = str(repo_root / "tools")
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    from gen_os_spec import collect_os_spec

    return collect_os_spec(repo_root)


def _parse_mdoc_page(man_path: pathlib.Path) -> tuple[str, list[str]]:
    """Extract summary text and option flags from one mdoc(7) manual page."""
    lines = man_path.read_text(encoding="utf-8").splitlines()
    summary = ""
    flags: list[str] = []
    for idx, line in enumerate(lines):
        if line.startswith(".Nd ") and not summary:
            summary = line[4:].strip()
            continue
        match = _MAN_OPTION_RE.match(line)
        if not match:
            continue
        flag = match.group(1)
        desc = match.group(2).strip()
        if not desc and idx + 1 < len(lines) and not lines[idx + 1].startswith("."):
            desc = lines[idx + 1].strip()
        flags.append(f"-{flag}: {desc}" if desc else f"-{flag}")
    return summary, flags


def extract_xcu_contracts(repo_root: pathlib.Path, os_spec: dict[str, Any]) -> list[dict[str, Any]]:
    """Extract deterministic CLI contracts for every sovereign XCU utility."""
    man_dir = repo_root / "docs" / "man" / "man1"
    utilities = sorted(str(name) for name in os_spec.get("xcu_utilities", []))
    records: list[dict[str, Any]] = []
    for util in utilities:
        man_path = man_dir / f"{util}.1"
        if man_path.is_file():
            raw = man_path.read_bytes()
            summary, flags = _parse_mdoc_page(man_path)
            rel_path = f"docs/man/man1/{util}.1"
        else:
            raw = util.encode("utf-8")
            summary, flags = f"Sovereign XCU utility {util}.", []
            rel_path = "os_spec.json"
        flag_text = "; ".join(flags) if flags else "No optional flags listed."
        reply = f"VictoriOS includes `{util}` ({summary}). Flags: {flag_text}"
        records.append(
            _make_record(
                f"tier_a:xcu:{util}",
                "xcu_contract",
                (rel_path, _sha256_bytes(raw)),
                f"What does the VictoriOS `{util}` utility do and which flags does it support?",
                reply,
            )
        )
    return records


def _posture_fact_records(os_spec: dict[str, Any], spec_hash: str) -> list[dict[str, Any]]:
    """Emit posture RAM floor and advisor tier facts from os_spec.json."""
    records: list[dict[str, Any]] = []
    postures = os_spec.get("postures", {})
    for name in sorted(postures.keys()):
        info = postures[name]
        tiers = info.get("advisor_model_tiers", {})
        reply = (
            f"Posture `{name}` requires at least {info.get('min_ram_mb')} MB host memory, "
            f"boots within {info.get('boot_budget_s')} s, uses security profile "
            f"`{info.get('security_profile')}`, reliability profile "
            f"`{info.get('reliability_profile')}`, and firewall mode "
            f"`{info.get('firewall_mode')}`. Advisor tiers select deterministic mode below "
            f"{tiers.get('none_below_mb', 3072)} MB, Qwen3.5-2B from "
            f"{tiers.get('qwen35_2b_mb', 3072)} MB, and Qwen3.5-4B from "
            f"{tiers.get('qwen35_4b_mb', 4096)} MB."
        )
        records.append(
            _make_record(
                f"tier_a:posture:{name}",
                "posture_fact",
                ("os_spec.json", spec_hash),
                f"What are the resource budgets and profiles for posture `{name}`?",
                reply,
            )
        )
    return records


def extract_quorum_facts(os_spec: dict[str, Any]) -> list[dict[str, Any]]:
    """Extract redundancy configuration keys, service IDs, timeouts, and quorum rules."""
    canonical = json.dumps(os_spec, separators=(",", ":"), sort_keys=True).encode("utf-8")
    spec_hash = _sha256_bytes(canonical)
    keys = ", ".join(os_spec.get("redundancy_conf_keys", []))
    services = ", ".join(f"{k}={v}" for k, v in sorted(os_spec.get("service_ids", {}).items()))
    ticks = os_spec.get("tick_timeouts", {})
    records = [
        _make_record(
            "tier_a:quorum:bounds",
            "quorum_fact",
            ("os_spec.json", spec_hash),
            "What quorum invariants govern VictoriOS redundancy groups?",
            "Every enabled redundancy group tuple (V, K, S) obeys 1 <= V <= 4, "
            "1 <= K <= V, 2K > V, S >= 0, and V + S <= 4.",
        ),
        _make_record(
            "tier_a:redundancy:schema",
            "redundancy_fact",
            ("os_spec.json", spec_hash),
            "Which keys, service identifiers, and tick timeouts does /etc/redundancy.conf use?",
            f"Keys: {keys}. Service IDs: {services}. Default timeouts: "
            f"heartbeat={ticks.get('heartbeat_ticks')} ticks, "
            f"inflight={ticks.get('inflight_ticks')} ticks at {ticks.get('timer_hz')} Hz.",
        ),
    ]
    records.extend(_posture_fact_records(os_spec, spec_hash))
    return records


def build_anti_linux_refusals() -> list[dict[str, Any]]:
    """Build deterministic contrastive refusals for unsupported Linux commands."""
    records: list[dict[str, Any]] = []
    for cmd, alternative in ANTI_LINUX_COMMANDS:
        refusal = f"`{cmd}` does not exist on VictoriOS. {alternative}"
        records.append(
            _make_record(
                f"tier_a:refusal:{cmd}",
                "anti_linux_refusal",
                ("builtin:anti_linux", _sha256_bytes(f"{cmd}:{alternative}".encode("utf-8"))),
                f"How do I run `{cmd}` on VictoriOS?",
                refusal,
            )
        )
    return records


def _extract_handbook_facts(repo_root: pathlib.Path) -> list[dict[str, Any]]:
    """Extract section headings from handbook TeX chapters."""
    chapters_dir = repo_root / "docs" / "handbook" / "chapters"
    if not chapters_dir.is_dir():
        return []
    records: list[dict[str, Any]] = []
    for tex_path in sorted(chapters_dir.glob("*.tex")):
        raw = tex_path.read_bytes()
        text = raw.decode("utf-8", errors="replace")
        headings = _TEX_SECTION_RE.findall(text)[:6]
        if not headings:
            continue
        rel = f"docs/handbook/chapters/{tex_path.name}"
        reply = f"Chapter `{tex_path.stem}` covers: " + "; ".join(headings) + "."
        records.append(
            _make_record(
                f"tier_a:handbook:{tex_path.stem}",
                "handbook_fact",
                (rel, _sha256_bytes(raw)),
                f"What topics are documented in handbook chapter `{tex_path.stem}`?",
                reply,
            )
        )
    return records


def _extract_commit_report_facts(repo_root: pathlib.Path) -> list[dict[str, Any]]:
    """Extract titles and executive summaries from commit reports."""
    reports_dir = repo_root / "docs" / "reports" / "commits"
    if not reports_dir.is_dir():
        return []
    records: list[dict[str, Any]] = []
    for md_path in sorted(reports_dir.glob("*.md")):
        raw = md_path.read_bytes()
        lines = raw.decode("utf-8", errors="replace").splitlines()
        title = md_path.stem
        for line in lines:
            match = _MD_HEADING_RE.match(line.strip())
            if match:
                title = match.group(1).strip()
                break
        rel = f"docs/reports/commits/{md_path.name}"
        records.append(
            _make_record(
                f"tier_a:report:{md_path.stem}",
                "report_fact",
                (rel, _sha256_bytes(raw)),
                f"What does engineering report `{md_path.stem}` document?",
                f"Report `{md_path.name}` documents: {title}.",
            )
        )
    return records


def _extract_sysml_summary(repo_root: pathlib.Path) -> list[dict[str, Any]]:
    """Extract requirement summary counts when sysml_verify_report.json exists."""
    report_path = repo_root / "build" / "verification" / "sysml_verify_report.json"
    if not report_path.is_file() or report_path.stat().st_size > 10_000_000:
        return []
    raw = report_path.read_bytes()
    data = json.loads(raw.decode("utf-8"))
    summary = data.get("summary", {}) if isinstance(data, dict) else {}
    req_count = summary.get("requirements_count", summary.get("total_requirements", 0))
    if not req_count and isinstance(data.get("requirements"), list):
        req_count = len(data["requirements"])
    reply = f"The latest verification report records {req_count} tracked requirements."
    return [
        _make_record(
            "tier_a:sysml:summary",
            "sysml_fact",
            ("build/verification/sysml_verify_report.json", _sha256_bytes(raw)),
            "How many requirements are tracked in the latest verification report?",
            reply,
        )
    ]


def extract_tier_a(
    repo_root: pathlib.Path,
    spec_path: pathlib.Path | None = None,
) -> list[dict[str, Any]]:
    """Extract all deterministic Tier A training records in canonical order."""
    os_spec = _load_os_spec(repo_root, spec_path)
    records: list[dict[str, Any]] = []
    records.extend(extract_xcu_contracts(repo_root, os_spec))
    records.extend(extract_quorum_facts(os_spec))
    records.extend(build_anti_linux_refusals())
    records.extend(_extract_handbook_facts(repo_root))
    records.extend(_extract_commit_report_facts(repo_root))
    records.extend(_extract_sysml_summary(repo_root))
    records.sort(key=lambda item: str(item["id"]))
    return records


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for deterministic Tier A extraction."""
    parser = argparse.ArgumentParser(description="Extract deterministic Tier A facts.")
    parser.add_argument("--repo-root", type=pathlib.Path, default=pathlib.Path("."))
    parser.add_argument("--os-spec", type=pathlib.Path, default=None)
    parser.add_argument("--output", type=pathlib.Path, default=None)
    return parser.parse_args()


def main() -> int:
    """CLI entry point writing deterministic Tier A JSONL records."""
    args = _parse_args()
    records = extract_tier_a(args.repo_root.resolve(), args.os_spec)
    lines = [json.dumps(rec, separators=(",", ":"), sort_keys=True) for rec in records]
    payload = ("\n".join(lines) + "\n").encode("utf-8")
    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(payload)
    print(f"Extracted {len(records)} Tier A records ({_sha256_bytes(payload)[:12]})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
