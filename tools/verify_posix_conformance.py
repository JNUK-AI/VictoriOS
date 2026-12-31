#!/usr/bin/env python3
"""External POSIX.1-2024 (Issue 8) conformance verification for victorios.

Runs independent external suites and strict Issue 8 tests against the in-tree
libc and QEMU image:

1. Strict ``-D_POSIX_C_SOURCE=202405L`` runtime tests under ``tests/posix/posix2024/``.
2. musl libc-test ``src/api/`` header contract checks compiled against
   ``libc/include/`` with clang (target ``x86_64-unknown-none-elf``).
3. musl libc-test ``src/functional/`` cross-compiled for victorios and
   executed inside QEMU.
4. A curated set of Open POSIX Test Suite (LTP) ``conformance/interfaces``
   categories cross-compiled and executed inside QEMU.

Static-binary and offline-QEMU exclusions are listed in ``EXCLUSIONS`` and
reported verbatim in the JSON results.
"""
from __future__ import annotations

import argparse
import concurrent.futures
from dataclasses import dataclass
import json
import os
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from posix_conformance_runner import (  # noqa: E402
    DYNAMIC_DSO_TESTS,
    DYNAMIC_PIE_TESTS,
    EXCLUSIONS,
    LIBC_TEST_SRC,
    OPEN_POSIX_INTERFACES,
    OPEN_POSIX_SRC,
    OUT_DIR,
    base_cflags,
    build_libtest,
    build_libtest_pic,
    clang_resource_dir,
    compile_obj,
    fetch_suites,
    gen_options_h,
    libtest_objects,
    link_elf,
    link_pie_elf,
    link_shared_lib,
    run_qemu_items,
    summarise,
    vpc,
)


def run_api_checks(clang_res: str, gen_dir: pathlib.Path) -> dict[str, object]:
    """Compile every libc-test src/api contract test against libc/include."""
    api_dir = LIBC_TEST_SRC / "src" / "api"
    common_dir = LIBC_TEST_SRC / "src" / "common"
    obj_dir = OUT_DIR / "api_obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    cflags = base_cflags(clang_res, [common_dir, gen_dir]) + [
        "-D_XOPEN_SOURCE=700", "-Werror", "-Wno-unused", "-O2", "-w",
        "-Wno-error=incompatible-function-pointer-types",
    ]

    def one(src: pathlib.Path) -> dict[str, object]:
        ok, diag = compile_obj(src, obj_dir / (src.stem + ".o"), cflags)
        return {
            "id": f"libc-test-api/{src.stem}",
            "status": "COMPILE_OK" if ok else "COMPILE_FAIL",
            "detail": diag,
        }

    sources = sorted(api_dir.glob("*.c"))
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 8) as pool:
        records = list(pool.map(one, sources))
    passed = sum(1 for r in records if r["status"] == "COMPILE_OK")
    print(f"libc-test api: {passed}/{len(records)} compile cleanly", flush=True)
    for r in records:
        if r["status"] != "COMPILE_OK":
            print(f"  FAIL {r['id']}: {r['detail']}", flush=True)
    return {
        "totals": {"PASS": passed, "total": len(records), "COMPILE_FAIL": len(records) - passed},
        "records": records,
    }


@dataclass(frozen=True)
class SuiteBuildContext:
    """Parameters describing one libc-test suite build."""

    clang_res: str
    gen_dir: pathlib.Path
    libtest: pathlib.Path
    suite_name: str
    subdir: str
    excl_key: str


@dataclass(frozen=True)
class _ExeBuildConfig:
    """Build flags and output paths for compiling libc-test executables."""

    suite_name: str
    bins_dir: pathlib.Path
    cflags: list[str]
    pic_cflags: list[str]
    libtest: pathlib.Path
    libtest_pic: pathlib.Path | None


def _build_dynamic_dsos(
    sources: list[pathlib.Path],
    bins_dir: pathlib.Path,
    pic_cflags: list[str],
    suite_name: str,
) -> tuple[list[pathlib.Path], list[dict[str, object]]]:
    """Compile and link dynamic shared objects required by PIE tests."""
    dso_paths: list[pathlib.Path] = []
    records: list[dict[str, object]] = []
    for src in sources:
        if src.name not in DYNAMIC_DSO_TESTS:
            continue
        test_id = f"libc-test-{suite_name}/{src.stem}"
        out_so = bins_dir / f"{src.stem}.so"
        obj = bins_dir / f"{src.stem}.o"
        ok, diag = compile_obj(src, obj, pic_cflags)
        if not ok:
            records.append({"id": test_id, "status": "COMPILE_FAIL", "detail": diag})
            continue
        ok, diag = link_shared_lib([obj], out_so, f"{src.stem}.so")
        obj.unlink(missing_ok=True)
        if not ok:
            records.append({"id": test_id, "status": "LINK_FAIL", "detail": diag})
            continue
        dso_paths.append(out_so)
    return dso_paths, records


