#!/usr/bin/env python3
"""Inject synthetic `#MC` machine-check faults via `QMP` and verify kernel handling."""

from __future__ import annotations

from dataclasses import dataclass
import io
import json
import pathlib
import shutil
import socket
import subprocess
import sys
import tarfile
import tempfile
import time

from qemu_kvm import apply_kvm_flags, check_kvm_available, parse_qemu_test_args, resolve_ovmf_paths

EXPECTED_FAILURE_EXIT = (0x11 << 1) | 1
OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()
READY_MARKER = "[MCE-READY]"
INIT_SCRIPT = b'echo "[MCE-READY]"\nsleep 15\n'
READY_TIMEOUT_S = 30.0
EXIT_TIMEOUT_S = 15.0


@dataclass(frozen=True)
class MceScenario:
    """Definition of one `QMP` machine-check injection scenario."""

    name: str
    hmp_command: str
    expected_mc_line: str
    requires_ap: bool = False


SCENARIOS: tuple[MceScenario, ...] = (
    MceScenario(
        name="bsp_timer_uc",
        hmp_command="mce 0 1 0xbe00000000800400 0x1 0xdeadbeef000 0x0",
        expected_mc_line=(
            "[VICTORIOS] #MC bank=0x0000000000000001 cat=0x0000000000000004 "
            "cod=0x0000000000000400 uc=0x0000000000000001 addr=0x00000deadbeef000"
        ),
    ),
    MceScenario(
        name="ap_mem_uc",
        hmp_command="mce 1 2 0xbe00000000800090 0x1 0xcafebabe000 0x0",
        expected_mc_line=(
            "[VICTORIOS] #MC bank=0x0000000000000002 cat=0x0000000000000001 "
            "cod=0x0000000000000090 uc=0x0000000000000001 addr=0x00000cafebabe000"
        ),
        requires_ap=True,
    ),
    MceScenario(
        name="broadcast_cache_uc",
        hmp_command="mce -b 0 3 0xbe00000000800134 0x1 0x12345000 0x0",
        expected_mc_line=(
            "[VICTORIOS] #MC bank=0x0000000000000003 cat=0x0000000000000002 "
            "cod=0x0000000000000134 uc=0x0000000000000001 addr=0x0000000012345000"
        ),
    ),
)


def _add_tar_bytes(tar: tarfile.TarFile, name: str, data: bytes, mode: int) -> None:
    """Append one deterministic `USTAR` file entry to `tar`."""
    info = tarfile.TarInfo(name=name)
    info.size = len(data)
    info.mode = mode
    info.mtime = 0
    info.uid = 0
    info.gid = 0
    tar.addfile(info, io.BytesIO(data))


def _build_mce_ramdisk(base_tar: pathlib.Path, out_tar: pathlib.Path) -> None:
    """Create a test ramdisk that prints the readiness marker and sleeps."""
    buf = io.BytesIO()
    skipped = {"etc/init.sh", "etc/interactive", "etc/skip_selftests"}
    with tarfile.open(base_tar, "r:") as src, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as dst:
        for member in src.getmembers():
            if member.name.lstrip("./") in skipped:
                continue
            handle = src.extractfile(member) if member.isfile() else None  # clean-allow: PY_ARCHIVE_PATH_TRAVERSAL
            dst.addfile(member, handle)
        _add_tar_bytes(dst, "etc/skip_selftests", b"\n", 0o644)
        _add_tar_bytes(dst, "etc/init.sh", INIT_SCRIPT, 0o755)
    out_tar.write_bytes(buf.getvalue())


def _prepare_scenario_images(build_dir: pathlib.Path, work: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path]:
    """Copy writable disk and firmware images and install the `#MC` ramdisk."""
    esp_img = work / "mce-esp.img"
    disk_img = work / "mce-disk.img"
    ovmf_vars = work / "OVMF_VARS_MCE.fd"
    tar_img = work / "mce.tar"
    shutil.copyfile(build_dir / "victorios-esp.img", esp_img)
    shutil.copyfile(build_dir / "victorios-disk.img", disk_img)
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    _build_mce_ramdisk(build_dir / "ramdisk.tar", tar_img)
    subprocess.run(
        ["mcopy", "-o", "-i", str(esp_img), str(tar_img), "::/EFI/VICTORIOS/ramdisk.tar"],
        check=True,
    )
    return esp_img, disk_img, ovmf_vars


def _build_qemu_cmd(
    images: tuple[pathlib.Path, pathlib.Path, pathlib.Path],
    qmp_sock: pathlib.Path,
    use_kvm: bool,
    smp_count: int,
) -> list[str]:
    """Assemble the `QEMU` command line with a `QMP` Unix socket."""
    esp_img, disk_img, ovmf_vars = images
    cmd = [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-cpu",
        "Haswell",
        "-m",
        "512M",
        "-smp",
        str(smp_count),
        "-nographic",
        "-no-reboot",
        "-serial",
        "stdio",
        "-monitor",
        "none",
        "-qmp",
        f"unix:{qmp_sock},server,nowait",
        "-device",
        "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-drive",
        f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive",
        f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive",
        f"if=ide,format=raw,file={esp_img}",
        "-drive",
        f"if=none,id=vd0,format=raw,file={disk_img}",
        "-device",
        "virtio-blk-pci,drive=vd0",
    ]
    return apply_kvm_flags(cmd, use_kvm)


def _qmp_command(handle: io.BufferedRWPair, payload: dict[str, object]) -> dict[str, object]:
    """Send one `QMP` request and wait for its synchronous reply."""
    handle.write((json.dumps(payload) + "\n").encode("utf-8"))
    for _ in range(32):
        raw = handle.readline()
        if not raw:
            raise RuntimeError("QMP socket closed before returning a command reply")
        msg = json.loads(raw.decode("utf-8", errors="replace"))
        if "return" in msg or "error" in msg:
            return msg
    raise RuntimeError("QMP command exceeded async event skip bound")


