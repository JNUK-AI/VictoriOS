#!/usr/bin/env python3
"""Validate a VictoriOS external driver scaffold under userspace/drivers/<category>/<vendor>/<device>/."""

from __future__ import annotations

import argparse
import pathlib
import sys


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


def _check_proofs(driver_dir: pathlib.Path) -> list[str]:
    errors: list[str] = []
    bmc_dir = driver_dir / "verification" / "bmc"
    smt_dir = driver_dir / "verification" / "smt"
    tla_dir = driver_dir / "verification" / "tla"

    bmc_files = sorted(bmc_dir.glob("*.cpp")) if bmc_dir.is_dir() else []
    smt_files = sorted(smt_dir.glob("*.py")) if smt_dir.is_dir() else []
    tla_files = sorted(tla_dir.glob("*.tla")) if tla_dir.is_dir() else []

    if not (bmc_files or smt_files or tla_files):
        errors.append("Missing formal proof under verification/{bmc,smt,tla}/")

    for bmc in bmc_files:
        text = bmc.read_text(encoding="utf-8")
        if "VICTORIOS_BMC_VACUITY_PROBE" not in text:
            errors.append(f"verification/bmc/{bmc.name}: missing VICTORIOS_BMC_VACUITY_PROBE guard")
        if "VANGUARD_VACUITY_PROBE" not in text:
            errors.append(f"verification/bmc/{bmc.name}: missing VANGUARD_VACUITY_PROBE assertion")
        if "--no-unwinding-assertions" in text:
            errors.append(f"verification/bmc/{bmc.name}: forbidden --no-unwinding-assertions flag")

    for tla in tla_files:
        if not tla.with_suffix(".cfg").is_file():
            errors.append(f"verification/tla/{tla.name}: missing sibling .cfg file")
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
    else:
        warnings.append("Repository root vanguard.toml not found")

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
