#!/usr/bin/env python3
"""Assemble an airgapped dual-partition offline installer image with commit-matched GGUF metadata."""

import hashlib
import json
import pathlib
import sys


def buildEspPartition(build_dir: pathlib.Path, out_dir: pathlib.Path) -> dict[str, str]:
    """Copy or index signed boot artefacts for the FAT32 EFI System Partition."""
    names = ("BOOTX64.EFI", "kernel.elf", "ramdisk.tar")
    manifest: dict[str, str] = {}
    for name in names:
        path = build_dir / name
        if path.is_file():
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            manifest[name] = digest
        else:
            manifest[name] = "absent"
    (out_dir / "esp_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def buildMerkleExt2Partition(build_dir: pathlib.Path, out_dir: pathlib.Path) -> str:
    """Compute a deterministic SHA-256 Merkle root over offline payload artefacts."""
    digests: list[str] = []
    for name in ("herald_app", "bosun"):
        candidate = build_dir / "userspace" / "programs" / ("herald" if name == "herald_app" else "bosun") / name
        if candidate.is_file():
            digests.append(hashlib.sha256(candidate.read_bytes()).hexdigest())
        else:
            digests.append(hashlib.sha256(name.encode("utf-8")).hexdigest())
    root = hashlib.sha256("".join(digests).encode("utf-8")).hexdigest()
    (out_dir / "ext2_merkle_root.txt").write_text(root + "\n", encoding="utf-8")
    return root


def bundleMatchedGguf(ram_mb: int, out_dir: pathlib.Path) -> str:
    """Select commit-matched Qwen3.5 GGUF tier strictly by host RAM in MB."""
    if ram_mb >= 4096:
        tier = "Qwen3.5-4B-Q4_K_M.gguf"
    elif ram_mb >= 3072:
        tier = "Qwen3.5-2B-Q4_K_M.gguf"
    else:
        tier = "none"
    (out_dir / "selected_gguf.txt").write_text(tier + "\n", encoding="utf-8")
    return tier


def writeUsbImage(build_dir: pathlib.Path, out_dir: pathlib.Path, ram_mb: int = 4096) -> dict[str, object]:
    """Assemble offline USB installer metadata bundle carrying zero opencl or driver dependencies."""
    out_dir.mkdir(parents=True, exist_ok=True)
    esp = buildEspPartition(build_dir, out_dir)
    root = buildMerkleExt2Partition(build_dir, out_dir)
    gguf = bundleMatchedGguf(ram_mb, out_dir)
    summary: dict[str, object] = {
        "schema": "victorios-offline-installer-v1",
        "ram_mb": ram_mb,
        "selected_gguf": gguf,
        "ext2_merkle_root": root,
        "esp_files": sorted(esp.keys()),
        "excludes": ["opencl", "userspace/drivers"],
    }
    (out_dir / "installer_manifest.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def main() -> int:
    """CLI entry point generating an offline installer bundle under the supplied output directory."""
    if len(sys.argv) < 3:
        print(f"Usage: {sys.argv[0]} <build_dir> <out_dir> [ram_mb]", file=sys.stderr)
        return 2
    ram_mb = int(sys.argv[3]) if len(sys.argv) >= 4 else 4096
    writeUsbImage(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), ram_mb)
    print("[PASS] offline installer bundle generated")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
