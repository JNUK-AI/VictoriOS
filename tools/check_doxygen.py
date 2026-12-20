#!/usr/bin/env python3
import json
import pathlib
import shlex
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

TARGET_DECL_KINDS = {
    "CXXRecordDecl",
    "EnumDecl",
    "EnumConstantDecl",
    "FieldDecl",
    "CXXMethodDecl",
    "FunctionDecl",
    "FunctionTemplateDecl",
    "ClassTemplateDecl",
    "VarDecl",
    "ConceptDecl",
    "TypeAliasDecl",
    "TypedefDecl",
}


def extract_explicit_file(node: dict) -> str | None:
    loc = node.get("loc")
    if isinstance(loc, dict):
        if "file" in loc:
            return loc["file"]
        expansion = loc.get("expansionLoc")
        if isinstance(expansion, dict) and "file" in expansion:
            return expansion["file"]
    rng = node.get("range")
    if isinstance(rng, dict):
        begin = rng.get("begin")
        if isinstance(begin, dict) and "file" in begin:
            return begin["file"]
    return None


def resolve_node_line(node: dict) -> int:
    loc = node.get("loc")
    if isinstance(loc, dict) and isinstance(loc.get("line"), int):
        return loc["line"]
    rng = node.get("range")
    if isinstance(rng, dict):
        begin = rng.get("begin")
        if isinstance(begin, dict) and isinstance(begin.get("line"), int):
            return begin["line"]
    return 0


def has_full_comment(node: dict) -> bool:
    for child in node.get("inner", ()):
        if child.get("kind") == "FullComment":
            return True
    kind = node.get("kind")
    if kind in ("FunctionTemplateDecl", "ClassTemplateDecl"):
        for child in node.get("inner", ()):
            if child.get("kind") in ("FunctionDecl", "CXXMethodDecl", "CXXRecordDecl"):
                if any(c.get("kind") == "FullComment" for c in child.get("inner", ())):
                    return True
    return False


def is_project_file(path_str: str | None, root: pathlib.Path) -> bool:
    if not path_str:
        return False
    try:
        resolved = pathlib.Path(path_str).resolve()
    except OSError:
        return False
    for folder in ("include", "boot", "kernel", "userspace", "libc"):
        base = (root / folder).resolve()
        if resolved == base or base in resolved.parents:
            return True
    return False


