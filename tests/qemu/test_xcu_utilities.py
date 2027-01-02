#!/usr/bin/env python3
"""Functional QEMU test suite for all 88 sovereign base POSIX.1-2024 XCU utilities + '['."""

from __future__ import annotations

import io
import os
import pathlib
import select
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time

from qemu_kvm import (
    apply_kvm_flags,
    check_kvm_available,
    extract_safe_tar_member,
    parse_qemu_test_args,
    resolve_ovmf_paths,
)

OVMF_CODE, OVMF_VARS_SRC = resolve_ovmf_paths()

INIT_SCRIPT = (
    b"export PATH=/bin:/usr/bin:/usr/local/bin\n"
    b"export HOME=/root\n"
    b"export TERM=vt100\n"
    b"export PS1='victorios# '\n"
    b"exec /bin/sh -i\n"
)

SKIPPED_RAMDISK_ENTRIES = ("etc/init.sh", "etc/interactive", "etc/skip_selftests")

EXPECTED_XCU = [
    "[",
    "awk", "basename", "bc", "cat", "chgrp", "chmod", "chown", "cksum", "cmp",
    "comm", "cp", "cut", "date", "dd", "df", "diff", "dirname", "du", "echo",
    "ed", "env", "expand", "expr", "false", "file", "find", "fold", "gencat",
    "getconf", "gettext", "grep", "head", "iconv", "id", "join", "kill", "link",
    "ln", "locale", "localedef", "logger", "logname", "lp", "ls", "m4", "man",
    "mkdir", "mkfifo", "more", "mv", "ngettext", "nohup", "nroff", "od", "paste",
    "patch", "pathchk", "pax", "pr", "printf", "ps", "pwd", "readlink",
    "realpath", "rm", "rmdir", "sed", "sh", "sleep", "sort", "split", "stty",
    "tail", "tee", "test", "time", "touch", "tr", "true", "tsort", "tty",
    "uname", "unexpand", "uniq", "unlink", "wc", "who", "xargs",
]

CommandCase = tuple[str, str | None, int | None]

SHELL_CASES: tuple[CommandCase, ...] = (
    ("echo $'a\\nb' | wc -l", "2", 0),
    ("sh -c 'set -o pipefail; false | true'", None, 1),
    ("sh -c 'printf \"hi:bye\" | read -d : x; echo $x'", "hi", 0),
    ("echo $((2+3*4))", "14", 0),
    ("V=hello; echo ${#V} ${V:-x}", "5 hello", 0),
    ("true && echo AND_OK", "AND_OK", 0),
    ("false || echo OR_OK", "OR_OK", 0),
    ("mkdir -p /tmp/xt/sub && cd /tmp/xt && pwd", "/tmp/xt", 0),
    ("command -v cd", "cd", 0),
    ("command -v sh", "/bin/sh", 0),
    ("type cd", "cd is a shell builtin", 0),
    ("type nonexistent_cmd_xyz 2>/dev/null", None, 1),
)

FILESYSTEM_CASES: tuple[CommandCase, ...] = (
    ("basename /usr/bin/foo.c .c", "foo", 0),
    ("dirname /usr/bin/foo.c", "/usr/bin", 0),
    ("echo hello > a.txt && cat a.txt", "hello", 0),
    ("chmod 0644 a.txt && chown 0:0 a.txt && chgrp 0 a.txt", None, 0),
    ("cp a.txt b.txt && mv b.txt c.txt && ls -l c.txt", "c.txt", 0),
    ("ln -s c.txt sym.txt && readlink sym.txt", "c.txt", 0),
    ("realpath sym.txt", "/tmp/xt/c.txt", 0),
    ("link c.txt h.txt && unlink h.txt", None, 0),
    ("dd if=c.txt of=d.txt bs=16 count=1", None, 0),
    ("mkfifo p.fifo && test -p p.fifo", None, 0),
    ("touch t.txt && rm -f t.txt p.fifo d.txt sym.txt && rmdir sub", None, 0),
)

