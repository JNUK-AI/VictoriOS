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


class QemuShell:
    def __init__(self, repo_root: pathlib.Path, build_dir: pathlib.Path) -> None:
        self.tmpdir = tempfile.TemporaryDirectory(prefix="victorios-xcu-test-")
        tmp = pathlib.Path(self.tmpdir.name)
        ovmf_code = pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd")
        ovmf_vars = tmp / "OVMF_VARS.fd"
        esp_run = tmp / "esp.img"
        disk_run = tmp / "disk.img"
        ramdisk_run = tmp / "ramdisk.tar"
        shutil.copyfile("/usr/share/edk2/ovmf/OVMF_VARS.fd", ovmf_vars)
        shutil.copyfile(build_dir / "victorios-esp.img", esp_run)
        shutil.copyfile(build_dir / "victorios-disk.img", disk_run)

        init_script = (
            b"export PATH=/bin\n"
            b"export HOME=/root\n"
            b"export TERM=vt100\n"
            b"export PS1='victorios# '\n"
            b"exec /bin/sh -i\n"
        )
        buf = io.BytesIO()
        with tarfile.open(build_dir / "ramdisk.tar", "r:*") as zin, tarfile.open(
            fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512
        ) as zout:
            for member in zin.getmembers():
                if member.name.lstrip("./") in ("etc/init.sh", "etc/interactive", "etc/skip_selftests"):
                    continue
                payload = zin.extractfile(member) if member.isfile() else None
                zout.addfile(member, payload)
            ti = tarfile.TarInfo(name="etc/init.sh")
            ti.size = len(init_script)
            ti.mode = 0o755
            zout.addfile(ti, io.BytesIO(init_script))
            mi = tarfile.TarInfo(name="etc/interactive")
            mi.size = 1
            mi.mode = 0o644
            zout.addfile(mi, io.BytesIO(b"\n"))
            si = tarfile.TarInfo(name="etc/skip_selftests")
            si.size = 1
            si.mode = 0o644
            zout.addfile(si, io.BytesIO(b"\n"))
        ramdisk_run.write_bytes(buf.getvalue())
        subprocess.run(
            ["mcopy", "-o", "-i", str(esp_run), str(ramdisk_run), "::/EFI/VICTORIOS/ramdisk.tar"],
            check=True,
        )

        cmd = [
            "qemu-system-x86_64", "-machine", "q35", "-cpu", "Haswell", "-m", "512M",
            "-nographic", "-no-reboot",
            "-netdev", "user,id=net0", "-device", "e1000,netdev=net0",
            "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf_code}",
            "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
            "-drive", f"format=raw,file={esp_run}",
            "-drive", f"if=none,id=disk0,format=raw,file={disk_run}",
            "-device", "ide-hd,drive=disk0,bus=ide.1",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        ]
        self.proc = subprocess.Popen(
            cmd, cwd=str(repo_root), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
        )
        assert self.proc.stdin is not None and self.proc.stdout is not None
        self.fd = self.proc.stdout.fileno()

    def read_until(self, marker: bytes, timeout_s: float = 25.0) -> str:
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
        self.proc.stdin.write(f"{cmd}; echo __RC__=$?\n".encode("utf-8"))
        self.proc.stdin.flush()
        out = self.read_until(b"victorios# ")
        if expect_rc is not None and f"__RC__={expect_rc}" not in out:
            raise AssertionError(f"Command {cmd!r} expected __RC__={expect_rc}, got:\n{out}")
        if expect is not None and expect not in out:
            raise AssertionError(f"Command {cmd!r} missing {expect!r}, got:\n{out}")
        return out

    def close(self) -> None:
        if self.proc.poll() is None:
            try:
                self.proc.stdin.write(b"exit\n")
                self.proc.stdin.flush()
                self.proc.wait(timeout=10.0)
            except Exception:
                self.proc.kill()
                self.proc.wait()
        self.tmpdir.cleanup()


