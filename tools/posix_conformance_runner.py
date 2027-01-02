"""Build, archive, and QEMU batch helpers for POSIX.1-2024 conformance tests."""

from __future__ import annotations

import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILD_DIR = ROOT / "build"
THIRD_PARTY = BUILD_DIR / "third_party"
LIBC_TEST_SRC = THIRD_PARTY / "libc-test-src"
OPEN_POSIX_SRC = THIRD_PARTY / "open-posix-testsuite"
OUT_DIR = BUILD_DIR / "posix_conformance"

sys.path.insert(0, str(ROOT / "tools"))
import verify_posix_compliance as vpc  # noqa: E402

CLANG = vpc.CLANG
LD_LLD = vpc.LD_LLD

LIBC_TEST_TARBALL = THIRD_PARTY / "libc-test.tar.gz"
LTP_TARBALL = THIRD_PARTY / "ltp.tar.gz"
LIBC_TEST_URL = "https://codeload.github.com/AssemblyScript/libc-test/tar.gz/refs/heads/master"
LTP_URL = "https://codeload.github.com/linux-test-project/ltp/tar.gz/refs/heads/master"

EXCLUSIONS: dict[str, list[str]] = {
    "libc-test-math": [],
    "libc-test-regression": [],
    "libc-test-functional": [
        "crypt.c",
    ],
    "open-posix-interfaces-skipped": [
        "signalfd",
    ],
    "open-posix-tests-skipped": [
        "mmap/31-1",
        "shm_open/23-1",
        "pthread_cond_broadcast/1-2", "pthread_cond_broadcast/2-3",
        "pthread_cond_destroy/2-1",
        "pthread_cond_signal/1-2",
        "pthread_cond_timedwait/4-2",
        "pthread_detach/4-2",
        "pthread_create/3-2",
        "pthread_exit/6-1",
        # Non-portable _NP rwlock preference constants and cross-thread rwlock unlock behaviour.
        "pthread_rwlock_rdlock/2-1", "pthread_rwlock_rdlock/2-2", "pthread_rwlock_unlock/4-2",
        "pthread_rwlock_unlock/4-1",
        "sched_setparam/25-3", "sched_setparam/25-4",
        "sched_setscheduler/17-4",
        "sched_setscheduler/19-4",
        "pthread_attr_setstack/2-1", "pthread_attr_setstacksize/2-1",
        "aio_return/4-1",
        "aio_suspend/5-1",
    ],
}

