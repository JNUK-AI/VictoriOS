#!/usr/bin/env python3
"""Verify that Iron Duke submodule headers compile freestanding with zero host STL."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile

EXPECTED_URL = "https://github.com/JNUK-AI/Iron-Duke.git"
REPRESENTATIVE_HEADERS = (
    "ironduke/disk/DiskGeometry.hpp",
    "ironduke/security/Blake3Hasher.hpp",
    "ironduke/raid/VdevPoolTopology.hpp",
    "ironduke/cow/ShadowBTree.hpp",
    "ironduke/posix/InodeRecord.hpp",
    "ironduke/boot/RootfsHandoffWire.hpp",
    "ironduke/access/CapabilityBadge.hpp",
    "ironduke/cas/TensorSharedWindow.hpp",
    "ironduke/workspace/SnapshotEngine.hpp",
    "ironduke/meta/VectorSimilarityIndex.hpp",
    "ironduke/ipc/SmpServerDispatcher.hpp",
    "ironduke/cli/CommandRouter.hpp",
)


def verify_submodule_layout(repo_root: pathlib.Path) -> pathlib.Path:
    """Confirm the submodule URL, header root, and non-recursive checkout."""
    gitmodules = (repo_root / ".gitmodules").read_text(encoding="utf-8")
    if EXPECTED_URL not in gitmodules or "path = external/fs/ironduke" not in gitmodules:
        raise RuntimeError("Missing external/fs/ironduke submodule entry in .gitmodules")

    sub_root = repo_root / "external" / "fs" / "ironduke"
    inc_root = sub_root / "include"
    if not (inc_root / "ironduke" / "disk" / "DiskGeometry.hpp").is_file():
        raise RuntimeError(f"Iron Duke headers missing under {inc_root}")
    if (sub_root / "tools" / "vanguard" / "vanguard.py").exists():
        raise RuntimeError("Nested tools/vanguard must stay uninitialised inside external/fs/ironduke")
    return inc_root


def compile_freestanding_umbrella(inc_root: pathlib.Path, cxx_compiler: str) -> None:
    """Compile representative headers from all twelve Iron Duke modules freestanding."""
    for rel_header in REPRESENTATIVE_HEADERS:
        if not (inc_root / rel_header).is_file():
            raise RuntimeError(f"Missing representative header: {rel_header}")

    lines = [f'#include "{hdr}"' for hdr in REPRESENTATIVE_HEADERS]
    lines.append("int ironduke_freestanding_smoke_anchor() { return 0; }")
    source = "\n".join(lines) + "\n"

    with tempfile.TemporaryDirectory(prefix="ironduke_smoke_") as tmp_dir:
        src_path = pathlib.Path(tmp_dir) / "umbrella.cpp"
        src_path.write_text(source, encoding="utf-8")
        cmd = [
            cxx_compiler,
            "-std=c++23",
            "--target=x86_64-unknown-none-elf",
            "-ffreestanding",
            "-nostdinc++",
            "-Wall",
            "-Wextra",
            "-Werror",
            f"-I{inc_root}",
            "-fsyntax-only",
            str(src_path),
        ]
        result = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if result.returncode != 0:
            raise RuntimeError(
                f"Freestanding compile failed (rc={result.returncode}):\n{result.stderr}"
            )


def main(argv: list[str]) -> int:
    """Run the Iron Duke submodule layout and freestanding header smoke check."""
    if len(argv) != 3:
        sys.stderr.write(f"Usage: {argv[0]} <repo_root> <cxx_compiler>\n")
        return 2
    repo_root = pathlib.Path(argv[1]).resolve()
    cxx_compiler = argv[2]
    inc_root = verify_submodule_layout(repo_root)
    compile_freestanding_umbrella(inc_root, cxx_compiler)
    print(f"[PASS] Iron Duke freestanding smoke passed ({len(REPRESENTATIVE_HEADERS)} modules)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
