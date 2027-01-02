#!/usr/bin/env python3
"""Verify opt-in UEFI GPT rootfs handoff, Trial->Active fallback, and fail-closed halts in QEMU."""

from __future__ import annotations

from dataclasses import dataclass
import pathlib
import shutil
import subprocess
import sys
import tempfile

from qemu_kvm import resolve_ovmf_paths

EXPECTED_EXIT = (0x10 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()


@dataclass(frozen=True)
class BootCase:
    """Parameters describing one QEMU/OVMF Iron Duke boot scenario."""

    name: str
    disk_mode: str
    cfg_text: str | None
    timeout_s: int = 40


def _run_boot_case(
    build_dir: pathlib.Path,
    work_dir: pathlib.Path,
    case: BootCase,
) -> tuple[int | None, str]:
    """Generate a GPT Iron Duke image and boot VictoriOS under QEMU/OVMF."""
    esp_img = work_dir / f"esp-{case.name}.img"
    ext2_img = work_dir / f"ext2-{case.name}.img"
    id_img = work_dir / f"id-{case.name}.img"
    ovmf_vars = work_dir / f"ovmf-{case.name}.fd"
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", ext2_img)
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    subprocess.run(
        [str(build_dir / "ironduke_boot_img_gen"), case.disk_mode, str(id_img)],
        check=True,
    )
    if case.cfg_text is not None:
        cfg_file = work_dir / f"{case.name}.cfg"
        cfg_file.write_text(case.cfg_text, encoding="utf-8")
        subprocess.run(
            ["mcopy", "-o", "-i", str(esp_img), str(cfg_file), "::/EFI/VICTORIOS/ironduke.cfg"],
            check=True,
        )
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35",
        "-device", "intel-iommu,intremap=off",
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
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=case.timeout_s)
        return proc.returncode, proc.stdout
    except subprocess.TimeoutExpired as exc:
        out = exc.stdout.decode("utf-8", errors="replace") if isinstance(exc.stdout, bytes) else (exc.stdout or "")
        return None, out


def _assert_markers(label: str, output: str, required: tuple[str, ...], forbidden: tuple[str, ...] = ()) -> None:
    """Assert required markers appear and forbidden markers remain absent."""
    for marker in required:
        if marker not in output:
            raise RuntimeError(f"{label}: missing marker {marker!r}:\n{output}")
    for marker in forbidden:
        if marker in output:
            raise RuntimeError(f"{label}: unexpected marker {marker!r}:\n{output}")


def _run_all_boot_cases(build_dir: pathlib.Path, work: pathlib.Path) -> None:
    """Execute the four opt-in, fallback, and fail-closed UEFI scenarios."""
    rc1, out1 = _run_boot_case(build_dir, work, BootCase("no-cfg", "healthy", None))
    if rc1 != EXPECTED_EXIT:
        raise RuntimeError(f"no-cfg exit={rc1}:\n{out1}")
    _assert_markers(
        "no-cfg",
        out1,
        ("[VICTORIOS] Microkernel booted", "[VICTORIOS] M6 self-test PASS"),
        ("IronDuke boot: verified rootfs handoff ready",),
    )

    rc2, out2 = _run_boot_case(build_dir, work, BootCase("opt-in", "healthy", "active=10\nfallback=9\n"))
    if rc2 != EXPECTED_EXIT:
        raise RuntimeError(f"opt-in exit={rc2}:\n{out2}")
    _assert_markers(
        "opt-in",
        out2,
        (
            "[VICTORIOS-UEFI] IronDuke boot: verified rootfs handoff ready",
            "[VICTORIOS-UEFI] Verified boot: Iron Duke root digest measured (PCR 10)",
            "[VICTORIOS] Microkernel booted",
            "[VICTORIOS] M6 self-test PASS",
        ),
    )

    fb_cfg = "trial=11\ntrial_armed=1\nactive=10\nfallback=9\n"
    rc3, out3 = _run_boot_case(build_dir, work, BootCase("fallback", "corrupt-trial", fb_cfg))
    if rc3 != EXPECTED_EXIT:
        raise RuntimeError(f"fallback exit={rc3}:\n{out3}")
    _assert_markers(
        "fallback",
        out3,
        (
            "[VICTORIOS-UEFI] IronDuke boot: verified rootfs handoff ready",
            "[VICTORIOS-UEFI] Verified boot: Iron Duke root digest measured (PCR 10)",
            "[VICTORIOS] M6 self-test PASS",
        ),
    )

    rc4, out4 = _run_boot_case(build_dir, work, BootCase("corrupt-all", "corrupt-all", fb_cfg, timeout_s=12))
    if rc4 == EXPECTED_EXIT:
        raise RuntimeError(f"corrupt-all unexpectedly booted cleanly (exit={rc4}):\n{out4}")
    _assert_markers(
        "corrupt-all",
        out4,
        ("[VICTORIOS-UEFI] IronDuke boot: FAIL-CLOSED halt (all Boot Environments failed)",),
        ("[VICTORIOS] Microkernel booted",),
    )


def main() -> int:
    """Run all four opt-in UEFI Iron Duke boot scenarios."""
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <build_dir>", file=sys.stderr)
        return 2
    build_dir = pathlib.Path(sys.argv[1])
    with tempfile.TemporaryDirectory(prefix="victorios-id-boot-") as tmp:
        _run_all_boot_cases(build_dir, pathlib.Path(tmp))
    print("QEMU Iron Duke UEFI boot test passed (4/4 scenarios).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