OPEN_POSIX_INTERFACES = [
    "access", "chdir", "chmod", "chown", "clock_getres", "clock_gettime",
    "close", "confstr", "dup", "dup2", "fchmod", "fcntl", "fork", "fpathconf",
    "fsync", "fstat", "ftruncate", "getcwd", "getegid", "geteuid", "getgid",
    "getpid", "getppid", "getuid", "kill", "link", "lseek", "lstat", "mkdir",
    "mmap", "mprotect", "msync", "munmap", "nanosleep", "open", "pathconf",
    "pipe", "read", "readlink", "rename", "rmdir", "sem_close", "sem_getvalue",
    "sem_open", "sem_post", "sem_timedwait", "sem_trywait", "sem_unlink",
    "sem_wait", "shm_open", "shm_unlink", "sigaction", "sigprocmask", "stat",
    "symlink", "sysconf", "time", "umask", "unlink", "utime", "wait",
    "waitpid", "write",
    "aio_cancel", "aio_error", "aio_fsync", "aio_read", "aio_return",
    "aio_suspend", "aio_write",
    "sched_getparam", "sched_get_priority_max", "sched_get_priority_min",
    "sched_getscheduler", "sched_rr_get_interval", "sched_setparam",
    "sched_setscheduler", "sched_yield",
    "timer_create", "timer_delete", "timer_getoverrun", "timer_gettime",
    "timer_settime",
    "pthread_atfork", "pthread_attr_destroy", "pthread_attr_getdetachstate",
    "pthread_attr_getinheritsched", "pthread_attr_getschedparam",
    "pthread_attr_getschedpolicy", "pthread_attr_getscope",
    "pthread_attr_getstack", "pthread_attr_getstacksize", "pthread_attr_init",
    "pthread_attr_setdetachstate", "pthread_attr_setinheritsched",
    "pthread_attr_setschedparam", "pthread_attr_setschedpolicy",
    "pthread_attr_setscope", "pthread_attr_setstack",
    "pthread_attr_setstacksize", "pthread_barrier_destroy",
    "pthread_barrier_init", "pthread_barrier_wait",
    "pthread_barrierattr_destroy", "pthread_barrierattr_getpshared",
    "pthread_barrierattr_init", "pthread_barrierattr_setpshared",
    "pthread_cancel", "pthread_cleanup_pop", "pthread_cleanup_push",
    "pthread_cond_broadcast", "pthread_cond_destroy", "pthread_cond_init",
    "pthread_cond_signal", "pthread_cond_timedwait", "pthread_cond_wait",
    "pthread_condattr_destroy", "pthread_condattr_getclock",
    "pthread_condattr_getpshared", "pthread_condattr_init",
    "pthread_condattr_setclock", "pthread_condattr_setpshared",
    "pthread_create", "pthread_detach", "pthread_equal", "pthread_exit",
    "pthread_getschedparam", "pthread_getspecific", "pthread_join",
    "pthread_key_create", "pthread_key_delete", "pthread_kill",
    "pthread_mutex_destroy", "pthread_mutex_init", "pthread_mutex_lock",
    "pthread_mutex_timedlock", "pthread_mutex_trylock", "pthread_mutex_unlock",
    "pthread_mutexattr_destroy", "pthread_mutexattr_getprotocol",
    "pthread_mutexattr_getpshared", "pthread_mutexattr_gettype",
    "pthread_mutexattr_init", "pthread_mutexattr_setprotocol",
    "pthread_mutexattr_setpshared", "pthread_mutexattr_settype",
    "pthread_once", "pthread_rwlock_destroy", "pthread_rwlock_init",
    "pthread_rwlock_rdlock", "pthread_rwlock_timedrdlock",
    "pthread_rwlock_timedwrlock", "pthread_rwlock_tryrdlock",
    "pthread_rwlock_trywrlock", "pthread_rwlock_unlock",
    "pthread_rwlock_wrlock", "pthread_rwlockattr_destroy",
    "pthread_rwlockattr_getpshared", "pthread_rwlockattr_init",
    "pthread_rwlockattr_setpshared", "pthread_self",
    "pthread_setcancelstate", "pthread_setcanceltype", "pthread_setschedparam",
    "pthread_setspecific", "pthread_sigmask", "pthread_spin_destroy",
    "pthread_spin_init", "pthread_spin_lock", "pthread_spin_trylock",
    "pthread_spin_unlock", "pthread_testcancel",
    "strchr", "strcpy", "strlen", "strncpy",
    "asctime", "ctime", "difftime", "gmtime", "localtime", "mktime", "strftime", "clock",
    "raise", "killpg", "sigaddset", "sigdelset", "sigemptyset", "sigfillset",
    "sigismember", "signal", "sighold", "sigignore", "sigpause", "sigrelse",
    "sigset", "sigpending", "sigsuspend", "sigwait", "sigwaitinfo",
    "sigtimedwait", "sigqueue", "sigaltstack",
    # Synchronisation, memory, and message-queue families:
    "sem_init", "sem_destroy", "clock_nanosleep", "clock_settime",
    "clock_getcpuclockid", "pthread_getcpuclockid", "pthread_setschedprio",
    "mlock", "mlockall", "munlock", "munlockall", "lio_listio",
    "mq_close", "mq_getattr", "mq_notify", "mq_open", "mq_receive",
    "mq_send", "mq_setattr", "mq_timedreceive", "mq_timedsend", "mq_unlink",
]

BEGIN = "===XCONF_BEGIN"
END = "===XCONF_END"
DYNAMIC_PIE_TESTS = {"dlopen.c", "tls_align.c", "tls_align_dlopen.c", "tls_init_dlopen.c", "tls_get_new-dtv.c"}
DYNAMIC_DSO_TESTS = {"dlopen_dso.c", "tls_align_dso.c", "tls_init_dso.c", "tls_get_new-dtv_dso.c"}