def _build_suite_executable(
    src: pathlib.Path,
    cfg: _ExeBuildConfig,
) -> tuple[dict[str, object] | None, dict[str, object] | None]:
    """Compile and link one static or dynamic PIE libc-test executable."""
    test_id = f"libc-test-{cfg.suite_name}/{src.stem}"
    out_elf = cfg.bins_dir / f"{src.stem}.elf"
    obj = cfg.bins_dir / f"{src.stem}.o"
    is_pie = src.name in DYNAMIC_PIE_TESTS
    ok, diag = compile_obj(src, obj, cfg.pic_cflags if is_pie else cfg.cflags)
    if not ok:
        return None, {"id": test_id, "status": "COMPILE_FAIL", "detail": diag}

    if is_pie:
        extra_deps = [obj, cfg.libtest_pic]
        if src.name == "tls_align.c":
            extra_deps.append(cfg.bins_dir / "tls_align_dso.so")
        ok, diag = link_pie_elf(extra_deps, out_elf)
    else:
        ok, diag = link_elf([obj, *libtest_objects(cfg.libtest)], out_elf)
    obj.unlink(missing_ok=True)
    if not ok:
        return None, {"id": test_id, "status": "LINK_FAIL", "detail": diag}
    return {"id": test_id, "tar_name": f"x/{src.stem}.elf", "elf_path": str(out_elf)}, None


def run_suite(base_esp: pathlib.Path, ctx: SuiteBuildContext) -> dict[str, object]:
    """Cross-compile and run a libc-test src subdirectory in QEMU."""
    func_dir = LIBC_TEST_SRC / "src" / ctx.subdir
    common_dir = LIBC_TEST_SRC / "src" / "common"
    bins_dir = OUT_DIR / f"{ctx.subdir}_bins"
    bins_dir.mkdir(parents=True, exist_ok=True)
    cflags = base_cflags(ctx.clang_res, [common_dir, ctx.gen_dir]) + ["-O2", "-w", "-Wno-implicit-function-declaration"]
    pic_cflags = ["-fPIC" if fl in ("-fno-pie", "-fno-pic") else fl for fl in cflags]
    excluded = set(EXCLUSIONS.get(ctx.excl_key, []))
    sources = sorted(s for s in func_dir.glob("*.c") if s.name not in excluded)
    has_dynamic = any(s.name in DYNAMIC_PIE_TESTS or s.name in DYNAMIC_DSO_TESTS for s in sources)
    libtest_pic = build_libtest_pic(ctx.clang_res, ctx.gen_dir) if has_dynamic else None

    dso_paths, records = _build_dynamic_dsos(sources, bins_dir, pic_cflags, ctx.suite_name)
    exe_cfg = _ExeBuildConfig(ctx.suite_name, bins_dir, cflags, pic_cflags, ctx.libtest, libtest_pic)
    exe_sources = [s for s in sources if s.name not in DYNAMIC_DSO_TESTS]
    items: list[dict[str, object]] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 8) as pool:
        for item, rec in pool.map(lambda s: _build_suite_executable(s, exe_cfg), exe_sources):
            if rec is not None:
                records.append(rec)
            else:
                items.append(item)

    print(f"libc-test {ctx.suite_name}: {len(items)} built, {len(records)} build failures ({len(excluded)} excluded)", flush=True)
    records.extend(run_qemu_items(base_esp, items, extra_shared=dso_paths if has_dynamic else None)["records"])
    for r in records:
        if r["status"] != "PASS":
            print(f"  {r['status']} {r['id']}: {str(r.get('detail'))[:160]}", flush=True)
    return {"totals": summarise(records), "records": records, "excluded": sorted(excluded)}


def run_functional(
    base_esp: pathlib.Path,
    clang_res: str,
    gen_dir: pathlib.Path,
    libtest: pathlib.Path,
) -> dict[str, object]:
    """Cross-compile and run libc-test src/functional in QEMU."""
    ctx = SuiteBuildContext(clang_res, gen_dir, libtest, "functional", "functional", "libc-test-functional")
    return run_suite(base_esp, ctx)


