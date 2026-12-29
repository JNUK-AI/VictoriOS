#!/usr/bin/env python3
"""Validate a VictoriOS external driver scaffold under userspace/drivers/<category>/<vendor>/<device>/."""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
import tomllib


REQUIRED_FILES = (
    "AGENTS.md",
    "ARCHITECTURE.md",
    "CMakeLists.txt",
    "README.md",
    "verification/tcb_assumptions.md",
)

REQUIRED_DIRS = (
    "include",
    "models/sysml",
    "src",
    "tests",
)


def _check_driver_depth(repo_root: pathlib.Path, driver_dir: pathlib.Path) -> tuple[list[str], str | None]:
    """Validate that driver_dir sits at userspace/drivers/<category>/<vendor>/<device>."""
    drivers_root = (repo_root / "userspace" / "drivers").resolve()
    try:
        rel_parts = driver_dir.relative_to(drivers_root).parts
    except ValueError:
        return [
            f"Driver directory must live under {drivers_root} "
            "(expected userspace/drivers/<category>/<vendor>/<device>)"
        ], None
    if len(rel_parts) != 3:
        return [
            f"Invalid driver path depth: 'userspace/drivers/{'/'.join(rel_parts)}' "
            "(expected exactly 3 levels: userspace/drivers/<category>/<vendor>/<device>)"
        ], None
    return [], "/".join(rel_parts)


def _check_required_layout(driver_dir: pathlib.Path) -> list[str]:
    errors: list[str] = []
    for rel in REQUIRED_FILES:
        if not (driver_dir / rel).is_file():
            errors.append(f"Missing required file: {rel}")
    for rel in REQUIRED_DIRS:
        if not (driver_dir / rel).is_dir():
            errors.append(f"Missing required directory: {rel}")

    sysml_dir = driver_dir / "models" / "sysml"
    if sysml_dir.is_dir() and not any(sysml_dir.glob("*.sysml")):
        errors.append("Missing SysML v2 model file: models/sysml/*.sysml")

    tests_dir = driver_dir / "tests"
    if tests_dir.is_dir() and not any(tests_dir.glob("*Test.cpp")):
        errors.append("Missing host GTest file: tests/*Test.cpp")
    return errors


_REQ_DEF_RE = re.compile(r"requirement\s+def\s+<'([^']+)'>")
_TRACE_BLOCK_RE = re.compile(r"@VerificationTrace\s*\{([^}]*)\}", re.DOTALL)
_TRACE_REQ_ID_RE = re.compile(r'\brequirementId\s*=\s*"([^"]+)"')
_TLA_DEF_RE = re.compile(
    r"^([A-Za-z_][A-Za-z0-9_]*)\s*==\s*(.+?)(?=\n[A-Za-z_][A-Za-z0-9_]*\s*==|\n====|\Z)",
    re.MULTILINE | re.DOTALL,
)
_TLA_LIT_PAT = r'(?:"[^"]*"|-?\d+|TRUE|FALSE)'
_TLA_SET_ATOM_RE = re.compile(rf"^(.+?)\s*(\\in|\\notin)\s*\{{\s*({_TLA_LIT_PAT}(?:\s*,\s*{_TLA_LIT_PAT})*)\s*\}}$")
_TLA_EQ_ATOM_RE = re.compile(rf"^(.+?)\s*(=|#|/=)\s*({_TLA_LIT_PAT})$")
_PCI_CMD_WRITE_RE = re.compile(r"writeConfig32\s*\([^;]*kPciRegCommandStatus\s*,\s*([^;]+)\)")
_PCI_READ_BDF_RE = re.compile(r"readConfig32\s*\(\s*bus\s*,\s*device\s*,\s*function\s*,")
_SET_TEST_DIR_RE = re.compile(r"set_tests_properties\s*\([^)]*\bDIRECTORY\b", re.DOTALL)
_SUBMIT_DISPATCH_RE = re.compile(r"\bsubmitDispatch\s*\(")
_HW_SUBMIT_EVIDENCE_RE = re.compile(r"\b(MmioDevice|Mmio::write32|Unsupported|NotImplemented)\b")


