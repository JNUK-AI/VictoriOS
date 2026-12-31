#!/usr/bin/env python3
"""Check cryptographic C++23 headers for secret-dependent branches, divisions, and lookups."""

from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import sys
from typing import Any

SECRET_TOKENS: tuple[str, ...] = (
    "secret",
    "priv",
    "key",
    "seed",
    "scalar",
    "nonce",
    "subkey",
    "roundkeys",
    "tag",
    "hmac",
    "dk",
    "sk",
    "prk",
    "ikm",
)

SAFE_INDEX_NAMES: frozenset[str] = frozenset({"i", "j", "k", "idx", "off", "offset", "r", "c", "row", "col", "w", "b"})


def _is_secret_name(name: str) -> bool:
    """Return True when an identifier suggests secret cryptographic material."""
    low = name.lower()
    if low in ("pk", "pubkey", "pub", "public", "keylen", "keysize", "kmax", "kblock", "kiv"):
        return False
    return any(token in low for token in SECRET_TOKENS)


def _node_mentions_secret(node: dict[str, Any], tainted: set[str]) -> bool:
    """Return True when any identifier inside node belongs to tainted names."""
    stack: list[dict[str, Any]] = [node]
    while stack:
        cur = stack.pop()
        if cur.get("kind") == "DeclRefExpr":
            ref = cur.get("referencedDecl", {})
            if isinstance(ref, dict) and str(ref.get("name", "")) in tainted:
                return True
        for child in cur.get("inner", []):
            if isinstance(child, dict):
                stack.append(child)
    return False


def _collect_tainted_names(func_node: dict[str, Any]) -> set[str]:
    """Collect parameter and local variable names tainted as secret values."""
    tainted: set[str] = set()
    stack: list[dict[str, Any]] = [func_node]
    while stack:
        cur = stack.pop()
        kind = str(cur.get("kind", ""))
        if kind in ("ParmVarDecl", "VarDecl"):
            name = str(cur.get("name", ""))
            if name and _is_secret_name(name):
                tainted.add(name)
        for child in cur.get("inner", []):
            if isinstance(child, dict):
                stack.append(child)
    return tainted


def _is_null_or_size_check(cond: dict[str, Any]) -> bool:
    """Return True when a branch condition checks only pointer nullness or span length."""
    opcode = str(cond.get("opcode", ""))
    if opcode in ("==", "!="):
        for child in cond.get("inner", []):
            if isinstance(child, dict) and child.get("kind") in ("CXXNullPtrLiteralExpr", "IntegerLiteral"):
                return True
    return False


def check_secret_branch(node: dict[str, Any], tainted: set[str], loc: str) -> str | None:
    """Flag branches whose condition directly depends on a secret value."""
    kind = str(node.get("kind", ""))
    if kind not in ("IfStmt", "ConditionalOperator", "SwitchStmt"):
        return None
    inner = [c for c in node.get("inner", []) if isinstance(c, dict)]
    if not inner:
        return None
    cond = inner[0]
    if _is_null_or_size_check(cond):
        return None
    if _node_mentions_secret(cond, tainted):
        return f"{loc}: secret-branch in {kind}"
    return None


def check_secret_division(node: dict[str, Any], tainted: set[str], loc: str) -> str | None:
    """Flag variable-time division or modulo operations using secret operands."""
    if str(node.get("kind", "")) != "BinaryOperator":
        return None
    if str(node.get("opcode", "")) not in ("/", "%", "/=", "%="):
        return None
    if _node_mentions_secret(node, tainted):
        return f"{loc}: secret-division with operator '{node.get('opcode')}'"
    return None


def check_secret_index(node: dict[str, Any], tainted: set[str], loc: str) -> str | None:
    """Flag array lookups indexed by a secret-tainted expression."""
    if str(node.get("kind", "")) != "ArraySubscriptExpr":
        return None
    inner = [c for c in node.get("inner", []) if isinstance(c, dict)]
    if len(inner) < 2:
        return None
    idx_expr = inner[1]
    if idx_expr.get("kind") == "DeclRefExpr":
        ref_name = str(idx_expr.get("referencedDecl", {}).get("name", ""))
        if ref_name in SAFE_INDEX_NAMES:
            return None
    if _node_mentions_secret(idx_expr, tainted):
        return f"{loc}: secret-index in ArraySubscriptExpr"
    return None


