// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 12 -ffreestanding -Ilibc/include
#include "victorios/fs/MountProviderOps.hpp"
#include "victorios/hal/InputEvent.hpp"
#include "victorios/hal/Ps2Mouse.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/mm/VmSyscallOps.hpp"
#include "victorios/net/ScmRightsOps.hpp"
#include "victorios/sys/PollBatchOps.hpp"

#include <assert.h>
#include <stdint.h>
#include <sys/fb.h>
#include <sys/input.h>
#include <sys/mount.h>
#include <sys/socket.h>

extern "C" int __VERIFIER_nondet_int(void);
extern "C" unsigned short __VERIFIER_nondet_ushort(void);
extern "C" unsigned long long __VERIFIER_nondet_ulonglong(void);
extern "C" bool __VERIFIER_nondet_bool(void);

struct MockBmcBackend {
    uint64_t allocateZeroedFrame() noexcept
    {
        return 0ULL;
    }
    bool freeFrame(uint64_t) noexcept
    {
        return true;
    }
    void* physToVirt(uint64_t) noexcept
    {
        return nullptr;
    }
};

static void verifySharedRegionAndVmBounds()
{
    static_assert(victorios::mm::kFallbackSharedRegionPages == 1024U);
    static_assert(victorios::mm::kMaxSharedRegionPages == 65536U);

    const uint64_t freeBytes = __VERIFIER_nondet_ulonglong();
    const size_t tierPages   = victorios::mm::selectSharedRegionMaxPages(freeBytes);
    assert((tierPages == victorios::mm::kFallbackSharedRegionPages)
        || (tierPages == victorios::mm::kMaxSharedRegionPages));

    victorios::ipc::CNode cnode;
    const uint64_t virtBase  = __VERIFIER_nondet_ulonglong();
    const uint64_t pageCount = __VERIFIER_nondet_ulonglong();
    const uint64_t maxPages  = __VERIFIER_nondet_ulonglong();
    if (victorios::mm::validateVmCreateSharedCapArgsWithLimit(&cnode, virtBase, pageCount, 0ULL, maxPages) == 0LL) {
        assert(pageCount >= 1ULL && pageCount <= victorios::mm::kMaxSharedRegionPages);
        assert(virtBase >= victorios::mm::kUserMmapBase && virtBase < victorios::mm::kUserMmapLimit);
        assert(pageCount <= ((victorios::mm::kUserMmapLimit - virtBase) / victorios::mm::kPageSize4K));
    }

    MockBmcBackend backend;
    uint64_t pool[4] {};
    victorios::mm::SharedRegionTable<2U, 2U> table;
    assert(table.attachPool(pool, 4U, 4U));
    const uint64_t frames[3] { 0x1000ULL, 0x2000ULL, 0x3000ULL };
    uint64_t id0 = 0ULL;
    assert(table.createFromPages(frames, 3U, id0));
    const victorios::mm::SharedRegion<2U>* reg = table.find(id0);
    assert(reg != nullptr && reg->usesPool && table.pageAt(*reg, 2U) == 0x3000ULL);
    assert(table.refCount(id0) == 1U);
    assert(table.retain(id0));
    assert(table.refCount(id0) == 2U);
    assert(!table.release(id0, backend));
    assert(table.releaseRefOnly(id0));
    assert(table.reapZeroRefRegions(backend) == 1U);
}

