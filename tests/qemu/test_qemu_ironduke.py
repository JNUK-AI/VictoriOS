#!/usr/bin/env python3
"""Verify secondary Iron Duke /mnt/ironduke mount and /usr/bin/irondukectl in QEMU (-smp 1 and -smp 4)."""

from __future__ import annotations

import io
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile

from qemu_kvm import extract_safe_tar_member, resolve_ovmf_paths

EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()


def _patch_ramdisk_for_irondukectl(src_tar: pathlib.Path, dst_tar: pathlib.Path) -> None:
    """Append a live /usr/bin/irondukectl conformance check into /etc/init.sh."""
    hook = (
        b'/usr/bin/irondukectl --no-colour --json conformance || exit 1\n'
        b'echo "[IRONDUKE] ctl conformance: OK"\n'
    )
    marker = b'echo "[XCU] self-test PASS"\n'
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            data = extract_safe_tar_member(zin, member)
            if member.name.lstrip("./") == "etc/init.sh" and data is not None:
                body = data.read()
                if marker in body:
                    body = body.replace(marker, hook + marker, 1)
                info = tarfile.TarInfo(name=member.name)
                info.size = len(body)
                info.mode = member.mode
                zout.addfile(info, io.BytesIO(body))
            else:
                zout.addfile(member, data)
    dst_tar.write_bytes(buf.getvalue())


def _build_mount_qemu_cmd(
    smp: int,
    ovmf_vars: pathlib.Path,
    esp_img: pathlib.Path,
    ext2_img: pathlib.Path,
    id_img: pathlib.Path,
) -> list[str]:
    """Assemble the QEMU command line with ext2 (ide.1) and Iron Duke (ide.2)."""
    return [
        "qemu-system-x86_64",
        "-machine", "q35",
        "-device", "intel-iommu,intremap=off",
        "-smp", str(smp),
        "-m", "256M",
        "-nographic",
        "-no-reboot",
        "-netdev", "user,id=net0",
        "-device", "e1000,netdev=net0",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_img}",
        "-drive", f"if=none,id=disk0,format=raw,file={ext2_img}",
        "-device", "ide-hd,drive=disk0,bus=ide.1",
        "-drive", f"if=none,id=ironduke0,format=raw,file={id_img}",
        "-device", "ide-hd,drive=ironduke0,bus=ide.2",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]


def _verify_mount_output(smp: int, output: str) -> None:
    """Assert all mount and live irondukectl markers appear without escape bytes."""
    required = (
        "[VICTORIOS] Blk AHCI: OK",
        "[VICTORIOS] VFS ext2 /mnt: OK",
        "[VICTORIOS] IronDuke server: OK",
        "[VICTORIOS] IronDuke volume mounted: OK",
        "[VICTORIOS] VFS IronDuke /mnt/ironduke: OK",
        "[IRONDUKE] ctl conformance: OK",
        "[VICTORIOS] M6 self-test PASS",
    )
    for marker in required:
        if marker not in output:
            raise RuntimeError(f"SMP-{smp} missing marker {marker!r}:\n{output}")
    ctl_lines = [ln for ln in output.splitlines() if '"label":"ok"' in ln and '"code":0' in ln]
    if not ctl_lines:
        raise RuntimeError(f"SMP-{smp} missing irondukectl JSON conformance line:\n{output}")
    if any("\x1b" in ln for ln in ctl_lines):
        raise RuntimeError(f"SMP-{smp} unexpected ANSI escape in irondukectl output: {ctl_lines!r}")


def _run_mount_scenario(build_dir: pathlib.Path, work_dir: pathlib.Path, smp: int) -> None:
    """Boot VictoriOS with ext2 (ide.1) and Iron Duke (ide.2) and verify markers."""
    esp_img = work_dir / f"esp-smp{smp}.img"
    ext2_img = work_dir / f"ext2-smp{smp}.img"
    id_img = work_dir / f"ironduke-smp{smp}.img"
    ovmf_vars = work_dir / f"ovmf-smp{smp}.fd"
    ramdisk_img = work_dir / f"ramdisk-smp{smp}.tar"
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", ext2_img)
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    _patch_ramdisk_for_irondukectl(build_dir / "ramdisk.tar", ramdisk_img)
    subprocess.run(
        ["mcopy", "-o", "-i", str(esp_img), str(ramdisk_img), "::/EFI/VICTORIOS/ramdisk.tar"],
        check=True,
    )
    mkfs_proc = subprocess.run(
        [str(build_dir / "irondukectl-host"), "--no-colour", "--json", "mkfs", str(id_img)],
        capture_output=True,
        text=True,
        timeout=30,
    )
    if mkfs_proc.returncode != 0:
        raise RuntimeError(f"irondukectl-host mkfs failed: {mkfs_proc.stdout} {mkfs_proc.stderr}")

    cmd = _build_mount_qemu_cmd(smp, ovmf_vars, esp_img, ext2_img, id_img)
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if proc.returncode != EXPECTED_EXIT:
        raise RuntimeError(f"SMP-{smp} QEMU exit={proc.returncode} (expected {EXPECTED_EXIT}):\n{proc.stdout}")
    _verify_mount_output(smp, proc.stdout)


def main() -> int:
    """Run secondary mount tests under both -smp 1 and -smp 4."""
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <build_dir>", file=sys.stderr)
        return 2
    build_dir = pathlib.Path(sys.argv[1])
    with tempfile.TemporaryDirectory(prefix="victorios-id-mnt-") as tmp:
        work = pathlib.Path(tmp)
        _run_mount_scenario(build_dir, work, 1)
        _run_mount_scenario(build_dir, work, 4)
    print("QEMU Iron Duke mount test passed (-smp 1 and -smp 4).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
