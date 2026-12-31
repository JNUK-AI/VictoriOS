#!/usr/bin/env python3
"""Live SMP-4 QEMU fault-injection scenarios for Active-Standby (1, 1, 1) blk.elf."""

from __future__ import annotations

INIT_SCRIPT_BLK_SCRUB = (
    b"sleep 2\n"
    b'echo "blk-scrub-ok" > /mnt/blk_probe || exit 1\n'
    b"cat /mnt/blk_probe || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_BLK_IDLE_STALL = (
    b'echo "blk-idle-trigger" > /mnt/blk_idle1 || exit 1\n'
    b"sleep 1\n"
    b'echo "blk-idle-after" > /mnt/blk_idle2 || exit 1\n'
    b"cat /mnt/blk_idle2 || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

INIT_SCRIPT_BLK_INFLIGHT_STALL = (
    b'echo "blk-inflight-ok" > /mnt/blk_inf || exit 1\n'
    b"cat /mnt/blk_inf || exit 1\n"
    b"date +%Y\n"
    b"cat /proc/edac\n"
    b'echo "===PROC_REDUNDANCY==="\n'
    b"cat /proc/redundancy\n"
    b'echo "[FAULT-INJECT] procfs verified"\n'
)

BLK_SCENARIOS: dict[str, dict[str, object]] = {
    "blk_scrub": {
        "payload": b"blk_scrub\n",
        "disable_scrub": False,
        "tight_heartbeat": False,
        "inflight_ticks": 50,
        "init_script": INIT_SCRIPT_BLK_SCRUB,
        "required": (
            "[VICTORIOS] Live blk Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live blk Active-Standby failover: OK",
            "[VICTORIOS] Live blk Hot-Standby respawned: OK",
            "blk-scrub-ok",
        ),
        "forbidden": (
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Redundancy inflight timeout",
        ),
        "ordered": (
            "[VICTORIOS] Live blk Primary EDAC fault planted (scrub): OK",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] Live blk Active-Standby failover: OK",
            "[VICTORIOS] Live blk Hot-Standby respawned: OK",
            "blk-scrub-ok",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 1,
        "min_failovers": 2,
        "min_ue_cutovers": 2,
        "min_standby": 1,
        "min_marker_counts": {"[VICTORIOS] Blk AHCI: OK": 2},
    },
    "blk_idle_stall": {
        "payload": b"blk_idle_stall\n",
        "disable_scrub": True,
        "tight_heartbeat": True,
        "inflight_ticks": 25,
        "init_script": INIT_SCRIPT_BLK_IDLE_STALL,
        "required": (
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Live blk Active-Standby failover: OK",
            "[VICTORIOS] Live blk Hot-Standby respawned: OK",
            "blk-idle-after",
        ),
        "forbidden": (
            "[VICTORIOS] Redundancy inflight timeout",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
        ),
        "ordered": (
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] Live blk Active-Standby failover: OK",
            "[VICTORIOS] Live blk Hot-Standby respawned: OK",
            "blk-idle-after",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_marker_counts": {"[VICTORIOS] Blk AHCI: OK": 2},
    },
    "blk_inflight_stall": {
        "payload": b"blk_inflight_stall\n",
        "disable_scrub": True,
        "tight_heartbeat": False,
        "inflight_ticks": 25,
        "init_script": INIT_SCRIPT_BLK_INFLIGHT_STALL,
        "required": (
            "[VICTORIOS] Redundancy inflight timeout",
            "[VICTORIOS] Live blk Active-Standby failover: OK",
            "[VICTORIOS] Live blk Hot-Standby respawned: OK",
            "blk-inflight-ok",
        ),
        "forbidden": (
            "[VICTORIOS] Redundancy heartbeat timeout",
            "[VICTORIOS] EDAC scrub UE->redundancy cutover: OK",
            "[VICTORIOS] EDAC #PF UE->redundancy cutover: OK",
        ),
        "ordered": (
            "[VICTORIOS] Redundancy inflight timeout",
            "[VICTORIOS] Live blk Active-Standby failover: OK",
            "[VICTORIOS] Live blk Hot-Standby respawned: OK",
            "blk-inflight-ok",
            "[FAULT-INJECT] procfs verified",
        ),
        "skip_common_drv": True,
        "min_scrubbed": 0,
        "min_failovers": 2,
        "min_ue_cutovers": 1,
        "min_standby": 1,
        "min_marker_counts": {"[VICTORIOS] Blk AHCI: OK": 2},
    },
}
