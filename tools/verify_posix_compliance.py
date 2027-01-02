#!/usr/bin/env python3
from __future__ import annotations

import argparse
import concurrent.futures
from dataclasses import dataclass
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

def _resolve_ovmf_paths() -> tuple[pathlib.Path, pathlib.Path]:
    """Return the first existing Fedora, Debian, local, or Homebrew OVMF firmware pair."""
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    candidates = (
        (pathlib.Path("/usr/share/edk2/ovmf/OVMF_CODE.fd"), pathlib.Path("/usr/share/edk2/ovmf/OVMF_VARS.fd")),
        (pathlib.Path("/usr/share/OVMF/OVMF_CODE_4M.fd"), pathlib.Path("/usr/share/OVMF/OVMF_VARS_4M.fd")),
        (
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_CODE.fd",
            repo_root / ".cache" / "verify-tools" / "ovmf" / "OVMF_VARS.fd",
        ),
        (pathlib.Path("/opt/homebrew/share/qemu/edk2-x86_64-code.fd"), pathlib.Path("/opt/homebrew/share/qemu/edk2-i386-vars.fd")),
    )
    for code_path, vars_path in candidates:
        if code_path.exists() and vars_path.exists():
            return code_path, vars_path
    return candidates[0]


CLANG = (
    shutil.which("clang", path="/opt/homebrew/opt/llvm/bin:/usr/local/opt/llvm/bin")
    or shutil.which("clang")
    or "/usr/bin/clang"
)
_LLD_FALLBACK_PATH = "/opt/homebrew/opt/lld/bin:/usr/local/opt/lld/bin"
LD_LLD = (
    shutil.which("ld.lld")
    or shutil.which("ld.lld-22")
    or shutil.which("ld.lld-19")
    or shutil.which("ld.lld", path=_LLD_FALLBACK_PATH)
    or "/usr/bin/ld.lld"
)
OVMF_CODE, OVMF_VARS_SRC = _resolve_ovmf_paths()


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


_BASE_RAMDISK_FILES: tuple[tuple[str, bytes, int], ...] = (
    ("etc/motd", b"Welcome to victorios M5\n", 0o644),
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
        "etc/group",
        b"root:x:0:root\n"
        b"bin:x:1:bin\n"
        b"daemon:x:2:daemon\n"
        b"nobody:x:65534:nobody\n"
        b"testuser:x:1000:testuser\n"
        b"testuser2:x:1001:testuser2\n",
        0o644,
    ),
    ("etc/shells", b"/bin/sh\n", 0o644),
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
    ("usr/libexec/tests/readme.txt", b"victorios userland ramdisk\n", 0o644),
)


def _trim_tar_padding(data: bytes) -> bytes:
    """Trim redundant trailing zero blocks while preserving the 1024-byte EOF marker."""
    if len(data) <= 4096:
        return data
    end = len(data)
    while (
        end >= 1536
        and data[end - 512 : end] == b"\x00" * 512
        and data[end - 1536 : end - 1024] == b"\x00" * 512
    ):
        end -= 512
    return data[:end]


def build_temp_ramdisk(
    tar_path: pathlib.Path,
    init_script: bytes,
    extra_files: list[tuple[str, bytes, int]],
    helpers: dict[str, bytes] | None = None,
    include_locales: bool = True,
) -> None:
    """Build a USTAR ramdisk image with base config, XCU utilities, and test payloads."""
    del include_locales
    xcu_bytes = (BUILD_DIR / "xcu.elf").read_bytes()
    from make_ramdisk import SOVEREIGN_XCU_UTILITIES

    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT, bufsize=512) as tar:
        for name, payload, mode in _BASE_RAMDISK_FILES:
            add_bytes_entry(tar, name, payload, mode)
        add_bytes_entry(tar, "etc/init.sh", init_script, 0o755)
        add_bytes_entry(tar, "bin/xcu", xcu_bytes, 0o755)
        for util in SOVEREIGN_XCU_UTILITIES:
            add_symlink_entry(tar, f"bin/{util}", "xcu")
        man_dir = ROOT / "docs" / "man" / "man1"
        if man_dir.is_dir():
            for man_file in sorted(man_dir.glob("*.1")):
                add_bytes_entry(tar, f"usr/share/man/man1/{man_file.name}", man_file.read_bytes(), 0o644)
        for name, payload in (helpers or {}).items():
            add_bytes_entry(tar, f"t/helpers/{name}", payload, 0o755)
        for tar_name, payload, mode in extra_files:
            add_bytes_entry(tar, tar_name, payload, mode)

    tar_path.write_bytes(_trim_tar_padding(buf.getvalue()))


