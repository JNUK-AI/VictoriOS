#!/usr/bin/env python3
"""Live SMP-4 QEMU fault-injection scenarios for Active-Standby (1, 1, 1) posix.elf."""

from __future__ import annotations

INIT_SCRIPT_POSIX_STANDBY_UE = (
    b"sleep 1\n"
    b"/usr/libexec/tests/hello_libc.elf || exit 1\n"
    b"echo posix-pipe-ok | cat || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

POSIX_SCENARIOS: dict[str, dict[str, object]] = {
    "posix_standby_ue": {
        "payload": b"posix_standby_ue\n",
        "disable_scrub": False,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "init_script": INIT_SCRIPT_POSIX_STANDBY_UE,
        "required": (
            "[VICTORIOS] Live posix Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live posix Active-Standby failover: OK",
            "posix-pipe-ok",
        ),
        "forbidden": (
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live posix Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live posix Active-Standby failover: OK",
            "posix-pipe-ok",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 1,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
        "min_marker_counts": {},
    },
}
