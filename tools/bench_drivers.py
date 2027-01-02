#!/usr/bin/env python3
"""Build and run the VictoriOS driver microbenchmark suite in QEMU."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import io
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import time
from typing import Any

from bench_core_os_assurance import extract_safe_tar_member
from bench_core_os import (
    BENCH_COMPILE_FLAGS,
    BENCH_LINK_FLAGS,
    BenchStreamParser,
    LD_LLD,
    OVMF_CODE,
    OVMF_VARS_SRC,
    QEMU_SUCCESS_EXIT,
    _stream_qemu_output,
    get_clang_resource_dir,
    get_git_head,
)
from bench_core_os_report import (
    CLANG,
    aggregate_runs,
    check_compare_env,
    collect_binary_sizes,
    collect_host_env,
    print_table,
)

_VFIO_BDF_RE = re.compile(r"^(?:[0-9a-fA-F]{4}:)?[0-9a-fA-F]{2}:[0-9a-fA-F]{2}\.[0-7]$")


@dataclass(frozen=True)
class DriverBenchConfig:
    """Configuration values for one driver benchmark invocation."""

    profile: str
    smp: int
    timeout_s: int
    kvm: bool
    runs: int
    skip_selftests: bool
    vfio_bdfs: tuple[str, ...]
    no_e1000: bool
    memory: str


def compile_driver_bench(repo_root: pathlib.Path, build_dir: pathlib.Path, bench_dir: pathlib.Path) -> pathlib.Path:
    """Compile and link the freestanding driver benchmark binary."""
    bench_dir.mkdir(parents=True, exist_ok=True)
    src = repo_root / "tests" / "bench" / "driver_bench.c"
    obj = bench_dir / "driver_bench.o"
    elf = bench_dir / "driver_bench.elf"
    clang_res = get_clang_resource_dir()
    libc_inc = repo_root / "libc" / "include"
    libc_dir = build_dir / "libc"

    subprocess.run(
        [
            CLANG,
            *BENCH_COMPILE_FLAGS,
            "-isystem",
            str(libc_inc),
            "-isystem",
            f"{clang_res}/include",
            "-c",
            str(src),
            "-o",
            str(obj),
        ],
        check=True,
    )
    subprocess.run(
        [
            LD_LLD,
            *BENCH_LINK_FLAGS,
            "-o",
            str(elf),
            str(libc_dir / "crti.o"),
            str(libc_dir / "crt0_pic.o"),
            str(obj),
            str(libc_dir / "libc_pic.a"),
            str(libc_dir / "crtn.o"),
        ],
        check=True,
    )
    return elf


def build_driver_ramdisk(
    src_tar: pathlib.Path,
    bench_elf: pathlib.Path,
    dst_tar: pathlib.Path,
    skip_selftests: bool,
) -> None:
    """Insert driver_bench and its init script into a USTAR ramdisk image."""
    init_script = b'/bin/driver_bench || exit 1\necho "[BENCH] ALL_DONE"\n'
    bench_bytes = bench_elf.read_bytes()
    buf = io.BytesIO()
    skipped = ("etc/init.sh", "etc/interactive", "etc/skip_selftests", "bin/driver_bench")
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            zout.addfile(member, extract_safe_tar_member(zin, member))
        _append_tar_file(zout, "bin/driver_bench", bench_bytes, 0o755)
        _append_tar_file(zout, "etc/init.sh", init_script, 0o755)
        if skip_selftests:
            _append_tar_file(zout, "etc/skip_selftests", b"\n", 0o644)
    dst_tar.write_bytes(buf.getvalue())


def _append_tar_file(archive: tarfile.TarFile, name: str, payload: bytes, mode: int) -> None:
    """Append one file payload into an open USTAR archive."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    archive.addfile(info, io.BytesIO(payload))