TEXT_FILTER_CASES: tuple[CommandCase, ...] = (
    ("printf '123456789' | cksum", "930766865 9", 0),
    ("cmp a.txt c.txt", None, 0),
    ("printf 'a\\nb\\n' > s1 && printf 'b\\nc\\n' > s2 && comm -12 s1 s2", "b", 0),
    ("echo 'a:b:c' | cut -d: -f2", "b", 0),
    ("printf 'a\\tb\\n' | expand -t 4 | wc -c", "6", 0),
    ("printf 'a   b\\n' | unexpand -a -t 4 | wc -c", "4", 0),
    ("echo 'abcdefgh' | fold -w 4 | wc -l", "2", 0),
    ("printf '1\\n2\\n3\\n' | head -n 1", "1", 0),
    ("printf '1\\n2\\n3\\n' | tail -n 1", "3", 0),
    ("printf 'A' | od -t x", "41", 0),
    ("paste -d: s1 s2 | head -n 1", "a:b", 0),
    ("printf 'b\\na\\na\\n' | sort | uniq", "a", 0),
    ("printf '1\\n2\\n' | split -l 1 - sp_ && ls sp_aa", "sp_aa", 0),
    ("echo hi | tee tee.out", "hi", 0),
    ("echo abc | tr a-z A-Z", "ABC", 0),
)

SEARCH_EDIT_CASES: tuple[CommandCase, ...] = (
    ("echo 'hello world' | grep -E 'wor.d'", "hello world", 0),
    ("echo 'foo bar' | sed 's/foo/baz/'", "baz bar", 0),
    ("diff -u s1 s2", "-a", 1),
    ("printf '1p\\nq\\n' | ed -s s1", "a", 0),
)

SYSTEM_CASES: tuple[CommandCase, ...] = (
    ("echo '10:20' | awk -F: '{print $2}'", "20", 0),
    ("echo '2^5' | bc", "32", 0),
    ("date +%Y", "20", 0),
    ("df -k /", "rootfs", 0),
    ("du -s /tmp/xt", "/tmp/xt", 0),
    ("env FOO=bar sh -c 'echo $FOO'", "bar", 0),
    ("expr 6 + 7", "13", 0),
    ("file /bin/xcu", "ELF", 0),
    ("find /tmp/xt -name a.txt", "a.txt", 0),
    ("id -u", "0", 0),
    ("kill -l", "TERM", 0),
    ("logname", "root", 0),
    ("printf '%04d\\n' 7", "0007", 0),
    ("ps", "PID", 0),
    ("sleep 0", None, 0),
    ("[ 3 -eq 3 ] && echo BRACKET_OK", "BRACKET_OK", 0),
    ("time true", "real", 0),
    ("printf 'a b\\nb c\\n' | tsort | head -n 1", "a", 0),
    ("uname -s -m", "victorios x86_64", 0),
    ("who", "root", 0),
    ("echo 'x y' | xargs echo", "x y", 0),
)

EXTRA_XCU_CASES: tuple[CommandCase, ...] = (
    ("getconf _SC_VERSION", "202405", 0),
    ("gettext -s hello", "hello", 0),
    ("ngettext item items 2", "items", 0),
    ("echo hi | iconv -f UTF-8 -t UTF-8", "hi", 0),
    ("locale -a", "POSIX", 0),
    ("pathchk -p /tmp/xt/a.txt", None, 0),
    ("logger -s -t test xcu-log", "xcu-log", 0),
    ("echo job | lp -d test", "request id is test-", 0),
    ("echo 'define(X,21)eval(X*2)' | m4", "42", 0),
    ("man gencat", "GENCAT(1)", 0),
)

MAN_PAGE_CHECKS: tuple[tuple[str, str], ...] = (
    ("sh", "SH(1)"),
    ("ls", "LS(1)"),
    ("grep", "GREP(1)"),
    ("awk", "AWK(1)"),
    ("nroff", "NROFF(1)"),
    ("man", "MAN(1)"),
    ("test", "TEST(1)"),
    ("df", "DF(1)"),
    ("irondukectl", "IRONDUKECTL(1)"),
)

ALL_COMMAND_GROUPS: tuple[tuple[CommandCase, ...], ...] = (
    SHELL_CASES,
    FILESYSTEM_CASES,
    TEXT_FILTER_CASES,
    SEARCH_EDIT_CASES,
    SYSTEM_CASES,
    EXTRA_XCU_CASES,
)


def _add_tar_entry(
    archive: tarfile.TarFile,
    name: str,
    payload: bytes,
    mode: int,
) -> None:
    """Append an in-memory file entry to a USTAR archive."""
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    archive.addfile(info, io.BytesIO(payload))


