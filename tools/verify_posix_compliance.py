#!/usr/bin/env python3
from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import io
import json
import os
import pathlib
import posixpath
import re
import shutil
import subprocess
import sys
import tarfile
from typing import Any


ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILD_DIR = ROOT / "build"
LIBC_INC_DIR = ROOT / "libc" / "include"
LIBC_BUILD_DIR = BUILD_DIR / "libc"
POSIX_TESTS_DIR = ROOT / "tests" / "posix"
OUT_DIR = BUILD_DIR / "posix_compliance"
BINS_DIR = OUT_DIR / "posix_bins"

CLANG = "/usr/bin/clang"
LD_LLD = "/usr/bin/ld.lld"
OVMF_CODE = pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd")
OVMF_VARS_SRC = pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")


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


def build_temp_ramdisk(
    tar_path: pathlib.Path,
    init_script: bytes,
    extra_files: list[tuple[str, bytes, int]],
    helpers: dict[str, bytes] | None = None,
    include_locales: bool = True,
) -> None:
    xcu_bytes = (BUILD_DIR / "xcu.elf").read_bytes()
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512) as tar:
        add_bytes_entry(tar, "etc/motd", b"Welcome to victorios M5\n", 0o644)
        add_bytes_entry(
            tar,
            "etc/man.conf",
            b"MANPATH /usr/share/man\n"
            b"DEFINE tbl cat\n"
            b"DEFINE col sh -c cat _\n"
            b"DEFINE nroff nroff -mandoc\n"
            b"DEFINE pager more\n",
            0o644,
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
            0o644,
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
            0o644,
        )
        add_bytes_entry(tar, "etc/shells", b"/bin/sh\n", 0o644)
        add_bytes_entry(
            tar,
            "etc/hosts",
            b"127.0.0.1 localhost victorios\n"
            b"::1 localhost ip6-localhost ip6-loopback\n"
            b"127.0.0.1 testhost.local testhost\n",
            0o644,
        )
        add_bytes_entry(tar, "etc/resolv.conf", b"nameserver 127.0.0.1\n", 0o644)
        add_bytes_entry(tar, "etc/protocols", b"ip 0 IP\nicmp 1 ICMP\ntcp 6 TCP\nudp 17 UDP\n", 0o644)
        add_bytes_entry(tar, "etc/services", b"http 80/tcp\nhttps 443/tcp\ndomain 53/udp\ndomain 53/tcp\nbabel 6696/udp\n", 0o644)
        add_bytes_entry(tar, "root/.profile", b"export PATH=/bin:/usr/bin\n", 0o644)
        add_bytes_entry(tar, "bin/readme.txt", b"victorios userland ramdisk\n", 0o644)
        add_bytes_entry(tar, "etc/init.sh", init_script, 0o755)
        add_bytes_entry(tar, "bin/xcu", xcu_bytes, 0o755)
        for util in SOVEREIGN_XCU_UTILITIES:
            add_symlink_entry(tar, f"bin/{util}", "xcu")
        man_dir = ROOT / "docs" / "man" / "man1"
        if man_dir.is_dir():
            for man_file in sorted(man_dir.glob("*.1")):
                add_bytes_entry(tar, f"usr/share/man/man1/{man_file.name}", man_file.read_bytes(), 0o644)
        if helpers:
            for name, payload in helpers.items():
                add_bytes_entry(tar, f"t/helpers/{name}", payload, 0o755)
        for tar_name, payload, mode in extra_files:
            add_bytes_entry(tar, tar_name, payload, mode)

    data = buf.getvalue()
    if len(data) > 4096:
        end = len(data)
        while (
            end >= 1536
            and data[end - 512 : end] == b"\x00" * 512
            and data[end - 1536 : end - 1024] == b"\x00" * 512
        ):
            end -= 512
        data = data[:end]
    tar_path.write_bytes(data)