def run_math(
    base_esp: pathlib.Path,
    clang_res: str,
    gen_dir: pathlib.Path,
    libtest: pathlib.Path,
) -> dict[str, object]:
    """Cross-compile and run libc-test src/math in QEMU."""
    ctx = SuiteBuildContext(clang_res, gen_dir, libtest, "math", "math", "libc-test-math")
    return run_suite(base_esp, ctx)


def run_regression(
    base_esp: pathlib.Path,
    clang_res: str,
    gen_dir: pathlib.Path,
    libtest: pathlib.Path,
) -> dict[str, object]:
    """Cross-compile and run libc-test src/regression in QEMU."""
    ctx = SuiteBuildContext(clang_res, gen_dir, libtest, "regression", "regression", "libc-test-regression")
    return run_suite(base_esp, ctx)


@dataclass(frozen=True)
class _OpenPosixBuildCtx:
    """Shared build directories and object paths for Open POSIX tests."""

    clang_res: str
    include_dir: pathlib.Path
    bins_dir: pathlib.Path
    common_obj: pathlib.Path


def _select_open_posix_interfaces(
    interfaces_root: pathlib.Path,
    iface_filter: str | None,
) -> list[str]:
    """Select curated Open POSIX interface directories matching optional filters."""
    skip_patterns = [re.compile(p.replace("*", ".*")) for p in EXCLUSIONS["open-posix-interfaces-skipped"]]
    allowed = set(OPEN_POSIX_INTERFACES)
    chosen = [
        d.name
        for d in sorted(interfaces_root.iterdir())
        if d.is_dir() and d.name in allowed and not any(p.match(d.name) for p in skip_patterns)
    ]
    if iface_filter:
        keep = re.compile("^(?:" + "|".join(re.escape(x.strip()) for x in iface_filter.split(",")) + ")$")
        chosen = [c for c in chosen if keep.fullmatch(c)]
    print(f"open-posix interfaces selected: {len(chosen)} -> {', '.join(chosen)}", flush=True)
    return chosen


def _collect_open_posix_jobs(
    interfaces_root: pathlib.Path,
    chosen: list[str],
    include_skipped: bool,
    test_filter: str | None,
) -> tuple[list[tuple[str, pathlib.Path]], list[dict[str, object]]]:
    """Gather Open POSIX test sources and emit SKIP records for excluded tests."""
    skipped_tests = set() if include_skipped else set(EXCLUSIONS["open-posix-tests-skipped"])
    filter_tokens = test_filter.split(",") if test_filter else []
    jobs: list[tuple[str, pathlib.Path]] = []
    records: list[dict[str, object]] = []
    for iface in chosen:
        for src in sorted((interfaces_root / iface).glob("*.c")):
            rel_key = f"{iface}/{src.stem}"
            if filter_tokens and not any(tok in rel_key for tok in filter_tokens):
                continue
            if rel_key in skipped_tests:
                records.append({"id": f"open-posix/{rel_key}", "status": "SKIP", "detail": "documented environment exclusion"})
                continue
            jobs.append((iface, src))
    return jobs, records


def _build_open_posix_test(
    job: tuple[str, pathlib.Path],
    ctx: _OpenPosixBuildCtx,
) -> tuple[dict[str, object] | None, dict[str, object] | None]:
    """Compile and link one Open POSIX conformance test."""
    iface, src = job
    test_id = f"open-posix/{iface}/{src.stem}"
    out_elf = ctx.bins_dir / f"{iface}__{src.stem}.elf"
    obj = ctx.bins_dir / f"{iface}__{src.stem}.o"
    cflags = base_cflags(ctx.clang_res, [ctx.include_dir, src.parent]) + [
        "-O2", "-w", "-D_XOPEN_SOURCE=700", "-D__linux__", "-Wno-implicit-function-declaration",
    ]
    ok, diag = compile_obj(src, obj, cflags)
    if not ok:
        return None, {"id": test_id, "status": "COMPILE_FAIL", "detail": diag}
    if src.stem.endswith("-buildonly"):
        obj.unlink(missing_ok=True)
        return None, {"id": test_id, "status": "BUILD_ONLY_OK", "detail": ""}
    ok, diag = link_elf([obj, ctx.common_obj], out_elf)
    obj.unlink(missing_ok=True)
    if not ok:
        return None, {"id": test_id, "status": "LINK_FAIL", "detail": diag}
    return {"id": test_id, "tar_name": f"o/{iface}__{src.stem}.elf", "elf_path": str(out_elf)}, None


