#!/usr/bin/env python3
"""Assemble untracked training splits, check QLoRA exports, and qualify models offline."""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import importlib
import json
import pathlib
import socket
import subprocess
import sys
from typing import Any, Callable, Iterator

# Metric SI ceilings for Q4_K_M GGUF advisor exports.
MODEL_SIZE_LIMITS_BYTES: dict[str, int] = {
    "Qwen3.5-2B": 1_500_000_000,
    "Qwen3.5-4B": 2_600_000_000,
}

PredictorFn = Callable[[dict[str, Any]], dict[str, Any]]


def _prompt_key(record: dict[str, Any]) -> str:
    """Compute a stable SHA-256 deduplication key for a record prompt."""
    messages = record.get("messages", [])
    user_text = ""
    if isinstance(messages, list) and messages and isinstance(messages[0], dict):
        user_text = str(messages[0].get("content", ""))
    if not user_text:
        user_text = str(record.get("id", ""))
    return hashlib.sha256(user_text.encode("utf-8")).hexdigest()


def _is_holdout_key(prompt_hash: str, holdout_ratio: float) -> bool:
    """Assign a prompt hash deterministically to the holdout bucket."""
    buckets = 100
    threshold = max(1, min(50, int(round(holdout_ratio * buckets))))
    value = int(prompt_hash[:8], 16) % buckets
    return value < threshold


def _balance_train_mix(
    train_a: list[dict[str, Any]],
    train_b: list[dict[str, Any]],
    target_tier_a_ratio: float,
) -> list[dict[str, Any]]:
    """Combine Tier A and Tier B training rows near the target mix ratio."""
    if not train_b or target_tier_a_ratio <= 0.0:
        return list(train_a) + list(train_b)
    desired_a = max(1, int(round(len(train_b) * target_tier_a_ratio / (1.0 - target_tier_a_ratio))))
    desired_b = max(1, int(round(len(train_a) * (1.0 - target_tier_a_ratio) / target_tier_a_ratio)))
    if len(train_a) > desired_a:
        selected_a = train_a[:desired_a]
        selected_b = train_b
    elif len(train_b) > desired_b:
        selected_a = train_a
        selected_b = train_b[:desired_b]
    else:
        selected_a = train_a
        selected_b = train_b
    return sorted(selected_a + selected_b, key=lambda rec: str(rec.get("id", "")))