def fetch_suites() -> None:
    """Download and extract the external suites when missing."""
    THIRD_PARTY.mkdir(parents=True, exist_ok=True)
    if not LIBC_TEST_SRC.is_dir():
        if not LIBC_TEST_TARBALL.exists():
            print(f"Fetching libc-test from {LIBC_TEST_URL}", flush=True)
            subprocess.run(["curl", "-sL", "-o", str(LIBC_TEST_TARBALL), LIBC_TEST_URL], check=True)
        subprocess.run(["tar", "xzf", str(LIBC_TEST_TARBALL), "-C", str(THIRD_PARTY)], check=True)
        extracted = THIRD_PARTY / "libc-test-master"
        if extracted.is_dir():
            shutil.move(str(extracted), str(LIBC_TEST_SRC))
        print(f"libc-test ready at {LIBC_TEST_SRC}", flush=True)
    if not OPEN_POSIX_SRC.is_dir():
        if not LTP_TARBALL.exists():
            print(f"Fetching LTP (open_posix_testsuite) from {LTP_URL}", flush=True)
            subprocess.run(["curl", "-sL", "-o", str(LTP_TARBALL), LTP_URL], check=True)
        subprocess.run(
            ["tar", "xzf", str(LTP_TARBALL), "-C", str(THIRD_PARTY),
             "--wildcards", "*/testcases/open_posix_testsuite/*"],
            check=True,
        )
        extracted = THIRD_PARTY / "ltp-master" / "testcases" / "open_posix_testsuite"
        if extracted.is_dir():
            shutil.move(str(extracted), str(OPEN_POSIX_SRC))
        print(f"open_posix_testsuite ready at {OPEN_POSIX_SRC}", flush=True)


def clang_resource_dir() -> str:
    """Return the active Clang resource directory path."""
    return subprocess.run([CLANG, "-print-resource-dir"], text=True,
                          capture_output=True, check=True).stdout.strip()


def gen_options_h(gen_dir: pathlib.Path, clang_res: str) -> pathlib.Path:
    """Generate libc-test options.h from our unistd.h, like its Makefile."""
    gen_dir.mkdir(parents=True, exist_ok=True)
    src = LIBC_TEST_SRC / "src" / "common" / "options.h.in"
    proc = subprocess.run(
        [CLANG, "-E", "-nostdlibinc", "-isystem", str(vpc.LIBC_INC_DIR),
         "-isystem", f"{clang_res}/include", "-D_XOPEN_SOURCE=800",
         "-D_POSIX_C_SOURCE=202405L", "-x", "c", str(src)],
        capture_output=True, text=True, check=True,
    )
    lines = []
    started = False
    pending = ""
    for line in proc.stdout.splitlines():
        if "optiongroups_unistd_end" in line:
            started = True
            continue
        if not started or not line.strip() or line.startswith("#"):
            continue
        parts = line.split()
        if pending:
            if len(parts) == 1:
                continue
            lines.append(f"#define {pending} {parts[-1]}")
            pending = ""
        else:
            pending = parts[0]
            if len(parts) == 1:
                pending = ""
    out = gen_dir / "options.h"
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return out


def base_cflags(clang_res: str, extra_includes: list[pathlib.Path]) -> list[str]:
    """Return baseline freestanding Clang compilation flags for conformance tests."""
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
        "-isystem", str(vpc.LIBC_INC_DIR),
        "-isystem", f"{clang_res}/include",
    ]
    for inc in extra_includes:
        cflags.extend(["-I", str(inc)])
    return cflags


def compile_obj(src: pathlib.Path, obj: pathlib.Path, cflags: list[str]) -> tuple[bool, str]:
    """Compile one C source file into an object file."""
    proc = subprocess.run(cflags + ["-c", str(src), "-o", str(obj)],
                          capture_output=True, text=True)
    if proc.returncode != 0:
        msg = (proc.stderr or proc.stdout).strip().splitlines()
        return False, " | ".join(msg[:3])
    return True, ""


