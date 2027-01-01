#pragma once

#include "gpu/amd/ellesmere/EllesmereRings.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief `PCIe` topology discriminator matching `opencl::clDeviceTopologyTypePcieAmd`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-005-01
inline constexpr uint32_t kAmdTopologyTypePcie = 1U;

/// @brief Maximum live generation-tagged buffer and fence slots in the bridge.
/// @satisfies VICTORIOS-DRV-ELLESMERE-005-01
inline constexpr size_t kOpenClMaxHandles = 16U;

/// @brief Packed 24-byte `AMD` topology struct matching `opencl::ClDeviceTopologyAmd`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-005-01
struct [[gnu::packed]] AmdOpenClTopology {
    /// @brief Topology discriminator (`kAmdTopologyTypePcie`).
    uint32_t type { kAmdTopologyTypePcie };
    /// @brief Reserved padding bytes matching the OpenCL extension layout.
    uint8_t unused[17] {};
    /// @brief `PCIe` bus number.
    uint8_t bus { 0U };
    /// @brief `PCIe` device slot number.
    uint8_t device { 0U };
    /// @brief `PCIe` function index.
    uint8_t function { 0U };
};

static_assert(sizeof(AmdOpenClTopology) == 24U, "AmdOpenClTopology must be 24 bytes");

/// @brief Descriptor for one `NDRANGE` compute kernel launch lowered to `MEC`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-005-01
struct OpenClDispatchDesc {
    /// @brief Page-aligned `GPU` virtual address of compiled kernel code.
    uint64_t shaderGpuVa { 0ULL };
    /// @brief User `SGPR` arguments passed to the compute shader.
    uint32_t userSgprs[8] {};
    /// @brief Number of valid entries inside `userSgprs` (`0..8`).
    uint8_t userSgprCount { 0U };
    /// @brief Global work-group count along X.
    uint32_t gridX { 0U };
    /// @brief Global work-group count along Y.
    uint32_t gridY { 1U };
    /// @brief Global work-group count along Z.
    uint32_t gridZ { 1U };
    /// @brief Local work-group size along X.
    uint32_t groupX { 64U };
    /// @brief Local work-group size along Y.
    uint32_t groupY { 1U };
    /// @brief Local work-group size along Z.
    uint32_t groupZ { 1U };
    /// @brief Generation-tagged buffer handles referenced by this dispatch.
    uint64_t boundHandles[4] {};
    /// @brief Count of entries in `boundHandles` (`0..4`).
    uint8_t boundCount { 0U };
};

/// @brief Generation-tagged compute bridge lowering OpenCL launches to `MEC` `PM4`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
class EllesmereOpenClBridge final {
public:
    /// @brief Construct an empty bridge with no allocated buffers.
    constexpr EllesmereOpenClBridge() noexcept = default;

    /// @brief Record the device `PCIe` topology returned to `userspace/libs/opencl`.
    /// @param info Validated Ellesmere device metadata.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    void setTopology(const EllesmereDeviceInfo& info) noexcept
    {
        m_topology          = AmdOpenClTopology {};
        m_topology.type     = kAmdTopologyTypePcie;
        m_topology.bus      = info.bus;
        m_topology.device   = info.device;
        m_topology.function = info.function;
    }

    /// @brief Return the 24-byte `AMD` `PCIe` topology record.
    /// @return Copy of the configured topology descriptor.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    AmdOpenClTopology topology() const noexcept
    {
        return m_topology;
    }

    /// @brief Allocate a generation-tagged buffer handle bound to a `VRAM` offset.
    /// @param vramOffset `VRAM` offset representing the backing allocation.
    /// @param outHandle Receives the non-zero packed handle `(gen << 32) | slot`.
    /// @return True when a slot is available.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    bool registerBuffer(uint64_t vramOffset, uint64_t& outHandle) noexcept
    {
        outHandle = 0ULL;
        for (size_t i = 0U; i < kOpenClMaxHandles; ++i) {
            if (!m_bufLive[i]) {
                m_bufLive[i] = true;
                m_bufAddr[i] = vramOffset;
                outHandle    = (static_cast<uint64_t>(m_bufGen[i]) << 32U) | static_cast<uint64_t>(i);
                return true;
            }
        }
        return false;
    }

    /// @brief `GFX8` `SH` register index for `mmCOMPUTE_PGM_LO` (`(0xB830 - 0xB000) >> 2`).
    static constexpr uint32_t kComputePgmLoShIndex = 0x020CU;

    /// @brief `DISPATCH_INITIATOR` flag enabling compute shader execution.
    static constexpr uint32_t kDispatchInitiatorComputeEn = 0x00000001U;

    /// @brief Record the highest hardware-retired fence sequence number for buffer release gating.
    /// @param fence Retired fence sequence number.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    void recordCompletedFence(uint64_t fence) noexcept
    {
        if (fence > m_completedFence)
            m_completedFence = fence;
    }

    /// @brief Release a live buffer handle when its last submitted fence has retired.
    /// @param handle Packed buffer handle to invalidate.
    /// @return True when the handle was live, retired, and released.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    bool releaseBuffer(uint64_t handle) noexcept
    {
        size_t slot = 0U;
        if (!resolveLiveHandle(handle, slot))
            return false;
        if (m_bufLastFence[slot] > m_completedFence)
            return false;
        m_bufLive[slot]      = false;
        m_bufAddr[slot]      = 0ULL;
        m_bufLastFence[slot] = 0ULL;
        ++m_bufGen[slot];
        if (m_bufGen[slot] == 0U)
            m_bufGen[slot] = 1U;
        return true;
    }

