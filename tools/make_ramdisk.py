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


STATIC_RAMDISK_ENTRIES: tuple[tuple[str, bytes, int], ...] = (
    ("etc/motd", b"Welcome to victorios M5\n", 0o644),
    (
        "etc/edac.conf",
        b"# VictoriOS Software RAM EDAC configuration\n"
        b"boot.screen = quick\n"
        b"boot.screen_max_frames = 64\n"
        b"scrub.pages_per_tick = 16\n"
        b"scrub.clflush = true\n"
        b"kernel.codec = secded64\n"
        b"kernel.enforce = scrub_ro\n"
        b"kernel.on_ue = panic\n"
        b"servers.codec = secded64\n"
        b"servers.enforce = cold_seal\n"
        b"servers.ce_threshold = 1\n"
        b"servers.on_ue = sigbus\n"
        b"userspace.codec = crc32c\n"
        b"userspace.enforce = scrub_ro\n"
        b"userspace.ce_threshold = 2\n"
        b"userspace.on_ue = sigbus\n",
        0o644,
    ),
    (
        "etc/redundancy.conf",
        b"# VictoriOS (V, K, S) Redundancy Group configuration\n"
        b"redundancy.enabled = true\n"
        b"redundancy.default_heartbeat_ticks = 500\n"
        b"redundancy.default_inflight_ticks = 50\n"
        b"group.drv.service_id = 1\n"
        b"group.drv.voters = 1\n"
        b"group.drv.quorum = 1\n"
        b"group.drv.standbys = 1\n"
        b"group.drv.simplex = false\n"
        b"group.drv.edac_ue_cutover = true\n"
        b"group.drv.distinct_cpu = true\n"
        b"group.blk.service_id = 2\n"
        b"group.blk.voters = 1\n"
        b"group.blk.quorum = 1\n"
        b"group.blk.standbys = 1\n"
        b"group.blk.simplex = false\n"
        b"group.blk.edac_ue_cutover = true\n"
        b"group.blk.distinct_cpu = true\n"
        b"group.net.service_id = 4\n"
        b"group.net.voters = 2\n"
        b"group.net.quorum = 2\n"
        b"group.net.standbys = 1\n"
        b"group.net.simplex = true\n"
        b"group.net.edac_ue_cutover = true\n"
        b"group.net.distinct_cpu = true\n"
        b"group.vfs.service_id = 3\n"
        b"group.vfs.voters = 3\n"
        b"group.vfs.quorum = 2\n"
        b"group.vfs.standbys = 1\n"
        b"group.vfs.simplex = true\n"
        b"group.vfs.edac_ue_cutover = true\n"
        b"group.vfs.distinct_cpu = true\n"
        b"group.posix.service_id = 5\n"
        b"group.posix.voters = 1\n"
        b"group.posix.quorum = 1\n"
        b"group.posix.standbys = 1\n"
        b"group.posix.simplex = true\n"
        b"group.posix.edac_ue_cutover = true\n"
        b"group.posix.distinct_cpu = true\n",
        0o644,
    ),
    (
        "etc/man.conf",
        b"MANPATH /usr/share/man\n"
        b"DEFINE tbl cat\n"
        b"DEFINE col sh -c cat _\n"
        b"DEFINE nroff nroff -mandoc\n"
        b"DEFINE pager more\n",
        0o644,
    ),
    (
        "etc/passwd",
        b"root:x:0:0:root:/root:/bin/sh\n"
        b"bin:x:1:1:bin:/bin:/bin/false\n"
        b"daemon:x:2:2:daemon:/:/bin/false\n"
        b"nobody:x:65534:65534:nobody:/:/bin/false\n"
        b"testuser:x:1000:1000:testuser:/tmp:/bin/sh\n"
        b"testuser2:x:1001:1001:testuser2:/tmp:/bin/sh\n",
        0o644,
    ),
    (
        "etc/shadow",
        b"root::19000:0:99999:7:::\n"
        b"testuser::19000:0:99999:7:::\n"
        b"testuser2::19000:0:99999:7:::\n",
        0o600,
    ),
    (
        "etc/group",
        b"root:x:0:root\n"
        b"bin:x:1:bin\n"
        b"daemon:x:2:daemon\n"
        b"nobody:x:65534:nobody\n"
        b"testuser:x:1000:testuser\n"
        b"testuser2:x:1001:testuser2\n",
        0o644,
    ),
    ("etc/gshadow", b"root:::root\n", 0o600),
    ("etc/shells", b"/bin/sh\n/usr/bin/vsh\n", 0o644),
    (
        "etc/hosts",
        b"127.0.0.1 localhost victorios\n"
        b"::1 localhost ip6-localhost ip6-loopback\n"
        b"127.0.0.1 testhost.local testhost\n",
        0o644,
    ),
    ("etc/resolv.conf", b"nameserver 127.0.0.1\n", 0o644),
    ("etc/protocols", b"ip 0 IP\nicmp 1 ICMP\ntcp 6 TCP\nudp 17 UDP\n", 0o644),
    (
        "etc/services",
        b"http 80/tcp\nhttps 443/tcp\ndomain 53/udp\ndomain 53/tcp\nbabel 6696/udp\n",
        0o644,
    ),
    ("root/.profile", b"export PATH=/bin:/usr/bin:/usr/local/bin\n", 0o644),
)