def prepare_base_esp() -> pathlib.Path:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    base_esp = OUT_DIR / "compliance-base-esp.img"
    if base_esp.exists():
        base_esp.unlink()
    subprocess.run(["truncate", "-s", "64M", str(base_esp)], check=True)
    mkfs_fat = (
        shutil.which("mkfs.fat")
        or shutil.which("mkfs.fat", path="/opt/homebrew/opt/dosfstools/sbin:/usr/local/opt/dosfstools/sbin:/usr/sbin:/sbin")
        or "/usr/sbin/mkfs.fat"
    )
    subprocess.run([mkfs_fat, "-F", "32", str(base_esp)], check=True, capture_output=True)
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
        (BUILD_DIR / "svc.elf", "::/EFI/VICTORIOS/svc.elf"),
        (BUILD_DIR / "m5client.elf", "::/EFI/VICTORIOS/m5client.elf"),
    ]
    for src, dst in copies:
        subprocess.run(["mcopy", "-i", str(base_esp), str(src), dst], check=True)
    return base_esp


def run_qemu_with_ramdisk(
    base_esp: pathlib.Path,
    ramdisk_path: pathlib.Path,
    timeout_s: int,
    smp_cpus: int = 1,
) -> tuple[bool, int | None, str]:
    esp_img = OUT_DIR / "compliance-esp.img"
    ovmf_vars = OUT_DIR / "OVMF_VARS.fd"
    shutil.copyfile(OVMF_VARS_SRC, ovmf_vars)
    shutil.copyfile(base_esp, esp_img)
    subprocess.run(["mcopy", "-o", "-i", str(esp_img), str(ramdisk_path), "::/EFI/VICTORIOS/ramdisk.tar"], check=True)

    smp = max(smp_cpus, int(os.environ.get("VICTORIOS_COMPLIANCE_SMP", "1")))
    kvm_raw = os.environ.get("VICTORIOS_COMPLIANCE_KVM", os.environ.get("VICTORIOS_QEMU_KVM", ""))
    use_kvm = kvm_raw.strip().lower() in ("1", "true", "yes", "on")
    cpu_args = ["-enable-kvm", "-cpu", "host"] if use_kvm else ["-cpu", "Haswell"]
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35",
        *cpu_args,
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
        proc = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=timeout_s)
        return False, proc.returncode, proc.stdout.replace("\r\n", "\n").replace("\r", "")
    except subprocess.TimeoutExpired as exc:
        out = ""
        if exc.stdout:
            out = exc.stdout.decode("utf-8", errors="replace") if isinstance(exc.stdout, bytes) else exc.stdout
        return True, None, out.replace("\r\n", "\n").replace("\r", "")


def _build_static_cflags(
    src_path: pathlib.Path,
    obj_path: pathlib.Path,
    clang_res: str,
    extra_cflags: list[str] | None,
) -> list[str]:
    """Build clang flags for compiling a freestanding static POSIX test."""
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
    return cflags