static void verifyScmRightsAndSocketHeader()
{
    static_assert(SCM_RIGHTS == victorios::net::kWireScmRights);
    static_assert(MSG_CTRUNC == static_cast<int>(victorios::net::kWireMsgCtrunc));
    static_assert(static_cast<uint32_t>(MSG_CMSG_CLOEXEC) == victorios::net::kWireMsgCmsgCloexec);
    static_assert(CMSG_ALIGN(sizeof(struct cmsghdr)) == victorios::net::kScmCmsgDataOffset);

    unsigned char ctrlBuf[64] {};
    struct msghdr mh {};
    mh.msg_control        = ctrlBuf;
    mh.msg_controllen     = sizeof(ctrlBuf);
    struct cmsghdr* first = CMSG_FIRSTHDR(&mh);
    assert(first == CMSG_NXTHDR(&mh, (struct cmsghdr*)0));
    first->cmsg_len   = static_cast<socklen_t>(CMSG_LEN(sizeof(int)));
    first->cmsg_level = SOL_SOCKET;
    first->cmsg_type  = SCM_RIGHTS;
    assert(CMSG_NXTHDR(&mh, first) != (struct cmsghdr*)0);

    const size_t bundleFds = static_cast<size_t>(__VERIFIER_nondet_ushort() % 9U);
    const size_t maxCtrl   = static_cast<size_t>(__VERIFIER_nondet_ushort() % 128U);
    bool truncated         = false;
    const size_t deliver   = victorios::net::computeScmDeliverCount(bundleFds, maxCtrl, truncated);
    assert(deliver <= bundleFds);
    assert(truncated == (deliver < bundleFds));

    victorios::sys::FdEntry unixSock { victorios::sys::FdKind::Socket, 1, 0ULL, 0U, false, false };
    assert(!victorios::net::isTransferableScmEntry(unixSock, true));
    assert(victorios::net::isTransferableScmEntry(unixSock, false));
}

static void verifyDisplayAndInputHeaders()
{
    static_assert(sizeof(victorios::hal::InputEvent) == 16U);
    static_assert(sizeof(struct input_event) == 16U);
    static_assert(sizeof(struct fb_info) == 32U);
    static_assert(EV_KEY == static_cast<unsigned int>(victorios::hal::InputEventType::Key));
    static_assert(EV_REL == static_cast<unsigned int>(victorios::hal::InputEventType::Rel));
    static_assert(REL_WHEEL == victorios::hal::kRelWheel);

    victorios::hal::InputEventQueue q;
    const victorios::hal::InputEvent e1 { 10ULL, EV_KEY, 0x1EU, KEY_PRESS };
    q.push(e1);
    assert(q.count() == 1U);
    victorios::hal::InputEvent popped {};
    assert(q.tryPop(popped));
    assert(popped.timestampTicks == 10ULL && popped.code == 0x1EU && popped.value == KEY_PRESS);
    assert(q.isEmpty());

    victorios::hal::Ps2MouseDecoder mouse;
    mouse.setHasWheel(true);
    mouse.feedByte(0x00U, 1ULL); // missing sync bit -> resync
    assert(mouse.resyncCount() == 1U);
    mouse.feedByte(0x09U, 2ULL); // sync + left button
    mouse.feedByte(0x05U, 2ULL); // dx = +5
    mouse.feedByte(0x03U, 2ULL); // raw dy = +3 -> relY = -3
    mouse.feedByte(0x0FU, 2ULL); // wheel = -1
    assert(mouse.packetCount() == 1U);
    victorios::hal::InputEvent mev {};
    assert(mouse.tryPopEvent(mev) && mev.code == BTN_LEFT && mev.value == KEY_PRESS);
    assert(mouse.tryPopEvent(mev) && mev.code == REL_X && mev.value == 5);
    assert(mouse.tryPopEvent(mev) && mev.code == REL_Y && mev.value == -3);
    assert(mouse.tryPopEvent(mev) && mev.code == REL_WHEEL && mev.value == -1);
}

