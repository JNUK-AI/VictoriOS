#!/usr/bin/env python3
import json
import pathlib
import re
import sys

FORBIDDEN_MODALS = re.compile(r"\b(should|might|could|may)\b", re.IGNORECASE)
FORBIDDEN_LATIN = re.compile(r"\b(e\.g\.|i\.e\.|etc\.)", re.IGNORECASE)
FORBIDDEN_PASSIVE = re.compile(
    r"\b((?:has|have|had)\s+been|(?:is|are|was|were)\s+being|(?:be|been)\s+[a-z]+ed)\b",
    re.IGNORECASE,
)
FORBIDDEN_WORDS = re.compile(
    r"\b(utilize|utilizes|utilized|commence|commences|terminate|terminates|"
    r"ensure|ensures|facilitate|facilitates|leverage|leverages|subsequently|"
    r"additionally|furthermore|nevertheless|however|in\s+order\s+to|prior\s+to)\b",
    re.IGNORECASE,
)

PARENTHETICAL_DEF = re.compile(r"\((?:`?#?)([A-Z][A-Z0-9-]{1,11}s?)(?:`?)(?:,\s*[^)]*)?\)")
ACRONYM_TOKEN = re.compile(r"\b([A-Z][A-Z0-9]{1,7})\b")
PROJECT_IDENTIFIERS = {"VICTORIOS", "BOOTX64"}


def load_allowlist(root: pathlib.Path) -> set[str]:
    allowlist_path = root / "docs" / "acronym-allowlist.json"
    if not allowlist_path.exists():
        return set()
    data = json.loads(allowlist_path.read_text(encoding="utf-8"))
    tokens: set[str] = set()
    for group in data.values():
        if isinstance(group, list):
            for item in group:
                tokens.add(str(item))
    return tokens


def strip_markdown_markup(text: str) -> str:
    text = re.sub(r"`[^`]*`", "CODE", text)
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    text = re.sub(r"\*\*([^*]+)\*\*", r"\1", text)
    text = re.sub(r"\*([^*]+)\*", r"\1", text)
    return text


def split_sentences(text: str) -> list[str]:
    # Protect decimal numbers (e.g. 6.38s, 2.10, 9.0) before splitting on sentence punctuation.
    protected = re.sub(r"(\d)\.(\d)", r"\1<DOT>\2", text)
    parts = re.split(r"(?<=[.!?])\s+", protected.strip())
    return [p.replace("<DOT>", ".").strip() for p in parts if p.strip()]


def register_line_definitions(line: str, defined: set[str]) -> None:
    for match in PARENTHETICAL_DEF.finditer(line):
        raw = match.group(1)
        defined.add(raw)
        if raw.endswith("s") and len(raw) > 2:
            defined.add(raw[:-1])
        for part in raw.split("-"):
            if len(part) >= 2:
                defined.add(part)
    # Also recognize "Milestone <N>" introducing M<N> shorthand.
    for m in re.finditer(r"\bMilestone\s+([1-9])\b", line):
        defined.add(f"M{m.group(1)}")


def strip_code_and_symbols_for_acronyms(line: str) -> str:
    # Remove inline backticked spans, markdown link URLs, image markers, filenames, and quoted literals.
    text = re.sub(r"!\[[^\]]*\]\([^)]+\)", " ", line)
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    text = re.sub(r"`[^`]*`", " ", text)
    text = re.sub(r'"[^"]*"', " ", text)
    text = re.sub(r"\b[A-Za-z0-9_.-]+\.(?:md|hpp|cpp|S|ld|py|json|svg|efi|elf|img)\b", " ", text)
    # Remove C++ macro/constant identifiers containing underscores (e.g. PT_LOAD, IA32_EFER).
    text = re.sub(r"\b[A-Z0-9]+_[A-Z0-9_]+\b", " ", text)
    # Remove template/type identifiers or hex literals.
    text = re.sub(r"\b0x[0-9A-Fa-f]+\b", " ", text)
    return text


def check_line_acronyms(
    file_rel: str,
    line_no: int,
    raw_line: str,
    allowlist: set[str],
    defined: set[str],
    violations: list[str],
) -> None:
    register_line_definitions(raw_line, defined)
    prose = strip_code_and_symbols_for_acronyms(raw_line)
    for match in ACRONYM_TOKEN.finditer(prose):
        token = match.group(1)
        # Skip single-unit suffixes like 4K/2M/8N1 or pure alphanumeric labels like W^X parts.
        if re.fullmatch(r"[0-9]+[A-Z]+", token):
            continue
        if token in PROJECT_IDENTIFIERS:
            continue
        if token in allowlist or token in defined:
            continue
        violations.append(
            f"{file_rel}:{line_no}: unexpanded-acronym ({token}): {raw_line.strip()}"
        )