def _inject_hmp_mce(qmp_sock: pathlib.Path, hmp_command: str) -> str | None:
    """Connect to `QMP`, negotiate capabilities, and send one `mce` command."""
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(5.0)
    try:
        sock.connect(str(qmp_sock))
        handle = sock.makefile("rwb", buffering=0)
        _ = handle.readline()
        caps = _qmp_command(handle, {"execute": "qmp_capabilities"})
        if "error" in caps:
            return f"qmp_capabilities failed: {caps['error']}"
        resp = _qmp_command(
            handle,
            {"execute": "human-monitor-command", "arguments": {"command-line": hmp_command}},
        )
        if "error" in resp:
            return f"human-monitor-command failed: {resp['error']}"
        ret_text = str(resp.get("return", "")).strip()
        if ret_text:
            return f"HMP mce rejected: {ret_text}"
        return None
    except (OSError, ValueError, RuntimeError) as exc:
        return str(exc)
    finally:
        sock.close()


def _wait_for_ready(proc: subprocess.Popen[str], lines: list[str]) -> bool:
    """Stream `QEMU` serial output until the guest emits the ready marker."""
    deadline = time.monotonic() + READY_TIMEOUT_S
    assert proc.stdout is not None
    while time.monotonic() < deadline:
        line = proc.stdout.readline()
        if not line:
            return False
        lines.append(line)
        if READY_MARKER in line:
            return True
    return False


def _verify_scenario_output(scenario: MceScenario, returncode: int, output: str) -> bool:
    """Assert the failure exit code and exact `#MC` serial lines."""
    if returncode != EXPECTED_FAILURE_EXIT:
        print(
            f"[{scenario.name}] Unexpected QEMU exit code {returncode}, expected {EXPECTED_FAILURE_EXIT}",
            file=sys.stderr,
        )
        print(output, file=sys.stderr)
        return False
    required = (
        scenario.expected_mc_line,
        "[VICTORIOS] Unexpected interrupt vector=0x0000000000000012",
        "[VICTORIOS] M3 self-test FAIL",
    )
    for marker in required:
        if marker not in output:
            print(f"[{scenario.name}] Missing marker: {marker!r}", file=sys.stderr)
            print(output, file=sys.stderr)
            return False
    mc_count = output.count("[VICTORIOS] #MC ")
    if mc_count != 1:
        print(f"[{scenario.name}] Expected exactly 1 #MC line, saw {mc_count}", file=sys.stderr)
        print(output, file=sys.stderr)
        return False
    return True


def _run_scenario(
    build_dir: pathlib.Path,
    scenario: MceScenario,
    use_kvm: bool,
    smp_count: int,
) -> bool:
    """Execute one live `#MC` injection scenario inside a temporary workspace."""
    with tempfile.TemporaryDirectory(prefix="victorios-mce-") as tmp:
        work = pathlib.Path(tmp)
        images = _prepare_scenario_images(build_dir, work)
        qmp_sock = work / "qmp.sock"
        cmd = _build_qemu_cmd(images, qmp_sock, use_kvm, smp_count)
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        lines: list[str] = []
        if not _wait_for_ready(proc, lines):
            proc.kill()
            rest, _ = proc.communicate()
            lines.append(rest)
            print(f"[{scenario.name}] Guest did not reach {READY_MARKER}", file=sys.stderr)
            print("".join(lines), file=sys.stderr)
            return False
        err = _inject_hmp_mce(qmp_sock, scenario.hmp_command)
        if err is not None:
            proc.kill()
            _ = proc.communicate()
            print(f"[{scenario.name}] QMP injection error: {err}", file=sys.stderr)
            return False
        try:
            rest, _ = proc.communicate(timeout=EXIT_TIMEOUT_S)
            lines.append(rest)
        except subprocess.TimeoutExpired:
            proc.kill()
            rest, _ = proc.communicate()
            lines.append(rest)
            print(f"[{scenario.name}] Timed out waiting for guest halt", file=sys.stderr)
            print("".join(lines), file=sys.stderr)
            return False
        return _verify_scenario_output(scenario, proc.returncode, "".join(lines))


def _validate_inputs(build_dir: pathlib.Path) -> bool:
    """Check required images and `OVMF` firmware files exist."""
    required = (
        build_dir / "victorios-esp.img",
        build_dir / "victorios-disk.img",
        build_dir / "ramdisk.tar",
        OVMF_CODE,
        OVMF_VARS_SRC,
    )
    for path in required:
        if not path.exists():
            print(f"Missing required file: {path}", file=sys.stderr)
            return False
    return True


def main() -> int:
    """Run all applicable `#MC` injection scenarios and report the verdict."""
    parsed = parse_qemu_test_args(sys.argv, default_smp=4)
    if parsed is None or parsed[0] is None:
        return 2
    build_dir, use_kvm, smp_count = parsed
    if use_kvm and not check_kvm_available():
        return 1
    if not _validate_inputs(build_dir):
        return 1

    active = [sc for sc in SCENARIOS if smp_count >= 2 or not sc.requires_ap]
    mode = "KVM" if use_kvm else "TCG"
    for scenario in active:
        ok = _run_scenario(build_dir, scenario, use_kvm, smp_count)
        if not ok:
            return 1
        print(f"[PASS] {scenario.name} ({mode}, -smp {smp_count})")
    print(f"QEMU #MC injection test passed ({len(active)}/{len(active)}, {mode}, -smp {smp_count}).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