def _deduplicate_by_prompt(records: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Deduplicate records by canonical prompt hash while preserving sort order."""
    seen: set[str] = set()
    unique: list[dict[str, Any]] = []
    for rec in sorted(records, key=lambda item: str(item.get("id", ""))):
        key = _prompt_key(rec)
        if key in seen:
            continue
        seen.add(key)
        unique.append(rec)
    return unique


def mix_dataset_shards(
    tier_a: list[dict[str, Any]],
    tier_b: list[dict[str, Any]],
    holdout_ratio: float = 0.1,
    target_tier_a_ratio: float = 0.25,
) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    """Partition Tier A and Tier B records into strictly disjoint train and holdout splits."""
    unique_all = _deduplicate_by_prompt(list(tier_a) + list(tier_b))
    train_a: list[dict[str, Any]] = []
    train_b: list[dict[str, Any]] = []
    holdout: list[dict[str, Any]] = []
    for rec in unique_all:
        key = _prompt_key(rec)
        if _is_holdout_key(key, holdout_ratio):
            holdout.append(rec)
        elif rec.get("tier") == "A":
            train_a.append(rec)
        else:
            train_b.append(rec)
    train = _balance_train_mix(train_a, train_b, target_tier_a_ratio)
    train_keys = {_prompt_key(rec) for rec in train}
    holdout_keys = {_prompt_key(rec) for rec in holdout}
    if not train_keys.isdisjoint(holdout_keys):
        raise ValueError("train and holdout splits overlap")
    return train, sorted(holdout, key=lambda rec: str(rec.get("id", "")))


def _write_jsonl(path: pathlib.Path, records: list[dict[str, Any]]) -> str:
    """Write sorted JSONL records and return the file SHA-256 digest."""
    lines = [json.dumps(item, separators=(",", ":"), sort_keys=True) for item in records]
    payload = ("\n".join(lines) + ("\n" if lines else "")).encode("utf-8")
    path.write_bytes(payload)
    return hashlib.sha256(payload).hexdigest()


def write_dataset_manifest(
    out_dir: pathlib.Path,
    train_records: list[dict[str, Any]],
    holdout_records: list[dict[str, Any]],
    git_head: str = "unknown",
) -> dict[str, Any]:
    """Write sft_train.jsonl, eval_holdout.jsonl, and dataset_manifest.json."""
    out_dir.mkdir(parents=True, exist_ok=True)
    train_keys = {_prompt_key(rec) for rec in train_records}
    holdout_keys = {_prompt_key(rec) for rec in holdout_records}
    if not train_keys.isdisjoint(holdout_keys):
        raise ValueError("manifest rejected overlapping train and holdout sets")
    train_sha = _write_jsonl(out_dir / "sft_train.jsonl", train_records)
    holdout_sha = _write_jsonl(out_dir / "eval_holdout.jsonl", holdout_records)
    tier_a_count = sum(1 for rec in train_records if rec.get("tier") == "A")
    total_train = len(train_records)
    tier_a_ratio = (tier_a_count / total_train) if total_train else 0.0
    manifest = {
        "schema_version": 1,
        "git_head": git_head,
        "train_count": total_train,
        "holdout_count": len(holdout_records),
        "tier_a_count": tier_a_count,
        "tier_b_count": total_train - tier_a_count,
        "tier_a_ratio": round(tier_a_ratio, 4),
        "tier_b_ratio": round(1.0 - tier_a_ratio, 4) if total_train else 0.0,
        "disjoint_prompts": True,
        "sft_train_sha256": train_sha,
        "eval_holdout_sha256": holdout_sha,
    }
    (out_dir / "dataset_manifest.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    return manifest


def export_qlora_gguf(
    model_variant: str,
    train_jsonl: pathlib.Path,
    out_gguf: pathlib.Path,
    dry_run: bool = True,
) -> dict[str, Any]:
    """Validate or execute QLoRA GGUF export within strict metric SI size limits."""
    if model_variant not in MODEL_SIZE_LIMITS_BYTES:
        raise ValueError(f"unsupported model variant: {model_variant}")
    limit_bytes = MODEL_SIZE_LIMITS_BYTES[model_variant]
    if not train_jsonl.is_file():
        raise FileNotFoundError(f"training file missing: {train_jsonl}")
    if out_gguf.is_file() and out_gguf.stat().st_size > limit_bytes:
        raise ValueError(
            f"{model_variant} export exceeds {limit_bytes} B ceiling ({out_gguf.stat().st_size} B)"
        )
    plan = {
        "model_variant": model_variant,
        "quantisation": "Q4_K_M",
        "max_bytes": limit_bytes,
        "train_jsonl": str(train_jsonl),
        "output_gguf": str(out_gguf),
        "dry_run": dry_run,
    }
    if dry_run:
        return plan
    if importlib.util.find_spec("unsloth") is None:
        raise RuntimeError("unsloth is not installed; install Unsloth in an opt-in GPU environment")
    raise RuntimeError("live Unsloth export requires an explicit GPU trainer harness")


@contextlib.contextmanager
def _block_network_sockets() -> Iterator[None]:
    """Block socket creation during in-process offline qualification replay."""
    orig_socket = socket.socket

    def _deny_socket(*_args: Any, **_kwargs: Any) -> Any:
        raise PermissionError("network disabled during offline qualification")

    socket.socket = _deny_socket  # type: ignore[assignment]
    try:
        yield
    finally:
        socket.socket = orig_socket  # type: ignore[assignment]


def build_unshare_command(script_args: list[str]) -> list[str]:
    """Build an unshare --net command list for network-isolated evaluation."""
    return ["unshare", "--net", "--", sys.executable, *script_args]


def _import_filter_shard() -> Callable[..., tuple[list[dict[str, Any]], list[dict[str, Any]]]]:
    """Import filter_dialogue_shard lazily to support standalone script execution."""
    from .oracle_filter import filter_dialogue_shard

    return filter_dialogue_shard


def run_offline_qualification(
    holdout_records: list[dict[str, Any]],
    predictor_fn: PredictorFn,
    os_spec: dict[str, Any],
    schemas_dir: pathlib.Path,
) -> dict[str, Any]:
    """Replay holdout prompts offline and enforce 100% schema validity and zero hallucinations."""
    filter_shard = _import_filter_shard()
    predictions: list[dict[str, Any]] = []
    with _block_network_sockets():
        for rec in holdout_records:
            predictions.append(predictor_fn(rec))
    accepted, rejections = filter_shard(predictions, os_spec, schemas_dir)
    schema_failures = sum(
        1
        for rej in rejections
        if any("schema" in reason or "JSON" in reason or "missing" in reason or "property" in reason for reason in rej["reasons"])
    )
    linux_hallucinations = sum(
        1
        for rej in rejections
        if any("Linux command" in reason for reason in rej["reasons"])
    )
    total = len(predictions)
    valid_pct = ((total - schema_failures) * 100.0 / total) if total else 100.0
    passed = total > 0 and not rejections and schema_failures == 0 and linux_hallucinations == 0
    return {
        "total": total,
        "accepted": len(accepted),
        "rejected": len(rejections),
        "schema_valid_pct": round(valid_pct, 2),
        "schema_failures": schema_failures,
        "linux_hallucinations": linux_hallucinations,
        "passed": passed,
        "rejections": rejections,
        "unshare_cmd_example": build_unshare_command(["-m", "tools.bosun_dataset.assemble_and_train", "--qualify"]),
    }


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for dataset assembly and qualification."""
    parser = argparse.ArgumentParser(description="Assemble Bosun training splits and qualify exports.")
    parser.add_argument("--out-dir", type=pathlib.Path, default=pathlib.Path("build/training"))
    parser.add_argument("--model", choices=sorted(MODEL_SIZE_LIMITS_BYTES), default="Qwen3.5-2B")
    parser.add_argument("--out-gguf", type=pathlib.Path, default=pathlib.Path("build/training/model.gguf"))
    parser.add_argument("--run-unsloth", action="store_true")
    parser.add_argument("--unshare-check", action="store_true")
    return parser.parse_args()


def main() -> int:
    """CLI entry point supporting dry-run planning and opt-in Unsloth exports."""
    args = _parse_args()
    if args.unshare_check:
        cmd = build_unshare_command(["-c", "print('offline-ok')"])
        proc = subprocess.run(cmd, check=False, capture_output=True, text=True)
        print(proc.stdout.strip() or proc.stderr.strip())
        return proc.returncode
    train_jsonl = args.out_dir / "sft_train.jsonl"
    plan = export_qlora_gguf(args.model, train_jsonl, args.out_gguf, dry_run=not args.run_unsloth)
    print(json.dumps(plan, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
