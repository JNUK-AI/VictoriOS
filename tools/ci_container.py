#!/usr/bin/env python3
"""Run VictoriOS builds, CTest gates, and tool inventories in pinned Podman images."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_IMAGE_PIN = REPO_ROOT / "containers" / "ci" / "image.json"
DEFAULT_LOCK_FILE = REPO_ROOT / "verification" / "toolchain.lock"
_DIGEST_RE = re.compile(r"^sha256:[0-9a-f]{64}$")
_IMAGE_REF_RE = re.compile(r"^[^\s@]+@sha256:[0-9a-f]{64}$")
_FORBIDDEN_PATHS = ("docker.sock", "podman.sock", ".ssh", ".aws", ".gnupg")


def validate_pinned_image(image_ref: str) -> str:
    """Validate that image_ref carries an immutable @sha256 digest."""
    clean = image_ref.strip()
    if not _IMAGE_REF_RE.match(clean):
        raise RuntimeError(
            f"Unpinned image reference {clean!r}. Use '<name>@sha256:<64 hex chars>'."
        )
    return clean


def load_pinned_image(pin_path: pathlib.Path = DEFAULT_IMAGE_PIN) -> str:
    """Load the pinned CI container reference from containers/ci/image.json."""
    if not pin_path.is_file():
        raise RuntimeError(f"Missing image pin file: {pin_path}")
    data = json.loads(pin_path.read_text(encoding="utf-8"))
    image_name = str(data.get("image_name", "")).strip()
    digest = str(data.get("pinned_digest", "")).strip()
    if not image_name:
        raise RuntimeError(f"Missing 'image_name' in {pin_path}")
    if not _DIGEST_RE.match(digest):
        raise RuntimeError(
            f"Image digest is not pinned in {pin_path}. Run build-ci-image.yml first."
        )
    return validate_pinned_image(f"{image_name}@{digest}")


def resolve_image(explicit_image: str | None, pin_path: pathlib.Path) -> str:
    """Return an explicit validated image ref or load the repository pin."""
    if explicit_image:
        return validate_pinned_image(explicit_image)
    return load_pinned_image(pin_path)


def sha256_file(path: pathlib.Path) -> str:
    """Compute the SHA-256 hex digest of a regular file."""
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def first_output_line(cmd: list[str]) -> str:
    """Run cmd and return the first non-empty output line."""
    proc = subprocess.run(cmd, capture_output=True, text=True, check=True)
    text = (proc.stdout or proc.stderr).strip()
    return text.splitlines()[0].strip() if text else ""


def _resolve_portable_path(raw_path: str, tools_dir: pathlib.Path) -> pathlib.Path:
    """Expand ${VANGUARD_TOOLS_DIR} into an absolute filesystem path."""
    return pathlib.Path(raw_path.replace("${VANGUARD_TOOLS_DIR}", str(tools_dir)))


def _probe_binary_tool(raw_path: str, tools_dir: pathlib.Path) -> dict[str, str]:
    """Measure the version banner and SHA-256 digest of a binary tool."""
    path = _resolve_portable_path(raw_path, tools_dir)
    if not path.exists():
        raise RuntimeError(f"Required tool missing: {path}")
    return {
        "executable": raw_path,
        "version": first_output_line([str(path), "--version"]),
        "sha256": sha256_file(path.resolve()),
    }


def _probe_z3_tool(tools_dir: pathlib.Path) -> dict[str, str]:
    """Measure the Z3 solver version and shared library digest."""
    py_path = tools_dir / "z3-venv" / "bin" / "python"
    if not py_path.exists():
        raise RuntimeError(f"Required Z3 Python interpreter missing: {py_path}")
    script = (
        "import pathlib, z3; "
        "pkg = pathlib.Path(z3.__file__).resolve().parent; "
        "print(z3.get_version_string()); "
        "print(sorted(pkg.glob('lib/libz3.*'))[0])"
    )
    proc = subprocess.run([str(py_path), "-c", script], capture_output=True, text=True, check=True)
    lines = [line.strip() for line in proc.stdout.splitlines() if line.strip()]
    lib_path = pathlib.Path(lines[1]).resolve()
    rel_lib = lib_path.relative_to(tools_dir.resolve()).as_posix()
    return {
        "python": "${VANGUARD_TOOLS_DIR}/z3-venv/bin/python",
        "lib_path": f"${{VANGUARD_TOOLS_DIR}}/{rel_lib}",
        "version": lines[0],
        "sha256": sha256_file(lib_path),
    }


def _probe_tlc_tool(tools_dir: pathlib.Path) -> dict[str, str]:
    """Measure the TLC model checker version and JAR digest."""
    java_path = tools_dir / "bin" / "java"
    jar_path = tools_dir / "tlc" / "tla2tools.jar"
    if not java_path.exists() or not jar_path.exists():
        raise RuntimeError(f"Required TLC runtime missing under {tools_dir}")
    proc = subprocess.run(
        [str(java_path), "-cp", str(jar_path), "tlc2.TLC", "-help"],
        capture_output=True,
        text=True,
    )
    match = re.search(r"Version\s+([0-9][0-9A-Za-z._-]*)", proc.stdout + "\n" + proc.stderr)
    if not match:
        raise RuntimeError("Could not parse TLC version banner.")
    return {
        "java": "${VANGUARD_TOOLS_DIR}/bin/java",
        "jar": "${VANGUARD_TOOLS_DIR}/tlc/tla2tools.jar",
        "version": match.group(1),
        "sha256": sha256_file(jar_path.resolve()),
    }


def collect_toolchain_inventory(tools_dir: pathlib.Path) -> dict[str, Any]:
    """Emit a portable toolchain.lock-compatible inventory for the active environment."""
    resolved_tools = tools_dir.resolve()
    tools = {
        "clang": _probe_binary_tool("/usr/bin/clang", resolved_tools),
        "clangxx": _probe_binary_tool("/usr/bin/clang++", resolved_tools),
        "lld": _probe_binary_tool("/usr/bin/ld.lld", resolved_tools),
        "sysml_validator": _probe_binary_tool("${VANGUARD_TOOLS_DIR}/bin/syster", resolved_tools),
        "z3": _probe_z3_tool(resolved_tools),
        "esbmc": _probe_binary_tool("${VANGUARD_TOOLS_DIR}/esbmc/release/bin/esbmc", resolved_tools),
        "tlc": _probe_tlc_tool(resolved_tools),
    }
    return {
        "schema_version": 1,
        "tools_dir_env": "VANGUARD_TOOLS_DIR",
        "tools": tools,
    }


def _check_safe_mount(path: pathlib.Path) -> str:
    """Reject sensitive host directories before mounting into a container."""
    resolved = str(path.resolve())
    for forbidden in _FORBIDDEN_PATHS:
        if forbidden in resolved:
            raise RuntimeError(f"Refusing to mount sensitive host path containing '{forbidden}'.")
    return resolved


def build_podman_cmd(
    image_ref: str,
    mounts: dict[str, pathlib.Path],
    inner_cmd: list[str],
    options: dict[str, Any] | None = None,
) -> list[str]:
    """Build a hardened rootless offline Podman command array."""
    opts = options or {}
    validated_image = validate_pinned_image(image_ref)
    src_path = _check_safe_mount(mounts["source"])
    build_path = _check_safe_mount(mounts["build"])
    cmd = [
        "podman",
        "run",
        "--rm",
        "--pull=never",
        "--network=none",
        "--read-only",
        "--security-opt",
        "no-new-privileges",
        "--security-opt",
        "label=disable",
        "--userns=keep-id:uid=65532,gid=65532",
        "--tmpfs",
        "/tmp:rw,exec,nosuid,nodev",
        "--workdir",
        "/work",
        "-e",
        "VANGUARD_IN_CONTAINER=1",
        "-e",
        "VANGUARD_TOOLS_DIR=/opt/vanguard-tools",
        "-e",
        "CCACHE_DISABLE=1",
        "-e",
        "PYTHONDONTWRITEBYTECODE=1",
        "-e",
        "HOME=/tmp/home",
        "-v",
        f"{src_path}:/work:ro",
        "-v",
        f"{build_path}:/build:rw",
    ]
    if bool(opts.get("no_cache", False)):
        cmd.extend(["-e", "VANGUARD_NO_CACHE=1"])
    _append_limits(cmd, opts)
    if bool(opts.get("kvm", False)):
        if not pathlib.Path("/dev/kvm").exists():
            raise RuntimeError("--kvm requested, but /dev/kvm is absent on this host.")
        cmd.extend(["--device", "/dev/kvm", "--group-add", "keep-groups"])
    cmd.append(validated_image)
    cmd.extend(inner_cmd)
    return cmd


def _append_limits(cmd: list[str], opts: dict[str, Any]) -> None:
    """Append optional CPU, memory byte, and PID limits to a Podman command."""
    for key, flag, suffix in (
        ("cpus", "--cpus", ""),
        ("memory_bytes", "--memory", "b"),
        ("pids_limit", "--pids-limit", ""),
    ):
        value = opts.get(key)
        if isinstance(value, int) and value > 0:
            cmd.extend([flag, f"{value}{suffix}"])


def _ensure_podman() -> None:
    """Fail closed when the Podman executable is absent."""
    if not shutil.which("podman"):
        raise RuntimeError("podman is not installed or not on PATH.")


def _cmd_print_image(args: argparse.Namespace) -> int:
    """Print the pinned OCI image reference from image.json."""
    print(load_pinned_image(args.pin_file))
    return 0


def _cmd_inventory(args: argparse.Namespace) -> int:
    """Emit observed toolchain.lock JSON for the active environment."""
    tools_dir = pathlib.Path(
        args.tools_dir or os.environ.get("VANGUARD_TOOLS_DIR", "/opt/vanguard-tools")
    )
    payload = collect_toolchain_inventory(tools_dir)
    rendered = json.dumps(payload, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(rendered, encoding="utf-8")
    else:
        sys.stdout.write(rendered)
    return 0


def _resolve_ctest_jobs(args: argparse.Namespace) -> int:
    """Resolve the parallel CTest job count from --jobs and --cpus flags."""
    if args.jobs < 0:
        raise RuntimeError("--jobs must be >= 0.")
    if args.jobs > 0:
        return args.jobs
    cpu_cap = args.cpus if args.cpus > 0 else (os.cpu_count() or 1)
    return max(1, min(8, cpu_cap))


def _build_ctest_script(args: argparse.Namespace) -> str:
    """Compose the configure, build, and CTest command string."""
    jobs = _resolve_ctest_jobs(args)
    ctest_args = ["ctest", "--test-dir", "/build", "--output-on-failure", "-V", "-j", str(jobs)]
    if args.ctest_regex:
        ctest_args.extend(["-R", args.ctest_regex])
    return (
        "mkdir -p /tmp/home && "
        "cmake -S /work -B /build -G Ninja "
        "-DCMAKE_CXX_COMPILER=/usr/bin/clang++ "
        "-DCMAKE_C_COMPILER=/usr/bin/clang && "
        "cmake --build /build && "
        + shlex.join(ctest_args)
    )


def _run_podman_command(args: argparse.Namespace, inner_cmd: list[str]) -> int:
    """Resolve the pinned image, prepare /build, and execute Podman."""
    _ensure_podman()
    image_ref = resolve_image(args.image, args.pin_file)
    build_dir = args.build_dir.resolve()
    if build_dir.is_relative_to(REPO_ROOT.resolve()):
        raise RuntimeError(
            f"--build-dir ({build_dir}) must be outside the repository root ({REPO_ROOT})."
        )
    build_dir.mkdir(parents=True, exist_ok=True)
    options = {
        "cpus": args.cpus,
        "memory_bytes": args.memory_bytes,
        "pids_limit": args.pids_limit,
        "kvm": args.kvm,
        "no_cache": bool(getattr(args, "no_cache", False)),
    }
    cmd = build_podman_cmd(
        image_ref,
        {"source": REPO_ROOT, "build": build_dir},
        inner_cmd,
        options,
    )
    return subprocess.run(cmd).returncode


def _cmd_ctest(args: argparse.Namespace) -> int:
    """Run configure, build, and CTest gates inside the pinned offline image."""
    script = _build_ctest_script(args)
    return _run_podman_command(args, ["/usr/bin/bash", "-ec", script])


def _image_exists_locally(image_ref: str) -> bool:
    """Return true when Podman holds `image_ref` in local image storage."""
    proc = subprocess.run(
        ["podman", "image", "exists", image_ref],
        capture_output=True,
        check=False,
    )
    return proc.returncode == 0


def _find_local_ci_image() -> str | None:
    """Return the newest locally cached pinned victorios-ci image digest, if present."""
    proc = subprocess.run(
        ["podman", "images", "--noheading", "--format", "{{.Repository}}@{{.Digest}}"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    for line in proc.stdout.splitlines():
        candidate = line.strip()
        if ("victorios-ci@sha256:" in candidate) and _IMAGE_REF_RE.match(candidate):
            return validate_pinned_image(candidate)
    return None


def _resolve_hook_image(explicit_image: str | None, pin_path: pathlib.Path) -> str:
    """Resolve a locally available pinned OCI image for Git hook execution."""
    env_image = os.environ.get("VICTORIOS_CI_IMAGE", "").strip()
    if explicit_image:
        candidate = validate_pinned_image(explicit_image)
    elif env_image:
        candidate = validate_pinned_image(env_image)
    else:
        candidate = load_pinned_image(pin_path)
    if _image_exists_locally(candidate):
        return candidate
    if not explicit_image and not env_image:
        local_ref = _find_local_ci_image()
        if local_ref:
            return local_ref
    raise RuntimeError(f"Pinned CI image is not cached locally: {candidate}")


def build_hook_inner_cmd(hook_name: str) -> list[str]:
    """Return the container command array executing the requested Git hook."""
    if hook_name == "pre-commit":
        return ["python3", "/work/tools/vanguard/vanguard.py", "hook-run", "pre-commit", "/work", "/build"]
    if hook_name == "pre-push":
        script = (
            "mkdir -p /tmp/home && "
            "cmake -S /work -B /build -G Ninja "
            "-DCMAKE_CXX_COMPILER=/usr/bin/clang++ "
            "-DCMAKE_C_COMPILER=/usr/bin/clang && "
            "cmake --build /build && "
            "python3 /work/tools/vanguard/vanguard.py hook-run pre-push /work /build"
        )
        return ["/usr/bin/bash", "-ec", script]
    raise RuntimeError(f"Unsupported hook name: {hook_name!r}. Expected 'pre-commit' or 'pre-push'.")


def _render_hook_wrapper(hook_name: str) -> str:
    """Render a POSIX shell hook wrapper delegating to Podman when outside the container."""
    return (
        "#!/usr/bin/env bash\n"
        "set -euo pipefail\n"
        'REPO_ROOT="$(git rev-parse --show-toplevel)"\n'
        'cd "$REPO_ROOT"\n'
        'if [[ "${VANGUARD_IN_CONTAINER:-0}" != "1" ]] && command -v podman >/dev/null 2>&1; then\n'
        f'  exec python3 "$REPO_ROOT/tools/ci_container.py" hook-run {hook_name}\n'
        "fi\n"
        'VANGUARD_CLI="vanguard.py"\n'
        '[[ -f "tools/vanguard/vanguard.py" ]] && VANGUARD_CLI="tools/vanguard/vanguard.py"\n'
        f'exec python3 "$VANGUARD_CLI" hook-run {hook_name} "$REPO_ROOT"\n'
    )


def install_podman_hooks(git_dir: pathlib.Path) -> list[pathlib.Path]:
    """Write executable Podman-aware pre-commit and pre-push wrappers under `git_dir/hooks`."""
    hooks_dir = git_dir / "hooks"
    hooks_dir.mkdir(parents=True, exist_ok=True)
    written: list[pathlib.Path] = []
    for hook_name in ("pre-commit", "pre-push"):
        hook_path = hooks_dir / hook_name
        hook_path.write_text(_render_hook_wrapper(hook_name), encoding="utf-8")
        hook_path.chmod(0o755)
        written.append(hook_path)
    return written


def _cmd_check(args: argparse.Namespace) -> int:
    """Run one Vanguard subcommand inside the pinned offline image."""
    inner = ["python3", "/work/tools/vanguard/vanguard.py", args.vanguard_cmd, "/work"]
    if args.vanguard_cmd not in {"dag", "format", "environment-check", "escape-check"}:
        inner.append("/build")
    inner.extend(args.extra_args)
    return _run_podman_command(args, inner)


def _cmd_hook_run(args: argparse.Namespace) -> int:
    """Execute a Git hook directly inside a container or delegate through Podman."""
    hook_name = args.hook_name
    inner_cmd = build_hook_inner_cmd(hook_name)
    build_dir = args.build_dir.resolve()
    if os.environ.get("VANGUARD_IN_CONTAINER") == "1":
        vanguard_cli = REPO_ROOT / "tools" / "vanguard" / "vanguard.py"
        return subprocess.run(
            [sys.executable, str(vanguard_cli), "hook-run", hook_name, str(REPO_ROOT), str(build_dir)]
        ).returncode
    _ensure_podman()
    image_ref = _resolve_hook_image(args.image, args.pin_file)
    if build_dir.is_relative_to(REPO_ROOT.resolve()):
        raise RuntimeError(
            f"--build-dir ({build_dir}) must be outside the repository root ({REPO_ROOT})."
        )
    build_dir.mkdir(parents=True, exist_ok=True)
    options = {
        "cpus": args.cpus,
        "memory_bytes": args.memory_bytes,
        "pids_limit": args.pids_limit,
        "kvm": args.kvm,
        "no_cache": bool(getattr(args, "no_cache", False)),
    }
    cmd = build_podman_cmd(image_ref, {"source": REPO_ROOT, "build": build_dir}, inner_cmd, options)
    return subprocess.run(cmd).returncode


def _cmd_install_hooks(args: argparse.Namespace) -> int:
    """Install Podman-aware pre-commit and pre-push Git hooks."""
    written = install_podman_hooks(args.git_dir.resolve())
    for path in written:
        print(f"Installed {path}")
    return 0


def _add_runtime_args(parser: argparse.ArgumentParser) -> None:
    """Register common container selection and resource limit flags."""
    parser.add_argument("--image", default=None, help="Explicit pinned image@sha256 reference")
    parser.add_argument("--pin-file", type=pathlib.Path, default=DEFAULT_IMAGE_PIN)
    parser.add_argument(
        "--build-dir",
        type=pathlib.Path,
        default=pathlib.Path(tempfile.gettempdir()) / "victorios-build-ci",
    )
    parser.add_argument("--cpus", type=int, default=0)
    parser.add_argument("--memory-bytes", type=int, default=0)
    parser.add_argument("--pids-limit", type=int, default=0)
    parser.add_argument("--kvm", action="store_true", help="Pass /dev/kvm when available")
    parser.add_argument("--no-cache", action="store_true", help="Bypass Vanguard proof and object caches")


def build_parser() -> argparse.ArgumentParser:
    """Create the command-line parser for tools/ci_container.py."""
    parser = argparse.ArgumentParser(
        description="Run VictoriOS CI gates inside the pinned Fedora 44 Podman image."
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_pin = sub.add_parser("print-image", help="Print the pinned OCI image reference")
    p_pin.add_argument("--pin-file", type=pathlib.Path, default=DEFAULT_IMAGE_PIN)

    p_inv = sub.add_parser("inventory", help="Emit observed toolchain.lock JSON")
    p_inv.add_argument("--tools-dir", default=None)
    p_inv.add_argument("--output", type=pathlib.Path, default=None)

    p_ctest = sub.add_parser("ctest", help="Configure, build, and run CTest in Podman")
    _add_runtime_args(p_ctest)
    p_ctest.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=0,
        help="Parallel CTest job count (0 selects auto up to 8)",
    )
    p_ctest.add_argument("--ctest-regex", default=None, help="Optional CTest -R filter")

    p_check = sub.add_parser("check", help="Run a Vanguard CLI check in Podman")
    _add_runtime_args(p_check)
    p_check.add_argument("vanguard_cmd", help="Vanguard subcommand name")
    p_check.add_argument("extra_args", nargs=argparse.REMAINDER)

    p_hook = sub.add_parser("hook-run", help="Run a Git hook inside the pinned Podman image")
    _add_runtime_args(p_hook)
    p_hook.add_argument("hook_name", choices=("pre-commit", "pre-push"))

    p_install = sub.add_parser("install-hooks", help="Install Podman-aware pre-commit and pre-push hooks")
    p_install.add_argument("--git-dir", type=pathlib.Path, default=REPO_ROOT / ".git")
    return parser


def main(argv: list[str] | None = None) -> int:
    """Dispatch CLI subcommands."""
    args = build_parser().parse_args(argv)
    handlers = {
        "print-image": _cmd_print_image,
        "inventory": _cmd_inventory,
        "ctest": _cmd_ctest,
        "check": _cmd_check,
        "hook-run": _cmd_hook_run,
        "install-hooks": _cmd_install_hooks,
    }
    try:
        return handlers[args.command](args)
    except RuntimeError as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