def prepare_base_esp() -> pathlib.Path:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    base_esp = OUT_DIR / "compliance-base-esp.img"
    if base_esp.exists():
        base_esp.unlink()
    subprocess.run(["truncate", "-s", "64M", str(base_esp)], check=True)
    subprocess.run(["mkfs.fat", "-F", "32", str(base_esp)], check=True, capture_output=True)
    subprocess.run(["mmd", "-i", str(base_esp), "::/EFI", "::/EFI/BOOT", "::/EFI/VICTORIOS"], check=True)
    copies = [
        (BUILD_DIR / "BOOTX64.EFI", "::/EFI/BOOT/BOOTX64.EFI"),
        (BUILD_DIR / "kernel.elf", "::/EFI/VICTORIOS/kernel.elf"),
        (BUILD_DIR / "init.elf", "::/EFI/VICTORIOS/init.elf"),
        (BUILD_DIR / "client.elf", "::/EFI/VICTORIOS/client.elf"),
        (BUILD_DIR / "drv.elf", "::/EFI/VICTORIOS/drv.elf"),
        (BUILD_DIR / "blk.elf", "::/EFI/VICTORIOS/blk.elf"),
        (BUILD_DIR / "vfs.elf", "::/EFI/VICTORIOS/vfs.elf"),
        (BUILD_DIR / "net.elf", "::/EFI/VICTORIOS/net.elf"),
        (BUILD_DIR / "posix.elf", "::/EFI/VICTORIOS/posix.elf"),
        (BUILD_DIR / "m5client.elf", "::/EFI/VICTORIOS/m5client.elf"),
    ]
    for src, dst in copies:
        subprocess.run(["mcopy", "-i", str(base_esp), str(src), dst], check=True)
    return base_esp


def run_qemu_with_ramdisk(
    base_esp: pathlib.Path,
    ramdisk_path: pathlib.Path,
    timeout_sec: int,
    smp_cpus: int = 1,
) -> tuple[bool, int | None, str]:
    esp_img = OUT_DIR / "compliance-esp.img"
    ovmf_vars = OUT_DIR / "OVMF_VARS.fd"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(base_esp, esp_img)
    subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(ramdisk_path), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)

    smp = max(smp_cpus, int(os.environ.get("VICTORIOS_COMPLIANCE_SMP", "1")))
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35",
        "-cpu", "Haswell",
        "-smp", str(smp),
        "-m", "512M",
        "-nographic",
        "-no-reboot",
        "-netdev", "user,id=net0",
        "-device", "e1000,netdev=net0",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={ovmf_vars}",
        "-drive", f"format=raw,file={esp_img}",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=timeout_sec)
        return False, proc.returncode, proc.stdout.replace("\r\n", "\n").replace("\r", "")
    except subprocess.TimeoutExpired as exc:
        out = ""
        if exc.stdout:
            out = exc.stdout.decode("utf-8", errors="replace") if isinstance(exc.stdout, bytes) else exc.stdout
        return True, None, out.replace("\r\n", "\n").replace("\r", "")


