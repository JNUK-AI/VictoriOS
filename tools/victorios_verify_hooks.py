#!/usr/bin/env python3
"""VictoriOS-specific verification hooks invoked by Vanguard."""

from __future__ import annotations

import pathlib
import re
import sys
from typing import Any


def _load_xcu_utilities(source_root: pathlib.Path) -> tuple[str, ...]:
    tools_dir = str(source_root / "tools")
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES

    return SOVEREIGN_XCU_UTILITIES


def _extract_enum_body(text: str, enum_name: str) -> str:
    match = re.search(rf"\benum\s+class\s+{enum_name}\b[^{{]*\{{(.*?)\}};", text, flags=re.DOTALL)
    if not match:
        raise RuntimeError(f"Missing C++ enum class '{enum_name}'")
    return match.group(1)


def extra_abi_checks(source_root: pathlib.Path, abi_counts: dict[str, int]) -> None:
    """Verify ABI invariants for external userspace libraries."""
    libs_root = source_root / "userspace" / "libs"
    if not libs_root.is_dir():
        return

    errors: list[str] = []
    checks = 0

    # 1. Http::StatusCode enum contract
    http_types = (libs_root / "http" / "include" / "http" / "Types.hpp").read_text(encoding="utf-8")
    status_body = _extract_enum_body(http_types, "StatusCode")
    cpp_statuses = {int(v) for v in re.findall(r"=\s*(\d+)", status_body)}
    expected_statuses = {200, 204, 400, 401, 404, 405, 429, 500}
    if cpp_statuses != expected_statuses:
        errors.append(
            f"Http::StatusCode mismatch: C++={sorted(cpp_statuses)} vs expected={sorted(expected_statuses)}"
        )
    checks += 1

    # 2. GGUF block sizeof static_asserts and byte-size constants
    gguf_quant = (libs_root / "gguf" / "include" / "gguf" / "Quant.hpp").read_text(encoding="utf-8")
    gguf_types = (libs_root / "gguf" / "include" / "gguf" / "Types.hpp").read_text(encoding="utf-8")
    expected_blocks = {
        "BlockQ40": ("q40BlockBytes", 18),
        "BlockQ80": ("q80BlockBytes", 34),
        "BlockQ4K": ("q4KBlockBytes", 144),
        "BlockQ5K": ("q5KBlockBytes", 176),
        "BlockQ6K": ("q6KBlockBytes", 210),
    }
    for struct_name, (const_name, expected_size) in expected_blocks.items():
        if f"static_assert(sizeof({struct_name}) == {const_name}" not in gguf_quant:
            errors.append(
                f"Missing static_assert(sizeof({struct_name}) == {const_name}) in userspace/libs/gguf/include/gguf/Quant.hpp"
            )
        cm = re.search(rf"\b{const_name}\s*(?:=\s*|\{{\s*)(\d+)\s*\}}?;", gguf_types)
        if not cm or int(cm.group(1)) != expected_size:
            errors.append(f"GGUF constant {const_name} mismatch: expected {expected_size}")
    checks += 1

    if errors:
        for err in errors:
            print(f"[FAIL] Library ABI check: {err}", file=sys.stderr)
        raise RuntimeError(f"Userspace library ABI checks failed ({len(errors)} issues)")

    abi_counts["userspace_lib_abi_checks"] = checks
    print(f"[PASS] Userspace library ABI checks verified ({checks} cross-artifact checks)")


def _validate_single_userspace_lib(
    lib_dir: pathlib.Path,
    trace_rows: list[dict[str, Any]],
) -> list[str]:
    """Validate SysML models, TLA+ proofs, docs, and traces for one library."""
    errors: list[str] = []
    rel_prefix = f"userspace/libs/{lib_dir.name}/"
    sysml_dir = lib_dir / "models" / "sysml"
    if not sysml_dir.is_dir() or not any(sysml_dir.glob("*.sysml")):
        errors.append(f"{rel_prefix}: missing models/sysml/*.sysml")

    tla_dir = lib_dir / "verification" / "tla"
    tla_files = sorted(tla_dir.glob("*.tla")) if tla_dir.is_dir() else []
    if not tla_files:
        errors.append(f"{rel_prefix}: missing verification/tla/*.tla")
    for tla in tla_files:
        if not tla.with_suffix(".cfg").is_file():
            errors.append(f"{rel_prefix}verification/tla/{tla.name}: missing sibling .cfg")

    for doc_name in ("AGENTS.md", "ARCHITECTURE.md", "README.md"):
        if not (lib_dir / doc_name).is_file():
            errors.append(f"{rel_prefix}: missing {doc_name}")

    has_trace = any(rel_prefix in row.get("component", "") for row in trace_rows)
    if not has_trace:
        errors.append(f"{rel_prefix}: no traced requirements found in traceability matrix")
    return errors