def _build_static_ld_cmd(obj_path: pathlib.Path, out_elf: pathlib.Path) -> list[str]:
    """Build ld.lld flags for linking a static POSIX test ELF."""
    return [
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


def compile_static_c(
    test_id: str,
    src_path: pathlib.Path,
    out_elf: pathlib.Path,
    clang_res: str,
    extra_cflags: list[str] | None = None,
) -> tuple[str, str]:
    """Compile and statically link one POSIX compliance C test."""
    del test_id
    obj_path = out_elf.with_suffix(".o")
    c_proc = subprocess.run(_build_static_cflags(src_path, obj_path, clang_res, extra_cflags), capture_output=True, text=True)
    if c_proc.returncode != 0:
        msg = (c_proc.stderr or c_proc.stdout).strip().splitlines()
        return "COMPILE_FAIL", " | ".join(msg[:3])

    l_proc = subprocess.run(_build_static_ld_cmd(obj_path, out_elf), capture_output=True, text=True)
    if obj_path.exists():
        obj_path.unlink()
    if l_proc.returncode != 0:
        msg = (l_proc.stderr or l_proc.stdout).strip().splitlines()
        return "LINK_FAIL", " | ".join(msg[:3])

    return "BUILT", ""


@dataclass(frozen=True)
class BatchExecSpec:
    """Configuration for executing a QEMU test batch with isolation."""

    begin_prefix: str
    end_prefix: str
    make_batch_inputs: Any
    timeout_s: int
    include_locales: bool = True


@dataclass(frozen=True)
class _BatchParseState:
    """Parsed QEMU stdout markers for one batch run."""

    completed_ids: set[str]
    current_id: str | None
    current_buf: list[str]


def _parse_batch_stdout(
    stdout: str,
    spec: BatchExecSpec,
    results: dict[str, dict[str, Any]],
) -> _BatchParseState:
    """Extract per-test results and active tail state from QEMU serial output."""
    completed_ids: set[str] = set()
    current_id: str | None = None
    current_buf: list[str] = []
    begin_re = re.compile(rf"{re.escape(spec.begin_prefix)}:([^=]+)===")
    end_re = re.compile(rf"{re.escape(spec.end_prefix)}:([^:=]+):(-?\d+)===")

    for line in stdout.splitlines():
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
            results[current_id] = {"status": "FINISHED", "exit_code": int(m_e.group(2)), "output": out_str}
            current_id = None
            current_buf = []
            continue
        if current_id is not None:
            current_buf.append(line)

    return _BatchParseState(completed_ids=completed_ids, current_id=current_id, current_buf=current_buf)


def _enqueue_retry_batches(
    queue: list[dict[str, Any]],
    state: _BatchParseState,
    outcome: tuple[bool, int | None, str],
    results: dict[str, dict[str, Any]],
) -> list[list[dict[str, Any]]]:
    """Record the failing test and return remaining sub-batches to re-run."""
    timed_out, rc, stdout = outcome
    if timed_out and len(queue) > 1:
        remaining = [it for it in queue if it["id"] not in state.completed_ids]
        if len(remaining) < len(queue):
            return [remaining]
        mid = len(remaining) // 2
        return [remaining[:mid], remaining[mid:]]

    culprit_id: str | None = None
    if state.current_id is not None and state.current_id not in state.completed_ids:
        culprit_id = state.current_id
        results[culprit_id] = {
            "status": "TIMEOUT" if timed_out else "CRASH",
            "exit_code": rc,
            "output": "\n".join(state.current_buf)[-600:],
        }
    elif not state.completed_ids:
        culprit_id = queue[0]["id"]
        results[culprit_id] = {
            "status": "TIMEOUT" if timed_out else "CRASH",
            "exit_code": rc,
            "output": stdout[-600:],
        }

    next_queue = [it for it in queue if it["id"] not in state.completed_ids and it["id"] != culprit_id]
    if len(next_queue) == len(queue):
        next_queue = queue[1:]
    return [next_queue] if next_queue else []


def execute_batch_with_isolation(
    base_esp: pathlib.Path,
    items: list[dict[str, Any]],
    spec: BatchExecSpec,
) -> dict[str, dict[str, Any]]:
    """Run a batch of QEMU tests and isolate crashing or hanging entries."""
    results: dict[str, dict[str, Any]] = {}
    pending_batches: list[list[dict[str, Any]]] = [list(items)]
    ramdisk_path = OUT_DIR / "compliance-ramdisk.tar"

    while pending_batches:
        queue = pending_batches.pop(0)
        if not queue:
            continue
        extra_files, init_script, helpers = spec.make_batch_inputs(queue)
        build_temp_ramdisk(ramdisk_path, init_script, extra_files, helpers, include_locales=spec.include_locales)
        timeout = spec.timeout_s if len(queue) > 1 else max(spec.timeout_s, 30)
        outcome = run_qemu_with_ramdisk(base_esp, ramdisk_path, timeout)
        timed_out, rc, stdout = outcome
        state = _parse_batch_stdout(stdout, spec, results)

        if "===BATCH_DONE===" in stdout and not timed_out and rc == 33:
            for item in queue:
                if item["id"] not in results:
                    results[item["id"]] = {"status": "CRASH", "exit_code": None, "output": "Missing marker before BATCH_DONE"}
            continue

        retries = _enqueue_retry_batches(queue, state, outcome, results)
        for batch in reversed(retries):
            pending_batches.insert(0, batch)

    return results


def _compile_posix_sources(clang_res: str) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    """Compile all in-tree ANSI and POSIX C compliance tests in parallel."""
    BINS_DIR.mkdir(parents=True, exist_ok=True)
    sources = [(suite, src) for suite in ("ansi", "posix") for src in sorted((POSIX_TESTS_DIR / suite).glob("*.c"))]
    compiled_items: list[dict[str, Any]] = []
    failed_records: list[dict[str, Any]] = []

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
                failed_records.append({"id": test_id, "suite": suite, "status": status, "detail": diag})
            else:
                compiled_items.append({
                    "id": test_id,
                    "suite": suite,
                    "tar_name": f"t/{suite}__{src.stem}.elf",
                    "elf_path": out_elf,
                })

    print(
        f"posix compile complete: {len(compiled_items)}/{len(sources)} compiled cleanly, "
        f"{len(failed_records)} compile/link failures",
        flush=True,
    )
    return compiled_items, failed_records


def _make_posix_batch_inputs(
    batch: list[dict[str, Any]],
) -> tuple[list[tuple[str, bytes, int]], bytes, dict[str, bytes] | None]:
    """Prepare ramdisk binaries and init script for one POSIX QEMU batch."""
    extra = [(it["tar_name"], it["elf_path"].read_bytes(), 0o755) for it in batch]
    lines = ["export LANG=en_US.utf8", "cd /tmp"]
    for it in batch:
        tid = it["id"]
        lines.append(f'echo "===POSIX_BEGIN:{tid}==="')
        lines.append("/" + it["tar_name"])
        lines.append(f'echo "===POSIX_END:{tid}:$?==="')
    lines.append('echo "===BATCH_DONE==="')
    return extra, ("\n".join(lines) + "\n").encode("utf-8"), None


def _evaluate_posix_records(
    compiled_items: list[dict[str, Any]],
    raw_exec: dict[str, dict[str, Any]],
) -> list[dict[str, Any]]:
    """Translate raw QEMU execution outcomes into PASS/FAIL compliance records."""
    records: list[dict[str, Any]] = []
    for it in compiled_items:
        r = raw_exec[it["id"]]
        st = r["status"]
        expected_rc = 134 if it["id"] == "posix/001_abort" else 0
        final_status = ("PASS" if r["exit_code"] == expected_rc else "FAIL") if st == "FINISHED" else st
        records.append({
            "id": it["id"],
            "suite": it["suite"],
            "status": final_status,
            "exit_code": r["exit_code"],
            "detail": (r["output"] or "").strip()[:400],
        })
    return records


def run_posix_suites(base_esp: pathlib.Path, clang_res: str) -> dict[str, Any]:
    """Compile and execute the in-tree ANSI and POSIX compliance suites in QEMU."""
    compiled_items, all_records = _compile_posix_sources(clang_res)
    spec = BatchExecSpec("===POSIX_BEGIN", "===POSIX_END", _make_posix_batch_inputs, timeout_s=28)
    batch_size = 8
    raw_exec: dict[str, dict[str, Any]] = {}
    total_batches = (len(compiled_items) + batch_size - 1) // batch_size
    for idx in range(0, len(compiled_items), batch_size):
        batch = compiled_items[idx : idx + batch_size]
        bnum = idx // batch_size + 1
        print(f"  Running posix QEMU batch {bnum}/{total_batches} ({batch[0]['id']} .. {batch[-1]['id']})...", flush=True)
        raw_exec.update(execute_batch_with_isolation(base_esp, batch, spec))

    all_records.extend(_evaluate_posix_records(compiled_items, raw_exec))
    all_records.sort(key=lambda x: x["id"])
    return summarise_records(all_records, ("ansi", "posix"))


def _collect_script_records(
    items: list[dict[str, Any]],
    raw: dict[str, dict[str, Any]],
    suite: str,
) -> list[dict[str, Any]]:
    """Convert raw QEMU script batch results into suite summary records."""
    records: list[dict[str, Any]] = []
    for it in items:
        r = raw[it["id"]]
        st = r["status"]
        status = ("PASS" if r["exit_code"] == 0 else "FAIL") if st == "FINISHED" else str(st)
        records.append({
            "id": it["id"],
            "suite": suite,
            "status": status,
            "exit_code": r["exit_code"],
            "detail": (r.get("output") or "").strip()[:300],
        })
    return records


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
        lines = ["export PATH=/bin:/usr/bin:/usr/local/bin", "cd /tmp"]
        for it in batch:
            tid = it["id"]
            lines.append(f'echo "===SH24_BEGIN:{tid}==="')
            lines.append(f"/bin/sh /t/{tid}.sh 2>&1")
            lines.append(f'echo "===SH24_END:{tid}:$?==="')
        lines.append('echo "===BATCH_DONE==="')
        return extra, ("\n".join(lines) + "\n").encode("utf-8"), None

    spec = BatchExecSpec("===SH24_BEGIN", "===SH24_END", make_batch_inputs, timeout_s=30, include_locales=False)
    raw = execute_batch_with_isolation(base_esp, items, spec)
    return summarise_records(_collect_script_records(items, raw, "posix2024_shell"), ("posix2024_shell",))


_POSIX2024_XCU_ITEMS: tuple[dict[str, str], ...] = (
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
)


def _make_xcu_batch_inputs(
    batch: list[dict[str, Any]],
) -> tuple[list[tuple[str, bytes, int]], bytes, dict[str, bytes] | None]:
    """Prepare manual pages and test scripts for one XCU QEMU batch."""
    extra: list[tuple[str, bytes, int]] = [
        ("etc/man.conf", b"MANPATH /usr/share/man\nDEFINE tbl cat\nDEFINE col sh -c cat _\nDEFINE nroff nroff -mandoc\nDEFINE pager more\n", 0o644),
    ]
    man_dir = ROOT / "docs" / "man" / "man1"
    if man_dir.is_dir():
        for page in sorted(man_dir.glob("*.1")):
            extra.append((f"usr/share/man/man1/{page.name}", page.read_bytes(), 0o644))
    extra.extend((f"t/{it['id']}.sh", it["script"].encode("utf-8"), 0o755) for it in batch)
    lines = ["export PATH=/bin:/usr/bin:/usr/local/bin", "cd /tmp"]
    for it in batch:
        tid = it["id"]
        lines.append(f'echo "===XCU_BEGIN:{tid}==="')
        lines.append(f"/bin/sh /t/{tid}.sh 2>&1")
        lines.append(f'echo "===XCU_END:{tid}:$?==="')
    lines.append('echo "===BATCH_DONE==="')
    return extra, ("\n".join(lines) + "\n").encode("utf-8"), None


def run_posix2024_xcu_suite(base_esp: pathlib.Path) -> dict[str, Any]:
    """Verify all 14 first-party POSIX.1-2024 base XCU utilities in QEMU."""
    items = list(_POSIX2024_XCU_ITEMS)
    spec = BatchExecSpec("===XCU_BEGIN", "===XCU_END", _make_xcu_batch_inputs, timeout_s=35, include_locales=False)
    raw: dict[str, dict[str, Any]] = {}
    batch_size = 7
    for idx in range(0, len(items), batch_size):
        raw.update(execute_batch_with_isolation(base_esp, items[idx : idx + batch_size], spec))
    return summarise_records(_collect_script_records(items, raw, "posix2024_xcu"), ("posix2024_xcu",))


def summarise_records(records: list[dict[str, Any]], suites: tuple[str, ...]) -> dict[str, Any]:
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


def _parse_args() -> argparse.Namespace:
    """Parse CLI arguments for the in-tree POSIX compliance runner."""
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
    parser.add_argument(
        "--kvm",
        action="store_true",
        help="Enable hardware KVM acceleration (-enable-kvm -cpu host) when /dev/kvm is accessible.",
    )
    return parser.parse_args()


def _print_suite_failures(label: str, summary: dict[str, Any]) -> None:
    """Print totals and any non-passing records for one suite summary."""
    if not summary["totals"]:
        return
    print(f"{label} total: {summary['totals']}")
    for r in summary.get("records", []):
        if r["status"] != "PASS":
            print(f"  {r['status']} {r['id']}: {r['detail']}")


def main() -> int:
    """Run selected POSIX compliance suites and write results.json."""
    args = _parse_args()
    os.environ["VICTORIOS_COMPLIANCE_SMP"] = str(max(1, args.smp))
    if args.kvm:
        kvm_dev = pathlib.Path("/dev/kvm")
        if not kvm_dev.exists() or not os.access(kvm_dev, os.R_OK | os.W_OK):
            print("--kvm requested, but /dev/kvm is missing or not read/write accessible", file=sys.stderr)
            return 1
        os.environ["VICTORIOS_COMPLIANCE_KVM"] = "1"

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
    _print_suite_failures("posix2024_shell", sh24_summary)
    _print_suite_failures("posix2024_xcu", xcu_summary)
    print(f"Detailed results written to {res_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