def compile_static_c(
    test_id: str,
    src_path: pathlib.Path,
    out_elf: pathlib.Path,
    clang_res: str,
    extra_cflags: list[str] | None = None,
) -> tuple[str, str]:
    obj_path = out_elf.with_suffix(".o")
    cflags = [
        CLANG,
        "--target=x86_64-unknown-none-elf",
        "-mno-red-zone",
        "-fno-pie",
        "-fno-pic",
        "-fno-stack-protector",
        "-ffunction-sections",
        "-fdata-sections",
        "-fhosted",
        "-fno-builtin",
        "-D_GNU_SOURCE",
        "-D_FILE_OFFSET_BITS=64",
        "-D_TIME_BITS=64",
        "-nostdlibinc",
        "-I", str(POSIX_TESTS_DIR),
        "-isystem", str(LIBC_INC_DIR),
        "-isystem", f"{clang_res}/include",
        "-O2",
        "-w",
    ]
    if extra_cflags:
        cflags.extend(extra_cflags)
    cflags.extend(["-c", str(src_path), "-o", str(obj_path)])

    c_proc = subprocess.run(cflags, capture_output=True, text=True)
    if c_proc.returncode != 0:
        msg = (c_proc.stderr or c_proc.stdout).strip().splitlines()
        return "COMPILE_FAIL", " | ".join(msg[:3])

    ld_cmd = [
        LD_LLD,
        "-z", "max-page-size=0x1000",
        "-z", "separate-code",
        "-z", "norelro",
        "--gc-sections",
        "-s",
        "-o", str(out_elf),
        str(LIBC_BUILD_DIR / "crti.o"),
        str(LIBC_BUILD_DIR / "crt0.o"),
        str(obj_path),
        "--start-group",
        str(LIBC_BUILD_DIR / "libc.a"),
        str(LIBC_BUILD_DIR / "libm.a"),
        "--end-group",
        str(LIBC_BUILD_DIR / "crtn.o"),
    ]
    l_proc = subprocess.run(ld_cmd, capture_output=True, text=True)
    if obj_path.exists():
        obj_path.unlink()
    if l_proc.returncode != 0:
        msg = (l_proc.stderr or l_proc.stdout).strip().splitlines()
        return "LINK_FAIL", " | ".join(msg[:3])

    return "BUILT", ""


def execute_batch_with_isolation(
    base_esp: pathlib.Path,
    items: list[dict[str, Any]],
    begin_prefix: str,
    end_prefix: str,
    make_batch_inputs: Any,
    timeout_sec: int,
    include_locales: bool = True,
) -> dict[str, dict[str, Any]]:
    results: dict[str, dict[str, Any]] = {}
    pending_batches: list[list[dict[str, Any]]] = [list(items)]
    ramdisk_path = OUT_DIR / "compliance-ramdisk.tar"

    while pending_batches:
        queue = pending_batches.pop(0)
        if not queue:
            continue
        extra_files, init_script, helpers = make_batch_inputs(queue)
        build_temp_ramdisk(ramdisk_path, init_script, extra_files, helpers, include_locales=include_locales)
        t = timeout_sec if len(queue) > 1 else max(timeout_sec, 30)
        timed_out, rc, stdout = run_qemu_with_ramdisk(base_esp, ramdisk_path, t)

        lines = stdout.splitlines()
        completed_ids: set[str] = set()
        current_id: str | None = None
        current_buf: list[str] = []

        begin_re = re.compile(rf"{re.escape(begin_prefix)}:([^=]+)===")
        end_re = re.compile(rf"{re.escape(end_prefix)}:([^:=]+):(-?\d+)===")

        for line in lines:
            m_b = begin_re.search(line)
            if m_b:
                current_id = m_b.group(1)
                current_buf = []
                continue
            m_e = end_re.search(line)
            if m_e and current_id == m_e.group(1):
                prefix_text = line[: m_e.start()]
                out_str = "\n".join(current_buf)
                if prefix_text:
                    out_str = (out_str + "\n" + prefix_text) if out_str else prefix_text
                elif current_buf:
                    out_str += "\n"
                completed_ids.add(current_id)
                results[current_id] = {
                    "status": "FINISHED",
                    "exit_code": int(m_e.group(2)),
                    "output": out_str,
                }
                current_id = None
                current_buf = []
                continue
            if current_id is not None:
                current_buf.append(line)

        if "===BATCH_DONE===" in stdout and not timed_out and rc == 33:
            for item in queue:
                if item["id"] not in results:
                    results[item["id"]] = {
                        "status": "CRASH",
                        "exit_code": None,
                        "output": "Missing marker before BATCH_DONE",
                    }
            continue

        if timed_out and len(queue) > 1:
            remaining = [it for it in queue if it["id"] not in completed_ids]
            if len(remaining) < len(queue):
                pending_batches.insert(0, remaining)
            else:
                mid = len(remaining) // 2
                pending_batches.insert(0, remaining[mid:])
                pending_batches.insert(0, remaining[:mid])
            continue

        culprit_id: str | None = None
        if current_id is not None and current_id not in completed_ids:
            culprit_id = current_id
            results[culprit_id] = {
                "status": "TIMEOUT" if timed_out else "CRASH",
                "exit_code": rc,
                "output": "\n".join(current_buf)[-600:],
            }
        elif not completed_ids:
            culprit_id = queue[0]["id"]
            results[culprit_id] = {
                "status": "TIMEOUT" if timed_out else "CRASH",
                "exit_code": rc,
                "output": stdout[-600:],
            }

        next_queue = [it for it in queue if it["id"] not in completed_ids and it["id"] != culprit_id]
        if len(next_queue) == len(queue):
            next_queue = queue[1:]
        if next_queue:
            pending_batches.insert(0, next_queue)

    return results