def _check_bmc_proofs(driver_dir: pathlib.Path, bmc_files: list[pathlib.Path]) -> list[str]:
    """Validate BMC vacuity guards, unwinding rules, and component source linkage."""
    errors: list[str] = []
    src_dir = driver_dir / "src"
    src_names = sorted(p.name for p in src_dir.glob("*.cpp")) if src_dir.is_dir() else []
    for bmc in bmc_files:
        text = bmc.read_text(encoding="utf-8")
        if "VICTORIOS_BMC_VACUITY_PROBE" not in text:
            errors.append(f"verification/bmc/{bmc.name}: missing VICTORIOS_BMC_VACUITY_PROBE guard")
        if "VANGUARD_VACUITY_PROBE" not in text:
            errors.append(f"verification/bmc/{bmc.name}: missing VANGUARD_VACUITY_PROBE assertion")
        if "--no-unwinding-assertions" in text:
            errors.append(f"verification/bmc/{bmc.name}: forbidden --no-unwinding-assertions flag")
        head = "\n".join(text.splitlines()[:8])
        for src_name in src_names:
            in_directive = "@esbmc-sources:" in head and src_name in head
            in_include = bool(re.search(rf'#include\s+"[^"]*{re.escape(src_name)}"', text))
            if not (in_directive or in_include):
                errors.append(f"verification/bmc/{bmc.name}: unlinked implementation source src/{src_name}")
    return errors


def _parse_tla_domain(expr: str) -> tuple[str, str, frozenset[str]] | None:
    """Parse a TLA+ variable membership or equality atom into a domain tuple."""
    norm = " ".join(expr.split()).strip().strip("()") if expr.strip().startswith("(") else " ".join(expr.split()).strip()
    match = _TLA_SET_ATOM_RE.fullmatch(norm)
    if match:
        op = "in" if match.group(2) == "\\in" else "notin"
        items = frozenset(tok.strip() for tok in re.findall(_TLA_LIT_PAT, match.group(3)))
        return " ".join(match.group(1).split()), op, items
    match = _TLA_EQ_ATOM_RE.fullmatch(norm)
    if match:
        op = "in" if match.group(2) == "=" else "notin"
        return " ".join(match.group(1).split()), op, frozenset({match.group(3).strip()})
    return None


def _tla_domains_imply(
    left_dom: tuple[str, str, frozenset[str]],
    right_dom: tuple[str, str, frozenset[str]],
) -> bool:
    """Return true when one parsed TLA+ domain constraint implies another."""
    if left_dom[0] != right_dom[0]:
        return False
    _, l_op, l_set = left_dom
    _, r_op, r_set = right_dom
    if l_op == "in" and r_op == "in":
        return l_set <= r_set
    if l_op == "in" and r_op == "notin":
        return l_set.isdisjoint(r_set)
    return l_op == "notin" and r_op == "notin" and r_set <= l_set


def _is_tla_implication_tautology(body: str) -> bool:
    """Return true when a TLA+ implication holds from syntax alone."""
    norm = " ".join(body.split()).strip()
    if "=>" not in norm:
        return False
    lhs, rhs = (part.strip() for part in norm.split("=>", 1))
    if lhs == rhs or rhs in ("TRUE", "(TRUE)", "1 = 1") or lhs in ("FALSE", "(FALSE)"):
        return True
    left_dom = _parse_tla_domain(lhs)
    right_dom = _parse_tla_domain(rhs)
    return left_dom is not None and right_dom is not None and _tla_domains_imply(left_dom, right_dom)


def _check_tla_proofs(tla_files: list[pathlib.Path]) -> list[str]:
    """Validate sibling TLC config files and reject tautological TLA+ invariants."""
    errors: list[str] = []
    for tla in tla_files:
        if not tla.with_suffix(".cfg").is_file():
            errors.append(f"verification/tla/{tla.name}: missing sibling .cfg file")
            continue
        text = tla.read_text(encoding="utf-8")
        for match in _TLA_DEF_RE.finditer(text):
            name, body = match.group(1), match.group(2).strip()
            if _is_tla_implication_tautology(body):
                errors.append(f"verification/tla/{tla.name}: tautological invariant '{name}'")
    return errors


