#!/usr/bin/env python3
"""Check Vanguard hooks, pinned toolchain tools, and host dependencies for VictoriOS."""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
from typing import Any

_EXPECTED_HOOKS = ("pre-commit", "commit-msg", "pre-push")
_EXTRA_BIN_DIRS = (
    "/usr/sbin",
    "/sbin",
    "/opt/homebrew/opt/lld/bin",
    "/opt/homebrew/opt/llvm/bin",
    "/opt/homebrew/opt/e2fsprogs/sbin",
    "/opt/homebrew/opt/dosfstools/sbin",
    "/opt/homebrew/opt/openjdk/bin",
    "/usr/local/opt/lld/bin",
    "/usr/local/opt/llvm/bin",
    "/usr/local/opt/e2fsprogs/sbin",
    "/usr/local/opt/dosfstools/sbin",
    "/usr/local/opt/openjdk/bin",
)
_OVMF_PAIRS = (
    (pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"), pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")),
    (pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
    (pathlib.Path("/opt/homebrew/share/qemu/edk2-x86_64-code.fd"), pathlib.Path("/opt/homebrew/share/qemu/edk2-i386-vars.fd")),
)
_REQUIRED_BINARIES: tuple[tuple[str, tuple[str, ...], str], ...] = (
    ("clang", ("clang",), "clang"),
    ("clang++", ("clang++",), "clang"),
    ("ninja", ("ninja",), "ninja-build"),
    ("cmake", ("cmake",), "cmake"),
    ("doxygen", ("doxygen",), "doxygen"),
    ("lld-link", ("lld-link", "lld-link-22", "lld-link-19"), "lld"),
    ("ld.lld", ("ld.lld", "ld.lld-22", "ld.lld-19"), "lld"),
    ("mkfs.ext2", ("mkfs.ext2",), "e2fsprogs"),
    ("e2fsck", ("e2fsck",), "e2fsprogs"),
    ("debugfs", ("debugfs",), "e2fsprogs"),
    ("mkfs.fat", ("mkfs.fat",), "dosfstools"),
    ("mcopy", ("mcopy",), "mtools"),
    ("qemu-system-x86_64", ("qemu-system-x86_64",), "qemu-system-x86"),
)
_LOCK_PATH_KEYS = ("executable", "python", "lib_path", "java", "jar")
_GIT_CMD_RE = re.compile(
    r"(?:^|[;&|\n]|\&\&|\|\|)\s*(?:env\s+(?:\S+=\S+\s+)*)?git(?:\s+(?:-[cC]\s+\S+|--[a-z-]+=\S+))*\s+(commit|push)\b(.*?)(?=$|[;&|\n]|\&\&|\|\|)"
)


def _resolve_git_hooks_dir(repo_root: pathlib.Path) -> pathlib.Path | None:
    """Resolve the active Git hooks directory for regular checkouts and worktrees."""
    dot_git = repo_root / ".git"
    if dot_git.is_dir():
        return dot_git / "hooks"
    if dot_git.is_file():
        content = dot_git.read_text(encoding="utf-8").strip()
        if content.startswith("gitdir:"):
            raw = pathlib.Path(content.split(":", 1)[1].strip())
            git_dir = raw if raw.is_absolute() else (repo_root / raw).resolve()
            return git_dir / "hooks"
    return None


def _inspect_git_hooks(repo_root: pathlib.Path) -> list[str]:
    """Return missing or stale Vanguard Git hook names inside the repository."""
    if os.environ.get("CI") == "true":
        return []
    hooks_dir = _resolve_git_hooks_dir(repo_root)
    if hooks_dir is None:
        return []
    missing: list[str] = []
    for name in _EXPECTED_HOOKS:
        hook_path = hooks_dir / name
        if not hook_path.is_file() or not os.access(hook_path, os.X_OK):
            missing.append(name)
            continue
        text = hook_path.read_text(encoding="utf-8", errors="replace")
        if f"hook-run {name}" not in text:
            missing.append(name)
    return missing