def run_open_posix(
    base_esp: pathlib.Path,
    clang_res: str,
    iface_filter: str | None = None,
    include_skipped: bool = False,
    test_filter: str | None = None,
) -> dict[str, object]:
    """Cross-compile and run curated Open POSIX Test Suite interfaces."""
    interfaces_root = OPEN_POSIX_SRC / "conformance" / "interfaces"
    include_dir = OPEN_POSIX_SRC / "include"
    bins_dir = OUT_DIR / "openposix_bins"
    bins_dir.mkdir(parents=True, exist_ok=True)
    common_obj = bins_dir / "opt_common.o"
    cflags_common = base_cflags(clang_res, [include_dir]) + [
        "-O2", "-w", "-D_XOPEN_SOURCE=700", "-D__linux__", "-Wno-implicit-function-declaration",
    ]
    ok, diag = compile_obj(OPEN_POSIX_SRC / "lib" / "common.c", common_obj, cflags_common)
    if not ok:
        raise RuntimeError(f"open-posix common.c: {diag}")

    chosen = _select_open_posix_interfaces(interfaces_root, iface_filter)
    jobs, records = _collect_open_posix_jobs(interfaces_root, chosen, include_skipped, test_filter)
    ctx = _OpenPosixBuildCtx(clang_res, include_dir, bins_dir, common_obj)
    items: list[dict[str, object]] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 8) as pool:
        for item, rec in pool.map(lambda j: _build_open_posix_test(j, ctx), jobs):
            if rec is not None:
                records.append(rec)
            else:
                items.append(item)
    print(f"open-posix: {len(items)} built, {len(records)} build failures", flush=True)

    isolated = [it for it in items if str(it["id"]).startswith(("open-posix/aio_", "open-posix/lio_"))]
    isolated_ids = {str(it["id"]) for it in isolated}
    batched = [it for it in items if str(it["id"]) not in isolated_ids]
    if batched:
        records.extend(run_qemu_items(base_esp, batched, batch_size=4, timeout_s=45)["records"])
    if isolated:
        records.extend(run_qemu_items(base_esp, isolated, batch_size=1, timeout_s=45)["records"])
    for r in records:
        if r["status"] != "PASS":
            print(f"  {r['status']} {r['id']}: {str(r.get('detail'))[:160]}", flush=True)
    return {
        "totals": summarise(records),
        "records": records,
        "interfaces": chosen,
        "excluded_patterns": EXCLUSIONS["open-posix-interfaces-skipped"],
    }


def run_issue8(base_esp: pathlib.Path, clang_res: str) -> dict[str, object]:
    """Compile and run strict -D_POSIX_C_SOURCE=202405L Issue 8 tests in QEMU."""
    issue8_dir = ROOT / "tests" / "posix" / "posix2024"
    out_dir = OUT_DIR / "issue8"
    out_dir.mkdir(parents=True, exist_ok=True)
    sources = sorted(issue8_dir.glob("*.c"))
    cflags = [
        fl for fl in base_cflags(clang_res, [])
        if fl != "-D_GNU_SOURCE"
    ] + ["-D_POSIX_C_SOURCE=202405L", "-O2", "-Wall", "-Wextra", "-Werror"]
    items: list[dict[str, object]] = []
    records: list[dict[str, object]] = []
    for src in sources:
        tid = f"posix2024/{src.stem}"
        elf = out_dir / f"{src.stem}.elf"
        obj = out_dir / f"{src.stem}.o"
        ok, diag = compile_obj(src, obj, cflags)
        if not ok:
            records.append({"id": tid, "status": "BUILD_FAIL", "exit_code": None, "detail": diag[:400]})
            continue
        ok, diag = link_elf([obj], elf)
        if not ok:
            records.append({"id": tid, "status": "LINK_FAIL", "exit_code": None, "detail": diag[:400]})
            continue
        items.append({"id": tid, "tar_name": f"p24_{src.stem}.elf", "elf_path": str(elf)})
    print(f"posix-2024-issue8: {len(items)} built, {len(records)} build failures", flush=True)
    if items:
        records.extend(run_qemu_items(base_esp, items, batch_size=8, timeout_s=35)["records"])
    return {"totals": summarise(records), "records": records}


