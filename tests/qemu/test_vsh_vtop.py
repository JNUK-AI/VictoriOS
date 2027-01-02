#!/usr/bin/env python3
"""End-to-end QEMU integration test for native VictoriOS vsh and vtop."""

from __future__ import annotations

import json
import os
import pathlib
import select
import shutil
import subprocess
import sys
import tempfile
import time

from qemu_kvm import apply_kvm_flags, check_kvm_available, parse_qemu_test_args, resolve_ovmf_paths
from test_xcu_utilities import _build_interactive_ramdisk

OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()


def _build_qemu_cmd(
    ovmf_vars: pathlib.Path,
    esp_run: pathlib.Path,
    disk_run: pathlib.Path,
    use_kvm: bool = False,
) -> list[str]:
    """Assemble the headless QEMU command line for vsh and vtop checks."""
    cmd = [
        "qemu-system-x86_64",
        "-machine",
        "q35",
        "-cpu",
        "Haswell",
        "-m",
        "512M",
        "-nographic",
        "-no-reboot",
        "-netdev",
        "user,id=net0",
        "-device",
        "e1000,netdev=net0",
        "-drive",
        f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive",
        f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive",
        f"format=raw,file={esp_run}",
        "-drive",
        f"if=none,id=disk0,format=raw,file={disk_run}",
        "-device",
        "ide-hd,drive=disk0,bus=ide.1",
        "-device",
        "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    return apply_kvm_flags(cmd, use_kvm)


class QemuSession:
    """Manage an interactive VictoriOS serial session inside QEMU."""

    def __init__(self, repo_root: pathlib.Path, build_dir: pathlib.Path, use_kvm: bool = False) -> None:
        """Copy runtime images, repack the ramdisk, and spawn QEMU."""
        self.tmpdir = tempfile.TemporaryDirectory(prefix="victorios-vsh-vtop-")
        tmp = pathlib.Path(self.tmpdir.name)
        ovmf_vars = tmp / "OVMF_VARS.fd"
        esp_run = tmp / "esp.img"
        disk_run = tmp / "disk.img"
        ramdisk_run = tmp / "ramdisk.tar"
        shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
        shutil.copyfile(build_dir / "victorios-esp.img", esp_run)
        shutil.copyfile(build_dir / "victorios-disk.img", disk_run)

        _build_interactive_ramdisk(build_dir / "ramdisk.tar", ramdisk_run)
        subprocess.run(
            ["mcopy", "-o", "-i", str(esp_run), str(ramdisk_run), "::/EFI/VICTORIOS/ramdisk.tar"],
            check=True,
        )
        cmd = _build_qemu_cmd(ovmf_vars, esp_run, disk_run, use_kvm=use_kvm)
        self.proc = subprocess.Popen(
            cmd,
            cwd=str(repo_root),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        assert self.proc.stdin is not None and self.proc.stdout is not None
        self.fd = self.proc.stdout.fileno()

    def send(self, payload: bytes) -> None:
        """Write raw bytes to guest serial input and flush immediately."""
        assert self.proc.stdin is not None
        self.proc.stdin.write(payload)
        self.proc.stdin.flush()

    def read_until(self, marker: bytes, timeout_s: float = 30.0) -> str:
        """Read serial output until marker appears or timeout expires."""
        buf = bytearray()
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            ready, _, _ = select.select([self.fd], [], [], 0.05)
            if self.fd in ready:
                chunk = os.read(self.fd, 4096)
                if not chunk:
                    break
                buf.extend(chunk)
                if marker in buf:
                    return buf.decode("utf-8", errors="replace")
            elif self.proc.poll() is not None:
                break
        raise AssertionError(f"Timeout waiting for {marker!r}; tail={buf[-500:]!r}")

    def run(self, cmd: str, expect: str | None = None, expect_rc: int = 0) -> str:
        """Execute a command at the POSIX shell prompt and verify status."""
        self.send(f"{cmd}; echo __RC__=$?\n".encode("utf-8"))
        out = self.read_until(b"victorios# ")
        if f"__RC__={expect_rc}" not in out:
            raise AssertionError(f"Command {cmd!r} expected __RC__={expect_rc}, got:\n{out}")
        if expect is not None and expect not in out:
            raise AssertionError(f"Command {cmd!r} missing {expect!r}, got:\n{out}")
        return out

    def close(self) -> None:
        """Exit the guest shell cleanly and delete temporary images."""
        if self.proc.poll() is None:
            try:
                self.send(b"exit\n")
                self.proc.wait(timeout=10.0)
            except Exception:
                self.proc.kill()
                self.proc.wait()
        self.tmpdir.cleanup()


def _extract_json_block(text: str) -> dict[str, object]:
    """Extract and parse the first complete JSON object from serial output."""
    start = text.find("{")
    end = text.rfind("}")
    if start < 0 or end <= start:
        raise AssertionError(f"Missing JSON object in vtop output:\n{text}")
    parsed = json.loads(text[start : end + 1])
    if not isinstance(parsed, dict):
        raise AssertionError("vtop JSON output must be an object")
    return parsed


def _verify_vsh_noninteractive(sh: QemuSession) -> None:
    """Verify non-interactive vsh version, builtins, and external pipelines."""
    sh.run("/usr/bin/vsh --version", expect="vsh 0.1.0 (VictoriOS)")
    sh.run("command -v vsh", expect="/usr/bin/vsh")
    sh.run("/usr/bin/vsh -c 'echo hello-from-vsh'", expect="hello-from-vsh")
    sh.run("/usr/bin/vsh -c 'uname -s -m'", expect="victorios x86_64")
    sh.run("/usr/bin/vsh -c 'ls /etc | take 3'")
    sh.run("/usr/bin/vsh -c 'tree'", expect="vsh: tree: command not found", expect_rc=127)


def _verify_vtop_noninteractive(sh: QemuSession) -> None:
    """Verify non-interactive vtop version, text snapshot, and JSON snapshot."""
    sh.run("/usr/bin/vtop --version", expect="vtop")
    snap = sh.run("/usr/bin/vtop --once", expect="CPU:")
    for token in ("Memory:", "Domains:", "edac=", "Processes:"):
        if token not in snap:
            raise AssertionError(f"vtop --once missing {token!r}:\n{snap}")
    raw_json = sh.run("/usr/bin/vtop --once --format json")
    payload = _extract_json_block(raw_json)
    for key in ("cpu_pct", "mem_used_kb", "mem_total_kb", "domains", "process_count", "top_processes"):
        if key not in payload:
            raise AssertionError(f"vtop JSON missing key {key!r}: {sorted(payload.keys())}")
    sh.run("/usr/bin/vsh -c 'vtop --once'", expect="Processes:")


def _verify_interactive_tui(sh: QemuSession) -> None:
    """Verify interactive vtop TUI startup, rendering, and clean quit."""
    sh.send(b"/usr/bin/vtop --interval 200; echo __VTOP_RC__=$?\n")
    sh.read_until(b"\x1b[2J", timeout_s=20.0)
    time.sleep(0.3)
    sh.send(b"q")
    out = sh.read_until(b"victorios# ", timeout_s=20.0)
    if "\x1b[?25h" not in out:
        raise AssertionError(f"vtop did not emit cursor-restore sequence:\n{out[-400:]!r}")
    if "__VTOP_RC__=0" not in out:
        raise AssertionError(f"vtop exited with unexpected status:\n{out[-400:]!r}")


def _verify_interactive_vsh_and_vtop(sh: QemuSession) -> None:
    """Verify interactive vsh line editing, launching vtop inside vsh, and exit."""
    sh.send(b"/usr/bin/vsh; echo __VSH_RC__=$?\n")
    sh.read_until(b"vsh> ", timeout_s=20.0)
    time.sleep(0.2)
    sh.send(b"echo interactive-vsh-ok\r")
    sh.read_until(b"\r\ninteractive-vsh-ok\r\n", timeout_s=15.0)
    sh.read_until(b"vsh> ", timeout_s=15.0)
    time.sleep(0.2)
    sh.send(b"vtop --interval 200\r")
    sh.read_until(b"\x1b[2J", timeout_s=20.0)
    time.sleep(0.3)
    sh.send(b"q")
    sh.read_until(b"\x1b[?25h", timeout_s=20.0)
    sh.read_until(b"vsh> ", timeout_s=15.0)
    time.sleep(0.2)
    sh.send(b"exit\r")
    out = sh.read_until(b"victorios# ", timeout_s=20.0)
    if "__VSH_RC__=0" not in out:
        raise AssertionError(f"vsh exited with unexpected status:\n{out[-400:]!r}")


def main() -> int:
    """Run all non-interactive and interactive vsh and vtop checks in QEMU."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    parsed = parse_qemu_test_args(sys.argv, default_smp=1, allow_default_build=True)
    if parsed is None:
        return 2
    parsed_build, use_kvm, _ = parsed
    if use_kvm and not check_kvm_available():
        return 1
    build_dir = parsed_build if parsed_build is not None else (repo_root / "build")
    sh = QemuSession(repo_root, build_dir, use_kvm=use_kvm)
    try:
        sh.read_until(b"victorios# ")
        _verify_vsh_noninteractive(sh)
        _verify_vtop_noninteractive(sh)
        _verify_interactive_tui(sh)
        _verify_interactive_vsh_and_vtop(sh)
        print("Verified native vsh and vtop (non-interactive and interactive) in QEMU.")
        return 0
    finally:
        sh.close()


if __name__ == "__main__":
    raise SystemExit(main())
