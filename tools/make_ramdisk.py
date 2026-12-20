#!/usr/bin/env python3
import argparse
import hashlib
import io
import pathlib
import posixpath
import sys
import tarfile

SOVEREIGN_XCU_UTILITIES = [
    "[",
    "awk",
    "basename",
    "bc",
    "cat",
    "chgrp",
    "chmod",
    "chown",
    "cksum",
    "cmp",
    "comm",
    "cp",
    "cut",
    "date",
    "dd",
    "df",
    "diff",
    "dirname",
    "du",
    "echo",
    "ed",
    "env",
    "expand",
    "expr",
    "false",
    "file",
    "find",
    "fold",
    "gencat",
    "getconf",
    "gettext",
    "grep",
    "head",
    "iconv",
    "id",
    "join",
    "kill",
    "link",
    "ln",
    "locale",
    "localedef",
    "logger",
    "logname",
    "lp",
    "ls",
    "m4",
    "man",
    "mkdir",
    "mkfifo",
    "more",
    "mv",
    "ngettext",
    "nohup",
    "nroff",
    "od",
    "paste",
    "patch",
    "pathchk",
    "pax",
    "pr",
    "printf",
    "ps",
    "pwd",
    "readlink",
    "realpath",
    "rm",
    "rmdir",
    "sed",
    "sh",
    "sleep",
    "sort",
    "split",
    "stty",
    "tail",
    "tee",
    "test",
    "time",
    "touch",
    "tr",
    "true",
    "tsort",
    "tty",
    "uname",
    "unexpand",
    "uniq",
    "unlink",
    "wc",
    "who",
    "xargs",
]


def add_bytes_entry(tar: tarfile.TarFile, name: str, payload: bytes, mode: int = 0o644) -> None:
    info = tarfile.TarInfo(name=name)
    info.size = len(payload)
    info.mode = mode
    info.mtime = 0
    info.uid = 0
    info.gid = 0
    tar.addfile(info, io.BytesIO(payload))