    /// @brief Validate an OpenCL dispatch, emit `PM4` packets to `DMA`, and ring the doorbell.
    /// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
    /// @param desc Dispatch shader, work-group dimensions, and bound buffer handles.
    /// @param mecRing Hardware-bound compute `MEC` command ring.
    /// @param mmioBase Mapped virtual base address of `BAR5`.
    /// @param doorbellBase Mapped virtual base address of `BAR2`.
    /// @param outFence Receives the allocated hardware writeback fence sequence number.
    /// @return True when hardware backing is bound, packets fit, and doorbell was rung.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    template <victorios::hal::MmioDevice Mmio>
    bool submitDispatch(const OpenClDispatchDesc& desc, EllesmereCommandRing& mecRing, uintptr_t mmioBase,
        uintptr_t doorbellBase, uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if (!mecRing.isHardwareBound() || (mmioBase == 0U) || (doorbellBase == 0U) || !validateDispatch(desc))
            return false;
        recordCompletedFence(mecRing.pollHardwareFence());
        // Reserve worst-case packet + wrap padding for SET_SH_REG(4), DISPATCH_DIRECT(5), RELEASE_MEM(7).
        if (!mecRing.canWrite(24U))
            return false;
        const uint32_t shPayload[3U]
            = { kComputePgmLoShIndex, static_cast<uint32_t>((desc.shaderGpuVa >> 8U) & 0xFFFFFFFFULL),
                  static_cast<uint32_t>((desc.shaderGpuVa >> 40U) & 0xFFULL) };
        if (!mecRing.appendPacket(kPkt3SetShReg, victorios::types::Span<const uint32_t>(shPayload, 3U)))
            return false;
        const uint32_t dispPayload[4U] = { desc.gridX, desc.gridY, desc.gridZ, kDispatchInitiatorComputeEn };
        if (!mecRing.appendPacket(kPkt3DispatchDirect, victorios::types::Span<const uint32_t>(dispPayload, 4U)))
            return false;
        if (!mecRing.emitHardwareFence(outFence))
            return false;
        for (size_t i = 0U; i < static_cast<size_t>(desc.boundCount); ++i) {
            size_t slot = 0U;
            if (resolveLiveHandle(desc.boundHandles[i], slot))
                m_bufLastFence[slot] = outFence;
        }
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        const uint32_t wptr = static_cast<uint32_t>(mecRing.writePointer());
        Mmio::write32(mmioBase, kRegCpHqdPqWptr, wptr);
        Mmio::write32(doorbellBase, kMecDoorbellDwordOffset * sizeof(uint32_t), wptr);
        return true;
    }

private:
    /// @brief Check whether `handle` resolves to a live generation-matched buffer slot.
    /// @param handle Packed handle `(gen << 32) | slot`.
    /// @param outSlot Receives the resolved slot index on success.
    /// @return True when live and matching current generation.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    bool resolveLiveHandle(uint64_t handle, size_t& outSlot) const noexcept
    {
        outSlot           = 0U;
        const size_t slot = static_cast<size_t>(handle & 0xFFFFFFFFULL);
        const uint32_t g  = static_cast<uint32_t>(handle >> 32U);
        if ((g == 0U) || (slot >= kOpenClMaxHandles) || !m_bufLive[slot] || (m_bufGen[slot] != g))
            return false;
        outSlot = slot;
        return true;
    }

    /// @brief Validate grid, work-group product (`<= 1024`), `SGPR` count, and live handles.
    /// @param desc Candidate OpenCL dispatch descriptor.
    /// @return True when the dispatch is safe to submit.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-005-02
    bool validateDispatch(const OpenClDispatchDesc& desc) const noexcept
    {
        if ((desc.shaderGpuVa == 0ULL) || ((desc.shaderGpuVa & 0xFFULL) != 0ULL))
            return false;
        if ((desc.userSgprCount > 8U) || (desc.boundCount > 4U))
            return false;
        if ((desc.gridX == 0U) || (desc.gridY == 0U) || (desc.gridZ == 0U))
            return false;
        const uint64_t wg = static_cast<uint64_t>(desc.groupX) * static_cast<uint64_t>(desc.groupY)
            * static_cast<uint64_t>(desc.groupZ);
        if ((wg == 0ULL) || (wg > 1024ULL))
            return false;
        for (size_t i = 0U; i < static_cast<size_t>(desc.boundCount); ++i) {
            size_t slot = 0U;
            if (!resolveLiveHandle(desc.boundHandles[i], slot))
                return false;
        }
        return true;
    }

    /// @brief Cached 24-byte `AMD` `PCIe` topology descriptor.
    AmdOpenClTopology m_topology {};
    /// @brief Per-slot live flags for registered buffers.
    bool m_bufLive[kOpenClMaxHandles] {};
    /// @brief Per-slot backing `VRAM` offsets.
    uint64_t m_bufAddr[kOpenClMaxHandles] {};
    /// @brief Per-slot last submitted fence sequence gating safe release.
    uint64_t m_bufLastFence[kOpenClMaxHandles] {};
    /// @brief Highest hardware-retired fence reported to the bridge.
    uint64_t m_completedFence { 0ULL };
    /// @brief Per-slot monotonic generations starting at `1`.
    uint32_t m_bufGen[kOpenClMaxHandles] { 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U };
};

} // namespace gpu::amd::ellesmere