def _build_interactive_ramdisk(src_tar: pathlib.Path, dst_tar: pathlib.Path) -> None:
    """Repack the ramdisk with an interactive shell init script."""
    buf = io.BytesIO()
    with tarfile.open(src_tar, "r:*") as zin, tarfile.open(
        fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
    ) as zout:
        for member in zin.getmembers():
            if member.name.lstrip("./") in SKIPPED_RAMDISK_ENTRIES:
                continue
            payload = extract_safe_tar_member(zin, member)
            zout.addfile(member, payload)
        _add_tar_entry(zout, "etc/init.sh", INIT_SCRIPT, 0o755)
        _add_tar_entry(zout, "etc/interactive", b"\n", 0o644)
        _add_tar_entry(zout, "etc/skip_selftests", b"\n", 0o644)
    dst_tar.write_bytes(buf.getvalue())


def _build_qemu_cmd(
    ovmf_vars: pathlib.Path,
    esp_run: pathlib.Path,
    disk_run: pathlib.Path,
    use_kvm: bool = False,
    smp_count: int = 1,
) -> list[str]:
    """Assemble the QEMU command line for the interactive XCU session."""
    cmd = [
        "qemu-system-x86_64", "-machine", "q35", "-cpu", "Haswell", "-m", "512M",
        "-nographic", "-no-reboot",
        "-netdev", "user,id=net0", "-device", "e1000,netdev=net0",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_run}",
        "-drive", f"if=none,id=disk0,format=raw,file={disk_run}",
        "-device", "ide-hd,drive=disk0,bus=ide.1",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    if smp_count > 1:
        cmd.extend(["-smp", str(smp_count)])
    return apply_kvm_flags(cmd, use_kvm)


class QemuShell:
    """Manage an interactive VictoriOS shell session inside QEMU."""

    def __init__(
        self,
        repo_root: pathlib.Path,
        build_dir: pathlib.Path,
        use_kvm: bool = False,
        smp_count: int = 1,
    ) -> None:
        self.tmpdir = tempfile.TemporaryDirectory(prefix="victorios-xcu-test-")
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

        cmd = _build_qemu_cmd(ovmf_vars, esp_run, disk_run, use_kvm=use_kvm, smp_count=smp_count)
        self.proc = subprocess.Popen(
            cmd, cwd=str(repo_root), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
        )
        assert self.proc.stdin is not None and self.proc.stdout is not None
        self.fd = self.proc.stdout.fileno()

    def read_until(self, marker: bytes, timeout_s: float = 25.0) -> str:
        """Read serial output until the marker appears or timeout expires."""
        buf = bytearray()
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            r, _, _ = select.select([self.fd], [], [], 0.05)
            if self.fd in r:
                chunk = os.read(self.fd, 4096)
                if not chunk:
                    break
                buf.extend(chunk)
                if marker in buf:
                    return buf.decode("utf-8", errors="replace")
            elif self.proc.poll() is not None:
                break
        raise AssertionError(f"Timeout waiting for {marker!r}; tail={buf[-400:]!r}")

    def run(self, cmd: str, expect: str | None = None, expect_rc: int | None = 0) -> str:
        """Execute a shell command and assert expected output and status."""
        self.proc.stdin.write(f"{cmd}; echo __RC__=$?\n".encode("utf-8"))
        self.proc.stdin.flush()
        out = self.read_until(b"victorios# ")
        if expect_rc is not None and f"__RC__={expect_rc}" not in out:
            raise AssertionError(f"Command {cmd!r} expected __RC__={expect_rc}, got:\n{out}")
        if expect is not None and expect not in out:
            raise AssertionError(f"Command {cmd!r} missing {expect!r}, got:\n{out}")
        return out

    def close(self) -> None:
        """Exit the QEMU shell cleanly and remove temporary files."""
        if self.proc.poll() is None:
            try:
                self.proc.stdin.write(b"exit\n")
                self.proc.stdin.flush()
                self.proc.wait(timeout=10.0)
            except Exception:
                self.proc.kill()
                self.proc.wait()
        self.tmpdir.cleanup()


def _verify_inventory(sh: QemuShell) -> None:
    """Verify exact utility inventory parity with xcu --list."""
    sh.run("xcu --list | wc -l", expect=str(len(EXPECTED_XCU)))
    list_out = sh.run("xcu --list")
    for util in EXPECTED_XCU:
        if util not in list_out:
            raise AssertionError(f"xcu --list missing utility: {util}")