def run_posix_suites(base_esp: pathlib.Path, clang_res: str) -> dict[str, Any]:
    BINS_DIR.mkdir(parents=True, exist_ok=True)
    sources: list[tuple[str, pathlib.Path]] = []
    for suite in ("ansi", "posix"):
        for src in sorted((POSIX_TESTS_DIR / suite).glob("*.c")):
            sources.append((suite, src))

    compiled_items: list[dict[str, Any]] = []
    all_records: list[dict[str, Any]] = []

    def build_one(entry: tuple[str, pathlib.Path]) -> tuple[str, pathlib.Path, str, str, pathlib.Path]:
        suite, src = entry
        test_id = f"{suite}/{src.stem}"
        out_elf = BINS_DIR / f"{suite}__{src.stem}.elf"
        status, diag = compile_static_c(test_id, src, out_elf, clang_res)
        return test_id, src, status, diag, out_elf

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 8) as pool:
        for test_id, src, status, diag, out_elf in pool.map(build_one, sources):
            suite = test_id.split("/", 1)[0]
            if status != "BUILT":
                all_records.append({
                    "id": test_id,
                    "suite": suite,
                    "status": status,
                    "detail": diag,
                })
            else:
                compiled_items.append({
                    "id": test_id,
                    "suite": suite,
                    "tar_name": f"t/{suite}__{src.stem}.elf",
                    "elf_path": out_elf,
                })

    print(f"posix compile complete: {len(compiled_items)}/{len(sources)} compiled cleanly, "
          f"{len(all_records)} compile/link failures", flush=True)

    def make_batch_inputs(batch: list[dict[str, Any]]) -> tuple[list[tuple[str, bytes, int]], bytes, dict[str, bytes] | None]:
        extra = [(it["tar_name"], it["elf_path"].read_bytes(), 0o755) for it in batch]
        lines = ["export LANG=en_US.utf8", "cd /tmp"]
        for it in batch:
            tid = it["id"]
            tpath = "/" + it["tar_name"]
            lines.append(f'echo "===POSIX_BEGIN:{tid}==="')
            lines.append(tpath)
            lines.append(f'echo "===POSIX_END:{tid}:$?==="')
        lines.append('echo "===BATCH_DONE==="')
        return extra, ("\n".join(lines) + "\n").encode("utf-8"), None

    batch_size = 8
    raw_exec: dict[str, dict[str, Any]] = {}
    total_batches = (len(compiled_items) + batch_size - 1) // batch_size
    for idx in range(0, len(compiled_items), batch_size):
        batch = compiled_items[idx : idx + batch_size]
        bnum = idx // batch_size + 1
        print(f"  Running posix QEMU batch {bnum}/{total_batches} ({batch[0]['id']} .. {batch[-1]['id']})...", flush=True)
        res = execute_batch_with_isolation(base_esp, batch, "===POSIX_BEGIN", "===POSIX_END", make_batch_inputs, timeout_sec=28)
        raw_exec.update(res)

    for it in compiled_items:
        r = raw_exec[it["id"]]
        st = r["status"]
        if st == "FINISHED":
            if it["id"] == "posix/001_abort":
                final_status = "PASS" if r["exit_code"] == 134 else "FAIL"
            else:
                final_status = "PASS" if r["exit_code"] == 0 else "FAIL"
        else:
            final_status = st
        all_records.append({
            "id": it["id"],
            "suite": it["suite"],
            "status": final_status,
            "exit_code": r["exit_code"],
            "detail": (r["output"] or "").strip()[:400],
        })

    all_records.sort(key=lambda x: x["id"])
    return summarize_records(all_records, ("ansi", "posix"))