def _try_install_hooks(repo_root: pathlib.Path) -> bool:
    """Attempt to install Vanguard Git hooks cleanly and report whether they succeeded."""
    vanguard_py = repo_root / "tools" / "vanguard" / "vanguard.py"
    if not vanguard_py.is_file():
        return False
    try:
        proc = subprocess.run(
            [sys.executable, str(vanguard_py), "install-hooks", str(repo_root)],
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
        )
    except (OSError, subprocess.SubprocessError):
        return False
    return proc.returncode == 0


def _resolve_tools_dir(repo_root: pathlib.Path) -> pathlib.Path:
    """Resolve the active verification tools directory from `VANGUARD_TOOLS_DIR` or the local cache."""
    raw = os.environ.get("VANGUARD_TOOLS_DIR", "").strip()
    return pathlib.Path(raw) if raw else repo_root / ".cache" / "verify-tools"


def _resolve_lock_path(repo_root: pathlib.Path, raw: object, tools_env: str, tools_dir: str) -> pathlib.Path:
    """Expand an optional `tools_dir_env` placeholder and resolve a lock-file path."""
    raw_str = str(raw)
    if tools_env:
        effective_dir = tools_dir.strip() or str(repo_root / ".cache" / "verify-tools")
        raw_str = raw_str.replace(f"${{{tools_env}}}", effective_dir)
    target = pathlib.Path(raw_str)
    return target if target.is_absolute() else repo_root / target


