#!/usr/bin/env python3
"""Synthesise Tier B multi-turn dialogues using SHA-256 caching and a local Herald teacher."""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import urllib.parse
import urllib.request
from typing import Any, Callable

DEFAULT_TEACHER_ENDPOINT = "http://127.0.0.1:8080/v1/chat/completions"
DEFAULT_TEACHER_MODEL = "Qwen4-35B-A3B"

TeacherFn = Callable[[str, str], list[dict[str, Any]]]
OracleFn = Callable[[list[dict[str, Any]]], tuple[list[dict[str, Any]], list[dict[str, Any]]]]
TransportFn = Callable[[dict[str, Any]], list[dict[str, Any]]]


def hash_source_artefact(
    source_path: str,
    content_bytes: bytes,
    grounding_facts: list[dict[str, Any]],
) -> str:
    """Compute a deterministic SHA-256 key over path, bytes, and grounding facts."""
    digest = hashlib.sha256()
    digest.update(source_path.encode("utf-8"))
    digest.update(b"\0")
    digest.update(content_bytes)
    digest.update(b"\0")
    canonical_facts = json.dumps(grounding_facts, separators=(",", ":"), sort_keys=True)
    digest.update(canonical_facts.encode("utf-8"))
    return digest.hexdigest()


def load_cached_shard(cache_dir: pathlib.Path, artefact_hash: str) -> list[dict[str, Any]] | None:
    """Load cached Tier B records for artefact_hash or return None on miss."""
    shard_path = cache_dir / f"{artefact_hash}.jsonl"
    if not shard_path.is_file():
        return None
    records: list[dict[str, Any]] = []
    for line in shard_path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        try:
            item = json.loads(line)
        except json.JSONDecodeError:
            return None
        if not isinstance(item, dict):
            return None
        records.append(item)
    return records


def _validate_loopback_endpoint(endpoint: str) -> None:
    """Reject non-HTTP or non-loopback Herald teacher endpoints."""
    parsed = urllib.parse.urlparse(endpoint)
    if parsed.scheme != "http":
        raise ValueError(f"teacher endpoint must use http scheme: {endpoint}")
    if parsed.hostname not in ("127.0.0.1", "localhost"):
        raise ValueError(f"teacher endpoint must bind to loopback host: {endpoint}")


def query_herald_teacher(
    prompt: str,
    endpoint: str = DEFAULT_TEACHER_ENDPOINT,
    model: str = DEFAULT_TEACHER_MODEL,
    timeout_s: float = 60.0,
    transport: TransportFn | None = None,
) -> list[dict[str, Any]]:
    """Query the local loopback Herald teacher or an injected offline transport."""
    _validate_loopback_endpoint(endpoint)
    payload: dict[str, Any] = {
        "model": model,
        "messages": [{"role": "user", "content": prompt}],
        "temperature": 0.2,
    }
    if transport is not None:
        return list(transport(payload))
    body = json.dumps(payload).encode("utf-8")
    request = urllib.request.Request(
        endpoint,
        data=body,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(request, timeout=timeout_s) as response:  # noqa: S310
        raw = json.loads(response.read().decode("utf-8"))
    content = raw["choices"][0]["message"]["content"]
    parsed = json.loads(content)
    return parsed if isinstance(parsed, list) else []


def _build_grounded_prompt(
    source_path: str,
    content_text: str,
    grounding_facts: list[dict[str, Any]],
) -> str:
    """Construct a Tier A-grounded teacher prompt for one source artefact."""
    facts_snippet = "\n".join(
        f"- {fact['id']}: {fact['messages'][1]['content']}"
        for fact in grounding_facts[:12]
        if isinstance(fact.get("messages"), list) and len(fact["messages"]) >= 2
    )
    return (
        f"Source artefact: {source_path}\n"
        f"Grounded VictoriOS facts:\n{facts_snippet}\n\n"
        f"Artefact excerpt:\n{content_text[:4000]}\n\n"
        "Generate concise multi-turn trade-off dialogues as a JSON list."
    )


def _write_shard_atomic(shard_path: pathlib.Path, records: list[dict[str, Any]]) -> None:
    """Write validated shard records atomically via a temporary sibling file."""
    shard_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = shard_path.with_suffix(".jsonl.tmp")
    lines = [json.dumps(item, separators=(",", ":"), sort_keys=True) for item in records]
    tmp_path.write_text("\n".join(lines) + ("\n" if lines else ""), encoding="utf-8")
    tmp_path.replace(shard_path)


def _select_grounding(source_path: str, tier_a_records: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Select relevant Tier A records grounding a source artefact."""
    matched = [rec for rec in tier_a_records if rec.get("source_path") == source_path]
    if matched:
        return matched
    return [rec for rec in tier_a_records if rec.get("category") in ("quorum_fact", "anti_linux_refusal")]


def synthesise_tier_b(
    artefacts: list[tuple[str, bytes]],
    tier_a_records: list[dict[str, Any]],
    cache_dir: pathlib.Path,
    teacher_fn: TeacherFn | None = None,
    oracle_fn: OracleFn | None = None,
) -> dict[str, Any]:
    """Generate or reuse cached Tier B shards gated by the deterministic oracle filter."""
    hits = 0
    misses = 0
    accepted_total = 0
    rejected_total = 0
    collected: list[dict[str, Any]] = []
    for source_path, content_bytes in sorted(artefacts, key=lambda pair: pair[0]):
        grounding = _select_grounding(source_path, tier_a_records)
        digest = hash_source_artefact(source_path, content_bytes, grounding)
        cached = load_cached_shard(cache_dir, digest)
        if cached is not None:
            hits += 1
            accepted_total += len(cached)
            collected.extend(cached)
            continue
        misses += 1
        if teacher_fn is None:
            continue
        prompt = _build_grounded_prompt(source_path, content_bytes.decode("utf-8", errors="replace"), grounding)
        candidates = teacher_fn(source_path, prompt)
        accepted, rejected = oracle_fn(candidates) if oracle_fn is not None else (candidates, [])
        accepted_total += len(accepted)
        rejected_total += len(rejected)
        _write_shard_atomic(cache_dir / f"{digest}.jsonl", accepted)
        collected.extend(accepted)
    return {
        "hits": hits,
        "misses": misses,
        "accepted": accepted_total,
        "rejected": rejected_total,
        "records": collected,
    }


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for cached Tier B synthesis."""
    parser = argparse.ArgumentParser(description="Synthesise cached Tier B dialogues.")
    parser.add_argument("--cache-dir", type=pathlib.Path, default=pathlib.Path(".cache/os-dataset"))
    parser.add_argument("--endpoint", default=DEFAULT_TEACHER_ENDPOINT)
    parser.add_argument("--model", default=DEFAULT_TEACHER_MODEL)
    parser.add_argument("--live-teacher", action="store_true")
    parser.add_argument("--source", action="append", default=[])
    return parser.parse_args()


def main() -> int:
    """CLI entry point requiring explicit --live-teacher for live Herald calls."""
    args = _parse_args()
    if not args.live_teacher:
        print("Tier B live synthesis skipped; pass --live-teacher to query local Herald.")
        return 0
    _validate_loopback_endpoint(args.endpoint)
    artefacts = [(src, pathlib.Path(src).read_bytes()) for src in args.source if pathlib.Path(src).is_file()]
    summary = synthesise_tier_b(
        artefacts,
        [],
        args.cache_dir,
        teacher_fn=lambda _p, prompt: query_herald_teacher(prompt, args.endpoint, args.model),
    )
    print(f"Tier B summary: hits={summary['hits']} misses={summary['misses']} accepted={summary['accepted']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