INIT_SMOKE_HOOKS: tuple[tuple[str, bytes], ...] = (
    ("native_smoke", b"/usr/libexec/tests/native_libc_smoke.elf || exit 1\n"),
    ("hello_dynamic", b'/usr/libexec/tests/hello_dynamic && echo "[XCU] dynamic loader: OK" || exit 1\n'),
    ("hello_shared", b'/usr/libexec/tests/hello_shared && echo "[XCU] shared libc: OK" || exit 1\n'),
    ("hello_dlfcn", b'/usr/libexec/tests/hello_dlfcn && echo "[XCU] dlfcn: OK" || exit 1\n'),
)

OPTIONAL_BINARY_ENTRIES: tuple[tuple[str, str], ...] = (
    ("svcctl", "bin/svcctl"),
    ("ld_so", "lib/ld-victorios.so.1"),
    ("libc_so", "lib/libc.so"),
    ("irondukectl", "usr/bin/irondukectl"),
    ("vsh", "usr/bin/vsh"),
    ("vtop", "usr/bin/vtop"),
    ("hello", "usr/libexec/tests/hello_libc.elf"),
    ("native_smoke", "usr/libexec/tests/native_libc_smoke.elf"),
    ("hello_dynamic", "usr/libexec/tests/hello_dynamic"),
    ("hello_shared", "usr/libexec/tests/hello_shared"),
    ("hello_dlfcn", "usr/libexec/tests/hello_dlfcn"),
    ("libhello_so", "usr/libexec/tests/libhello.so"),
)

DEFAULT_SVC_MANIFESTS: tuple[tuple[str, bytes], ...] = (
    (
        "herald.json",
        b'{\n'
        b'  "name": "herald",\n'
        b'  "version": 2,\n'
        b'  "binary": "/usr/bin/herald",\n'
        b'  "pledge": ["compute", "stdio", "loopback", "fs_read"],\n'
        b'  "unveil": [{"path": "/usr/share/bosun/models", "rights": "r"}],\n'
        b'  "sockets": [{"protocol": "tcp", "direction": "inbound", "port": 8080, "loopback_only": true}],\n'
        b'  "service": {\n'
        b'    "supervisor": "root",\n'
        b'    "tier": "standby",\n'
        b'    "criticality": "important",\n'
        b'    "readiness_mode": "notify_fd",\n'
        b'    "stdio": "ring",\n'
        b'    "provides": [{"kind": "tcp_socket", "name": "herald.http", "port": 8080, "loopback_only": true}],\n'
        b'    "requires": [{"kind": "vfs_path", "path": "/usr/share/bosun/models"}]\n'
        b'  }\n'
        b'}\n',
    ),
    (
        "bosun.json",
        b'{\n'
        b'  "name": "bosun",\n'
        b'  "version": 2,\n'
        b'  "binary": "/usr/bin/bosun",\n'
        b'  "pledge": ["stdio", "loopback", "fs_read"],\n'
        b'  "unveil": [{"path": "/usr/share/bosun", "rights": "r"}, {"path": "/proc", "rights": "r"}],\n'
        b'  "sockets": [{"protocol": "tcp", "direction": "outbound", "port": 8080, "loopback_only": true}],\n'
        b'  "service": {\n'
        b'    "supervisor": "herald",\n'
        b'    "tier": "supervised",\n'
        b'    "criticality": "optional",\n'
        b'    "readiness_mode": "immediate",\n'
        b'    "stdio": "ring",\n'
        b'    "requires": [{"kind": "tcp_socket", "name": "herald.http", "port": 8080, "loopback_only": true}]\n'
        b'  }\n'
        b'}\n',
    ),
    (
        "console_sh.json",
        b'{\n'
        b'  "name": "console_sh",\n'
        b'  "version": 2,\n'
        b'  "binary": "/bin/sh",\n'
        b'  "pledge": ["stdio", "fs_read", "fs_write", "exec"],\n'
        b'  "service": {\n'
        b'    "supervisor": "root",\n'
        b'    "tier": "supervised",\n'
        b'    "criticality": "critical",\n'
        b'    "readiness_mode": "immediate",\n'
        b'    "stdio": "console"\n'
        b'  }\n'
        b'}\n',
    ),
)