def _audit_external_userspace_libs(
    source_root: pathlib.Path,
    trace_rows: list[dict[str, Any]],
    orphan_audit: dict[str, Any],
) -> None:
    """Verify every library under userspace/libs/ has models, TLA+ proofs, docs, and traces."""
    libs_root = source_root / "userspace" / "libs"
    if not libs_root.is_dir():
        return

    lib_dirs = sorted(p for p in libs_root.iterdir() if p.is_dir())
    errors: list[str] = []
    for lib_dir in lib_dirs:
        errors.extend(_validate_single_userspace_lib(lib_dir, trace_rows))

    if errors:
        for err in errors:
            print(f"[FAIL] {err}", file=sys.stderr)
        raise RuntimeError(f"External userspace library audit failed ({len(errors)} issues)")

    orphan_audit["userspace_libs_verified"] = len(lib_dirs)
    print(f"[PASS] External userspace library models, proofs, and docs verified ({len(lib_dirs)} libraries)")


def post_traceability_audit(
    source_root: pathlib.Path,
    trace_rows: list[dict[str, Any]],
    orphan_audit: dict[str, Any],
) -> None:
    """Verify every packaged /bin utility maps to a traced POSIX-2024-XCU requirement."""
    traced_req_ids = {row["id"] for row in trace_rows}
    utilities = _load_xcu_utilities(source_root)
    missing_xcu_reqs: list[str] = []
    for util in utilities:
        req_id = "POSIX-2024-XCU-TEST" if util == "[" else f"POSIX-2024-XCU-{util.upper()}"
        if req_id not in traced_req_ids:
            missing_xcu_reqs.append(f"{util} -> {req_id}")

    if missing_xcu_reqs:
        for item in missing_xcu_reqs:
            print(f"[FAIL] Packaged /bin utility missing SysML requirement: {item}", file=sys.stderr)
        raise RuntimeError(
            f"VictoriOS XCU traceability audit failed ({len(missing_xcu_reqs)} untraced utilities)"
        )

    orphan_audit["utilities_traced"] = len(utilities)
    print(f"[PASS] Sovereign /bin utility traceability verified ({len(utilities)} utilities traced)")
    _audit_external_userspace_libs(source_root, trace_rows, orphan_audit)


_REQUIRED_MDOC_MARKERS = (
    ".Dd ",
    ".Dt ",
    ".Os ",
    ".Sh NAME",
    ".Sh SYNOPSIS",
    ".Sh DESCRIPTION",
    ".Sh EXIT STATUS",
    ".Sh STANDARDS",
    ".St -p1003.1-2024",
    "GLOSSARY.md",
)

_REQUIRED_BMC_HEADERS = (
    "victorios/hal/IommuVtd.hpp",
    "victorios/libc/Allocator.hpp",
    "victorios/libc/PrintfScanf.hpp",
    "victorios/libc/StdioCore.hpp",
    "victorios/libc/PatternOps.hpp",
    "victorios/sys/DispatchGuards.hpp",
)


def _audit_man_pages(source_root: pathlib.Path) -> int:
    """Verify all packaged /bin utilities have valid FreeBSD mdoc(7) manual pages."""
    utilities = _load_xcu_utilities(source_root)
    man_dir = source_root / "docs" / "man" / "man1"
    errors: list[str] = []
    for util in utilities:
        page = man_dir / f"{util}.1"
        if not page.is_file():
            errors.append(f"Missing manual page for /bin/{util}: docs/man/man1/{util}.1")
            continue
        content = page.read_text(encoding="utf-8")
        missing = [m for m in _REQUIRED_MDOC_MARKERS if m not in content]
        if missing:
            errors.append(f"docs/man/man1/{util}.1 missing mdoc(7) markers: {missing}")

    if errors:
        for err in errors:
            print(f"[FAIL] {err}", file=sys.stderr)
        raise RuntimeError(f"Man page coverage audit failed ({len(errors)} issues)")

    print(f"[PASS] Man page coverage verified ({len(utilities)}/{len(utilities)} FreeBSD mdoc(7) pages)")
    return len(utilities)