def _node_line(node: dict[str, Any], header_path: pathlib.Path, inside_header: bool = False) -> str:
    """Return a file:line string when node originates inside header_path."""
    loc = node.get("loc", {})
    if isinstance(loc, dict):
        exp = loc.get("expansionLoc", loc)
        if isinstance(exp, dict):
            fname = str(exp.get("file", ""))
            line = exp.get("line", 0)
            if fname:
                return f"{header_path.name}:{line}" if pathlib.Path(fname).resolve() == header_path.resolve() else ""
            if inside_header and line:
                return f"{header_path.name}:{line}"
    if inside_header:
        begin = node.get("range", {}).get("begin", {})
        line = begin.get("line", 0) if isinstance(begin, dict) else 0
        return f"{header_path.name}:{line}"
    return ""


def _scan_function_ast(func_node: dict[str, Any], header_path: pathlib.Path) -> list[str]:
    """Scan one function AST subtree for constant-time violations."""
    tainted = _collect_tainted_names(func_node)
    if not tainted:
        return []
    findings: list[str] = []
    stack: list[dict[str, Any]] = [func_node]
    while stack:
        cur = stack.pop()
        loc = _node_line(cur, header_path, inside_header=True)
        if loc:
            for checker in (check_secret_branch, check_secret_division, check_secret_index):
                hit = checker(cur, tainted, loc)
                if hit is not None:
                    findings.append(hit)
        for child in cur.get("inner", []):
            if isinstance(child, dict):
                stack.append(child)
    return findings


def _dump_header_ast(header_path: pathlib.Path, include_dir: pathlib.Path) -> dict[str, Any]:
    """Invoke clang++ to dump the C++23 AST of one header as JSON."""
    cmd = [
        "/usr/bin/clang++",
        "-x",
        "c++-header",
        "-std=c++23",
        "-ffreestanding",
        f"-I{include_dir}",
        "-fsyntax-only",
        "-Xclang",
        "-ast-dump=json",
        str(header_path),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False, timeout=60)
    if proc.returncode != 0 or not proc.stdout.strip():
        raise RuntimeError(f"clang AST dump failed for {header_path}: {proc.stderr.strip()[:200]}")
    parsed = json.loads(proc.stdout)
    if not isinstance(parsed, dict):
        raise RuntimeError(f"invalid AST JSON for {header_path}")
    return parsed


def scan_crypto_header(header_path: pathlib.Path, include_dir: pathlib.Path) -> list[str]:
    """Analyse one cryptographic header and return constant-time violation strings."""
    root = _dump_header_ast(header_path, include_dir)
    findings: list[str] = []
    stack: list[dict[str, Any]] = [root]
    while stack:
        cur = stack.pop()
        kind = str(cur.get("kind", ""))
        if kind in ("FunctionDecl", "CXXMethodDecl"):
            loc = _node_line(cur, header_path)
            if loc:
                findings.extend(_scan_function_ast(cur, header_path))
                continue
        for child in cur.get("inner", []):
            if isinstance(child, dict):
                stack.append(child)
    return sorted(set(findings))


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for constant-time AST scanning."""
    parser = argparse.ArgumentParser(description="Check cryptographic headers for constant-time leaks.")
    parser.add_argument("--include-dir", type=pathlib.Path, default=pathlib.Path("include"))
    parser.add_argument("--header-dir", type=pathlib.Path, default=pathlib.Path("include/victorios/crypto"))
    parser.add_argument("--file", action="append", type=pathlib.Path, default=[])
    return parser.parse_args()


def main() -> int:
    """CLI entry point failing closed on any detected constant-time violation."""
    args = _parse_args()
    targets = args.file if args.file else sorted(args.header_dir.glob("*.hpp"))
    if not targets:
        print("[FAIL] no headers selected for constant-time check", file=sys.stderr)
        return 2
    all_findings: list[str] = []
    for target in targets:
        all_findings.extend(scan_crypto_header(target.resolve(), args.include_dir.resolve()))
    if all_findings:
        for finding in all_findings:
            print(f"[FAIL] {finding}", file=sys.stderr)
        return 1
    print(f"[PASS] constant-time AST check passed ({len(targets)} headers)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