RELIABILITY_PROFILES: dict[str, tuple[bytes, bytes]] = {
    "performance": (
        b"# VictoriOS profile: performance (EDAC disabled)\n"
        b"boot.screen = off\n"
        b"boot.screen_max_frames = 0\n"
        b"scrub.pages_per_tick = 0\n"
        b"scrub.clflush = false\n"
        b"kernel.codec = off\n"
        b"kernel.enforce = scrub_ro\n"
        b"kernel.on_ue = log\n"
        b"servers.codec = off\n"
        b"servers.enforce = scrub_ro\n"
        b"servers.ce_threshold = 1\n"
        b"servers.on_ue = log\n"
        b"userspace.codec = off\n"
        b"userspace.enforce = scrub_ro\n"
        b"userspace.ce_threshold = 1\n"
        b"userspace.on_ue = log\n",
        b"# VictoriOS profile: performance (redundancy disabled)\n"
        b"redundancy.enabled = false\n"
        b"redundancy.default_heartbeat_ticks = 500\n"
        b"redundancy.default_inflight_ticks = 50\n",
    ),
    "aging_ram": (
        b"# VictoriOS profile: aging_ram\n"
        b"boot.screen = quick\n"
        b"boot.screen_max_frames = 128\n"
        b"scrub.pages_per_tick = 16\n"
        b"scrub.clflush = true\n"
        b"kernel.codec = secded64\n"
        b"kernel.enforce = scrub_ro\n"
        b"kernel.on_ue = panic\n"
        b"servers.codec = secded64\n"
        b"servers.enforce = cold_seal\n"
        b"servers.ce_threshold = 1\n"
        b"servers.on_ue = sigbus\n"
        b"userspace.codec = crc32c\n"
        b"userspace.enforce = scrub_ro\n"
        b"userspace.ce_threshold = 2\n"
        b"userspace.on_ue = sigbus\n",
        b"# VictoriOS profile: aging_ram\n"
        b"redundancy.enabled = true\n"
        b"redundancy.default_heartbeat_ticks = 500\n"
        b"redundancy.default_inflight_ticks = 50\n"
        b"group.drv.service_id = 1\n"
        b"group.drv.voters = 1\n"
        b"group.drv.quorum = 1\n"
        b"group.drv.standbys = 1\n"
        b"group.drv.simplex = false\n"
        b"group.drv.edac_ue_cutover = true\n"
        b"group.drv.distinct_cpu = true\n"
        b"group.blk.service_id = 2\n"
        b"group.blk.voters = 1\n"
        b"group.blk.quorum = 1\n"
        b"group.blk.standbys = 1\n"
        b"group.blk.simplex = false\n"
        b"group.blk.edac_ue_cutover = true\n"
        b"group.blk.distinct_cpu = true\n"
        b"group.net.service_id = 4\n"
        b"group.net.voters = 2\n"
        b"group.net.quorum = 2\n"
        b"group.net.standbys = 1\n"
        b"group.net.simplex = true\n"
        b"group.net.edac_ue_cutover = true\n"
        b"group.net.distinct_cpu = true\n"
        b"group.vfs.service_id = 3\n"
        b"group.vfs.voters = 1\n"
        b"group.vfs.quorum = 1\n"
        b"group.vfs.standbys = 1\n"
        b"group.vfs.simplex = true\n"
        b"group.vfs.edac_ue_cutover = true\n"
        b"group.vfs.distinct_cpu = true\n"
        b"group.posix.service_id = 5\n"
        b"group.posix.voters = 1\n"
        b"group.posix.quorum = 1\n"
        b"group.posix.standbys = 1\n"
        b"group.posix.simplex = true\n"
        b"group.posix.edac_ue_cutover = true\n"
        b"group.posix.distinct_cpu = true\n",
    ),
    "extreme_assurance": (
        b"# VictoriOS profile: extreme_assurance\n"
        b"boot.screen = march_clflush\n"
        b"boot.screen_max_frames = 128\n"
        b"scrub.pages_per_tick = 32\n"
        b"scrub.clflush = true\n"
        b"kernel.codec = secded64\n"
        b"kernel.enforce = scrub_ro\n"
        b"kernel.on_ue = panic\n"
        b"servers.codec = replica_crc\n"
        b"servers.enforce = cold_seal\n"
        b"servers.ce_threshold = 1\n"
        b"servers.on_ue = sigbus\n"
        b"userspace.codec = secded64\n"
        b"userspace.enforce = cold_seal\n"
        b"userspace.ce_threshold = 1\n"
        b"userspace.on_ue = sigbus\n",
        b"# VictoriOS profile: extreme_assurance\n"
        b"redundancy.enabled = true\n"
        b"redundancy.default_heartbeat_ticks = 100\n"
        b"redundancy.default_inflight_ticks = 25\n"
        b"group.drv.service_id = 1\n"
        b"group.drv.voters = 1\n"
        b"group.drv.quorum = 1\n"
        b"group.drv.standbys = 1\n"
        b"group.drv.simplex = false\n"
        b"group.drv.edac_ue_cutover = true\n"
        b"group.drv.distinct_cpu = true\n"
        b"group.blk.service_id = 2\n"
        b"group.blk.voters = 1\n"
        b"group.blk.quorum = 1\n"
        b"group.blk.standbys = 1\n"
        b"group.blk.simplex = false\n"
        b"group.blk.edac_ue_cutover = true\n"
        b"group.blk.distinct_cpu = true\n"
        b"group.net.service_id = 4\n"
        b"group.net.voters = 2\n"
        b"group.net.quorum = 2\n"
        b"group.net.standbys = 1\n"
        b"group.net.simplex = true\n"
        b"group.net.edac_ue_cutover = true\n"
        b"group.net.distinct_cpu = true\n"
        b"group.vfs.service_id = 3\n"
        b"group.vfs.voters = 3\n"
        b"group.vfs.quorum = 2\n"
        b"group.vfs.standbys = 1\n"
        b"group.vfs.simplex = true\n"
        b"group.vfs.edac_ue_cutover = true\n"
        b"group.vfs.distinct_cpu = true\n"
        b"group.posix.service_id = 5\n"
        b"group.posix.voters = 1\n"
        b"group.posix.quorum = 1\n"
        b"group.posix.standbys = 1\n"
        b"group.posix.simplex = true\n"
        b"group.posix.edac_ue_cutover = true\n"
        b"group.posix.distinct_cpu = true\n",
    ),
}


