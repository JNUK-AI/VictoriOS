"""Live SMP-4 VFS Active-Standby and TMR fault-injection scenario specs."""

from __future__ import annotations

INIT_SCRIPT_VFS_STANDBY_UE = (
    b'echo "vfs-standby-state-ok" > /tmp/pre_cutover.txt || exit 1\n'
    b"sleep 2\n"
    b"cat /tmp/pre_cutover.txt\n"
    b"/usr/libexec/tests/hello_libc.elf || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_VFS_TMR = (
    b"/usr/libexec/tests/hello_libc.elf || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_VFS_TMR_UE = (
    b"sleep 1\n"
    b"/usr/libexec/tests/hello_libc.elf || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

VFS_SCENARIOS: dict[str, dict[str, object]] = {
    "vfs_standby_ue": {
        "payload": b"vfs_standby_ue\n",
        "disable_scrub": False,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "vfs_group": (1, 1, 1),
        "init_script": INIT_SCRIPT_VFS_STANDBY_UE,
        "required": (
            "[VICTORIOS] Live voted VFS EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live voted VFS replica quarantined: OK",
            "vfs-standby-state-ok",
            "[VICTORIOS] Ext2 storage smoke: OK",
        ),
        "forbidden": (
            "[VICTORIOS] Live voted VFS TMR divergence masked: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live voted VFS EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live voted VFS replica quarantined: OK",
            "vfs-standby-state-ok",
            "[VICTORIOS] Ext2 storage smoke: OK",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 1,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
    },
    "vfs_tmr_sdc": {
        "payload": b"vfs_tmr_sdc\n",
        "disable_scrub": True,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "vfs_group": (3, 2, 1),
        "init_script": INIT_SCRIPT_VFS_TMR,
        "required": (
            "[VICTORIOS] Live voted VFS TMR divergence masked: OK",
            "[VICTORIOS] Live voted VFS replica quarantined: OK",
            "[VICTORIOS] Ext2 storage smoke: OK",
        ),
        "forbidden": (
            "[VICTORIOS] Live voted VFS Simplex fallback: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live voted VFS TMR divergence masked: OK",
            "[VICTORIOS] Ext2 storage smoke: OK",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_voted_commits": 5,
        "min_divergences": 1,
        "max_quorum_failures": 0,
        "max_simplex": 0,
    },
    "vfs_tmr_ue": {
        "payload": b"vfs_tmr_ue\n",
        "disable_scrub": False,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "vfs_group": (3, 2, 1),
        "init_script": INIT_SCRIPT_VFS_TMR_UE,
        "required": (
            "[VICTORIOS] Live voted VFS EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live voted VFS replica quarantined: OK",
            "[VICTORIOS] Ext2 storage smoke: OK",
        ),
        "forbidden": (
            "[VICTORIOS] Live voted VFS Simplex fallback: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live voted VFS EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live voted VFS replica quarantined: OK",
            "[VICTORIOS] Ext2 storage smoke: OK",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 1,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
        "min_voted_commits": 5,
        "max_quorum_failures": 0,
        "max_simplex": 0,
    },
}
