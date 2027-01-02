#include "victorios/fs/IronDukeBridgeOps.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

using victorios::fs::IronDukeHandleTable;
using victorios::fs::IronDukeMountMode;
using victorios::fs::IronDukeOpenHandle;
using victorios::fs::isValidIronDukeCtlOp;
using victorios::fs::kIronDukeHandleBase;
using victorios::fs::kMaxIronDukeHandles;
using victorios::fs::matchIronDukeMount;
using victorios::fs::translateIronDukeDispatchError;
using victorios::types::StringView;

namespace {

/// @brief Shadow oracle record mirroring one `IronDukeHandleTable` slot.
struct ShadowSlot {
    bool active { false };
    bool disconnected { false };
    uint32_t refCount { 0U };
};

/// @brief Execute one differential handle-table step against the shadow oracle.
static void stepHandleTable(
    IronDukeHandleTable& table, ShadowSlot (&oracle)[kMaxIronDukeHandles], uint8_t action, uint8_t idx) noexcept
{
    const size_t slot    = static_cast<size_t>(idx % kMaxIronDukeHandles);
    const int32_t handle = kIronDukeHandleBase + static_cast<int32_t>(slot);
    if (action == 0U) {
        const int32_t got = table.allocate(static_cast<uint64_t>(slot) + 1ULL, 1U, (idx & 1U) != 0U, "/mnt/ironduke/f");
        if (got >= 0) {
            const size_t gotSlot = static_cast<size_t>(got - kIronDukeHandleBase);
            assert(gotSlot < kMaxIronDukeHandles);
            assert(!oracle[gotSlot].active);
            oracle[gotSlot].active       = true;
            oracle[gotSlot].disconnected = false;
            oracle[gotSlot].refCount     = 1U;
        }
    } else if (action == 1U) {
        const int64_t rc = table.addRef(handle);
        if (oracle[slot].active) {
            assert(rc == 0LL);
            ++oracle[slot].refCount;
        } else {
            assert(rc < 0LL);
        }
    } else if (action == 2U) {
        bool freed       = false;
        const int64_t rc = table.release(handle, freed);
        if (oracle[slot].active) {
            assert(rc == 0LL);
            --oracle[slot].refCount;
            assert(freed == (oracle[slot].refCount == 0U));
            if (freed) {
                oracle[slot] = ShadowSlot {};
            }
        } else {
            assert(rc < 0LL);
        }
    } else if (action == 3U) {
        table.markAllDisconnected();
        for (size_t i = 0U; i < kMaxIronDukeHandles; ++i) {
            if (oracle[i].active) {
                oracle[i].disconnected = true;
            }
        }
    } else {
        const IronDukeOpenHandle* const ptr = table.lookup(handle);
        assert((ptr != nullptr) == oracle[slot].active);
        if (ptr != nullptr) {
            assert(ptr->disconnected == oracle[slot].disconnected);
            assert(ptr->refCount == oracle[slot].refCount);
        }
    }
}

/// @brief Verify mount routing, control validation, and error translation for one fuzz chunk.
static void fuzzStatelessHelpers(const uint8_t* data, size_t size) noexcept
{
    if (size < 10U) {
        return;
    }
    uint64_t rawOp = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        rawOp |= static_cast<uint64_t>(data[i]) << (i * 8U);
    }
    const size_t payLen = static_cast<size_t>(data[8]) | (static_cast<size_t>(data[9]) << 8U);
    const bool valid    = isValidIronDukeCtlOp(rawOp, payLen);
    assert(valid == ((((rawOp >= 0x701ULL) && (rawOp <= 0x70FULL)) || (rawOp == 0x7FFULL)) && (payLen <= 7848U)));

    const uint8_t status = data[0];
    if (status != 0U) {
        assert(translateIronDukeDispatchError(status) < 0LL);
    } else {
        assert(translateIronDukeDispatchError(status) == 0LL);
    }

    char pathBuf[64] {};
    const size_t pLen = ((size - 10U) < (sizeof(pathBuf) - 1U)) ? (size - 10U) : (sizeof(pathBuf) - 1U);
    for (size_t i = 0U; i < pLen; ++i) {
        pathBuf[i] = static_cast<char>(data[10U + i]);
    }
    const StringView path(pathBuf, pLen);
    StringView rel {};
    assert(!matchIronDukeMount("/dev/ironduke", IronDukeMountMode::Rootfs, rel));
    assert(!matchIronDukeMount("/proc/stat", IronDukeMountMode::Rootfs, rel));
    (void)matchIronDukeMount(path, static_cast<IronDukeMountMode>(data[0] % 3U), rel);
}

} // namespace

/// @brief Stateful differential libFuzzer entry point for `IronDukeBridgeOps.hpp`.
/// @satisfies VICTORIOS-IRONDUKE-006-02
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 2U)) {
        return 0;
    }
    IronDukeHandleTable table {};
    ShadowSlot oracle[kMaxIronDukeHandles] {};
    table.reset();
    for (size_t i = 0U; (i + 1U) < size; i += 2U) {
        stepHandleTable(table, oracle, data[i] % 5U, data[i + 1U]);
    }
    fuzzStatelessHelpers(data, size);
    return 0;
}