def _check_proofs(driver_dir: pathlib.Path) -> list[str]:
    """Verify local BMC, SMT, or TLA+ proofs exist and satisfy hygiene checks."""
    bmc_dir = driver_dir / "verification" / "bmc"
    smt_dir = driver_dir / "verification" / "smt"
    tla_dir = driver_dir / "verification" / "tla"

    bmc_files = sorted(bmc_dir.glob("*.cpp")) if bmc_dir.is_dir() else []
    smt_files = sorted(smt_dir.glob("*.py")) if smt_dir.is_dir() else []
    tla_files = sorted(tla_dir.glob("*.tla")) if tla_dir.is_dir() else []

    if not (bmc_files or smt_files or tla_files):
        return ["Missing formal proof under verification/{bmc,smt,tla}/"]
    errors = _check_bmc_proofs(driver_dir, bmc_files)
    errors.extend(_check_tla_proofs(tla_files))
    return errors


def _check_sysml_traces(driver_dir: pathlib.Path) -> list[str]:
    """Verify every requirement definition in local SysML models has a trace block."""
    sysml_dir = driver_dir / "models" / "sysml"
    if not sysml_dir.is_dir():
        return []
    req_ids: set[str] = set()
    traced_ids: set[str] = set()
    for sysml_file in sorted(sysml_dir.glob("*.sysml")):
        text = sysml_file.read_text(encoding="utf-8")
        req_ids.update(_REQ_DEF_RE.findall(text))
        for block in _TRACE_BLOCK_RE.finditer(text):
            traced_ids.update(_TRACE_REQ_ID_RE.findall(block.group(1)))
    return [f"models/sysml: requirement '{rid}' lacks @VerificationTrace" for rid in sorted(req_ids - traced_ids)]


def _check_driver_source_pci(driver_dir: pathlib.Path, path: pathlib.Path) -> list[str]:
    """Check one driver header or source for PCI R/W1C masking and BDF bounds."""
    rel = path.relative_to(driver_dir).as_posix()
    text = path.read_text(encoding="utf-8")
    errors: list[str] = []
    for cmd_match in _PCI_CMD_WRITE_RE.finditer(text):
        expr_upper = cmd_match.group(1).upper()
        if "0X0000FFFF" not in expr_upper and "0XFFFFU" not in expr_upper and "0XFFFF)" not in expr_upper:
            errors.append(f"{rel}: kPciRegCommandStatus write must mask upper 16-bit R/W1C STATUS bits")
    if _PCI_READ_BDF_RE.search(text):
        has_dev = bool(re.search(r"\bdevice\s*(?:>=|>|<)\s*32U?\b", text))
        has_fn = bool(re.search(r"\bfunction\s*(?:>=|>|<)\s*8U?\b", text))
        if not (has_dev and has_fn):
            errors.append(f"{rel}: PCI probe lacks device (< 32) or function (< 8) bounds check")
    return errors


def _check_driver_test_mocks(tests_dir: pathlib.Path) -> list[str]:
    """Reject direct test-body resets of mock hardware INUSE_STS ownership flags."""
    if not tests_dir.is_dir():
        return []
    errors: list[str] = []
    for test_file in sorted(tests_dir.glob("*Test.cpp")):
        text = test_file.read_text(encoding="utf-8")
        first_test = re.search(r"^\s*TEST(?:_F)?\s*\(", text, flags=re.MULTILINE)
        body = text[first_test.start() :] if first_test is not None else ""
        if re.search(r"\.inUse\s*=\s*false\b", body):
            errors.append(f"tests/{test_file.name}: direct mock '.inUse = false' mutation hides semaphore leaks")
    return errors


