#!/usr/bin/env python3
"""Orchestrate SysML v2 validation, ABI refinement checks, and formal proofs."""

import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time

REQ_DECL_RE = re.compile(
    r"\brequirement(?:\s+def)?\s+(?:<'([^']+)'>\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*\{"
)
PART_DEF_RE = re.compile(r"\bpart\s+def\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{")
NORM_REF_RE = re.compile(r"@NormativeRef\s*\{([^}]*)\}", re.DOTALL)
VERIFY_TRACE_RE = re.compile(r"@VerificationTrace\s*\{([^}]*)\}", re.DOTALL)
ATTR_ASSIGN_RE = re.compile(
    r"(?:'([A-Za-z_][A-Za-z0-9_]*)'|([A-Za-z_][A-Za-z0-9_]*))\s*=\s*\"([^\"]*)\""
)
SYSML_INT_ATTR_RE = re.compile(
    r"^\s*attribute\s+([A-Za-z_][A-Za-z0-9_]*)\s*:\s*Integer\s*=\s*(-?(?:0x[0-9A-Fa-f]+|\d+))\s*;",
    re.MULTILINE,
)

VALID_TRACE_STATUSES = {"verified", "audited_tcb", "planned"}
VALID_PLANNED_PHASES = {"Phase 2", "Phase 3", "Phase 4", "Phase 5"}


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def resolve_tool_path(source_root: pathlib.Path, raw_path: str) -> pathlib.Path:
    p = pathlib.Path(raw_path)
    if p.is_absolute():
        return p
    return source_root / p


def first_line(cmd: list[str]) -> str:
    proc = subprocess.run(cmd, capture_output=True, text=True, check=True)
    text = (proc.stdout or proc.stderr).strip()
    return text.splitlines()[0].strip() if text else ""


def extract_block(text: str, open_brace_index: int) -> str:
    depth = 0
    for idx in range(open_brace_index, len(text)):
        ch = text[idx]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[open_brace_index + 1 : idx]
    return ""


def has_direct_doc(body: str) -> bool:
    """Return True if body contains a top-level `doc /* ... */` block."""
    depth = 0
    idx = 0
    length = len(body)
    while idx < length:
        if body.startswith("/*", idx):
            end = body.find("*/", idx + 2)
            if end == -1:
                return False
            idx = end + 2
            continue
        if body.startswith("//", idx):
            end = body.find("\n", idx + 2)
            if end == -1:
                return False
            idx = end + 1
            continue
        ch = body[idx]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
        elif depth == 0 and body.startswith("doc", idx):
            prev_ok = idx == 0 or not (body[idx - 1].isalnum() or body[idx - 1] == "_")
            after = idx + 3
            next_ok = after < length and not (body[after].isalnum() or body[after] == "_")
            if prev_ok and next_ok:
                rest = body[after:].lstrip()
                if rest.startswith("/*"):
                    return True
        idx += 1
    return False