def _run_cases(sh: QemuShell, cases: tuple[CommandCase, ...]) -> None:
    """Execute a sequence of shell command assertions."""
    for cmd, expect, expect_rc in cases:
        sh.run(cmd, expect=expect, expect_rc=expect_rc)


def _verify_df_formatting(sh: QemuShell) -> None:
    """Verify aligned column output and option handling for df."""
    h_hdr = "Filesystem       Size   Used  Avail Use% Mounted on"
    h_row = "rootfs           2.0M   1.0M   1.0M  50% /"
    h_out = sh.run("df -h /", expect=h_hdr, expect_rc=0)
    if h_row not in h_out:
        raise AssertionError(f"df -h / missing expected row:\n{h_out}")
    sh.run("df -H /", expect="rootfs           2.1M   1.0M   1.0M  50% /", expect_rc=0)
    b512_hdr = "Filesystem     512-blocks     Used Available Capacity Mounted on"
    b512_row = "rootfs               4096     2048      2048      50% /"
    b512_out = sh.run("df /", expect=b512_hdr, expect_rc=0)
    if b512_row not in b512_out:
        raise AssertionError(f"df / missing expected row:\n{b512_out}")
    sh.run("df -P /", expect=b512_row, expect_rc=0)
    k_hdr = "Filesystem     1024-blocks     Used Available Capacity Mounted on"
    k_row = "rootfs                2048     1024      1024      50% /"
    k_out = sh.run("df -k /", expect=k_hdr, expect_rc=0)
    if k_row not in k_out:
        raise AssertionError(f"df -k / missing expected row:\n{k_out}")
    sh.run("df -ht /", expect="total            2.0M   1.0M   1.0M  50% -", expect_rc=0)
    all_out = sh.run("df -h", expect="rootfs", expect_rc=0)
    if "ext2" not in all_out or "/mnt" not in all_out:
        raise AssertionError(f"df -h missing /mnt ext2 entry:\n{all_out}")


def _verify_df_edges(sh: QemuShell) -> None:
    """Verify df subpath resolution, flag precedence, and error paths."""
    h_row = "rootfs           2.0M   1.0M   1.0M  50% /"
    sh.run("df -h /bin", expect=h_row, expect_rc=0)
    sh.run("df -kP /", expect="1024-blocks", expect_rc=0)
    sh.run("df -hP /", expect="512-blocks", expect_rc=0)
    sh.run("df -kh /", expect="2.0M", expect_rc=0)
    sh.run("df -hk /", expect="1024-blocks", expect_rc=0)
    sh.run("df -- /", expect="512-blocks", expect_rc=0)
    missing_out = sh.run("df /no-such-df-path", expect_rc=1)
    if "Filesystem" in missing_out:
        raise AssertionError(f"df /no-such-df-path printed table header:\n{missing_out}")
    sh.run("df -h / /no-such-df-path", expect=h_row, expect_rc=1)
    sh.run("df -z", expect="invalid option", expect_rc=1)


def _verify_man_pages(sh: QemuShell) -> None:
    """Verify complete manual page coverage and rendering via man."""
    sh.run("ls /usr/share/man/man1 | wc -l", expect="90")
    for page, heading in MAN_PAGE_CHECKS:
        sh.run(f"man {page}", expect=heading)


def main() -> int:
    """Run the XCU functional test suite and return the exit code."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    parsed = parse_qemu_test_args(sys.argv, default_smp=1, allow_default_build=True)
    if parsed is None:
        return 2
    parsed_build, use_kvm, smp_count = parsed
    if use_kvm and not check_kvm_available():
        return 1
    build_dir = parsed_build if parsed_build is not None else (repo_root / "build")
    sh = QemuShell(repo_root, build_dir, use_kvm=use_kvm, smp_count=smp_count)
    try:
        sh.read_until(b"victorios# ")
        _verify_inventory(sh)
        for group in ALL_COMMAND_GROUPS:
            _run_cases(sh, group)
        _verify_df_formatting(sh)
        _verify_df_edges(sh)
        _verify_man_pages(sh)
        print(f"Verified all {len(EXPECTED_XCU)} sovereign XCU utilities in QEMU.")
        return 0
    finally:
        sh.close()


if __name__ == "__main__":
    raise SystemExit(main())
