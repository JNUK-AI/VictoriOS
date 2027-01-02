#!/usr/bin/env python3
"""Shared OVMF path resolution, CLI parsing, and KVM helpers for QEMU tests."""

from __future__ import annotations

import argparse
import os
import pathlib
import posixpath
import sys
import tarfile
from typing import IO

_TRUTHY_ENV = ("1", "true", "yes", "on")
_FALSY_ENV = ("0", "false", "no", "off")


def resolve_kvm_mode(cli_kvm: bool) -> tuple[bool, bool]:
    """Resolve effective KVM mode and whether the caller explicitly requested KVM."""
    raw = os.environ.get("VICTORIOS_QEMU_KVM", "").strip().lower()
    if cli_kvm or raw in _TRUTHY_ENV:
        return True, True
    if raw in _FALSY_ENV:
        return False, False
    kvm_dev = pathlib.Path("/dev/kvm")
    return kvm_dev.exists() and os.access(kvm_dev, os.R_OK | os.W_OK), False


def resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora, Debian, local, or Homebrew OVMF firmware pair."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    candidates = (
        (
            pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"),
            pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd"),
        ),
        (
            pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"),
            pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd"),
        ),
        (
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_CODE.fd",
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_VARS.fd",
        ),
        (
            pathlib.Path("/opt/homebrew/share/qemu/edk2-x86_64-code.fd"),
            pathlib.Path("/opt/homebrew/share/qemu/edk2-i386-vars.fd"),
        ),
    )
    for code_path, vars_path in candidates:
        if code_path.exists() and vars_path.exists():
            return code_path, vars_path
    return candidates[0]


def kvm_enabled_from_env() -> bool:
    """Return True when VICTORIOS_QEMU_KVM requests hardware KVM acceleration."""
    raw = os.environ.get("VICTORIOS_QEMU_KVM", "").strip().lower()
    return raw in _TRUTHY_ENV


def check_kvm_available() -> bool:
    """Verify that /dev/kvm exists and permits read and write access."""
    kvm_dev = pathlib.Path("/dev/kvm")
    if kvm_dev.exists() and os.access(kvm_dev, os.R_OK | os.W_OK):
        return True
    print(
        "--kvm requested, but /dev/kvm is missing or not read/write accessible",
        file=sys.stderr,
    )
    return False


def _strip_cpu_flag(cmd: list[str]) -> list[str]:
    """Remove any existing `-cpu <model>` pair from a QEMU command list."""
    out: list[str] = []
    idx = 0
    while idx < len(cmd):
        if cmd[idx] == "-cpu" and idx + 1 < len(cmd):
            idx += 2
            continue
        out.append(cmd[idx])
        idx += 1
    return out


def apply_kvm_flags(cmd: list[str], use_kvm: bool) -> list[str]:
    """Insert `-enable-kvm -cpu host` after `-machine <type>` when KVM is enabled."""
    if not use_kvm:
        return cmd
    stripped = _strip_cpu_flag(cmd)
    insert_at = 1
    for idx in range(len(stripped) - 1):
        if stripped[idx] == "-machine":
            insert_at = idx + 2
            break
    return stripped[:insert_at] + ["-enable-kvm", "-cpu", "host"] + stripped[insert_at:]


def parse_qemu_test_args(
    argv: list[str],
    default_smp: int = 1,
    allow_default_build: bool = False,
) -> tuple[pathlib.Path | None, bool, int] | None:
    """Parse `<build_dir> [--kvm] [--smp N]` arguments for QEMU test scripts."""
    parser = argparse.ArgumentParser()
    parser.add_argument("build_dir", nargs="?" if allow_default_build else None)
    parser.add_argument(
        "--kvm",
        action="store_true",
        help="Enable hardware KVM acceleration (-enable-kvm -cpu host).",
    )
    parser.add_argument(
        "--smp",
        type=int,
        default=default_smp,
        help="Number of virtual CPUs passed to QEMU.",
    )
    ns = parser.parse_args(argv[1:])
    if ns.smp < 1:
        print(f"Invalid --smp value: {ns.smp} (must be >= 1)", file=sys.stderr)
        return None
    build_dir = pathlib.Path(ns.build_dir).resolve() if ns.build_dir else None
    use_kvm, _ = resolve_kvm_mode(bool(ns.kvm))
    return build_dir, use_kvm, int(ns.smp)


def extract_safe_tar_member(
    archive: tarfile.TarFile,
    member: tarfile.TarInfo,
) -> IO[bytes] | None:
    """Return a file handle for a regular member inside the archive root."""
    if not member.isfile():
        return None
    root = pathlib.PurePosixPath("/ramdisk")
    norm = pathlib.PurePosixPath(posixpath.normpath(f"/ramdisk/{member.name}"))
    if not norm.is_relative_to(root):
        raise ValueError(f"Unsafe tar member path: {member.name!r}")
    return archive.extractfile(member)


def read_safe_tar_bytes(archive: tarfile.TarFile, member_name: str) -> bytes:
    """Read raw bytes from a named member inside the archive root."""
    info = archive.getmember(member_name)
    handle = extract_safe_tar_member(archive, info)
    if handle is None:
        raise ValueError(f"Missing regular tar member: {member_name!r}")
    return handle.read()