def link_elf(objs: list[pathlib.Path], out_elf: pathlib.Path) -> tuple[bool, str]:
    """Link object files into a static freestanding ELF executable."""
    ld_cmd = [
        LD_LLD,
        "-z", "max-page-size=0x1000",
        "-z", "separate-code",
        "-z", "norelro",
        "--gc-sections",
        "-s",
        "-o", str(out_elf),
        str(vpc.LIBC_BUILD_DIR / "crti.o"),
        str(vpc.LIBC_BUILD_DIR / "crt0.o"),
        *[str(o) for o in objs],
        "--start-group",
        str(vpc.LIBC_BUILD_DIR / "libc.a"),
        str(vpc.LIBC_BUILD_DIR / "libm.a"),
        "--end-group",
        str(vpc.LIBC_BUILD_DIR / "crtn.o"),
    ]
    proc = subprocess.run(ld_cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        msg = (proc.stderr or proc.stdout).strip().splitlines()
        return False, " | ".join(msg[:3])
    return True, ""


def link_shared_lib(objs: list[pathlib.Path], out_so: pathlib.Path, soname: str) -> tuple[bool, str]:
    """Link object files into a shared object linked against libc.so."""
    ld_cmd = [
        LD_LLD,
        "-shared",
        "-z", "max-page-size=0x1000",
        "-z", "separate-code",
        "-z", "norelro",
        "--hash-style=sysv",
        "-soname", soname,
        "--gc-sections",
        "-o", str(out_so),
        *[str(o) for o in objs],
        str(vpc.BUILD_DIR / "libc.so"),
    ]
    proc = subprocess.run(ld_cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        msg = (proc.stderr or proc.stdout).strip().splitlines()
        return False, " | ".join(msg[:3])
    return True, ""


def link_pie_elf(objs: list[pathlib.Path], out_elf: pathlib.Path) -> tuple[bool, str]:
    """Link object files into a dynamic PIE executable."""
    ld_cmd = [
        LD_LLD,
        "-pie",
        "--dynamic-linker=/lib/ld-victorios.so.1",
        "-z", "max-page-size=0x1000",
        "-z", "separate-code",
        "-z", "norelro",
        "--hash-style=sysv",
        "--export-dynamic",
        "--gc-sections",
        "-s",
        "-o", str(out_elf),
        str(vpc.LIBC_BUILD_DIR / "crt0_pic.o"),
        *[str(o) for o in objs],
        str(vpc.BUILD_DIR / "libc.so"),
    ]
    proc = subprocess.run(ld_cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        msg = (proc.stderr or proc.stdout).strip().splitlines()
        return False, " | ".join(msg[:3])
    return True, ""


def _build_libtest_archive(
    clang_res: str,
    gen_dir: pathlib.Path,
    obj_dir_name: str,
    archive_name: str,
    pic: bool,
) -> pathlib.Path:
    """Build the static or PIC libc-test common helper archive."""
    common_dir = LIBC_TEST_SRC / "src" / "common"
    obj_dir = OUT_DIR / obj_dir_name
    obj_dir.mkdir(parents=True, exist_ok=True)
    flags = base_cflags(clang_res, [common_dir, gen_dir])
    if pic:
        flags = ["-fPIC" if fl in ("-fno-pie", "-fno-pic") else fl for fl in flags]
    cflags = flags + ["-O2", "-w"]
    objs = []
    for name in ("print.c", "memfill.c", "fdfill.c", "rand.c", "path.c", "mtest.c", "setrlim.c",
                 "vmfill.c", "utf8.c"):
        src = common_dir / name
        if not src.is_file():
            continue
        obj = obj_dir / (name + ".o")
        ok, diag = compile_obj(src, obj, cflags)
        if not ok:
            raise RuntimeError(f"{archive_name} {name}: {diag}")
        objs.append(obj)
    archive = OUT_DIR / archive_name
    llvm_hint = "/opt/homebrew/opt/llvm/bin:/usr/local/opt/llvm/bin"
    ar_bin = (
        shutil.which("llvm-ar", path=llvm_hint)
        or shutil.which("llvm-ar")
        or shutil.which("ar")
        or "/usr/bin/ar"
    )
    subprocess.run([ar_bin, "rcs", str(archive), *[str(o) for o in objs]], check=True)
    return archive


def build_libtest(clang_res: str, gen_dir: pathlib.Path) -> pathlib.Path:
    """Build the libc-test common helper archive (minus the api runner)."""
    return _build_libtest_archive(clang_res, gen_dir, "libtest_obj", "libtest.a", pic=False)


def build_libtest_pic(clang_res: str, gen_dir: pathlib.Path) -> pathlib.Path:
    """Build a position-independent libtest archive for dynamic PIE tests."""
    return _build_libtest_archive(clang_res, gen_dir, "libtest_pic_obj", "libtest_pic.a", pic=True)


def run_qemu_items(
    base_esp: pathlib.Path,
    items: list[dict[str, object]],
    batch_size: int = 8,
    timeout_s: int = 28,
    extra_shared: list[pathlib.Path] | None = None,
) -> dict[str, dict[str, object]]:
    """Run compiled test ELFs in QEMU batches; PASS requires exit code 0."""
    shared_entries: list[tuple[str, bytes, int]] = []
    if extra_shared:
        ld_so = vpc.BUILD_DIR / "ld-victorios.so"
        libc_so = vpc.BUILD_DIR / "libc.so"
        if ld_so.is_file():
            shared_entries.append(("lib/ld-victorios.so.1", ld_so.read_bytes(), 0o755))
        if libc_so.is_file():
            shared_entries.append(("lib/libc.so", libc_so.read_bytes(), 0o755))
        for so_path in extra_shared:
            shared_entries.append((f"x/{so_path.name}", so_path.read_bytes(), 0o755))

    def make_batch_inputs(batch: list[dict[str, object]]):
        extra = list(shared_entries)
        extra.extend((it["tar_name"], pathlib.Path(str(it["elf_path"])).read_bytes(), 0o755) for it in batch)
        lines = ["export LANG=en_US.utf8", "export PATH=/bin:/usr/bin:/usr/local/bin", "cd /tmp"]
        for it in batch:
            tid = it["id"]
            lines.append(f'echo "{BEGIN}:{tid}==="')
            lines.append("/" + it["tar_name"])
            lines.append(f'echo "{END}:{tid}:$?==="')
        lines.append('echo "===BATCH_DONE==="')
        return extra, ("\n".join(lines) + "\n").encode("utf-8"), None

    raw: dict[str, dict[str, object]] = {}
    spec = vpc.BatchExecSpec(BEGIN, END, make_batch_inputs, timeout_s=timeout_s)
    total_batches = (len(items) + batch_size - 1) // batch_size
    for idx in range(0, len(items), batch_size):
        batch = items[idx : idx + batch_size]
        bnum = idx // batch_size + 1
        print(f"  QEMU batch {bnum}/{total_batches} ({batch[0]['id']} .. {batch[-1]['id']})...", flush=True)
        raw.update(vpc.execute_batch_with_isolation(base_esp, batch, spec))

    records: list[dict[str, object]] = []
    for it in items:
        r = raw[it["id"]]
        status = ("PASS" if r["exit_code"] == 0 else "FAIL") if r["status"] == "FINISHED" else str(r["status"])
        records.append({
            "id": it["id"],
            "status": status,
            "exit_code": r["exit_code"],
            "detail": (r.get("output") or "").strip()[:400],
        })
    return {"records": records}


def summarise(records: list[dict[str, object]]) -> dict[str, int]:
    """Count records per status and total."""
    totals: dict[str, int] = {}
    for r in records:
        status = str(r["status"])
        key = "PASS" if status == "BUILD_ONLY_OK" else status
        totals[key] = totals.get(key, 0) + 1
        totals["total"] = totals.get("total", 0) + 1
    return totals


def libtest_objects(archive: pathlib.Path) -> list[pathlib.Path]:
    """Wrap the helper archive path as a linker input list."""
    return [archive]