def _parse_conformance_args() -> argparse.Namespace:
    """Parse CLI arguments for the external POSIX conformance runner."""
    parser = argparse.ArgumentParser(description="External POSIX.1-2024 (Issue 8) conformance verification.")
    parser.add_argument("--fetch", action="store_true", help="Only fetch the external suites.")
    parser.add_argument("--issue8", action="store_true", help="Run strict POSIX.1-2024 Issue 8 runtime tests.")
    parser.add_argument("--api", action="store_true", help="Run only libc-test src/api compile checks.")
    parser.add_argument("--functional", action="store_true", help="Run only libc-test functional QEMU tests.")
    parser.add_argument("--math", action="store_true", help="Run only libc-test src/math QEMU tests.")
    parser.add_argument("--regression", action="store_true", help="Run only libc-test src/regression QEMU tests.")
    parser.add_argument("--openposix", action="store_true", help="Run only Open POSIX Test Suite QEMU tests.")
    parser.add_argument("--all", action="store_true", help="Run issue8 + api + functional + math + regression + openposix.")
    parser.add_argument("--smp", type=int, default=1, help="Number of virtual CPUs passed to QEMU (-smp).")
    parser.add_argument(
        "--kvm",
        action="store_true",
        help="Enable hardware KVM acceleration (-enable-kvm -cpu host) when /dev/kvm is accessible.",
    )
    parser.add_argument("--ifaces", default=None,
                        help="Comma-separated Open POSIX interface names to run (exact match).")
    parser.add_argument("--include-skipped", action="store_true",
                        help="Also run tests listed in the documented per-test skip list.")
    parser.add_argument("--tests", default=None,
                        help="Comma-separated substrings; only matching open-posix tests run.")
    return parser.parse_args()


def _resolve_suite_flags(args: argparse.Namespace) -> dict[str, bool]:
    """Determine which conformance suites to execute from parsed CLI flags."""
    flags = {
        "issue8": bool(args.all or args.issue8),
        "api": bool(args.all or args.api),
        "functional": bool(args.all or args.functional),
        "math": bool(args.all or args.math),
        "regression": bool(args.all or args.regression),
        "openposix": bool(args.all or args.openposix),
    }
    if not any(flags.values()):
        return {k: True for k in flags}
    return flags


def _execute_selected_suites(
    flags: dict[str, bool],
    args: argparse.Namespace,
    clang_res: str,
    gen_dir: pathlib.Path,
) -> dict[str, object]:
    """Run every enabled conformance suite and collect structured results."""
    results: dict[str, object] = {"exclusions": EXCLUSIONS}
    if flags["api"]:
        results["libc-test-api"] = run_api_checks(clang_res, gen_dir)
    needs_qemu = any(flags[k] for k in ("issue8", "functional", "math", "regression", "openposix"))
    base_esp = vpc.prepare_base_esp() if needs_qemu else None
    if flags["issue8"]:
        results["posix-2024-issue8"] = run_issue8(base_esp, clang_res)
    if any(flags[k] for k in ("functional", "math", "regression")):
        libtest = build_libtest(clang_res, gen_dir)
        suite_runners = (
            ("functional", "libc-test-functional", run_functional),
            ("math", "libc-test-math", run_math),
            ("regression", "libc-test-regression", run_regression),
        )
        for flag_key, result_key, runner in suite_runners:
            if flags[flag_key]:
                results[result_key] = runner(base_esp, clang_res, gen_dir, libtest)
    if flags["openposix"]:
        results["open-posix"] = run_open_posix(base_esp, clang_res, args.ifaces, args.include_skipped, args.tests)
    return results


def main() -> int:
    """Run selected external POSIX.1-2024 conformance suites and save results."""
    args = _parse_conformance_args()
    os.environ["VICTORIOS_COMPLIANCE_SMP"] = str(max(1, args.smp))
    if args.kvm:
        kvm_dev = pathlib.Path("/dev/kvm")
        if not kvm_dev.exists() or not os.access(kvm_dev, os.R_OK | os.W_OK):
            print("--kvm requested, but /dev/kvm is missing or not read/write accessible", file=sys.stderr)
            return 1
        os.environ["VICTORIOS_COMPLIANCE_KVM"] = "1"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    if args.fetch:
        fetch_suites()
        return 0

    flags = _resolve_suite_flags(args)
    clang_res = clang_resource_dir()
    gen_dir = OUT_DIR / "libc-test-gen"
    if any(flags[k] for k in ("api", "functional", "math", "regression", "openposix")):
        fetch_suites()
        gen_options_h(gen_dir, clang_res)

    results = _execute_selected_suites(flags, args, clang_res, gen_dir)
    res_path = OUT_DIR / "results.json"
    res_path.write_text(json.dumps(results, indent=2), encoding="utf-8")
    print("\n=== External POSIX.1-2024 Conformance Summary ===")
    for key in ("posix-2024-issue8", "libc-test-api", "libc-test-functional", "libc-test-math", "libc-test-regression", "open-posix"):
        if key in results:
            print(f"{key}: {results[key]['totals']}")
    print(f"Detailed results written to {res_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