def collect_ast_coverage(
    node: dict,
    root: pathlib.Path,
    current_file: str | None,
    seen: set[tuple[str, int, str, str]],
    counts: dict[str, int],
    missing: list[str],
) -> str | None:
    kind = node.get("kind", "")
    explicit = extract_explicit_file(node)
    if explicit is not None:
        current_file = explicit

    if kind in ("TranslationUnitDecl", "NamespaceDecl", "LinkageSpecDecl"):
        child_file = current_file
        for child in node.get("inner", ()):
            child_file = collect_ast_coverage(child, root, child_file, seen, counts, missing)
        return child_file

    if kind in TARGET_DECL_KINDS:
        if node.get("isImplicit", False):
            return current_file
        # Skip pure forward declarations (e.g., `struct EfiSystemTable;`).
        if kind in ("CXXRecordDecl", "EnumDecl") and not node.get("completeDefinition", False):
            return current_file
        if kind == "ClassTemplateSpecializationDecl":
            return current_file

        if is_project_file(current_file, root):
            name = node.get("name", "<anonymous>")
            line = resolve_node_line(node)
            if line > 0:
                rel_file = str(pathlib.Path(current_file).resolve().relative_to(root))
                key = (rel_file, line, kind, name)
                if key not in seen:
                    seen.add(key)
                    counts[kind] = counts.get(kind, 0) + 1
                    if not has_full_comment(node):
                        missing.append(f"{rel_file}:{line}: {kind} {name}")

        # Recurse into class/struct/enum/template declarations for fields, methods, constants.
        # Do not descend into function bodies to avoid local variables.
        child_file = current_file
        if kind in ("CXXRecordDecl", "EnumDecl"):
            for child in node.get("inner", ()):
                child_file = collect_ast_coverage(
                    child, root, child_file, seen, counts, missing
                )
        elif kind == "ClassTemplateDecl":
            for child in node.get("inner", ()):
                if child.get("kind") == "CXXRecordDecl":
                    for member in child.get("inner", ()):
                        child_file = collect_ast_coverage(
                            member, root, child_file, seen, counts, missing
                        )
        return child_file

    child_file = current_file
    for child in node.get("inner", ()):
        if child.get("kind") in (
            "NamespaceDecl",
            "LinkageSpecDecl",
            "CXXRecordDecl",
            "EnumDecl",
            "ClassTemplateDecl",
            "FunctionTemplateDecl",
        ):
            child_file = collect_ast_coverage(
                child, root, child_file, seen, counts, missing
            )
    return child_file


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: check_doxygen.py <source_root> <build_dir>", file=sys.stderr)
        return 2

    root = pathlib.Path(sys.argv[1]).resolve()
    build_dir = pathlib.Path(sys.argv[2]).resolve()
    doxygen_dir = build_dir / "docs" / "doxygen"
    if doxygen_dir.exists():
        shutil.rmtree(doxygen_dir)
    doxygen_dir.mkdir(parents=True, exist_ok=True)

    doxyfile = build_dir / "Doxyfile"
    if not doxyfile.exists():
        print(f"Missing configured Doxyfile at {doxyfile}", file=sys.stderr)
        return 1

    dox_proc = subprocess.run(["/usr/bin/doxygen", str(doxyfile)], capture_output=True, text=True)
    if dox_proc.returncode != 0:
        sys.stderr.write(dox_proc.stdout)
        sys.stderr.write(dox_proc.stderr)
        return dox_proc.returncode

    html_root = doxygen_dir / "html"
    xml_root = doxygen_dir / "xml"
    index_html = html_root / "index.html"
    index_xml = xml_root / "index.xml"
    if not index_html.exists():
        print(f"Missing Doxygen index.html at {index_html}", file=sys.stderr)
        return 1
    if not index_xml.exists():
        print(f"Missing Doxygen index.xml at {index_xml}", file=sys.stderr)
        return 1

    html_files = sorted(html_root.rglob("*.html"))
    xml_files = sorted(xml_root.rglob("*.xml"))
    if not html_files or not xml_files:
        print("Doxygen generated zero HTML or XML files.", file=sys.stderr)
        return 1

    for xf in xml_files:
        ET.parse(xf)

    headers = sorted((root / "include").rglob("*.hpp"))
    headers.extend(sorted((root / "boot").rglob("*.hpp")))
    headers.extend(sorted((root / "userspace").rglob("*.hpp")))

    umbrella_path = build_dir / "doxygen_umbrella.cpp"
    umbrella_lines = [f'#include "{h.resolve()}"\n' for h in headers]
    umbrella_path.write_text("".join(umbrella_lines), encoding="utf-8")

    tu_files: list[pathlib.Path] = [umbrella_path]
    for folder in ("boot", "kernel", "userspace"):
        base = root / folder
        if base.exists():
            tu_files.extend(sorted(base.rglob("*.cpp")))

    common_flags = [
        "-std=c++23",
        "-ffreestanding",
        f"-I{root / 'include'}",
        f"-I{root / 'boot' / 'uefi'}",
        f"-I{root / 'userspace' / 'lib'}",
    ]

    seen: set[tuple[str, int, str, str]] = set()
    counts: dict[str, int] = {}
    missing: list[str] = []

    for tu in tu_files:
        ast_cmd = [
            "/usr/bin/clang++",
            *common_flags,
            "-Xclang",
            "-ast-dump=json",
            "-fsyntax-only",
            str(tu),
        ]
        ast_proc = subprocess.run(ast_cmd, capture_output=True, text=True)
        if ast_proc.returncode != 0:
            sys.stderr.write(ast_proc.stderr)
            return ast_proc.returncode
        ast_root = json.loads(ast_proc.stdout)
        collect_ast_coverage(ast_root, root, str(tu), seen, counts, missing)

    libc_src_dir = root / "libc" / "src"
    if libc_src_dir.is_dir():
        clang_res = subprocess.run(
            ["/usr/bin/clang++", "-print-resource-dir"], text=True, capture_output=True, check=True
        ).stdout.strip()
        for cpp in sorted(libc_src_dir.rglob("*.cpp")):
            ast_cmd = [
                "/usr/bin/clang++",
                "-std=c++23",
                "--target=x86_64-unknown-none-elf",
                "-ffreestanding",
                "-nostdlibinc",
                f"-I{root / 'libc' / 'include'}",
                f"-I{root / 'include'}",
                "-isystem",
                f"{clang_res}/include",
                "-Xclang",
                "-ast-dump=json",
                "-fsyntax-only",
                str(cpp),
            ]
            ast_proc = subprocess.run(ast_cmd, capture_output=True, text=True)
            if ast_proc.returncode != 0:
                sys.stderr.write(ast_proc.stderr)
                return ast_proc.returncode
            ast_root = json.loads(ast_proc.stdout)
            collect_ast_coverage(ast_root, root, str(cpp), seen, counts, missing)

    if missing:
        print("Undocumented declarations found:", file=sys.stderr)
        for item in sorted(missing):
            print(f"  - {item}", file=sys.stderr)
        return 1

    summary = {
        "html_files": len(html_files),
        "xml_files": len(xml_files),
        "verified_declarations": len(seen),
        "by_kind": dict(sorted(counts.items())),
    }
    (doxygen_dir / "coverage_summary.json").write_text(
        json.dumps(summary, indent=2), encoding="utf-8"
    )
    print(
        f"Doxygen check passed: {len(html_files)} HTML files, {len(xml_files)} XML files generated, "
        f"{len(seen)} declarations 100% documented."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