def _append_profile_devices(cmd: list[str], config: DriverBenchConfig) -> None:
    """Append profile-specific PCI devices to a QEMU command list."""
    if config.profile == "platform":
        cmd.extend([
            "-audiodev", "none,id=aud0",
            "-device", "qemu-xhci,id=xhci0",
            "-device", "usb-kbd,bus=xhci0.0",
            "-device", "ich9-usb-ehci1,id=ehci0",
            "-device", "usb-mouse,bus=ehci0.0",
            "-device", "usb-ehci,id=ehci1",
            "-device", "usb-mouse,bus=ehci1.0",
            "-device", "ich9-intel-hda,id=hda0",
            "-device", "hda-duplex,bus=hda0.0,audiodev=aud0",
            "-netdev", "user,id=net0",
            "-device", "e1000,netdev=net0",
        ])
        return
    if config.profile == "i210":
        cmd.extend([
            "-netdev", "user,id=net0",
            "-device", "pcie-root-port,id=igb_rp1,chassis=1,slot=1",
            "-device", "igb,netdev=net0,bus=igb_rp1",
            "-netdev", "user,id=net1",
            "-device", "pcie-root-port,id=igb_rp2,chassis=2,slot=2",
            "-device", "igb,netdev=net1,bus=igb_rp2",
        ])
        return
    if not config.no_e1000:
        cmd.extend(["-netdev", "user,id=net0", "-device", "e1000,netdev=net0"])
    for idx, bdf in enumerate(config.vfio_bdfs, start=1):
        port_id = f"vfio_rp{idx}"
        cmd.extend([
            "-device", f"pcie-root-port,id={port_id},chassis={idx},slot={idx}",
            "-device", f"vfio-pci,host={bdf},bus={port_id}",
        ])


def _build_qemu_cmd(
    config: DriverBenchConfig,
    ovmf_vars: pathlib.Path,
    esp_img: pathlib.Path,
    disk_img: pathlib.Path,
) -> list[str]:
    """Assemble the QEMU command line for one driver benchmark profile."""
    iommu = "intel-iommu,intremap=off,caching-mode=on" if config.vfio_bdfs else "intel-iommu,intremap=off"
    cmd = ["qemu-system-x86_64", "-machine", "q35"]
    if config.kvm:
        cmd.extend(["-enable-kvm", "-cpu", "host"])
    cmd.extend(["-device", iommu, "-smp", str(config.smp), "-m", config.memory, "-nographic", "-no-reboot"])
    _append_profile_devices(cmd, config)
    cmd.extend([
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_img}",
        "-drive", f"if=none,id=disk0,format=raw,file={disk_img}",
        "-device", "ide-hd,drive=disk0,bus=ide.1",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ])
    return cmd


def run_once(
    build_dir: pathlib.Path,
    bench_dir: pathlib.Path,
    ramdisk_tar: pathlib.Path,
    config: DriverBenchConfig,
) -> dict[str, Any]:
    """Run one QEMU driver benchmark pass and return collected metrics."""
    ovmf_vars = bench_dir / f"drv-bench-{config.profile}-VARS.fd"
    esp_img = bench_dir / f"drv-bench-{config.profile}-esp.img"
    disk_img = bench_dir / f"drv-bench-{config.profile}-disk.img"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
    subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(ramdisk_tar), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)

    cmd = _build_qemu_cmd(config, ovmf_vars, esp_img, disk_img)
    t_start = time.monotonic()
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
    parser = BenchStreamParser(t_boot_start=t_start)
    rc = _stream_qemu_output(proc, parser, t_start + config.timeout_s, config.timeout_s)
    total_wall_ms = (time.monotonic() - t_start) * 1000.0
    if not parser.all_done or parser.failed_count != 0 or rc != QEMU_SUCCESS_EXIT:
        tail = "\n".join(parser.recent_lines[-40:])
        raise RuntimeError(
            f"Driver benchmark failed: all_done={parser.all_done}, passed={parser.passed_count}, "
            f"failed={parser.failed_count}, qemu_rc={rc}\n--- Serial tail ---\n{tail}"
        )
    return {
        "boot_to_userspace_ms": round(parser.boot_to_userspace_ms or 0.0, 3),
        "total_wall_ms": round(total_wall_ms, 3),
        "passed": parser.passed_count,
        "failed": parser.failed_count,
        "benchmarks": parser.results,
    }