def _check_driver_cmake_labels(driver_dir: pathlib.Path) -> list[str]:
    """Require local CTest unit labels without CMake 3.28 DIRECTORY syntax."""
    cmake_path = driver_dir / "CMakeLists.txt"
    if not cmake_path.is_file():
        return []
    text = cmake_path.read_text(encoding="utf-8")
    errors: list[str] = []
    if _SET_TEST_DIR_RE.search(text):
        errors.append("CMakeLists.txt: forbidden set_tests_properties(... DIRECTORY ...)")
    if "add_test(" in text and ('set_tests_properties(' not in text or 'LABELS "unit"' not in text):
        errors.append('CMakeLists.txt: missing local set_tests_properties(... LABELS "unit")')
    return errors


def _check_driver_header_dma_and_submit(driver_dir: pathlib.Path, path: pathlib.Path) -> list[str]:
    """Check one driver header for MMIO submission evidence and volatile DMA descriptors."""
    text = path.read_text(encoding="utf-8")
    rel = path.relative_to(driver_dir).as_posix()
    errors: list[str] = []
    if _SUBMIT_DISPATCH_RE.search(text) and not _HW_SUBMIT_EVIDENCE_RE.search(text):
        errors.append(f"{rel}: submitDispatch() lacks MMIO submission or Unsupported fail-closed")
    has_dma_mmio = "m_dmaVirt" in text and ("write32(" in text or "writeMmio16(" in text)
    if has_dma_mmio and "volatile" not in text:
        errors.append(f"{rel}: owns m_dmaVirt with MMIO writes but lacks volatile descriptor access")
    return errors


def _check_hardware_hygiene(driver_dir: pathlib.Path) -> list[str]:
    """Verify PCI R/W1C masking, BDF bounds, volatile DMA, submission, CMake, and mocks."""
    errors: list[str] = []
    for sub in ("include", "src"):
        base = driver_dir / sub
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in (".hpp", ".cpp"):
                continue
            errors.extend(_check_driver_source_pci(driver_dir, path))
            if sub == "include":
                errors.extend(_check_driver_header_dma_and_submit(driver_dir, path))
    errors.extend(_check_driver_cmake_labels(driver_dir))
    errors.extend(_check_driver_test_mocks(driver_dir / "tests"))
    return errors


def _check_vanguard_ast_profiles(vanguard_path: pathlib.Path) -> list[str]:
    """Reject duplicate directory entries across doxygen.ast_profiles in vanguard.toml."""
    raw = tomllib.loads(vanguard_path.read_text(encoding="utf-8"))
    profiles = raw.get("doxygen", {}).get("ast_profiles", [])
    seen: dict[str, dict[str, str]] = {"umbrella_header_dirs": {}, "tu_dirs": {}}
    errors: list[str] = []
    for idx, profile in enumerate(profiles):
        label = str(profile.get("name", "")).strip() or f"ast_profiles[{idx}]"
        for field in ("umbrella_header_dirs", "tu_dirs"):
            for entry in profile.get(field, []):
                norm = str(entry).strip().rstrip("/")
                if norm in seen[field]:
                    errors.append(f"vanguard.toml: duplicate {field} '{norm}' in '{seen[field][norm]}' and '{label}'")
                else:
                    seen[field][norm] = label
    return errors


def _has_cmake_subdir_wiring(drivers_root: pathlib.Path, subdir_rel: str) -> bool:
    """Accept direct add_subdirectory(<cat>/<vendor>/<dev>) or chained category/vendor CMakeLists."""
    cat, vendor, device = subdir_rel.split("/")
    top_cmake = drivers_root / "CMakeLists.txt"
    if not top_cmake.is_file():
        return False
    top_text = top_cmake.read_text(encoding="utf-8")
    if f"add_subdirectory({subdir_rel})" in top_text:
        return True
    cat_cmake = drivers_root / cat / "CMakeLists.txt"
    if f"add_subdirectory({cat})" in top_text and cat_cmake.is_file():
        cat_text = cat_cmake.read_text(encoding="utf-8")
        if f"add_subdirectory({vendor}/{device})" in cat_text:
            return True
        vendor_cmake = drivers_root / cat / vendor / "CMakeLists.txt"
        if f"add_subdirectory({vendor})" in cat_text and vendor_cmake.is_file():
            return f"add_subdirectory({device})" in vendor_cmake.read_text(encoding="utf-8")
    return False


