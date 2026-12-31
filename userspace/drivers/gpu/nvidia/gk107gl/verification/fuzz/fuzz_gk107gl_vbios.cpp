#include "../../src/Gk107glMm.cpp"
#include "gpu/nvidia/gk107gl/Gk107glChannels.hpp"
#include "gpu/nvidia/gk107gl/Gk107glFifo.hpp"
#include "gpu/nvidia/gk107gl/Gk107glOpenClBridge.hpp"
#include "gpu/nvidia/gk107gl/Gk107glVbios.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace gpu::nvidia::gk107gl;

    if (data == nullptr)
        return 0;

    // Fuzz BIT VBIOS ROM parser safely on arbitrary lengths.
    NvidiaVbiosSummary summary {};
    const bool romOk = parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(data, size), summary);
    if (romOk) {
        if (!summary.valid || (summary.romBytes != size) || (size < kMinNvidiaVbiosBytes)
            || (static_cast<size_t>(summary.bitHeaderOffset) >= size)) {
            __builtin_trap();
        }
    } else if (summary.valid || (summary.romBytes != 0U)) {
        __builtin_trap();
    }

    // Fuzz GOP scanout validation inside 128 MB BAR1.
    if (size >= 16U) {
        GopScanoutInfo req {};
        req.width       = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8U);
        req.height      = static_cast<uint32_t>(data[2]) | (static_cast<uint32_t>(data[3]) << 8U);
        req.pitchPixels = static_cast<uint32_t>(data[4]) | (static_cast<uint32_t>(data[5]) << 8U);
        req.vramOffset  = static_cast<uint64_t>(data[6]) << 12U;
        GopScanoutInfo gop {};
        if (validateGopScanout(req, kBar1VramBytes, gop)) {
            if (!gop.active || (gop.width == 0U) || (gop.height == 0U) || (gop.pitchPixels < gop.width)
                || (gop.vramOffset >= kBar1VramBytes)) {
                __builtin_trap();
            }
        }
    }

    // Fuzz Kepler method header and GPFIFO entry encoders.
    if (size >= 6U) {
        uint32_t hdr = 0U;
        (void)encodeKeplerMethodHeader(data[0], static_cast<uint16_t>(data[1]) | (static_cast<uint16_t>(data[2]) << 8U),
            static_cast<uint16_t>(data[3]) | (static_cast<uint16_t>(data[4]) << 8U), hdr);
        GpFifoEntry entry {};
        (void)encodeGpFifoEntry(static_cast<uint64_t>(data[5]) << 2U, static_cast<uint32_t>(data[0]) + 1U, entry);
        KeplerPde pde {};
        (void)encodeKeplerPde(static_cast<uint64_t>(data[1]) << 12U, static_cast<KeplerMemTarget>(data[2] & 3U),
            static_cast<uint8_t>(data[3] & 3U), pde);
        KeplerRunlistEntry rl {};
        (void)encodeRunlistEntry(static_cast<uint32_t>(data[4]), static_cast<uint16_t>(data[5]), rl);
    }

    // Fuzz OpenCL dispatch validation against a clean hardware-bound compute ring.
    if (size >= 12U) {
        struct FuzzMmio {
            static uint32_t read32(uintptr_t, uint32_t) noexcept
            {
                return 0U;
            }
            static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
        };
        alignas(256) uint32_t hwPush[kPushRingDwords] {};
        alignas(128) GpFifoEntry hwGp[kGpFifoEntries] {};
        alignas(8) uint64_t hwFence = 0ULL;
        ChannelRingBacking backing {};
        backing.pushVirt      = hwPush;
        backing.pushGpuAddr   = 0x00A00000ULL;
        backing.gpfifoVirt    = hwGp;
        backing.gpfifoGpuAddr = 0x00A00100ULL;
        backing.fenceVirt     = &hwFence;
        backing.fenceGpuAddr  = 0x00A00200ULL;
        backing.userdVirt     = 0x2000U;
        Gk107glOpenClBridge bridge;
        Gk107glPushRing ring;
        (void)ring.bindHardware(backing);
        OpenClDispatchDesc desc {};
        desc.programGpuVa      = static_cast<uint64_t>(data[0]) << 8U;
        desc.gridX             = static_cast<uint32_t>(data[1]);
        desc.groupX            = static_cast<uint32_t>(data[2]) | (static_cast<uint32_t>(data[3]) << 8U);
        desc.groupY            = static_cast<uint32_t>(data[4]);
        desc.groupZ            = static_cast<uint32_t>(data[5]);
        desc.sharedMemoryBytes = static_cast<uint32_t>(data[6]) << 8U;
        desc.boundCount        = static_cast<uint8_t>(data[7] & 0x07U);
        uint64_t fence         = 0ULL;
        (void)bridge.submitDispatch<FuzzMmio>(desc, ring, backing.userdVirt, fence);
    }

    return 0;
}
