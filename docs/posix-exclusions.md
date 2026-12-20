# POSIX.1-2024 Conformance Exclusions

This document lists every external `POSIX.1-2024` conformance exclusion enforced by [tools/verify_posix_conformance.py](../tools/verify_posix_conformance.py) (`EXCLUSIONS`).
It covers the Open POSIX Test Suite from the Linux Test Project (`LTP`), excluded non-POSIX interfaces, and `libc-test` functional exclusions.

## Open POSIX Test Suite Exclusions (22 Tests)

These 22 entries match `EXCLUSIONS["open-posix-tests-skipped"]` in [tools/verify_posix_conformance.py](../tools/verify_posix_conformance.py).

| Test | Category | Reason |
| :--- | :--- | :--- |
| `mmap/31-1` | Upstream / 64-bit | Test explicitly returns `UNSUPPORTED` on 64-bit architectures. |
| `aio_return/4-1` | Upstream `LTP` bug | Test checks `aio_error(&aiocb)` instead of `aio_error(&aiocb2)` and returns `PTS_UNTESTED`. |
| `aio_suspend/5-1` | Upstream `LTP` stub | Stub unconditionally calls `exit(PTS_UNTESTED)`. |
| `shm_open/23-1` | Resource limit | Test spawns more concurrent processes than one QEMU batch allows. |
| `pthread_cond_broadcast/1-2` | Resource limit | Fixed kernel thread pool capacity (`192` threads) limits the required concurrent waiter count. |
| `pthread_cond_broadcast/2-3` | Resource limit | Fixed kernel thread pool capacity (`192` threads) limits the required concurrent waiter count. |
| `pthread_cond_destroy/2-1` | Resource limit | Fixed kernel thread pool capacity (`192` threads) limits the required concurrent waiter count. |
| `pthread_cond_signal/1-2` | Resource limit | Fixed kernel thread pool capacity (`192` threads) limits the required concurrent waiter count. |
| `pthread_cond_timedwait/4-2` | Resource limit | Fixed kernel thread pool capacity (`192` threads) limits the required concurrent waiter count. |
| `pthread_detach/4-2` | Resource limit | Fixed kernel thread pool capacity (`192` threads) limits the required concurrent waiter count. |
| `pthread_create/3-2` | Scenario edge case | Alternate-stack scenario combinations in `threads_scenarii` exceed current test-harness bounds. |
| `pthread_exit/6-1` | Scenario edge case | Alternate-stack scenario combinations in `threads_scenarii` exceed current test-harness bounds. |
| `pthread_rwlock_rdlock/2-1` | Non-portable extension | Test relies on non-portable `_NP` rwlock preference constants. |
| `pthread_rwlock_rdlock/2-2` | Non-portable extension | Test relies on non-portable `_NP` rwlock preference constants. |
| `pthread_rwlock_unlock/4-1` | Non-portable extension | Test relies on undefined cross-thread rwlock unlock behavior. |
| `pthread_rwlock_unlock/4-2` | Non-portable extension | Test relies on undefined cross-thread rwlock unlock behavior. |
| `pthread_attr_setstack/2-1` | Non-portable extension | Test relies on non-portable `_NP` attribute introspection. |
| `pthread_attr_setstacksize/2-1` | Non-portable extension | Test relies on non-portable `_NP` attribute introspection. |
| `sched_setparam/25-3` | Optional `SCHED_SPORADIC` | Optional sporadic-server (`sched_ss_*`) parameter validation edge case. |
| `sched_setparam/25-4` | Optional `SCHED_SPORADIC` | Optional sporadic-server (`sched_ss_*`) parameter validation edge case. |
| `sched_setscheduler/17-4` | Optional `SCHED_SPORADIC` | Optional sporadic-server (`sched_ss_*`) parameter validation edge case. |
| `sched_setscheduler/19-4` | Optional `SCHED_SPORADIC` | Optional sporadic-server (`sched_ss_*`) parameter validation edge case. |

## Excluded Non-POSIX Interface (1 Interface)

This entry matches `EXCLUSIONS["open-posix-interfaces-skipped"]` in [tools/verify_posix_conformance.py](../tools/verify_posix_conformance.py).

| Interface | Reason |
| :--- | :--- |
| `signalfd` | Linux-specific extension outside `POSIX.1-2024` (`IEEE` Std 1003.1-2024). |

## libc-test Functional Exclusions (1 Test)

This entry matches `EXCLUSIONS["libc-test-functional"]` in [tools/verify_posix_conformance.py](../tools/verify_posix_conformance.py).

| Test | Reason |
| :--- | :--- |
| `crypt.c` | Requires optional `libcrypt`, which the in-tree `libc` omits. |

## Running Excluded Tests

Pass `--include-skipped` to execute the excluded Open POSIX Test Suite cases:

```bash
python3 tools/verify_posix_conformance.py --openposix --include-skipped --smp 4
```
