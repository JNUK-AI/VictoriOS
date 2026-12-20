#!/usr/bin/env python3
"""VictoriOS-specific verification hooks invoked by Vanguard."""

from __future__ import annotations

import pathlib
import sys
from typing import Any


def _load_xcu_utilities(source_root: pathlib.Path) -> tuple[str, ...]:
    tools_dir = str(source_root / "tools")
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES

    return SOVEREIGN_XCU_UTILITIES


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
    return {"man_page_audit": {"pages_verified": len(utilities)}}