def run_posix2024_shell_suite(base_esp: pathlib.Path) -> dict[str, Any]:
    """Verify POSIX.1-2024 (Issue 8) shell features in sovereign /bin/sh inside QEMU."""
    items = [
        {
            "id": "posix2024_shell/dollar_squote",
            "suite": "posix2024_shell",
            "script": "x=$'a\\tb\\x41'\n[ \"$x\" = \"$(printf 'a\\tbA')\" ]\n",
        },
        {
            "id": "posix2024_shell/pipefail",
            "suite": "posix2024_shell",
            "script": "set -o pipefail\nif false | true; then exit 1; fi\nset +o pipefail\nfalse | true\n",
        },
        {
            "id": "posix2024_shell/read_delim",
            "suite": "posix2024_shell",
            "script": "out=''\nprintf 'alpha:beta' | { IFS= read -r -d : out || true; [ \"$out\" = 'alpha' ]; }\n",
        },
    ]

    def make_batch_inputs(batch: list[dict[str, Any]]) -> tuple[list[tuple[str, bytes, int]], bytes, dict[str, bytes] | None]:
        extra = [(f"t/{it['id']}.sh", it["script"].encode("utf-8"), 0o755) for it in batch]
        lines = ["export PATH=/bin:/usr/bin", "cd /tmp"]
        for it in batch:
            tid = it["id"]
            lines.append(f'echo "===SH24_BEGIN:{tid}==="')
            lines.append(f"/bin/sh /t/{tid}.sh 2>&1")
            lines.append(f'echo "===SH24_END:{tid}:$?==="')
        lines.append('echo "===BATCH_DONE==="')
        return extra, ("\n".join(lines) + "\n").encode("utf-8"), None

    raw = execute_batch_with_isolation(
        base_esp, items, "===SH24_BEGIN", "===SH24_END", make_batch_inputs, timeout_sec=30, include_locales=False
    )
    records: list[dict[str, Any]] = []
    for it in items:
        r = raw[it["id"]]
        st = r["status"]
        if st == "FINISHED":
            status = "PASS" if r["exit_code"] == 0 else "FAIL"
        else:
            status = str(st)
        records.append({
            "id": it["id"],
            "suite": "posix2024_shell",
            "status": status,
            "exit_code": r["exit_code"],
            "detail": (r.get("output") or "").strip()[:300],
        })
    return summarize_records(records, ("posix2024_shell",))