def resolve_static_payload(name: str, default_payload: bytes, args: argparse.Namespace) -> bytes:
    """Resolve config overrides for etc/edac.conf and etc/redundancy.conf."""
    if name == "etc/edac.conf":
        if args.edac_conf and pathlib.Path(args.edac_conf).is_file():
            return pathlib.Path(args.edac_conf).read_bytes()
        if args.reliability_profile in RELIABILITY_PROFILES:
            return RELIABILITY_PROFILES[args.reliability_profile][0]
    if name == "etc/redundancy.conf":
        if args.redundancy_conf and pathlib.Path(args.redundancy_conf).is_file():
            return pathlib.Path(args.redundancy_conf).read_bytes()
        if args.reliability_profile in RELIABILITY_PROFILES:
            return RELIABILITY_PROFILES[args.reliability_profile][1]
    return default_payload


def parse_args() -> argparse.Namespace:
    """Parse command-line arguments for ramdisk generation."""
    parser = argparse.ArgumentParser()
    parser.add_argument("output_tar_path")
    parser.add_argument("--hello", default="")
    parser.add_argument("--svcctl", default="")
    parser.add_argument("--xcu", default="")
    parser.add_argument("--native-smoke", default="")
    parser.add_argument("--irondukectl", default="")
    parser.add_argument("--man-dir", default="")
    parser.add_argument("--ld-so", default="")
    parser.add_argument("--hello-dynamic", default="")
    parser.add_argument("--libc-so", default="")
    parser.add_argument("--hello-shared", default="")
    parser.add_argument("--libhello-so", default="")
    parser.add_argument("--hello-dlfcn", default="")
    parser.add_argument(
        "--reliability-profile",
        choices=("custom", "performance", "aging_ram", "extreme_assurance"),
        default="custom",
    )
    parser.add_argument("--edac-conf", default="")
    parser.add_argument("--redundancy-conf", default="")
    parser.add_argument("--os-spec", default="")
    parser.add_argument("--vsh", default="")
    parser.add_argument("--vtop", default="")
    return parser.parse_args()