def add_symlink_entry(tar: tarfile.TarFile, name: str, target: str) -> None:
    info = tarfile.TarInfo(name=name)
    info.type = tarfile.SYMTYPE
    info.linkname = target
    info.mode = 0o777
    info.mtime = 0
    info.uid = 0
    info.gid = 0
    tar.addfile(info)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("output_tar_path")
    parser.add_argument("--hello", default="")
    parser.add_argument("--xcu", default="")
    parser.add_argument("--native-smoke", default="")
    parser.add_argument("--man-dir", default="")
    parser.add_argument("--ld-so", default="")
    parser.add_argument("--hello-dynamic", default="")
    parser.add_argument("--libc-so", default="")
    parser.add_argument("--hello-shared", default="")
    parser.add_argument("--libhello-so", default="")
    parser.add_argument("--hello-dlfcn", default="")
    args = parser.parse_args()

    out_path = pathlib.Path(args.output_tar_path).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)

    init_script = (
        b'echo "[XCU] sh started"\n'
        b"uname -s -m\n"
        b"cat /etc/motd\n"
        b"ls /etc\n"
        b"mkdir /tmp/xcudir\n"
        b'echo "pipe-test-ok" | /bin/cat\n'
        b'echo "[XCU] self-test PASS"\n'
    )

    if args.native_smoke and pathlib.Path(args.native_smoke).is_file():
        init_script = init_script.replace(
            b'echo "[XCU] self-test PASS"\n',
            b'/bin/native_libc_smoke.elf || exit 1\necho "[XCU] self-test PASS"\n',
            1,
        )
    if args.hello_dynamic and pathlib.Path(args.hello_dynamic).is_file():
        init_script = init_script.replace(
            b'echo "[XCU] self-test PASS"\n',
            b'/hello_dynamic && echo "[XCU] dynamic loader: OK" || exit 1\n'
            b'echo "[XCU] self-test PASS"\n',
            1,
        )
    if args.hello_shared and pathlib.Path(args.hello_shared).is_file():
        init_script = init_script.replace(
            b'echo "[XCU] self-test PASS"\n',
            b'/hello_shared && echo "[XCU] shared libc: OK" || exit 1\n'
            b'echo "[XCU] self-test PASS"\n',
            1,
        )
    if args.hello_dlfcn and pathlib.Path(args.hello_dlfcn).is_file():
        init_script = init_script.replace(
            b'echo "[XCU] self-test PASS"\n',
            b'/hello_dlfcn && echo "[XCU] dlfcn: OK" || exit 1\n'
            b'echo "[XCU] self-test PASS"\n',
            1,
        )

    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512) as tar:
        add_bytes_entry(tar, "etc/motd", b"Welcome to victorios M5\n")
        add_bytes_entry(
            tar,
            "etc/man.conf",
            b"MANPATH /usr/share/man\n"
            b"DEFINE tbl cat\n"
            b"DEFINE col sh -c cat _\n"
            b"DEFINE nroff nroff -mandoc\n"
            b"DEFINE pager more\n",
        )
        add_bytes_entry(
            tar,
            "etc/passwd",
            b"root:x:0:0:root:/root:/bin/sh\n"
            b"bin:x:1:1:bin:/bin:/bin/false\n"
            b"daemon:x:2:2:daemon:/sbin:/bin/false\n"
            b"nobody:x:65534:65534:nobody:/:/bin/false\n"
            b"testuser:x:1000:1000:testuser:/tmp:/bin/sh\n"
            b"testuser2:x:1001:1001:testuser2:/tmp:/bin/sh\n",
        )
        add_bytes_entry(
            tar,
            "etc/shadow",
            b"root::19000:0:99999:7:::\n"
            b"testuser::19000:0:99999:7:::\n"
            b"testuser2::19000:0:99999:7:::\n",
            mode=0o600,
        )
        add_bytes_entry(
            tar,
            "etc/group",
            b"root:x:0:root\n"
            b"bin:x:1:bin\n"
            b"daemon:x:2:daemon\n"
            b"nobody:x:65534:nobody\n"
            b"testuser:x:1000:testuser\n"
            b"testuser2:x:1001:testuser2\n",
        )
        add_bytes_entry(tar, "etc/gshadow", b"root:::root\n", mode=0o600)
        add_bytes_entry(tar, "etc/shells", b"/bin/sh\n")
        add_bytes_entry(
            tar,
            "etc/hosts",
            b"127.0.0.1 localhost victorios\n"
            b"::1 localhost ip6-localhost ip6-loopback\n"
            b"127.0.0.1 testhost.local testhost\n",
        )
        add_bytes_entry(tar, "etc/resolv.conf", b"nameserver 127.0.0.1\n")
        add_bytes_entry(tar, "etc/protocols", b"ip 0 IP\nicmp 1 ICMP\ntcp 6 TCP\nudp 17 UDP\n")
        add_bytes_entry(
            tar,
            "etc/services",
            b"http 80/tcp\nhttps 443/tcp\ndomain 53/udp\ndomain 53/tcp\nbabel 6696/udp\n",
        )
        add_bytes_entry(tar, "root/.profile", b"export PATH=/bin:/usr/bin\n")
        add_bytes_entry(tar, "bin/readme.txt", b"victorios userland ramdisk\n")
        add_bytes_entry(tar, "etc/init.sh", init_script, mode=0o755)

        if args.hello and pathlib.Path(args.hello).is_file():
            add_bytes_entry(tar, "bin/hello_libc.elf", pathlib.Path(args.hello).read_bytes(), mode=0o755)

        if args.ld_so and pathlib.Path(args.ld_so).is_file():
            add_bytes_entry(tar, "lib/ld-victorios.so.1", pathlib.Path(args.ld_so).read_bytes(), mode=0o755)

        if args.hello_dynamic and pathlib.Path(args.hello_dynamic).is_file():
            add_bytes_entry(tar, "hello_dynamic", pathlib.Path(args.hello_dynamic).read_bytes(), mode=0o755)

        if args.libc_so and pathlib.Path(args.libc_so).is_file():
            add_bytes_entry(tar, "lib/libc.so", pathlib.Path(args.libc_so).read_bytes(), mode=0o755)

        if args.hello_shared and pathlib.Path(args.hello_shared).is_file():
            add_bytes_entry(tar, "hello_shared", pathlib.Path(args.hello_shared).read_bytes(), mode=0o755)

        if args.libhello_so and pathlib.Path(args.libhello_so).is_file():
            add_bytes_entry(tar, "lib/libhello.so", pathlib.Path(args.libhello_so).read_bytes(), mode=0o755)

        if args.hello_dlfcn and pathlib.Path(args.hello_dlfcn).is_file():
            add_bytes_entry(tar, "hello_dlfcn", pathlib.Path(args.hello_dlfcn).read_bytes(), mode=0o755)

        if args.native_smoke and pathlib.Path(args.native_smoke).is_file():
            add_bytes_entry(tar, "bin/native_libc_smoke.elf", pathlib.Path(args.native_smoke).read_bytes(), mode=0o755)

        if args.xcu and pathlib.Path(args.xcu).is_file():
            add_bytes_entry(tar, "bin/xcu", pathlib.Path(args.xcu).read_bytes(), mode=0o755)
            for util in SOVEREIGN_XCU_UTILITIES:
                add_symlink_entry(tar, f"bin/{util}", "xcu")

        if args.man_dir:
            man_dir = pathlib.Path(args.man_dir)
            if man_dir.is_dir():
                for man_file in sorted(man_dir.glob("*.1")):
                    add_bytes_entry(tar, f"usr/share/man/man1/{man_file.name}", man_file.read_bytes(), mode=0o644)

    data = buf.getvalue()
    if len(data) > 4096:
        end = len(data)
        while end > 1024 and data[end - 512 : end] == (b"\x00" * 512):
            end -= 512
        data = data[: min(len(data), end + 1024)]
    out_path.write_bytes(data)

    sha = hashlib.sha256(data).hexdigest()[:16]
    print(f"Wrote {out_path} ({len(data)} bytes, {len(SOVEREIGN_XCU_UTILITIES)} sovereign XCU links, sha256={sha}...)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