def _audit_required_bmc_headers(source_root: pathlib.Path) -> int:
    """Verify every critical core header is directly included by at least one BMC harness."""
    bmc_dir = source_root / "verification" / "bmc"
    bmc_files = sorted(bmc_dir.glob("*.cpp")) if bmc_dir.is_dir() else []
    included_text = "\n".join(bmc.read_text(encoding="utf-8") for bmc in bmc_files)
    uncovered = [hdr for hdr in _REQUIRED_BMC_HEADERS if f'#include "{hdr}"' not in included_text]
    _fail_if_nonempty(
        uncovered,
        "Critical header not directly #include-d by any BMC harness",
        "Critical BMC header coverage failed",
        "uncovered headers",
    )
    print(f"[PASS] Critical BMC header coverage verified ({len(_REQUIRED_BMC_HEADERS)}/{len(_REQUIRED_BMC_HEADERS)} headers)")
    return len(bmc_files)


def _fail_if_nonempty(items: list[str], prefix: str, error_title: str, unit: str) -> None:
    """Print each failure entry and raise RuntimeError when items is non-empty."""
    if not items:
        return
    for item in items:
        print(f"[FAIL] {prefix}: {item}", file=sys.stderr)
    raise RuntimeError(f"{error_title} ({len(items)} {unit})")


def _audit_satisfies_tags(source_root: pathlib.Path, trace_rows: list[dict[str, Any]]) -> int:
    """Verify @satisfies citations in public headers resolve to traced requirements."""
    traced_ids = {row["id"] for row in trace_rows}
    sat_re = re.compile(r"@satisfies\s+`?([A-Z0-9][A-Z0-9.\-]+)`?")
    sat_checked = 0
    sat_dangling: list[str] = []
    inc_root = source_root / "include" / "victorios"
    for hdr in sorted(inc_root.rglob("*.hpp")):
        rel = str(hdr.relative_to(source_root))
        for match in sat_re.finditer(hdr.read_text(encoding="utf-8")):
            req_id = match.group(1)
            sat_checked += 1
            if req_id not in traced_ids:
                sat_dangling.append(f"{rel}: {req_id}")

    dispatch_hdr = inc_root / "sys" / "DispatchGuards.hpp"
    if not dispatch_hdr.is_file() or not sat_re.search(dispatch_hdr.read_text(encoding="utf-8")):
        raise RuntimeError("Missing @satisfies annotations in include/victorios/sys/DispatchGuards.hpp")
    _fail_if_nonempty(sat_dangling, "Dangling @satisfies tag", "@satisfies audit failed", "dangling references")
    print(f"[PASS] @satisfies symbol references verified ({sat_checked} citations)")
    return sat_checked


def _audit_c_abi_file_lengths(source_root: pathlib.Path, max_lines: int = 800) -> int:
    """Verify every C and C++ file under libc/ and ports/ stays within max_lines with no suppressions."""
    exts = {".h", ".hpp", ".c", ".cpp"}
    violations: list[str] = []
    checked = 0
    for folder in ("libc", "ports"):
        base = source_root / folder
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in exts:
                continue
            checked += 1
            text = path.read_text(encoding="utf-8")
            line_count = len(text.splitlines())
            rel = str(path.relative_to(source_root))
            if line_count > max_lines:
                violations.append(f"{rel}: {line_count} lines exceeds limit {max_lines}")
            if "clean-allow" in text:
                violations.append(f"{rel}: contains forbidden clean-allow suppression")
    _fail_if_nonempty(violations, "C-ABI CC-009 check", "C-ABI file length audit failed", "violations")
    print(f"[PASS] C-ABI file length audit verified ({checked} files, max {max_lines} lines)")
    return checked