def run_posix2024_xcu_suite(base_esp: pathlib.Path) -> dict[str, Any]:
    """Verify all 14 first-party POSIX.1-2024 base XCU utilities in QEMU."""
    items = [
        {"id": "posix2024_xcu/getconf", "suite": "posix2024_xcu",
         "script": "[ \"$(getconf _SC_VERSION)\" = 202405 ] && [ \"$(getconf _SC_XOPEN_VERSION)\" = 800 ]\n"},
        {"id": "posix2024_xcu/gettext", "suite": "posix2024_xcu",
         "script": "[ \"$(gettext hello)\" = hello ] && [ \"$(gettext -s -n ok)\" = ok ]\n"},
        {"id": "posix2024_xcu/ngettext", "suite": "posix2024_xcu",
         "script": "[ \"$(ngettext item items 1)\" = item ] && [ \"$(ngettext item items 2)\" = items ]\n"},
        {"id": "posix2024_xcu/iconv", "suite": "posix2024_xcu",
         "script": "iconv -l | grep -q UTF-8 && [ \"$(printf abc | iconv -f UTF-8 -t ASCII)\" = abc ]\n"},
        {"id": "posix2024_xcu/locale", "suite": "posix2024_xcu",
         "script": "locale -a | grep -q POSIX && locale -m | grep -q UTF-8 && locale -k charmap | grep -q charmap\n"},
        {"id": "posix2024_xcu/localedef", "suite": "posix2024_xcu",
         "script": "printf 'LC_CTYPE\\nEND LC_CTYPE\\n' > /tmp/ldef.in && localedef -f UTF-8 -i /tmp/ldef.in /tmp/ldef.out && grep -q SECTIONS=1 /tmp/ldef.out\n"},
        {"id": "posix2024_xcu/gencat", "suite": "posix2024_xcu",
         "script": "printf '$set 1\\n$quote \"\\n1 \"hi\"\\n' > /tmp/gc.msg && gencat /tmp/gc.cat /tmp/gc.msg && grep -q '^1 hi$' /tmp/gc.cat\n"},
        {"id": "posix2024_xcu/join", "suite": "posix2024_xcu",
         "script": "printf '1:a\\n2:b\\n' > /tmp/j1 && printf '1:x\\n3:z\\n' > /tmp/j2 && [ \"$(join -t : /tmp/j1 /tmp/j2)\" = '1:a:x' ]\n"},
        {"id": "posix2024_xcu/pathchk", "suite": "posix2024_xcu",
         "script": "pathchk -p -P dir/file_1.txt && ! pathchk -P -bad/name\n"},
        {"id": "posix2024_xcu/pr", "suite": "posix2024_xcu",
         "script": "printf 'one\\ntwo\\n' | pr -t -n:1 | grep -q '1:one'\n"},
        {"id": "posix2024_xcu/logger", "suite": "posix2024_xcu",
         "script": "logger -t xcutest -p user.info 'hello log' && grep -q 'xcutest: hello log' /var/log/messages\n"},
        {"id": "posix2024_xcu/lp", "suite": "posix2024_xcu",
         "script": "printf 'printme\\n' | lp -c -d main -n 1 -t doc | grep -q 'request id is main-'\n"},
        {"id": "posix2024_xcu/m4", "suite": "posix2024_xcu",
         "script": "[ \"$(printf 'define(X,2)eval(X*21)' | m4)\" = 42 ]\n"},
        {"id": "posix2024_xcu/pax", "suite": "posix2024_xcu",
         "script": "printf 'payload' > /tmp/px.in && pax -w -x pax -f /tmp/px.arc /tmp/px.in && pax -f /tmp/px.arc | grep -q px.in\n"},
        {"id": "posix2024_xcu/man", "suite": "posix2024_xcu",
         "script": "PAGER=cat man gencat | grep -q 'GENCAT(1)' && PAGER=cat man gencat | grep -q 'POSIX.1-2024' && ! (PAGER=cat man gencat 2>&1 | grep -q 'not found')\n"},
    ]

    def make_batch_inputs(batch: list[dict[str, Any]]) -> tuple[list[tuple[str, bytes, int]], bytes, dict[str, bytes] | None]:
        extra: list[tuple[str, bytes, int]] = [
            ("etc/man.conf", b"MANPATH /usr/share/man\nDEFINE tbl cat\nDEFINE col sh -c cat _\nDEFINE nroff nroff -mandoc\nDEFINE pager more\n", 0o644),
        ]
        man_dir = ROOT / "docs" / "man" / "man1"
        if man_dir.is_dir():
            for page in sorted(man_dir.glob("*.1")):
                extra.append((f"usr/share/man/man1/{page.name}", page.read_bytes(), 0o644))
        extra.extend((f"t/{it['id']}.sh", it["script"].encode("utf-8"), 0o755) for it in batch)
        lines = ["export PATH=/bin:/usr/bin", "cd /tmp"]
        for it in batch:
            tid = it["id"]
            lines.append(f'echo "===XCU_BEGIN:{tid}==="')
            lines.append(f"/bin/sh /t/{tid}.sh 2>&1")
            lines.append(f'echo "===XCU_END:{tid}:$?==="')
        lines.append('echo "===BATCH_DONE==="')
        return extra, ("\n".join(lines) + "\n").encode("utf-8"), None

    raw: dict[str, dict[str, Any]] = {}
    batch_size = 7
    for idx in range(0, len(items), batch_size):
        batch = items[idx : idx + batch_size]
        raw.update(
            execute_batch_with_isolation(
                base_esp, batch, "===XCU_BEGIN", "===XCU_END", make_batch_inputs, timeout_sec=35, include_locales=False
            )
        )
    records: list[dict[str, Any]] = []
    for it in items:
        r = raw[it["id"]]
        st = r["status"]
        status = ("PASS" if r["exit_code"] == 0 else "FAIL") if st == "FINISHED" else str(st)
        records.append({
            "id": it["id"],
            "suite": "posix2024_xcu",
            "status": status,
            "exit_code": r["exit_code"],
            "detail": (r.get("output") or "").strip()[:300],
        })
    return summarize_records(records, ("posix2024_xcu",))