def _check_toolchain_lock(repo_root: pathlib.Path) -> list[str]:
    """Verify every pinned path listed in `verification/toolchain.lock` exists on disk."""
    lock_path = repo_root / "verification" / "toolchain.lock"
    if not lock_path.is_file():
        return ["missing verification/toolchain.lock"]
    try:
        data = json.loads(lock_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        return [f"invalid verification/toolchain.lock: {exc}"]
    tools_env = str(data.get("tools_dir_env", "")).strip() or "VANGUARD_TOOLS_DIR"
    tools_dir = _resolve_tools_dir(repo_root)
    effective_dir = os.environ.get(tools_env, "").strip() or str(tools_dir)
    issues: list[str] = []
    for tool_name, entry in data.get("tools", {}).items():
        if not isinstance(entry, dict):
            continue
        for key in _LOCK_PATH_KEYS:
            raw = entry.get(key)
            if not raw:
                continue
            resolved = _resolve_lock_path(repo_root, raw, tools_env, effective_dir)
            if not resolved.exists():
                issues.append(f"toolchain.lock '{tool_name}.{key}' missing: {resolved}")
    if not (tools_dir / "bin" / "clang-format").is_file() and shutil.which("clang-format") is None:
        issues.append("missing clang-format (install clang-format or populate .cache/verify-tools/bin/)")
    return issues


def _find_any_binary(candidates: tuple[str, ...], repo_root: pathlib.Path) -> str | None:
    """Locate the first executable matching `candidates` on `PATH` or known tool directories."""
    local_bin = str(repo_root / ".cache" / "verify-tools" / "bin")
    env_bin = str(_resolve_tools_dir(repo_root) / "bin")
    extra_path = os.pathsep.join((env_bin, local_bin, *_EXTRA_BIN_DIRS))
    search_path = os.pathsep.join((os.environ.get("PATH", ""), extra_path))
    for candidate in candidates:
        found = shutil.which(candidate, path=search_path)
        if found:
            return found
    return None


def _check_host_dependencies(repo_root: pathlib.Path) -> tuple[list[str], list[str]]:
    """Verify required build and QEMU host tools and collect package hints."""
    missing: list[str] = []
    packages: list[str] = []
    for label, candidates, pkg in _REQUIRED_BINARIES:
        if _find_any_binary(candidates, repo_root) is None:
            missing.append(f"missing host binary: {label}")
            if pkg not in packages:
                packages.append(pkg)
    local_ovmf = (
        repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_CODE.fd",
        repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_VARS.fd",
    )
    ovmf_pairs = (*_OVMF_PAIRS[:2], local_ovmf, *_OVMF_PAIRS[2:])
    if not any(code.is_file() and vars_file.is_file() for code, vars_file in ovmf_pairs):
        missing.append("missing OVMF firmware pair (OVMF_CODE / OVMF_VARS)")
        if "ovmf" not in packages:
            packages.append("ovmf")
    return missing, packages


def run_checks(repo_root: pathlib.Path, fix_hooks: bool) -> dict[str, Any]:
    """Run Vanguard submodule, hook, toolchain lock, and host dependency checks."""
    required_issues: list[str] = []
    vanguard_py = repo_root / "tools" / "vanguard" / "vanguard.py"
    if not vanguard_py.is_file():
        required_issues.append("missing tools/vanguard/vanguard.py (run: git submodule update --init --recursive)")
    required_issues.extend(_check_toolchain_lock(repo_root))
    host_issues, missing_pkgs = _check_host_dependencies(repo_root)
    required_issues.extend(host_issues)

    hook_issues = _inspect_git_hooks(repo_root)
    hooks_auto_installed = False
    if hook_issues and fix_hooks and vanguard_py.is_file():
        if _try_install_hooks(repo_root):
            hook_issues = _inspect_git_hooks(repo_root)
            hooks_auto_installed = len(hook_issues) == 0

    return {
        "required_issues": required_issues,
        "hook_issues": hook_issues,
        "missing_packages": missing_pkgs,
        "hooks_auto_installed": hooks_auto_installed,
    }


def _format_summary(report: dict[str, Any]) -> str:
    """Render a concise plain-text preflight summary with remediation commands."""
    lines: list[str] = []
    if report["hooks_auto_installed"]:
        lines.append("[PASS] Vanguard Git hooks installed automatically.")
    elif not report["hook_issues"]:
        lines.append("[PASS] Vanguard Git hooks installed.")
    else:
        names = ", ".join(report["hook_issues"])
        lines.append(f"[WARN] Vanguard Git hooks missing or stale: {names}")
        lines.append("       Remediate: python3 tools/vanguard/vanguard.py install-hooks .")
    for issue in report["required_issues"]:
        lines.append(f"[FAIL] {issue}")
    if any(issue.startswith("toolchain.lock ") for issue in report["required_issues"]):
        lines.append(
            "       Remediate (pinned CI container): python3 tools/ci_container.py ctest --build-dir /tmp/victorios-build-ci"
        )
        lines.append(
            "       Remediate (local host tools): set VANGUARD_TOOLS_DIR or provision into .cache/verify-tools"
        )
        lines.append(
            "       Remediate (bypass CMake preflight on non-pinned host): pass -DVICTORIOS_SKIP_ENV_CHECK=ON"
        )
    if report["missing_packages"]:
        pkg_str = " ".join(report["missing_packages"])
        if sys.platform == "darwin":
            lines.append(
                "       Remediate (macOS): brew install ninja doxygen lld e2fsprogs "
                "dosfstools mtools qemu googletest openjdk gcc esbmc"
            )
        else:
            lines.append(f"       Remediate (Debian/Ubuntu): sudo apt-get install -y {pkg_str}")
    if not report["required_issues"]:
        lines.append("[PASS] Vanguard toolchain lock and host build/QEMU dependencies ready.")
    return "\n".join(lines)


def _resolve_payload_repo_root(payload: dict[str, Any]) -> pathlib.Path:
    """Determine the active repository root from a hook payload."""
    workspaces = payload.get("workspacePaths")
    if isinstance(workspaces, list) and workspaces and isinstance(workspaces[0], str):
        return pathlib.Path(workspaces[0])
    cwd = payload.get("cwd")
    if isinstance(cwd, str) and cwd:
        return pathlib.Path(cwd)
    return pathlib.Path(__file__).resolve().parent.parent


def _read_stdin_json() -> dict[str, Any]:
    """Parse JSON from standard input, returning an empty dictionary on invalid input."""
    try:
        raw = sys.stdin.read()
        data = json.loads(raw) if raw.strip() else {}
    except (OSError, json.JSONDecodeError):
        return {}
    return data if isinstance(data, dict) else {}


def _run_session_start_hook() -> int:
    """Emit an Antigravity `SessionStart` protojson message reporting preflight status."""
    payload = _read_stdin_json()
    repo_root = _resolve_payload_repo_root(payload)
    report = run_checks(repo_root, fix_hooks=True)
    header = "[VictoriOS preflight] OK"
    if report["required_issues"] or report["hook_issues"]:
        header = "[VictoriOS preflight WARNING]"
    message = f"{header}\n{_format_summary(report)}"
    output = {"injectSteps": [{"systemMessage": {"systemMessage": message}}]}
    print(json.dumps(output))
    return 0


def _split_git_args(raw_args: str) -> list[str]:
    """Tokenise arguments following `git commit` or `git push` safely."""
    try:
        return shlex.split(raw_args)
    except ValueError:
        return raw_args.split()


def _check_git_bypass_and_hooks(command_line: str, repo_root: pathlib.Path) -> str | None:
    """Return a denial reason when a git commit or push bypasses or lacks Vanguard hooks."""
    matches = list(_GIT_CMD_RE.finditer(command_line))
    if not matches:
        return None
    for match in matches:
        subcmd = match.group(1)
        tokens = _split_git_args(match.group(2))
        if "--no-verify" in tokens:
            return f"Blocked 'git {subcmd} --no-verify'. Run Vanguard hooks without bypassing verification."
        if subcmd == "commit" and "-n" in tokens:
            return "Blocked 'git commit -n' (--no-verify). Run Vanguard hooks without bypassing verification."
    hook_issues = _inspect_git_hooks(repo_root)
    if hook_issues:
        names = ", ".join(hook_issues)
        return (
            f"Vanguard Git hooks are missing or stale ({names}). "
            "Run: python3 tools/vanguard/vanguard.py install-hooks ."
        )
    return None


def _run_pre_tool_use_hook() -> int:
    """Gate `run_command` invocations of `git commit` and `git push`."""
    payload = _read_stdin_json()
    tool_call = payload.get("toolCall")
    if not isinstance(tool_call, dict) or tool_call.get("name") != "run_command":
        print(json.dumps({"decision": "allow"}))
        return 0
    args = tool_call.get("args")
    cmd = args.get("CommandLine", "") if isinstance(args, dict) else ""
    if not isinstance(cmd, str) or not cmd.strip():
        print(json.dumps({"decision": "allow"}))
        return 0
    repo_root = _resolve_payload_repo_root(payload)
    reason = _check_git_bypass_and_hooks(cmd, repo_root)
    if reason is not None:
        print(json.dumps({"decision": "deny", "reason": reason}))
    else:
        print(json.dumps({"decision": "allow"}))
    return 0


def _build_parser() -> argparse.ArgumentParser:
    """Construct the command-line argument parser."""
    parser = argparse.ArgumentParser(description="Check VictoriOS Vanguard hooks and host dependencies.")
    parser.add_argument(
        "--repo-root",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parent.parent,
        help="Path to the VictoriOS repository root.",
    )
    parser.add_argument("--fix-hooks", action="store_true", help="Install missing or stale Vanguard Git hooks.")
    parser.add_argument("--cmake", action="store_true", help="Fail only on missing toolchain or host dependencies.")
    parser.add_argument("--hook-session-start", action="store_true", help="Run as an Antigravity SessionStart hook.")
    parser.add_argument("--hook-pre-tool-use", action="store_true", help="Run as an Antigravity PreToolUse hook.")
    return parser


def main() -> int:
    """Dispatch the requested preflight check mode."""
    args = _build_parser().parse_args()
    if args.hook_session_start:
        return _run_session_start_hook()
    if args.hook_pre_tool_use:
        return _run_pre_tool_use_hook()
    report = run_checks(args.repo_root.resolve(), fix_hooks=args.fix_hooks)
    print(_format_summary(report))
    if report["required_issues"]:
        return 1
    if not args.cmake and report["hook_issues"]:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