def build_init_script(args: argparse.Namespace) -> bytes:
    """Generate the /etc/init.sh script with optional smoke-test hooks."""
    pass_marker = b'echo "[XCU] self-test PASS"\n'
    init_script = (
        b'echo "[XCU] sh started"\n'
        b"uname -s -m\n"
        b"cat /etc/motd\n"
        b"ls /etc\n"
        b"mkdir /tmp/xcudir\n"
        b'echo "pipe-test-ok" | /bin/cat\n'
        + pass_marker
    )
    for attr_name, hook_cmd in INIT_SMOKE_HOOKS:
        src_path = getattr(args, attr_name)
        if src_path and pathlib.Path(src_path).is_file():
            init_script = init_script.replace(pass_marker, hook_cmd + pass_marker, 1)
    return init_script


def add_optional_binaries(tar: tarfile.TarFile, args: argparse.Namespace) -> None:
    """Add optional ELF binaries and sovereign XCU utility links to the tar archive."""
    has_selftests = False
    for attr_name, tar_name in OPTIONAL_BINARY_ENTRIES:
        src_path = getattr(args, attr_name)
        if src_path and pathlib.Path(src_path).is_file():
            add_bytes_entry(tar, tar_name, pathlib.Path(src_path).read_bytes(), mode=0o755)
            if tar_name.startswith("usr/libexec/tests/"):
                has_selftests = True
    if has_selftests:
        add_bytes_entry(tar, "usr/libexec/tests/readme.txt", b"victorios userland ramdisk\n", mode=0o644)

    if args.xcu and pathlib.Path(args.xcu).is_file():
        add_bytes_entry(tar, "bin/xcu", pathlib.Path(args.xcu).read_bytes(), mode=0o755)
        for util in SOVEREIGN_XCU_UTILITIES:
            add_symlink_entry(tar, f"bin/{util}", "xcu")


def add_default_service_generation(tar: tarfile.TarFile) -> None:
    """Package immutable generation 1 manifests and bundle under /etc/svc/generations/1/."""
    bundle_parts = [b"# VictoriOS immutable service generation 1\ngeneration 1\n"]
    for filename, payload in DEFAULT_SVC_MANIFESTS:
        add_bytes_entry(tar, f"etc/svc/generations/1/{filename}", payload, mode=0o644)
        bundle_parts.append(b"---\n")
        bundle_parts.append(payload)
    add_bytes_entry(tar, "etc/svc/generations/1/generation.bundle", b"".join(bundle_parts), mode=0o644)
    add_symlink_entry(tar, "etc/svc/generations/current", "1")


def add_man_pages(tar: tarfile.TarFile, man_dir_str: str) -> None:
    """Add section-1 manual pages from the configured directory."""
    if not man_dir_str:
        return
    man_dir = pathlib.Path(man_dir_str)
    if not man_dir.is_dir():
        return
    for man_file in sorted(man_dir.glob("*.1")):
        add_bytes_entry(tar, f"usr/share/man/man1/{man_file.name}", man_file.read_bytes(), mode=0o644)


def trim_tar_padding(data: bytes) -> bytes:
    """Trim redundant trailing zero blocks while preserving the tar terminator."""
    if len(data) <= 4096:
        return data
    end = len(data)
    while end > 1024 and data[end - 512 : end] == (b"\x00" * 512):
        end -= 512
    return data[: min(len(data), end + 1024)]


def main() -> int:
    """Build the USTAR ramdisk image and report its SHA-256 digest."""
    args = parse_args()
    out_path = pathlib.Path(args.output_tar_path).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)

    init_script = build_init_script(args)
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512) as tar:
        for name, payload, mode in STATIC_RAMDISK_ENTRIES:
            resolved = resolve_static_payload(name, payload, args)
            add_bytes_entry(tar, name, resolved, mode=mode)
        add_bytes_entry(tar, "etc/init.sh", init_script, mode=0o755)
        add_default_service_generation(tar)
        if args.os_spec and pathlib.Path(args.os_spec).is_file():
            add_bytes_entry(tar, "usr/share/bosun/os_spec.json", pathlib.Path(args.os_spec).read_bytes(), mode=0o644)
        add_optional_binaries(tar, args)
        add_man_pages(tar, args.man_dir)

    data = trim_tar_padding(buf.getvalue())
    out_path.write_bytes(data)

    sha = hashlib.sha256(data).hexdigest()[:16]
    print(f"Wrote {out_path} ({len(data)} bytes, {len(SOVEREIGN_XCU_UTILITIES)} sovereign XCU links, sha256={sha}...)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