def _check_repo_wiring(repo_root: pathlib.Path, subdir_rel: str) -> list[str]:
    warnings: list[str] = []
    rel_prefix = f"userspace/drivers/{subdir_rel}"

    vanguard_path = repo_root / "vanguard.toml"
    if vanguard_path.is_file():
        vanguard_text = vanguard_path.read_text(encoding="utf-8")
        if rel_prefix not in vanguard_text:
            warnings.append(
                f"vanguard.toml does not reference '{rel_prefix}' "
                "(wire [doxygen.ast_profiles], [sanitisers], [code_standards], and [ste100])"
            )
        warnings.extend(_check_vanguard_ast_profiles(vanguard_path))
    else:
        warnings.append("Repository root vanguard.toml not found")
    if not (repo_root / "tools" / "vanguard" / "vanguard.py").is_file():
        warnings.append("tools/vanguard/vanguard.py missing; initialise the Vanguard submodule first")

    drivers_root = repo_root / "userspace" / "drivers"
    drivers_cmake = drivers_root / "CMakeLists.txt"
    if not drivers_cmake.is_file():
        warnings.append("userspace/drivers/CMakeLists.txt does not exist yet")
    elif not _has_cmake_subdir_wiring(drivers_root, subdir_rel):
        warnings.append(
            f"userspace/drivers/CMakeLists.txt missing add_subdirectory({subdir_rel}) "
            "(or chained category/vendor CMakeLists.txt)"
        )

    arch_sysml = repo_root / "models" / "sysml" / "architecture" / "system.sysml"
    if arch_sysml.is_file():
        arch_text = arch_sysml.read_text(encoding="utf-8")
        if "ExternalUserspaceDrivers" not in arch_text:
            warnings.append("models/sysml/architecture/system.sysml missing ExternalUserspaceDrivers")
    return warnings


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Validate a VictoriOS external driver scaffold under "
            "userspace/drivers/<category>/<vendor>/<device>/."
        )
    )
    parser.add_argument(
        "driver_dir",
        type=pathlib.Path,
        help="Path to the driver directory (for example userspace/drivers/smbus/intel/i801).",
    )
    parser.add_argument(
        "--repo-root",
        type=pathlib.Path,
        default=pathlib.Path("."),
        help="Path to the VictoriOS repository root (default: current directory).",
    )
    parser.add_argument(
        "--strict-wiring",
        action="store_true",
        help="Treat missing repository wiring checks as failures instead of warnings.",
    )
    return parser.parse_args(argv)


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    driver_dir = args.driver_dir.resolve()
    repo_root = args.repo_root.resolve()

    if not driver_dir.is_dir():
        print(f"[FAIL] Driver directory does not exist: {driver_dir}", file=sys.stderr)
        return 1

    errors, subdir_rel = _check_driver_depth(repo_root, driver_dir)
    errors.extend(_check_required_layout(driver_dir))
    errors.extend(_check_proofs(driver_dir))
    errors.extend(_check_sysml_traces(driver_dir))
    errors.extend(_check_hardware_hygiene(driver_dir))
    warnings = _check_repo_wiring(repo_root, subdir_rel) if subdir_rel is not None else []

    for err in errors:
        print(f"[FAIL] {err}", file=sys.stderr)
    for warn in warnings:
        prefix = "[FAIL]" if args.strict_wiring else "[WARN]"
        stream = sys.stderr if args.strict_wiring else sys.stdout
        print(f"{prefix} {warn}", file=stream)

    if errors or (args.strict_wiring and warnings):
        return 1

    print(f"[PASS] Driver scaffold valid: {driver_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