def summarize_records(records: list[dict[str, Any]], suites: tuple[str, ...]) -> dict[str, Any]:
    by_suite: dict[str, dict[str, int]] = {}
    totals: dict[str, int] = {}
    for s in suites:
        by_suite[s] = {"total": 0}
    for r in records:
        st = r["status"]
        su = r["suite"]
        totals[st] = totals.get(st, 0) + 1
        totals["total"] = totals.get("total", 0) + 1
        if su not in by_suite:
            by_suite[su] = {"total": 0}
        by_suite[su][st] = by_suite[su].get(st, 0) + 1
        by_suite[su]["total"] += 1
    return {
        "totals": totals,
        "by_suite": by_suite,
        "records": records,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify POSIX compliance suites in QEMU.")
    parser.add_argument(
        "--shell-only",
        action="store_true",
        help="Run only the sovereign /bin/sh POSIX.1-2024 shell suite.",
    )
    parser.add_argument(
        "--posix-only",
        action="store_true",
        help="Run only the in-tree tests/posix ANSI and POSIX compliance suites.",
    )
    parser.add_argument(
        "--smp",
        type=int,
        default=1,
        help="Number of virtual CPUs passed to QEMU (-smp).",
    )
    args = parser.parse_args()
    os.environ["VICTORIOS_COMPLIANCE_SMP"] = str(max(1, args.smp))

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    clang_res = subprocess.run([CLANG, "-print-resource-dir"], text=True, capture_output=True, check=True).stdout.strip()
    base_esp = prepare_base_esp()

    posix_summary = {"by_suite": {}} if args.shell_only else run_posix_suites(base_esp, clang_res)
    sh24_summary = {"totals": {}, "by_suite": {}} if args.posix_only else run_posix2024_shell_suite(base_esp)
    xcu_summary = {"totals": {}, "by_suite": {}} if args.shell_only else run_posix2024_xcu_suite(base_esp)

    results = {
        "posix": posix_summary,
        "posix2024_shell": sh24_summary,
        "posix2024_xcu": xcu_summary,
    }
    res_path = OUT_DIR / "results.json"
    res_path.write_text(json.dumps(results, indent=2), encoding="utf-8")

    print("\n=== In-Tree POSIX Compliance Summary ===")
    if "totals" in posix_summary:
        print(f"posix total: {posix_summary['totals']}")
    for su, stats in posix_summary["by_suite"].items():
        print(f"posix/{su}: {stats}")
    if sh24_summary["totals"]:
        print(f"posix2024_shell total: {sh24_summary['totals']}")
        for r in sh24_summary.get("records", []):
            if r["status"] != "PASS":
                print(f"  {r['status']} {r['id']}: {r['detail']}")
    if xcu_summary["totals"]:
        print(f"posix2024_xcu total: {xcu_summary['totals']}")
        for r in xcu_summary.get("records", []):
            if r["status"] != "PASS":
                print(f"  {r['status']} {r['id']}: {r['detail']}")
    print(f"Detailed results written to {res_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