def _parse_args(repo_root: pathlib.Path) -> argparse.Namespace:
    """Parse command-line options for driver benchmarks."""
    parser = argparse.ArgumentParser(description="Run VictoriOS driver microbenchmarks in QEMU.")
    parser.add_argument("--profile", choices=("platform", "i210", "vfio"), default="platform")
    parser.add_argument("--build-dir", default=str(repo_root / "build"))
    parser.add_argument("--build", action="store_true")
    parser.add_argument("--smp", type=int, default=1)
    parser.add_argument("--runs", type=int, default=1)
    parser.add_argument("--timeout", type=int, default=180)
    parser.add_argument("--memory", default="256M")
    parser.add_argument("--skip-selftests", action="store_true")
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--vfio-pci", action="append", default=[])
    parser.add_argument("--no-e1000", action="store_true")
    parser.add_argument("--save", default="")
    parser.add_argument("--compare", default="")
    parser.add_argument("--allow-cross-host", action="store_true")
    return parser.parse_args()


def _validate_args(args: argparse.Namespace, build_dir: pathlib.Path) -> int | None:
    """Validate CLI parameters and required build artefacts."""
    if args.kvm and (not pathlib.Path("/dev/kvm").exists() or not os.access("/dev/kvm", os.R_OK | os.W_OK)):
        print("--kvm requested, but /dev/kvm is missing or inaccessible", file=sys.stderr)
        return 1
    if args.runs < 1:
        print("--runs must be >= 1", file=sys.stderr)
        return 2
    for bdf in args.vfio_pci:
        if not _VFIO_BDF_RE.fullmatch(bdf.strip()):
            print(f"Invalid VFIO PCI BDF: {bdf!r}", file=sys.stderr)
            return 2
    if args.build:
        subprocess.run(["cmake", "--build", str(build_dir)], check=True)
    needed = (build_dir / "victorios-esp.img", build_dir / "victorios-disk.img", build_dir / "ramdisk.tar", OVMF_CODE)
    for item in needed:
        if not item.exists():
            print(f"Missing required artefact: {item}", file=sys.stderr)
            return 1
    return None


def _load_compare_report(
    args: argparse.Namespace,
    host_env: dict[str, Any],
) -> tuple[dict[str, Any] | None, list[str], bool]:
    """Load comparison JSON and verify host compatibility when requested."""
    if not args.compare:
        return None, [], True
    compare_data = json.loads(pathlib.Path(args.compare).read_text(encoding="utf-8"))
    mismatches = check_compare_env(args.smp, args.kvm, host_env, compare_data)
    if mismatches and not args.allow_cross_host:
        print("Refusing mismatched comparison (pass --allow-cross-host to override).", file=sys.stderr)
        return None, mismatches, False
    return compare_data, mismatches, True


def main() -> int:
    """Build, run, save, and report driver microbenchmarks."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    args = _parse_args(repo_root)
    build_dir = pathlib.Path(args.build_dir).resolve()
    if (err := _validate_args(args, build_dir)) is not None:
        return err

    host_env = collect_host_env(kvm=args.kvm)
    compare_data, mismatches, ok = _load_compare_report(args, host_env)
    if not ok:
        return 3

    config = DriverBenchConfig(
        profile=args.profile,
        smp=args.smp,
        timeout_s=args.timeout,
        kvm=args.kvm,
        runs=args.runs,
        skip_selftests=args.skip_selftests,
        vfio_bdfs=tuple(b.strip() for b in args.vfio_pci),
        no_e1000=args.no_e1000,
        memory=args.memory,
    )
    bench_dir = build_dir / "benchmarks"
    elf = compile_driver_bench(repo_root, build_dir, bench_dir)
    ramdisk = bench_dir / f"bench-drivers-{config.profile}-ramdisk.tar"
    build_driver_ramdisk(build_dir / "ramdisk.tar", elf, ramdisk, config.skip_selftests)

    runs_data = [run_once(build_dir, bench_dir, ramdisk, config) for _ in range(config.runs)]
    report = {
        "git_head": get_git_head(repo_root),
        "profile": config.profile,
        "smp": config.smp,
        "kvm": config.kvm,
        "runs": config.runs,
        "host_env": host_env,
        "binary_sizes_bytes": collect_binary_sizes(build_dir),
        **aggregate_runs(runs_data),
    }
    if args.save:
        save_path = pathlib.Path(args.save)
        save_path.parent.mkdir(parents=True, exist_ok=True)
        save_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print_table(report, compare_data, cross_host_mismatches=mismatches)
    if args.save:
        print(f"\nSaved JSON report to {args.save}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