def strip_sysml_comments(text: str) -> str:
    """Remove block and line comments from SysML v2 source text."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", text)


def parse_attrs(block: str) -> dict[str, str]:
    attrs: dict[str, str] = {}
    for match in ATTR_ASSIGN_RE.finditer(block):
        key = match.group(1) or match.group(2)
        attrs[key] = match.group(3)
    return attrs


def parse_sysml_int_part(text: str, part_name: str) -> dict[str, int]:
    for match in PART_DEF_RE.finditer(text):
        if match.group(1) == part_name:
            body = extract_block(text, match.end() - 1)
            return {m.group(1): int(m.group(2), 0) for m in SYSML_INT_ATTR_RE.finditer(body)}
    raise RuntimeError(f"Missing SysML part def '{part_name}'")


def parse_cpp_enum(text: str, enum_name: str) -> dict[str, int]:
    match = re.search(rf"enum\s+class\s+{enum_name}\s*:\s*\w+\s*\{{(.*?)\}};", text, re.DOTALL)
    if not match:
        raise RuntimeError(f"Missing C++ enum class '{enum_name}'")
    result: dict[str, int] = {}
    for em in re.finditer(
        r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(0x[0-9A-Fa-f]+|\d+)(?:ULL|UL|LL|U|L)?\s*,?",
        match.group(1),
        re.MULTILINE,
    ):
        result[em.group(1)] = int(em.group(2), 0)
    return result


def parse_cpp_constexpr_int(text: str, name: str) -> int:
    match = re.search(
        rf"inline\s+constexpr\s+(?:uint64_t|int64_t|uint32_t|size_t)\s+{name}\s*=\s*(-?(?:0x[0-9A-Fa-f]+|\d+))(?:ULL|UL|LL|U|L)?\s*;",
        text,
    )
    if not match:
        raise RuntimeError(f"Missing C++ constexpr '{name}'")
    return int(match.group(1), 0)


def parse_cpp_sizeof_assert(text: str, struct_name: str) -> int:
    match = re.search(rf"static_assert\s*\(\s*sizeof\s*\(\s*{struct_name}\s*\)\s*==\s*(\d+)U?", text)
    if not match:
        raise RuntimeError(f"Missing static_assert(sizeof({struct_name}) == ...) assertion")
    return int(match.group(1), 10)


def parse_cpp_offsetof_assert(text: str, struct_name: str, field_name: str) -> int:
    match = re.search(
        rf"static_assert\s*\(\s*offsetof\s*\(\s*{struct_name}\s*,\s*{field_name}\s*\)\s*==\s*(\d+)U?",
        text,
    )
    if not match:
        raise RuntimeError(f"Missing static_assert(offsetof({struct_name}, {field_name}) == ...) assertion")
    return int(match.group(1), 10)


def compare_maps(label: str, model: dict[str, int], code: dict[str, int], errors: list[str]) -> int:
    for key in sorted(set(model) | set(code)):
        if key not in model:
            errors.append(f"{label}: missing in SysML model: {key} = {code[key]}")
        elif key not in code:
            errors.append(f"{label}: extra in SysML model (missing in C++): {key} = {model[key]}")
        elif model[key] != code[key]:
            errors.append(f"{label}: value mismatch for {key}: SysML={model[key]} vs C++={code[key]}")
    return len(code)


def verify_abi_refinement(source_root: pathlib.Path) -> dict[str, int]:
    errors: list[str] = []

    syscall_hpp = (source_root / "include" / "victorios" / "abi" / "Syscall.hpp").read_text(encoding="utf-8")
    syscall_sysml = (source_root / "models" / "sysml" / "abi" / "syscalls.sysml").read_text(encoding="utf-8")

    ipc_hpp = (source_root / "include" / "victorios" / "ipc" / "ServiceProtocol.hpp").read_text(encoding="utf-8")
    ipc_sysml = (source_root / "models" / "sysml" / "abi" / "ipc_protocol.sysml").read_text(encoding="utf-8")

    syscall_count = compare_maps(
        "SyscallNumber",
        parse_sysml_int_part(syscall_sysml, "SyscallNumbers"),
        parse_cpp_enum(syscall_hpp, "SyscallNumber"),
        errors,
    )

    syscall_consts_code = {
        "kTimerHz": parse_cpp_constexpr_int(syscall_hpp, "kTimerHz"),
        "kDefaultRlimitAs": parse_cpp_constexpr_int(syscall_hpp, "kDefaultRlimitAs"),
        "kMaxDebugWriteBytes": parse_cpp_constexpr_int(syscall_hpp, "kMaxDebugWriteBytes"),
        "kMaxExecImageBytes": parse_cpp_constexpr_int(syscall_hpp, "kMaxExecImageBytes"),
        "kSyscallFrameBytes": parse_cpp_sizeof_assert(syscall_hpp, "SyscallFrame"),
        "kPerCpuKernelRspOffset": parse_cpp_offsetof_assert(syscall_hpp, "PerCpuData", "kernelRsp"),
        "kPerCpuUserRspScratchOffset": parse_cpp_offsetof_assert(syscall_hpp, "PerCpuData", "userRspScratch"),
    }
    const_count = compare_maps(
        "SyscallAbiConstants",
        parse_sysml_int_part(syscall_sysml, "SyscallAbiConstants"),
        syscall_consts_code,
        errors,
    )

    ipc_path_max = parse_cpp_constexpr_int(ipc_hpp, "kIpcPathMax")
    ipc_data_max = parse_cpp_constexpr_int(ipc_hpp, "kIpcDataMax")
    creds_bytes = parse_cpp_constexpr_int(ipc_hpp, "kVfsCallerCredsBytes")
    ipc_wire_code = {
        "kSharedIpcBufferBytes": parse_cpp_sizeof_assert(ipc_hpp, "SharedIpcBuffer"),
        "kIpcPathMax": ipc_path_max,
        "kIpcDataMax": ipc_data_max,
        "kVfsCallerCredsBytes": creds_bytes,
        "kIpcPayloadMax": ipc_data_max - creds_bytes,
        "kStatExtMetaBytes": parse_cpp_sizeof_assert(ipc_hpp, "StatExtMeta"),
        "kFlockWireBytes": parse_cpp_sizeof_assert(ipc_hpp, "FlockWire"),
        "kFcntlLockWireBytes": parse_cpp_sizeof_assert(ipc_hpp, "FcntlLockWire"),
        "kUtimensPayloadBytes": parse_cpp_sizeof_assert(ipc_hpp, "UtimensPayload"),
    }
    const_count += compare_maps(
        "IpcWireSizes",
        parse_sysml_int_part(ipc_sysml, "IpcWireSizes"),
        ipc_wire_code,
        errors,
    )

    opcode_count = 0
    for sysml_part, cpp_enum in (
        ("DriverOps", "DriverOp"),
        ("VfsOps", "VfsOp"),
        ("PosixOps", "PosixOp"),
        ("NetOps", "NetOp"),
        ("BlkOps", "BlkOp"),
    ):
        opcode_count += compare_maps(
            cpp_enum,
            parse_sysml_int_part(ipc_sysml, sysml_part),
            parse_cpp_enum(ipc_hpp, cpp_enum),
            errors,
        )

    if errors:
        for err in errors:
            print(f"[FAIL] ABI {err}", file=sys.stderr)
        raise RuntimeError(f"ABI model-to-code refinement failed ({len(errors)} mismatches)")

    print(
        f"[PASS] ABI model-to-code refinement verified "
        f"({syscall_count} syscalls, {opcode_count} IPC opcodes, {const_count} layout constants)"
    )
    return {"syscalls": syscall_count, "ipc_opcodes": opcode_count, "layout_constants": const_count}


def verify_toolchain_lock(source_root: pathlib.Path) -> dict:
    lock_path = source_root / "verification" / "toolchain.lock"
    if not lock_path.is_file():
        raise RuntimeError(f"Missing toolchain lock file: {lock_path}")
    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    tools = lock.get("tools", {})
    if not tools:
        raise RuntimeError("toolchain.lock contains no tools")

    def check_file_pin(name: str, raw_path: str, expected_sha: str) -> pathlib.Path:
        resolved = resolve_tool_path(source_root, raw_path)
        if not resolved.exists():
            raise RuntimeError(f"Toolchain pin '{name}' missing: {resolved}")
        actual_sha = sha256_file(resolved.resolve())
        if actual_sha != expected_sha:
            raise RuntimeError(
                f"Toolchain SHA-256 mismatch for '{name}': expected {expected_sha}, got {actual_sha}"
            )
        return resolved

    for tool_name in ("clang", "clangxx", "lld", "sysml_validator", "esbmc"):
        entry = tools[tool_name]
        exe = check_file_pin(tool_name, entry["executable"], entry["sha256"])
        actual_ver = first_line([str(exe), "--version"])
        if actual_ver != entry["version"]:
            raise RuntimeError(
                f"Version mismatch for '{tool_name}': expected '{entry['version']}', got '{actual_ver}'"
            )

    z3_entry = tools["z3"]
    z3_py = resolve_tool_path(source_root, z3_entry["python"])
    if not z3_py.exists():
        raise RuntimeError(f"Z3 python missing: {z3_py}")
    check_file_pin("z3", z3_entry["lib_path"], z3_entry["sha256"])
    z3_ver = first_line([str(z3_py), "-c", "import z3; print(z3.get_version_string())"])
    if z3_ver != z3_entry["version"]:
        raise RuntimeError(f"Version mismatch for 'z3': expected '{z3_entry['version']}', got '{z3_ver}'")

    tlc_entry = tools["tlc"]
    java_path = resolve_tool_path(source_root, tlc_entry["java"])
    if not java_path.exists():
        raise RuntimeError(f"Java runtime missing: {java_path}")
    jar_path = check_file_pin("tlc", tlc_entry["jar"], tlc_entry["sha256"])
    tlc_help = subprocess.run(
        [str(java_path), "-cp", str(jar_path), "tlc2.TLC", "-help"],
        capture_output=True,
        text=True,
    )
    if f"Version {tlc_entry['version']}" not in (tlc_help.stdout + tlc_help.stderr):
        raise RuntimeError(f"Version mismatch for 'tlc': expected '{tlc_entry['version']}'")

    print(f"[PASS] toolchain.lock verified ({len(tools)} tools pinned)")
    return tools


def discover_component_sysml_dirs(source_root: pathlib.Path) -> list[pathlib.Path]:
    userspace_dir = source_root / "userspace"
    if not userspace_dir.is_dir():
        return []
    found: list[pathlib.Path] = []
    for candidate in sorted(userspace_dir.rglob("models/sysml")):
        if candidate.is_dir() and any(candidate.rglob("*.sysml")):
            found.append(candidate)
    return found


def validate_sysml_models(source_root: pathlib.Path, tools: dict) -> list[pathlib.Path]:
    models_dir = source_root / "models" / "sysml"
    core_files = sorted(models_dir.rglob("*.sysml"))
    if not core_files:
        raise RuntimeError(f"No .sysml files found under {models_dir}")

    component_dirs = discover_component_sysml_dirs(source_root)
    sysml_files = list(core_files)
    for comp_dir in component_dirs:
        sysml_files.extend(sorted(comp_dir.rglob("*.sysml")))
    sysml_files = sorted(sysml_files)

    has_syside_license = bool(os.environ.get("SYSIDE_LICENSE_KEY") or os.environ.get("SYSIDE_LICENSE_FILE"))
    syside_bin = shutil.which("syside")
    if has_syside_license and syside_bin:
        base_cmd = [syside_bin, "check"]
        validator_name = "syside"
    else:
        syster_bin = resolve_tool_path(source_root, tools["sysml_validator"]["executable"])
        base_cmd = [str(syster_bin), "-v", "--no-stdlib"]
        validator_name = "syster"

    if component_dirs:
        with tempfile.TemporaryDirectory(prefix="victorios-sysml-") as staging:
            staging_path = pathlib.Path(staging)
            (staging_path / "core").symlink_to(models_dir, target_is_directory=True)
            for idx, comp_dir in enumerate(component_dirs):
                (staging_path / f"component_{idx}").symlink_to(comp_dir, target_is_directory=True)
            proc = subprocess.run([*base_cmd, str(staging_path)], capture_output=True, text=True)
    else:
        proc = subprocess.run([*base_cmd, str(models_dir)], capture_output=True, text=True)

    combined = proc.stdout + "\n" + proc.stderr
    if proc.returncode != 0 or "parse error:" in combined.lower() or "error:" in combined.lower():
        sys.stderr.write(combined)
        raise RuntimeError(f"SysML v2 validation failed ({validator_name})")

    print(
        f"[PASS] SysML v2 validation passed via {validator_name} "
        f"({len(sysml_files)} files, {len(component_dirs)} component model dir(s))"
    )
    return sysml_files


def audit_requirements_and_traceability(
    source_root: pathlib.Path,
    sysml_files: list[pathlib.Path],
) -> tuple[list[dict], list[dict]]:
    requirements: list[dict] = []
    traces: dict[str, dict] = {}
    errors: list[str] = []

    for path in sysml_files:
        rel = str(path.relative_to(source_root))
        text = path.read_text(encoding="utf-8")

        for match in REQ_DECL_RE.finditer(text):
            req_id = match.group(1) or match.group(2)
            req_name = match.group(2)
            brace_pos = match.end() - 1
            body = extract_block(text, brace_pos)
            norm_match = NORM_REF_RE.search(body)
            if not norm_match:
                errors.append(f"{rel}: requirement '{req_id}' ({req_name}) is missing @NormativeRef")
                continue
            attrs = parse_attrs(norm_match.group(1))
            missing = [k for k in ("standard", "volume", "clause", "normType") if not attrs.get(k)]
            if missing:
                errors.append(f"{rel}: requirement '{req_id}' @NormativeRef missing {missing}")
                continue
            requirements.append(
                {
                    "id": req_id,
                    "name": req_name,
                    "file": rel,
                    "normative_ref": attrs,
                }
            )

        for match in VERIFY_TRACE_RE.finditer(text):
            attrs = parse_attrs(match.group(1))
            req_id = attrs.get("requirementId", "")
            if not req_id:
                errors.append(f"{rel}: @VerificationTrace is missing requirementId")
                continue
            if req_id in traces:
                errors.append(f"{rel}: duplicate @VerificationTrace for requirementId '{req_id}'")
                continue

            status = attrs.get("status", "")
            if status not in VALID_TRACE_STATUSES:
                errors.append(f"{rel}: invalid status '{status}' for '{req_id}'")
                continue

            component = attrs.get("component", "")
            comp_parts = [c.strip() for c in component.split(",") if c.strip()]
            if not comp_parts:
                errors.append(f"{rel}: trace for '{req_id}' is missing component")
            else:
                for cp in comp_parts:
                    if not (source_root / cp).exists():
                        errors.append(f"{rel}: trace for '{req_id}' references missing component: '{cp}'")

            target_phase = attrs.get("targetPhase", "")
            if status == "verified":
                for key in ("smtProof", "bmcProof", "tlaModel", "runtimeTest"):
                    ref = attrs.get(key, "")
                    if ref and not (source_root / ref).exists():
                        errors.append(f"{rel}: verified trace for '{req_id}' references missing {key}: {ref}")
            elif status == "planned":
                if target_phase not in VALID_PLANNED_PHASES:
                    errors.append(f"{rel}: planned trace for '{req_id}' has invalid targetPhase '{target_phase}'")
                has_evidence = any(attrs.get(k, "") for k in ("smtProof", "bmcProof", "tlaModel", "runtimeTest"))
                if not has_evidence:
                    errors.append(f"{rel}: planned trace for '{req_id}' lists no proof or runtime test target")

            traces[req_id] = {"file": rel, **attrs}

    if not requirements:
        raise RuntimeError("No SysML v2 requirements found under models/sysml/")

    pkg_decl_re = re.compile(r"\bpackage\s+(?:<'[^']+'>\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*\{")
    def_decl_re = re.compile(
        r"\b(part|port|enum|metadata|action|verification|requirement|constraint|connection|interface|item|attribute|state)\s+def\s+(?:<'[^']+'>\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*([;{])"
    )
    usage_corpus_parts: list[str] = []
    usage_check_defs: list[tuple[str, str, str]] = []
    for path in sysml_files:
        rel = str(path.relative_to(source_root))
        text = path.read_text(encoding="utf-8")
        usage_corpus_parts.append(strip_sysml_comments(text))
        for pm in pkg_decl_re.finditer(text):
            pkg_name = pm.group(1)
            body = extract_block(text, pm.end() - 1)
            if not has_direct_doc(body):
                errors.append(f"{rel}: package '{pkg_name}' is missing direct doc /* ... */ block")
        for dm in def_decl_re.finditer(text):
            def_kind = dm.group(1)
            def_name = dm.group(2)
            if def_kind in ("part", "port", "action"):
                usage_check_defs.append((rel, def_kind, def_name))
            if dm.group(3) == ";":
                errors.append(f"{rel}: definition '{def_name}' is missing doc /* ... */ block")
                continue
            body = extract_block(text, dm.end() - 1)
            if not has_direct_doc(body):
                errors.append(f"{rel}: definition '{def_name}' is missing direct doc /* ... */ block")

    usage_corpus = "\n".join(usage_corpus_parts)
    for rel, def_kind, def_name in usage_check_defs:
        usage_re = re.compile(
            rf"(?::>?|\bspecializes\b)\s*(?:[A-Za-z_][A-Za-z0-9_]*::)*{re.escape(def_name)}\b"
        )
        if not usage_re.search(usage_corpus):
            errors.append(f"{rel}: {def_kind} def '{def_name}' is not referenced by any usage")

    trace_rows: list[dict] = []
    for req in requirements:
        req_id = req["id"]
        trace = traces.get(req_id)
        if not trace:
            errors.append(f"Requirement '{req_id}' has no @VerificationTrace entry")
            continue
        proofs = [p for p in (trace.get("smtProof"), trace.get("bmcProof"), trace.get("tlaModel")) if p]
        trace_rows.append(
            {
                "id": req_id,
                "name": req["name"],
                "subsystem": trace.get("subsystem", ""),
                "status": trace.get("status", ""),
                "target_phase": trace.get("targetPhase", ""),
                "standard": req["normative_ref"]["standard"],
                "volume": req["normative_ref"]["volume"],
                "clause": req["normative_ref"]["clause"],
                "component": trace.get("component", ""),
                "proofs": proofs,
                "runtime_test": trace.get("runtimeTest", ""),
            }
        )

    if errors:
        for err in errors:
            print(f"[FAIL] {err}", file=sys.stderr)
        raise RuntimeError("SysML v2 @NormativeRef or traceability audit failed")

    print(f"[PASS] @NormativeRef and traceability verified ({len(requirements)} requirements, 100% cited)")
    return requirements, trace_rows


def run_smt_proofs(source_root: pathlib.Path, tools: dict) -> list[dict]:
    smt_dir = source_root / "verification" / "smt"
    scripts = sorted(smt_dir.glob("*.py"))
    userspace_dir = source_root / "userspace"
    if userspace_dir.is_dir():
        scripts.extend(sorted(userspace_dir.rglob("verification/smt/*.py")))
    if not scripts:
        raise RuntimeError(f"No SMT proofs found in {smt_dir}")
    z3_py = resolve_tool_path(source_root, tools["z3"]["python"])
    results: list[dict] = []
    for script in scripts:
        rel = str(script.relative_to(source_root))
        start = time.monotonic()
        proc = subprocess.run([str(z3_py), str(script)], capture_output=True, text=True)
        elapsed = round(time.monotonic() - start, 3)
        if proc.returncode != 0:
            sys.stderr.write(proc.stdout)
            sys.stderr.write(proc.stderr)
            raise RuntimeError(f"SMT proof failed: {rel}")
        print(f"[PASS] SMT {rel} ({elapsed}s)")
        results.append({"file": rel, "seconds": elapsed, "status": "PASS"})
    return results


def run_tla_checks(source_root: pathlib.Path, tools: dict) -> list[dict]:
    tla_dir = source_root / "verification" / "tla"
    specs = sorted(tla_dir.glob("*.tla"))
    userspace_dir = source_root / "userspace"
    if userspace_dir.is_dir():
        specs.extend(sorted(userspace_dir.rglob("verification/tla/*.tla")))
    if not specs:
        raise RuntimeError(f"No TLA+ specs found in {tla_dir}")
    java_path = resolve_tool_path(source_root, tools["tlc"]["java"])
    jar_path = resolve_tool_path(source_root, tools["tlc"]["jar"])
    results: list[dict] = []
    for spec in specs:
        cfg = spec.with_suffix(".cfg")
        if not cfg.exists():
            continue
        rel = str(spec.relative_to(source_root))
        start = time.monotonic()
        with tempfile.TemporaryDirectory(prefix="victorios-tlc-") as tmpdir:
            cmd = [
                str(java_path),
                "-XX:+UseParallelGC",
                "-cp",
                str(jar_path),
                "tlc2.TLC",
                "-workers",
                "1",
                "-cleanup",
                "-metadir",
                tmpdir,
                "-config",
                str(cfg),
                str(spec),
            ]
            proc = subprocess.run(cmd, cwd=tmpdir, capture_output=True, text=True)
        elapsed = round(time.monotonic() - start, 3)
        combined = proc.stdout + "\n" + proc.stderr
        if proc.returncode != 0 or "No error has been found." not in combined:
            sys.stderr.write(combined)
            raise RuntimeError(f"TLA+ model check failed: {rel}")
        print(f"[PASS] TLA+ {rel} ({elapsed}s)")
        results.append({"file": rel, "seconds": elapsed, "status": "PASS"})
    return results


def run_bmc_proofs(source_root: pathlib.Path, tools: dict) -> list[dict]:
    bmc_dir = source_root / "verification" / "bmc"
    harnesses = sorted(bmc_dir.glob("*.cpp"))
    userspace_dir = source_root / "userspace"
    if userspace_dir.is_dir():
        harnesses.extend(sorted(userspace_dir.rglob("verification/bmc/*.cpp")))
    if not harnesses:
        raise RuntimeError(f"No BMC harnesses found in {bmc_dir}")
    esbmc_bin = resolve_tool_path(source_root, tools["esbmc"]["executable"])
    results: list[dict] = []
    for harness in harnesses:
        rel = str(harness.relative_to(source_root))
        head_lines = harness.read_text(encoding="utf-8").splitlines()[:5]
        use_irep2_adjust = not any("@esbmc-no-irep2-adjust" in line for line in head_lines)
        extra_flags: list[str] = []
        for line in head_lines:
            if "@esbmc-extra-flags:" in line:
                raw_flags = line.split("@esbmc-extra-flags:", 1)[1].strip()
                if raw_flags:
                    extra_flags.extend(raw_flags.split())

        base_cmd = [str(esbmc_bin), "--z3"]
        if use_irep2_adjust:
            base_cmd.append("--clang-cpp-irep2-adjust-only")
        include_flags = [f"-I{source_root / 'include'}"]
        if len(harness.parts) >= 4 and harness.parent.name == "bmc" and harness.parent.parent.name == "verification":
            comp_root = harness.parent.parent.parent
            if comp_root != source_root:
                comp_inc = comp_root / "include"
                if comp_inc.is_dir():
                    include_flags.append(f"-I{comp_inc}")
                include_flags.append(f"-I{comp_root}")
        base_cmd.extend(["--std", "c++23", *include_flags, *extra_flags])

        start = time.monotonic()
        normal_proc = subprocess.run([*base_cmd, str(harness)], capture_output=True, text=True)
        normal_out = normal_proc.stdout + "\n" + normal_proc.stderr
        if normal_proc.returncode != 0 or "VERIFICATION SUCCESSFUL" not in normal_out:
            sys.stderr.write(normal_out)
            raise RuntimeError(f"BMC proof failed: {rel}")

        vac_proc = subprocess.run(
            [*base_cmd, "-DVICTORIOS_BMC_VACUITY_PROBE", str(harness)],
            capture_output=True,
            text=True,
        )
        vac_out = vac_proc.stdout + "\n" + vac_proc.stderr
        if vac_proc.returncode == 0 or "VERIFICATION FAILED" not in vac_out:
            sys.stderr.write(vac_out)
            raise RuntimeError(f"BMC vacuity check FAILED (harness may be vacuous): {rel}")

        elapsed = round(time.monotonic() - start, 3)
        print(f"[PASS] BMC {rel} + vacuity probe ({elapsed}s)")
        results.append({"file": rel, "seconds": elapsed, "status": "PASS", "vacuity_probe": "FAILED_AS_EXPECTED"})
    return results


def verify_executed_proofs(trace_rows: list[dict], executed_files: set[str]) -> None:
    missing: list[str] = []
    for row in trace_rows:
        if row["status"] != "verified":
            continue
        for proof_file in row["proofs"]:
            if proof_file not in executed_files:
                missing.append(f"{row['id']}: verified proof did not execute: {proof_file}")
    if missing:
        for item in missing:
            print(f"[FAIL] {item}", file=sys.stderr)
        raise RuntimeError("Verified requirements reference unexecuted proof artifacts")


def write_traceability_markdown(path: pathlib.Path, trace_rows: list[dict], counts: dict[str, int]) -> None:
    lines = [
        "# SysML v2 Traceability Matrix",
        "",
        f"Total requirements: **{len(trace_rows)}** "
        f"(verified: **{counts['verified']}**, audited TCB: **{counts['audited_tcb']}**, "
        f"planned: **{counts['planned']}**).",
        "",
        "| Requirement ID | Subsystem | Standard & Clause | Component | Formal Proofs | Runtime Test | Status / Target |",
        "| :--- | :--- | :--- | :--- | :--- | :--- | :--- |",
    ]
    for row in trace_rows:
        proofs = ", ".join(f"`{p}`" for p in row["proofs"]) if row["proofs"] else "TCB audit"
        runtime = f"`{row['runtime_test']}`" if row["runtime_test"] else "audit"
        status_label = f"{row['status']} ({row['target_phase']})"
        lines.append(
            f"| `{row['id']}` | {row['subsystem']} | {row['standard']} `{row['clause']}` | "
            f"`{row['component']}` | {proofs} | {runtime} | {status_label} |"
        )
    lines.append("")
    path.write_text("\n".join(lines), encoding="utf-8")


def print_traceability_summary(trace_rows: list[dict]) -> dict[str, int]:
    counts = {"verified": 0, "audited_tcb": 0, "planned": 0}
    by_phase: dict[str, int] = {}
    for row in trace_rows:
        counts[row["status"]] = counts.get(row["status"], 0) + 1
        if row["status"] == "planned":
            by_phase[row["target_phase"]] = by_phase.get(row["target_phase"], 0) + 1

    phase_summary = ", ".join(f"{k}: {v}" for k, v in sorted(by_phase.items()))
    print(
        f"\nTraceability Summary: {len(trace_rows)} total | "
        f"verified: {counts['verified']} | audited_tcb: {counts['audited_tcb']} | "
        f"planned: {counts['planned']} ({phase_summary})"
    )
    print("Traceability Matrix (Requirement -> Standard & Clause -> Component -> Formal Proof -> Runtime Test):")
    for row in trace_rows:
        proofs = ", ".join(row["proofs"]) if row["proofs"] else "TCB audit"
        runtime = row["runtime_test"] or "audit"
        print(
            f"  [{row['status']}:{row['target_phase']}] {row['id']} -> "
            f"{row['standard']} ({row['clause']}) -> {row['component']} -> [{proofs}] -> {runtime}"
        )
    return counts


def audit_zero_orphan_code(source_root: pathlib.Path, trace_rows: list[dict]) -> dict:
    traced_files: set[str] = set()
    traced_dirs: set[pathlib.Path] = set()
    traced_req_ids: set[str] = set()
    for row in trace_rows:
        traced_req_ids.add(row["id"])
        for part in row.get("component", "").split(","):
            clean = part.strip()
            if not clean:
                continue
            target = source_root / clean
            if target.is_dir():
                traced_dirs.add(target.resolve())
            else:
                traced_files.add(clean)

    tcb_files: set[str] = set()
    tcb_candidates = [source_root / "verification" / "tcb_assumptions.md"]
    userspace_dir = source_root / "userspace"
    if userspace_dir.is_dir():
        tcb_candidates.extend(sorted(userspace_dir.rglob("verification/tcb_assumptions.md")))
    for tcb_path in tcb_candidates:
        if tcb_path.is_file():
            for match in re.finditer(
                r"`((?:boot|kernel|include|userspace|libc|ports)/[^`\s]+)`",
                tcb_path.read_text(encoding="utf-8"),
            ):
                tcb_files.add(match.group(1))

    exts = {".hpp", ".cpp", ".h", ".c", ".S"}
    impl_roots = ("boot", "kernel", "include/victorios", "userspace", "libc", "ports")
    total_files = 0
    orphans: list[str] = []
    for root_name in impl_roots:
        base = source_root / root_name
        if not base.exists():
            continue
        for f in sorted(base.rglob("*")):
            if not f.is_file() or f.suffix not in exts:
                continue
            rel_path = f.relative_to(source_root)
            if root_name == "userspace" and (
                "verification" in rel_path.parts or "tests" in rel_path.parts
            ):
                continue
            total_files += 1
            rel = str(rel_path)
            if rel in traced_files or rel in tcb_files:
                continue
            resolved = f.resolve()
            if any(d == resolved or d in resolved.parents for d in traced_dirs):
                continue
            orphans.append(rel)

    missing_component_models: list[str] = []
    for category in ("drivers", "libs", "programs"):
        cat_dir = source_root / "userspace" / category
        if not cat_dir.is_dir():
            continue
        for comp_dir in sorted(cat_dir.iterdir()):
            if not comp_dir.is_dir():
                continue
            has_code = any(
                f.is_file()
                and f.suffix in exts
                and "verification" not in f.relative_to(comp_dir).parts
                and "tests" not in f.relative_to(comp_dir).parts
                for f in comp_dir.rglob("*")
            )
            if not has_code:
                continue
            local_sysml = comp_dir / "models" / "sysml"
            if not local_sysml.is_dir() or not any(local_sysml.rglob("*.sysml")):
                missing_component_models.append(str(comp_dir.relative_to(source_root)))

    sys.path.insert(0, str(source_root / "tools"))
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES

    missing_xcu_reqs: list[str] = []
    for util in SOVEREIGN_XCU_UTILITIES:
        req_id = "POSIX-2024-XCU-TEST" if util == "[" else f"POSIX-2024-XCU-{util.upper()}"
        if req_id not in traced_req_ids:
            missing_xcu_reqs.append(f"{util} -> {req_id}")

    if orphans or missing_xcu_reqs or missing_component_models:
        for item in orphans:
            print(f"[FAIL] Orphan implementation file (no SysML requirement or TCB entry): {item}", file=sys.stderr)
        for item in missing_xcu_reqs:
            print(f"[FAIL] Packaged /bin utility missing SysML requirement: {item}", file=sys.stderr)
        for item in missing_component_models:
            print(
                f"[FAIL] External userspace component missing local models/sysml/*.sysml: {item}",
                file=sys.stderr,
            )
        raise RuntimeError(
            f"Zero-orphan-code audit failed ({len(orphans)} orphans, "
            f"{len(missing_xcu_reqs)} untraced utilities, "
            f"{len(missing_component_models)} components missing local SysML models)"
        )

    print(
        f"[PASS] Zero orphan implementation code verified "
        f"({total_files} files checked, {len(SOVEREIGN_XCU_UTILITIES)} /bin utilities traced)"
    )
    return {
        "files_checked": total_files,
        "orphans": 0,
        "utilities_traced": len(SOVEREIGN_XCU_UTILITIES),
    }


def audit_man_page_coverage(source_root: pathlib.Path) -> dict:
    sys.path.insert(0, str(source_root / "tools"))
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES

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
    for util in SOVEREIGN_XCU_UTILITIES:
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

    print(f"[PASS] Man page coverage verified ({len(SOVEREIGN_XCU_UTILITIES)}/{len(SOVEREIGN_XCU_UTILITIES)} FreeBSD mdoc(7) pages)")
    return {"pages_verified": len(SOVEREIGN_XCU_UTILITIES)}


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print("usage: sysml_verify.py <source_root> [build_dir]", file=sys.stderr)
        return 2

    source_root = pathlib.Path(sys.argv[1]).resolve()
    build_dir = pathlib.Path(sys.argv[2]).resolve() if len(sys.argv) == 3 else None

    try:
        tools = verify_toolchain_lock(source_root)
        sysml_files = validate_sysml_models(source_root, tools)
        abi_counts = verify_abi_refinement(source_root)
        requirements, trace_rows = audit_requirements_and_traceability(source_root, sysml_files)
        orphan_audit = audit_zero_orphan_code(source_root, trace_rows)
        man_audit = audit_man_page_coverage(source_root)
        smt_results = run_smt_proofs(source_root, tools)
        tla_results = run_tla_checks(source_root, tools)
        bmc_results = run_bmc_proofs(source_root, tools)

        executed_files = {r["file"] for r in (*smt_results, *tla_results, *bmc_results)}
        verify_executed_proofs(trace_rows, executed_files)
        counts = print_traceability_summary(trace_rows)

        report = {
            "status": "PASS",
            "sysml_files": [str(p.relative_to(source_root)) for p in sysml_files],
            "requirements_count": len(requirements),
            "status_counts": counts,
            "abi_refinement": abi_counts,
            "orphan_code_audit": orphan_audit,
            "man_page_audit": man_audit,
            "traceability": trace_rows,
            "smt": smt_results,
            "tla": tla_results,
            "bmc": bmc_results,
        }
        if build_dir is not None:
            out_dir = build_dir / "verification"
            out_dir.mkdir(parents=True, exist_ok=True)
            report_path = out_dir / "sysml_verify_report.json"
            matrix_path = out_dir / "traceability_matrix.md"
            report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
            write_traceability_markdown(matrix_path, trace_rows, counts)
            print(f"\nWrote verification report to {report_path}")
            print(f"Wrote traceability matrix to {matrix_path}")

        print("\nsysml_verify passed.")
        return 0
    except RuntimeError as exc:
        print(f"sysml_verify FAILED: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