def _parse_struct_bodies(header_text: str) -> dict[str, str]:
    """Extract top-level struct bodies from KernelBss.hpp keyed by struct name."""
    bodies: dict[str, str] = {}
    for match in re.finditer(r"\bstruct\s+(?:alignas\([^)]*\)\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*\{", header_text):
        name = match.group(1)
        depth = 1
        pos = match.end()
        while pos < len(header_text) and depth > 0:
            char = header_text[pos]
            if char == "{":
                depth += 1
            elif char == "}":
                depth -= 1
            pos += 1
        bodies[name] = header_text[match.end() : pos - 1]
    return bodies


def _collect_guarded_stack_paths(
    struct_name: str,
    bodies: dict[str, str],
    prefix: str,
    seen: set[str],
) -> list[str]:
    """Recursively collect dotted bss member paths for every GuardedStack field."""
    if struct_name in seen or struct_name not in bodies:
        return []
    next_seen = seen | {struct_name}
    paths: list[str] = []
    body = bodies[struct_name]
    for match in re.finditer(r"\bGuardedStack<[^>]+>\s+([A-Za-z_][A-Za-z0-9_]*)", body):
        paths.append(f"{prefix}{match.group(1)}")
    for field_match in re.finditer(r"\b([A-Za-z_][A-Za-z0-9_]*)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{\s*\}\s*;", body):
        field_type, field_name = field_match.group(1), field_match.group(2)
        if field_type in bodies and not field_type.startswith("GuardedStack"):
            paths.extend(_collect_guarded_stack_paths(field_type, bodies, f"{prefix}{field_name}.", next_seen))
    return paths


def _extract_function_body(source_text: str, func_name: str) -> str:
    """Extract the brace-delimited body of func_name from C++ source text."""
    match = re.search(rf"\b{func_name}\s*\([^)]*\)[^{{]*\{{", source_text)
    if not match:
        raise RuntimeError(f"Missing function '{func_name}' in kernel/KernelMm.cpp")
    depth = 1
    pos = match.end()
    while pos < len(source_text) and depth > 0:
        if source_text[pos] == "{":
            depth += 1
        elif source_text[pos] == "}":
            depth -= 1
        pos += 1
    return source_text[match.end() : pos - 1]


def _audit_guarded_stacks(source_root: pathlib.Path) -> int:
    """Verify every GuardedStack field in KernelBss.hpp is unmapped in unmapKernelStackGuards."""
    bss_path = source_root / "kernel" / "KernelBss.hpp"
    mm_path = source_root / "kernel" / "KernelMm.cpp"
    bodies = _parse_struct_bodies(bss_path.read_text(encoding="utf-8"))
    stack_paths = _collect_guarded_stack_paths("KernelBssStorage", bodies, "", set())
    if not stack_paths:
        raise RuntimeError("No GuardedStack members found in kernel/KernelBss.hpp")
    unmap_body = _extract_function_body(mm_path.read_text(encoding="utf-8"), "unmapKernelStackGuards")
    missing = [
        f"bss.{path}"
        for path in stack_paths
        if not re.search(rf"\bbss\.{re.escape(path)}(?:\[[^\]]+\])?\.guardAddr\(\)", unmap_body)
    ]
    _fail_if_nonempty(missing, "Unmapped GuardedStack guard page", "GuardedStack audit failed", "missing unmaps")
    print(f"[PASS] GuardedStack unmap audit verified ({len(stack_paths)} stack declarations)")
    return len(stack_paths)


def extra_sysml_audits(
    source_root: pathlib.Path,
    trace_rows: list[dict[str, Any]],
    orphan_audit: dict[str, Any],
) -> dict[str, Any]:
    """Run VictoriOS manual page, symbolic BMC, @satisfies, C-ABI length, and GuardedStack audits."""
    del orphan_audit
    return {
        "man_page_audit": {"pages_verified": _audit_man_pages(source_root)},
        "symbolic_bmc_audit": {"harnesses_verified": _audit_required_bmc_headers(source_root)},
        "satisfies_audit": {"citations_verified": _audit_satisfies_tags(source_root, trace_rows)},
        "c_abi_file_length_audit": {"files_verified": _audit_c_abi_file_lengths(source_root)},
        "guarded_stack_audit": {"stacks_verified": _audit_guarded_stacks(source_root)},
    }
