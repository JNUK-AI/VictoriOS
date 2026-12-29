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
    (void)parseAtomBiosRom(victorios::types::Span<const uint8_t>(data, size), summary);

    // Fuzz GOP scanout validation.
    if (size >= 16U) {
        GopScanoutInfo req {};
        req.width       = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8U);
        req.height      = static_cast<uint32_t>(data[2]) | (static_cast<uint32_t>(data[3]) << 8U);
        req.pitchPixels = static_cast<uint32_t>(data[4]) | (static_cast<uint32_t>(data[5]) << 8U);
        req.vramOffset  = static_cast<uint64_t>(data[6]) << 12U;
        GopScanoutInfo gop {};
        (void)validateGopScanout(req, kBar0VramBytes, gop);
    }

    // Fuzz PM4 Type-3 packet encoder and command ring.
    if (size >= 3U) {
        uint32_t hdr = 0U;
        (void)encodePm4Type3Header(
            data[0], static_cast<uint16_t>(data[1]) | (static_cast<uint16_t>(data[2]) << 8U), hdr);
    }

    // Fuzz OpenCL dispatch validation against a clean bridge.
    if (size >= 12U) {
        EllesmereOpenClBridge bridge;
        EllesmereCommandRing ring;
        OpenClDispatchDesc desc {};
        desc.shaderGpuVa = static_cast<uint64_t>(data[0]) << 8U;
        desc.gridX       = static_cast<uint32_t>(data[1]);
        desc.groupX      = static_cast<uint32_t>(data[2]) | (static_cast<uint32_t>(data[3]) << 8U);
        desc.groupY      = static_cast<uint32_t>(data[4]);
        desc.groupZ      = static_cast<uint32_t>(data[5]);
        desc.boundCount  = static_cast<uint8_t>(data[6] & 0x07U);
        uint64_t fence   = 0ULL;
        (void)bridge.submitDispatch(desc, ring, fence);
    }

    return 0;
}
