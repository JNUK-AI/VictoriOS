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
    errors: list[str] = []
    checks = 0
    libs_root = source_root / "userspace" / "libs"
    if not libs_root.is_dir():
        return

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

        has_trace = any(
            rel_prefix in row.get("component", "")
            for row in trace_rows
        )
        if not has_trace:
            errors.append(f"{rel_prefix}: no traced requirements found in traceability matrix")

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


def extra_sysml_audits(
    source_root: pathlib.Path,
    trace_rows: list[dict[str, Any]],
    orphan_audit: dict[str, Any],
) -> dict[str, Any]:
    """Verify all packaged /bin utilities have valid FreeBSD mdoc(7) manual pages."""
    utilities = _load_xcu_utilities(source_root)
    man_dir = source_root / "docs" / "man" / "man1"
    required_markers = (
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
    errors: list[str] = []
    for util in utilities:
        page = man_dir / f"{util}.1"
        if not page.is_file():
            errors.append(f"Missing manual page for /bin/{util}: docs/man/man1/{util}.1")
            continue
        content = page.read_text(encoding="utf-8")
        missing = [m for m in required_markers if m not in content]
        if missing:
            errors.append(f"docs/man/man1/{util}.1 missing mdoc(7) markers: {missing}")

    if errors:
        for err in errors:
            print(f"[FAIL] {err}", file=sys.stderr)
        raise RuntimeError(f"Man page coverage audit failed ({len(errors)} issues)")

    print(f"[PASS] Man page coverage verified ({len(utilities)}/{len(utilities)} FreeBSD mdoc(7) pages)")

    bmc_dir = source_root / "verification" / "bmc"
    bmc_files = sorted(bmc_dir.glob("*.cpp")) if bmc_dir.is_dir() else []
    concrete_only: list[str] = []
    missing_includes: list[str] = []
    included_text = ""
    for bmc in bmc_files:
        text = bmc.read_text(encoding="utf-8")
        included_text += "\n" + text
        if "nondet_" not in text:
            concrete_only.append(str(bmc.relative_to(source_root)))
        if not re.search(r'#include\s+"[^"]*(?:victorios/|libc/include/)', text):
            missing_includes.append(str(bmc.relative_to(source_root)))
    if concrete_only:
        for item in concrete_only:
            print(f"[FAIL] BMC harness lacks symbolic nondet_ input: {item}", file=sys.stderr)
        raise RuntimeError(
            f"Symbolic BMC audit failed ({len(concrete_only)} concrete-only harnesses)"
        )
    if missing_includes:
        for item in missing_includes:
            print(f"[FAIL] BMC harness lacks direct project header include: {item}", file=sys.stderr)
        raise RuntimeError(
            f"BMC header include audit failed ({len(missing_includes)} harnesses without includes)"
        )
    required_bmc_headers = (
        "victorios/hal/IommuVtd.hpp",
        "victorios/libc/Allocator.hpp",
        "victorios/libc/PrintfScanf.hpp",
        "victorios/libc/StdioCore.hpp",
        "victorios/libc/PatternOps.hpp",
        "victorios/sys/DispatchGuards.hpp",
    )
    uncovered_headers = [
        hdr for hdr in required_bmc_headers if f'#include "{hdr}"' not in included_text
    ]
    if uncovered_headers:
        for hdr in uncovered_headers:
            print(f"[FAIL] Critical header not directly #include-d by any BMC harness: {hdr}", file=sys.stderr)
        raise RuntimeError(
            f"Critical BMC header coverage failed ({len(uncovered_headers)} uncovered headers)"
        )
    print(f"[PASS] Symbolic BMC inputs verified ({len(bmc_files)}/{len(bmc_files)} harnesses)")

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
    if sat_dangling:
        for item in sat_dangling:
            print(f"[FAIL] Dangling @satisfies tag: {item}", file=sys.stderr)
        raise RuntimeError(f"@satisfies audit failed ({len(sat_dangling)} dangling references)")
    print(f"[PASS] @satisfies symbol references verified ({sat_checked} citations)")

    return {
        "man_page_audit": {"pages_verified": len(utilities)},
        "symbolic_bmc_audit": {"harnesses_verified": len(bmc_files)},
        "satisfies_audit": {"citations_verified": sat_checked},
    }
