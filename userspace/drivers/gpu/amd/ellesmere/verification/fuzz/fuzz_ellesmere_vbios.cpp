#include "gpu/amd/ellesmere/EllesmereOpenClBridge.hpp"
#include "gpu/amd/ellesmere/EllesmereRings.hpp"
#include "gpu/amd/ellesmere/EllesmereVbios.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace gpu::amd::ellesmere;

    if (data == nullptr)
        return 0;

    // Fuzz AtomBIOS ROM parser safely on arbitrary lengths.
    AtomBiosSummary summary {};
    const bool romOk = parseAtomBiosRom(victorios::types::Span<const uint8_t>(data, size), summary);
    if (romOk) {
        if (!summary.valid || (summary.romBytes != size) || (size < kMinAtomBiosBytes)
            || (static_cast<size_t>(summary.cmdTableOffset) >= size)
            || (static_cast<size_t>(summary.dataTableOffset) >= size)) {
            __builtin_trap();
        }
    } else if (summary.valid || (summary.romBytes != 0U)) {
        __builtin_trap();
    }

    // Fuzz GOP scanout validation.
    if (size >= 16U) {
        GopScanoutInfo req {};
        req.width       = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8U);
        req.height      = static_cast<uint32_t>(data[2]) | (static_cast<uint32_t>(data[3]) << 8U);
        req.pitchPixels = static_cast<uint32_t>(data[4]) | (static_cast<uint32_t>(data[5]) << 8U);
        req.vramOffset  = static_cast<uint64_t>(data[6]) << 12U;
        GopScanoutInfo gop {};
        if (validateGopScanout(req, kBar0VramBytes, gop)) {
            if (!gop.active || (gop.width == 0U) || (gop.height == 0U) || (gop.pitchPixels < gop.width)
                || (gop.vramOffset >= kBar0VramBytes)) {
                __builtin_trap();
            }
        }
    }

    // Fuzz PM4 Type-3 packet encoder and command ring.
    if (size >= 3U) {
        uint32_t hdr       = 0U;
        const uint16_t cnt = static_cast<uint16_t>(data[1]) | (static_cast<uint16_t>(data[2]) << 8U);
        if (encodePm4Type3Header(data[0], cnt, hdr)) {
            if ((hdr >> 30U) != 3U) {
                __builtin_trap();
            }
        }
    }

    // Fuzz OpenCL dispatch validation against a clean hardware-bound bridge.
    if (size >= 12U) {
        struct FuzzMmio {
            static uint32_t read32(uintptr_t, uint32_t) noexcept
            {
                return 0U;
            }
            static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
        };
        alignas(256) uint32_t hwRing[kCommandRingDwords] {};
        alignas(8) uint64_t hwFence = 0ULL;
        EllesmereOpenClBridge bridge;
        EllesmereCommandRing ring;
        (void)ring.bindHardware(hwRing, 0x00A00000ULL, &hwFence, 0x00A00200ULL);
        OpenClDispatchDesc desc {};
        desc.shaderGpuVa = static_cast<uint64_t>(data[0]) << 8U;
        desc.gridX       = static_cast<uint32_t>(data[1]);
        desc.groupX      = static_cast<uint32_t>(data[2]) | (static_cast<uint32_t>(data[3]) << 8U);
        desc.groupY      = static_cast<uint32_t>(data[4]);
        desc.groupZ      = static_cast<uint32_t>(data[5]);
        desc.boundCount  = static_cast<uint8_t>(data[6] & 0x07U);
        uint64_t fence   = 0ULL;
        (void)bridge.submitDispatch<FuzzMmio>(desc, ring, 0x1000U, 0x2000U, fence);
    }

    return 0;
}