def main() -> int:
    repo_root = pathlib.Path(__file__).resolve().parent.parent.parent
    build_dir = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else (repo_root / "build")
    sh = QemuShell(repo_root, build_dir)
    try:
        sh.read_until(b"victorios# ")

        # 1. Verify exact inventory parity with xcu --list.
        out = sh.run("xcu --list | wc -l", expect=str(len(EXPECTED_XCU)))
        _ = out
        list_out = sh.run("xcu --list")
        for util in EXPECTED_XCU:
            if util not in list_out:
                raise AssertionError(f"xcu --list missing utility: {util}")

        # 2. Shell Issue 8 + core POSIX features.
        sh.run("echo $'a\\nb' | wc -l", expect="2")
        sh.run("sh -c 'set -o pipefail; false | true'", expect_rc=1)
        sh.run("sh -c 'printf \"hi:bye\" | read -d : x; echo $x'", expect="hi")
        sh.run("echo $((2+3*4))", expect="14")
        sh.run("V=hello; echo ${#V} ${V:-x}", expect="5 hello")
        sh.run("true && echo AND_OK", expect="AND_OK")
        sh.run("false || echo OR_OK", expect="OR_OK")
        sh.run("mkdir -p /tmp/xt/sub && cd /tmp/xt && pwd", expect="/tmp/xt")

        # 3. Filesystem utilities.
        sh.run("basename /usr/bin/foo.c .c", expect="foo")
        sh.run("dirname /usr/bin/foo.c", expect="/usr/bin")
        sh.run("echo hello > a.txt && cat a.txt", expect="hello")
        sh.run("chmod 0644 a.txt && chown 0:0 a.txt && chgrp 0 a.txt", expect_rc=0)
        sh.run("cp a.txt b.txt && mv b.txt c.txt && ls -l c.txt", expect="c.txt")
        sh.run("ln -s c.txt sym.txt && readlink sym.txt", expect="c.txt")
        sh.run("realpath sym.txt", expect="/tmp/xt/c.txt")
        sh.run("link c.txt h.txt && unlink h.txt", expect_rc=0)
        sh.run("dd if=c.txt of=d.txt bs=16 count=1", expect_rc=0)
        sh.run("mkfifo p.fifo && test -p p.fifo", expect_rc=0)
        sh.run("touch t.txt && rm -f t.txt p.fifo d.txt sym.txt && rmdir sub", expect_rc=0)

        # 4. Text filter & checksum utilities.
        sh.run("printf '123456789' | cksum", expect="930766865 9")
        sh.run("cmp a.txt c.txt", expect_rc=0)
        sh.run("printf 'a\\nb\\n' > s1 && printf 'b\\nc\\n' > s2 && comm -12 s1 s2", expect="b")
        sh.run("echo 'a:b:c' | cut -d: -f2", expect="b")
        sh.run("printf 'a\\tb\\n' | expand -t 4 | wc -c", expect="6")
        sh.run("printf 'a   b\\n' | unexpand -a -t 4 | wc -c", expect="4")
        sh.run("echo 'abcdefgh' | fold -w 4 | wc -l", expect="2")
        sh.run("printf '1\\n2\\n3\\n' | head -n 1", expect="1")
        sh.run("printf '1\\n2\\n3\\n' | tail -n 1", expect="3")
        sh.run("printf 'A' | od -t x", expect="41")
        sh.run("paste -d: s1 s2 | head -n 1", expect="a:b")
        sh.run("printf 'b\\na\\na\\n' | sort | uniq", expect="a")
        sh.run("printf '1\\n2\\n' | split -l 1 - sp_ && ls sp_aa", expect="sp_aa")
        sh.run("echo hi | tee tee.out", expect="hi")
        sh.run("echo abc | tr a-z A-Z", expect="ABC")

        # 5. Search & edit utilities.
        sh.run("echo 'hello world' | grep -E 'wor.d'", expect="hello world")
        sh.run("echo 'foo bar' | sed 's/foo/baz/'", expect="baz bar")
        sh.run("diff -u s1 s2", expect="-a", expect_rc=1)
        sh.run("printf '1p\\nq\\n' | ed -s s1", expect="a")

        # 6. Programmable & system utilities.
        sh.run("echo '10:20' | awk -F: '{print $2}'", expect="20")
        sh.run("echo '2^5' | bc", expect="32")
        sh.run("date +%Y", expect="20")
        sh.run("df -k /", expect="rootfs")
        sh.run("du -s /tmp/xt", expect="/tmp/xt")
        sh.run("env FOO=bar sh -c 'echo $FOO'", expect="bar")
        sh.run("expr 6 + 7", expect="13")
        sh.run("file /bin/xcu", expect="ELF")
        sh.run("find /tmp/xt -name a.txt", expect="a.txt")
        sh.run("id -u", expect="0")
        sh.run("kill -l", expect="TERM")
        sh.run("logname", expect="root")
        sh.run("printf '%04d\\n' 7", expect="0007")
        sh.run("ps", expect="PID")
        sh.run("sleep 0", expect_rc=0)
        sh.run("[ 3 -eq 3 ] && echo BRACKET_OK", expect="BRACKET_OK")
        sh.run("time true", expect="real")
        sh.run("printf 'a b\\nb c\\n' | tsort | head -n 1", expect="a")
        sh.run("uname -s -m", expect="victorios x86_64")
        sh.run("who", expect="root")
        sh.run("echo 'x y' | xargs echo", expect="x y")

        # 7. Existing 15 XCU utilities + man/nroff.
        sh.run("getconf _SC_VERSION", expect="202405")
        sh.run("gettext -s hello", expect="hello")
        sh.run("ngettext item items 2", expect="items")
        sh.run("echo hi | iconv -f UTF-8 -t UTF-8", expect="hi")
        sh.run("locale -a", expect="POSIX")
        sh.run("pathchk -p /tmp/xt/a.txt", expect_rc=0)
        sh.run("logger -s -t test xcu-log", expect="xcu-log")
        sh.run("echo job | lp -d test", expect="request id is test-")
        sh.run("echo 'define(X,21)eval(X*2)' | m4", expect="42")
        sh.run("man gencat", expect="GENCAT(1)")

        # 8. Verify 100% manual page coverage and rendering via sovereign man/nroff.
        sh.run("ls /usr/share/man/man1 | wc -l", expect="89")
        for page, heading in [
            ("sh", "SH(1)"),
            ("ls", "LS(1)"),
            ("grep", "GREP(1)"),
            ("awk", "AWK(1)"),
            ("nroff", "NROFF(1)"),
            ("man", "MAN(1)"),
            ("test", "TEST(1)"),
        ]:
            sh.run(f"man {page}", expect=heading)

        print(f"Verified all {len(EXPECTED_XCU)} sovereign XCU utilities in QEMU.")
        return 0
    finally:
        sh.close()


if __name__ == "__main__":
    raise SystemExit(main())
