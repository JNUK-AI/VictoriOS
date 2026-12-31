#!/usr/bin/env python3
"""Unit tests for tools/make_offline_installer.py RAM-tiered GGUF selection and excludes."""

import json
import pathlib
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
import make_offline_installer as moi  # noqa: E402


def main() -> int:
    """Verify RAM-tiered Qwen3.5 selection, deterministic Merkle root, and driver/opencl exclusion."""
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        build_dir = root / "build"
        out_dir = root / "usb"
        build_dir.mkdir()
        assert moi.bundleMatchedGguf(2048, root) == "none"
        assert moi.bundleMatchedGguf(3072, root) == "Qwen3.5-2B-Q4_K_M.gguf"
        assert moi.bundleMatchedGguf(4096, root) == "Qwen3.5-4B-Q4_K_M.gguf"
        summary = moi.writeUsbImage(build_dir, out_dir, 4096)
        assert summary["selected_gguf"] == "Qwen3.5-4B-Q4_K_M.gguf"
        assert summary["excludes"] == ["opencl", "userspace/drivers"]
        loaded = json.loads((out_dir / "installer_manifest.json").read_text(encoding="utf-8"))
        assert loaded["ext2_merkle_root"] == summary["ext2_merkle_root"]
    print("[PASS] test_offline_installer")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
