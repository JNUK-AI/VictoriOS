#!/usr/bin/env python3
import json
import pathlib
import shutil
import subprocess
import sys


def pct(covered: int, total: int) -> float:
    if total == 0:
        return 100.0
    return round((covered * 100.0) / total, 1)


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: check_coverage.py <source_root> <build_dir>", file=sys.stderr)
        return 2

    root = pathlib.Path(sys.argv[1]).resolve()
    build_dir = pathlib.Path(sys.argv[2]).resolve()
    cov_dir = build_dir / "coverage"
    if cov_dir.exists():
        shutil.rmtree(cov_dir)
    cov_dir.mkdir(parents=True, exist_ok=True)

    test_files = sorted((root / "tests" / "host").glob("*.cpp"))
    if not test_files:
        print("No host test files found.", file=sys.stderr)
        return 1

    obj_files: list[pathlib.Path] = []
    for tf in test_files:
        obj = cov_dir / f"{tf.stem}.o"
        obj_files.append(obj)
        compile_cmd = [
            "/usr/bin/g++",
            "-std=c++23",
            "--coverage",
            "-O0",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wpedantic",
            f"-I{root / 'include'}",
            "-c",
            str(tf),
            "-o",
            str(obj),
        ]
        proc = subprocess.run(compile_cmd, capture_output=True, text=True)
        if proc.returncode != 0:
            sys.stderr.write(proc.stdout)
            sys.stderr.write(proc.stderr)
            return proc.returncode

    cov_bin = cov_dir / "victorios_host_cov"
    link_cmd = [
        "/usr/bin/g++",
        "--coverage",
        *[str(o) for o in obj_files],
        "-lgtest",
        "-lgtest_main",
        "-lpthread",
        "-o",
        str(cov_bin),
    ]
    link_proc = subprocess.run(link_cmd, capture_output=True, text=True)
    if link_proc.returncode != 0:
        sys.stderr.write(link_proc.stdout)
        sys.stderr.write(link_proc.stderr)
        return link_proc.returncode

    run_proc = subprocess.run([str(cov_bin)], capture_output=True, text=True)
    if run_proc.returncode != 0:
        sys.stderr.write(run_proc.stdout)
        sys.stderr.write(run_proc.stderr)
        return run_proc.returncode

    include_victorios = (root / "include" / "victorios").resolve()
    line_counts: dict[tuple[str, int], int] = {}
    func_counts: dict[tuple[str, str], int] = {}
    branch_counts: dict[tuple[str, int, int], int] = {}

    for obj in obj_files:
        gcov_cmd = ["/usr/bin/gcov", "-b", "-j", "-t", str(obj)]
        gcov_proc = subprocess.run(gcov_cmd, capture_output=True, text=True)
        if gcov_proc.returncode != 0:
            sys.stderr.write(gcov_proc.stderr)
            return gcov_proc.returncode

        for raw_line in gcov_proc.stdout.splitlines():
            raw_line = raw_line.strip()
            if not raw_line:
                continue
            data = json.loads(raw_line)
            for fentry in data.get("files", ()):
                fpath_raw = fentry.get("file", "")
                if not fpath_raw:
                    continue
                try:
                    resolved = pathlib.Path(fpath_raw).resolve()
                except OSError:
                    continue
                if include_victorios != resolved and include_victorios not in resolved.parents:
                    continue
                rel = str(resolved.relative_to(root))

                for lentry in fentry.get("lines", ()):
                    lno = int(lentry["line_number"])
                    cnt = int(lentry.get("count", 0))
                    lkey = (rel, lno)
                    if cnt > line_counts.get(lkey, -1):
                        line_counts[lkey] = cnt

                    for bidx, bentry in enumerate(lentry.get("branches", ())):
                        bcnt = int(bentry.get("count", 0))
                        bkey = (rel, lno, bidx)
                        if bcnt > branch_counts.get(bkey, -1):
                            branch_counts[bkey] = bcnt

                for fcentry in fentry.get("functions", ()):
                    fname = str(fcentry.get("name", ""))
                    fcnt = int(fcentry.get("execution_count", 0))
                    fkey = (rel, fname)
                    if fcnt > func_counts.get(fkey, -1):
                        func_counts[fkey] = fcnt

    if not line_counts:
        print("No gcov coverage records found under include/victorios/.", file=sys.stderr)
        return 1

    per_file: dict[str, dict[str, object]] = {}
    all_files = sorted({rel for rel, _ in line_counts})
    for rel in all_files:
        f_lines = [cnt for (f, _), cnt in line_counts.items() if f == rel]
        f_funcs = [cnt for (f, _), cnt in func_counts.items() if f == rel]
        f_branches = [cnt for (f, _, _), cnt in branch_counts.items() if f == rel]

        lc = sum(1 for c in f_lines if c > 0)
        lt = len(f_lines)
        fc = sum(1 for c in f_funcs if c > 0)
        ft = len(f_funcs)
        bc = sum(1 for c in f_branches if c > 0)
        bt = len(f_branches)

        per_file[rel] = {
            "lines_covered": lc,
            "lines_total": lt,
            "line_pct": pct(lc, lt),
            "functions_covered": fc,
            "functions_total": ft,
            "function_pct": pct(fc, ft),
            "branches_covered": bc,
            "branches_total": bt,
            "branch_pct": pct(bc, bt),
        }

    lines_covered = sum(1 for c in line_counts.values() if c > 0)
    lines_total = len(line_counts)
    funcs_covered = sum(1 for c in func_counts.values() if c > 0)
    funcs_total = len(func_counts)
    branches_covered = sum(1 for c in branch_counts.values() if c > 0)
    branches_total = len(branch_counts)

    line_pct = pct(lines_covered, lines_total)
    func_pct = pct(funcs_covered, funcs_total)
    branch_pct = pct(branches_covered, branches_total)

    summary = {
        "scope": "include/victorios/",
        "lines_covered": lines_covered,
        "lines_total": lines_total,
        "line_pct": line_pct,
        "functions_covered": funcs_covered,
        "functions_total": funcs_total,
        "function_pct": func_pct,
        "branches_covered": branches_covered,
        "branches_total": branches_total,
        "branch_pct": branch_pct,
        "per_file": per_file,
    }
    (cov_dir / "coverage_summary.json").write_text(
        json.dumps(summary, indent=2), encoding="utf-8"
    )

    if line_pct < 90.0 or func_pct < 95.0:
        print(
            f"Coverage below threshold: lines {line_pct}% (min 90%), "
            f"functions {func_pct}% (min 95%).",
            file=sys.stderr,
        )
        return 1

    print(
        f"Host test coverage passed: lines {lines_covered}/{lines_total} ({line_pct}%), "
        f"functions {funcs_covered}/{funcs_total} ({func_pct}%), "
        f"branches {branches_covered}/{branches_total} ({branch_pct}%)."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