static void verifyMountProviderOps()
{
    static_assert(sizeof(victorios::fs::MountWireReq) == 320U);
    static_assert(sizeof(struct MountProviderReq) == 320U);
    static_assert(sizeof(victorios::fs::MountWireRep) == 304U);
    static_assert(sizeof(struct MountProviderRep) == 304U);
    static_assert(sizeof(victorios::fs::MountCompletedEnvelope) == 312U);
    static_assert(MOUNT_TRANSFER_WINDOW_BYTES == victorios::fs::kMountTransferBytes);
    static_assert(MNT_NODE_FILE == 1U && MNT_NODE_DIR == 2U && MNT_NODE_SYMLINK == 4U);
    static_assert(victorios::ipc::kCNodeSlots >= 216U);

    victorios::fs::ExternalMountTable mounts;
    assert(mounts.registerMount(0U, victorios::types::StringView("/dev/x", 6U), 10, 0U) == victorios::abi::kErrBusy);
    assert(mounts.registerMount(0U, victorios::types::StringView("/proc/x", 7U), 10, 0U) == victorios::abi::kErrBusy);
    assert(mounts.registerMount(0U, victorios::types::StringView("/", 1U), 10, 0U) == victorios::abi::kErrBusy);
    assert(mounts.registerMount(0U, victorios::types::StringView("/mnt/../x", 9U), 10, 0U)
        == victorios::abi::kErrInvalidArg);
    assert(mounts.registerMount(0U, victorios::types::StringView("/mnt/ai", 7U), 10, MNT_RDONLY) == 0LL);

    uint32_t outId = 99U;
    victorios::types::StringView rel {};
    assert(mounts.resolvePath(victorios::types::StringView("/mnt/ai/file", 12U), 10, outId, rel)
        == victorios::abi::kErrDeadlk);
    assert(mounts.resolvePath(victorios::types::StringView("/mnt/ai/file", 12U), 11, outId, rel) == 0LL);
    assert(outId == 0U && rel.size() == 5U);
    assert(mounts.checkOwnerRecursion(0U, 10) == victorios::abi::kErrDeadlk);
    assert(mounts.checkOwnerRecursion(0U, 11) == 0LL);

    uint32_t rmId = 99U;
    assert(mounts.unregisterByPrefix(victorios::types::StringView("/mnt/ai", 7U), rmId) == 0LL);
    assert(rmId == 0U && !mounts.hasActiveMounts());
}

int main()
{
    static_assert(sizeof(victorios::sys::PollBatchWireItem) == 8U);
    static_assert(static_cast<uint64_t>(victorios::ipc::PosixOp::PollBatch) == 0x37DULL);
    static_assert(static_cast<uint64_t>(victorios::ipc::PosixOp::PollEpochMap) == 0x37EULL);

    const uint64_t count = __VERIFIER_nondet_ulonglong();
    if (victorios::sys::isValidPollBatchCount(static_cast<size_t>(count))) {
        assert(count <= victorios::sys::kMaxPollBatchItems);
        assert(count * sizeof(victorios::sys::PollBatchWireItem) <= victorios::ipc::kIpcDataMax);
    }

    const int16_t reqEvents = static_cast<int16_t>(__VERIFIER_nondet_ushort());
    const uint64_t kind     = __VERIFIER_nondet_ulonglong();
    const int16_t rev       = victorios::sys::translateWirePollEvents(reqEvents, kind);
    const uint16_t allowed
        = static_cast<uint16_t>(victorios::sys::kPollBitIn | victorios::sys::kPollBitOut | victorios::sys::kPollBitErr
            | victorios::sys::kPollBitHup | victorios::sys::kPollBitRdNorm | victorios::sys::kPollBitWrNorm);
    assert((static_cast<uint16_t>(rev) & static_cast<uint16_t>(~allowed)) == 0U);

    const int32_t timeoutMs = __VERIFIER_nondet_int();
    const uint64_t elapsed  = __VERIFIER_nondet_ulonglong();
    const bool hasExt       = __VERIFIER_nondet_bool();
    const uint64_t ticks    = victorios::sys::computePollSleepTicks(timeoutMs, elapsed, hasExt);
    if (timeoutMs == 0) {
        assert(ticks == 0ULL);
    } else if (hasExt) {
        assert(ticks <= victorios::sys::kExternalPollSliceTicks);
    }

    verifySharedRegionAndVmBounds();
    verifyScmRightsAndSocketHeader();
    verifyDisplayAndInputHeaders();
    verifyMountProviderOps();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