def check_sentence(
    file_rel: str,
    line_no: int,
    raw_sentence: str,
    is_procedural: bool,
    violations: list[str],
) -> None:
    if FORBIDDEN_LATIN.search(raw_sentence):
        violations.append(f"{file_rel}:{line_no}: latin-abbrev: {raw_sentence}")

    cleaned = strip_markdown_markup(raw_sentence)
    cleaned = re.sub(r"^\s*(?:[-*]|\d+\.)\s+", "", cleaned).strip()
    if not cleaned:
        return

    words = re.findall(r"[A-Za-z0-9_'/+-]+", cleaned)
    if not words:
        return

    max_words = 20 if is_procedural else 25
    if len(words) > max_words:
        violations.append(
            f"{file_rel}:{line_no}: sentence-length ({len(words)}>{max_words}): {raw_sentence}"
        )

    if FORBIDDEN_MODALS.search(cleaned):
        violations.append(f"{file_rel}:{line_no}: ambiguous-modal: {raw_sentence}")

    if FORBIDDEN_PASSIVE.search(cleaned):
        violations.append(f"{file_rel}:{line_no}: passive-auxiliary: {raw_sentence}")

    if FORBIDDEN_WORDS.search(cleaned):
        violations.append(f"{file_rel}:{line_no}: non-ste-word: {raw_sentence}")

    lowered_words = [w.lower() for w in words]
    if "if" in lowered_words:
        first_if = lowered_words.index("if")
        if first_if > 2:
            violations.append(
                f"{file_rel}:{line_no}: trailing-if-condition: {raw_sentence}"
            )


def check_markdown_file(
    path: pathlib.Path,
    root: pathlib.Path,
    allowlist: set[str],
    violations: list[str],
) -> int:
    rel = str(path.relative_to(root))
    lines = path.read_text(encoding="utf-8").splitlines()
    in_fence = False
    paragraph_lines: list[tuple[int, str, bool]] = []
    defined_acronyms: set[str] = set()
    sentences_checked = 0

    def flush_paragraph() -> None:
        nonlocal sentences_checked
        if not paragraph_lines:
            return
        start_line = paragraph_lines[0][0]
        is_proc = paragraph_lines[0][2]
        joined = " ".join(item[1] for item in paragraph_lines)
        sents = split_sentences(joined)
        if len(sents) > 6:
            violations.append(
                f"{rel}:{start_line}: paragraph-length ({len(sents)}>6 sentences)"
            )
        for s in sents:
            sentences_checked += 1
            check_sentence(rel, start_line, s, is_proc, violations)
        paragraph_lines.clear()

    for idx, line in enumerate(lines, start=1):
        stripped = line.strip()
        if stripped.startswith("```"):
            flush_paragraph()
            in_fence = not in_fence
            continue
        if in_fence:
            continue

        if not stripped.startswith("!["):
            check_line_acronyms(rel, idx, stripped, allowlist, defined_acronyms, violations)

        if (
            not stripped
            or stripped.startswith("#")
            or stripped.startswith("|")
            or stripped.startswith("![")
            or stripped.startswith("**Date:**")
            or stripped.startswith("**Status:**")
            or stripped.startswith("**Target:**")
        ):
            flush_paragraph()
            continue

        is_bullet = bool(re.match(r"^[-*]\s+", stripped))
        is_numbered = bool(re.match(r"^\d+\.\s+", stripped))
        if is_bullet or is_numbered:
            flush_paragraph()
            paragraph_lines.append((idx, stripped, is_numbered))
            flush_paragraph()
            continue

        paragraph_lines.append((idx, stripped, False))

    flush_paragraph()
    return sentences_checked


def check_cpp_file(
    path: pathlib.Path,
    root: pathlib.Path,
    allowlist: set[str],
    violations: list[str],
) -> int:
    rel = str(path.relative_to(root))
    lines = path.read_text(encoding="utf-8").splitlines()
    defined_acronyms: set[str] = set()
    sentences_checked = 0

    for idx, line in enumerate(lines, start=1):
        stripped = line.strip()
        if not stripped.startswith("///"):
            continue
        text = stripped[3:].strip()
        text = re.sub(r"^@(?:brief|return)\s*", "", text)
        text = re.sub(r"^@(?:param|tparam)\s+\S+\s*", "", text)
        if not text:
            continue
        check_line_acronyms(rel, idx, text, allowlist, defined_acronyms, violations)
        for s in split_sentences(text):
            sentences_checked += 1
            check_sentence(rel, idx, s, False, violations)

    return sentences_checked


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: check_ste100.py <source_root>", file=sys.stderr)
        return 2

    root = pathlib.Path(sys.argv[1]).resolve()
    allowlist = load_allowlist(root)
    violations: list[str] = []
    files_checked = 0
    sentences_checked = 0

    for root_doc in ("AGENTS.md", "ARCHITECTURE.md", "README.md"):
        doc_path = root / root_doc
        if doc_path.exists():
            files_checked += 1
            sentences_checked += check_markdown_file(
                doc_path, root, allowlist, violations
            )

    for folder in ("adr", "reports", "uml"):
        base = root / "docs" / folder
        if not base.exists():
            continue
        for md in sorted(base.rglob("*.md")):
            files_checked += 1
            sentences_checked += check_markdown_file(md, root, allowlist, violations)

    for folder in ("include", "boot", "kernel", "userspace", "libc"):
        base = root / folder
        if not base.exists():
            continue
        exts = ("*.hpp", "*.cpp", "*.h") if folder == "libc" else ("*.hpp", "*.cpp")
        for ext in exts:
            for cpp in sorted(base.rglob(ext)):
                files_checked += 1
                sentences_checked += check_cpp_file(cpp, root, allowlist, violations)

    if violations:
        print("ASD-STE100 violations found:", file=sys.stderr)
        for v in violations:
            print(f"  - {v}", file=sys.stderr)
        return 1

    print(
        f"ASD-STE100 check passed ({files_checked} files, {sentences_checked} sentences checked)."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
