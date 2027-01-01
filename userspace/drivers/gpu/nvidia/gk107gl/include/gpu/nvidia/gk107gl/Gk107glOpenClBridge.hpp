#pragma once

#include "gpu/nvidia/gk107gl/Gk107glChannels.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Maximum live generation-tagged buffer handles in the bridge.
/// @satisfies VICTORIOS-DRV-GK107GL-005-01
inline constexpr size_t kOpenClMaxHandles = 16U;

/// @brief Maximum shared memory per `SM` 3.0 work-group (`48 kB`).
/// @satisfies VICTORIOS-DRV-GK107GL-005-01
inline constexpr uint32_t kKeplerMaxSharedMemBytes = 49152U;

/// @brief `KEPLER_COMPUTE_A` `SEND_PCAS_A` method offset used for `QMD` submission.
/// @satisfies VICTORIOS-DRV-GK107GL-005-01
inline constexpr uint16_t kMethodSendPcasA = 0x02B4U;

/// @brief Packed 16-byte `NVIDIA` `PCI` topology and `SM` 3.0 capability record.
/// @satisfies VICTORIOS-DRV-GK107GL-005-01
struct [[gnu::packed]] NvidiaOpenClTopology {
    /// @brief `PCI` segment domain identifier.
    uint32_t domain { 0U };
    /// @brief `PCI` bus number.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot number.
    uint8_t device { 0U };
    /// @brief `PCI` function index.
    uint8_t function { 0U };
    /// @brief Compute capability major version (`3` for Kepler).
    uint8_t smMajor { 3U };
    /// @brief Compute capability minor version (`0` for `GK107`).
    uint8_t smMinor { 0U };
    /// @brief Streaming multiprocessor count per `GK107` die.
    uint8_t smCount { 1U };
    /// @brief Reserved alignment bytes.
    uint16_t reserved { 0U };
    /// @brief Total per-`GPU` `DDR3` `VRAM` reported in `MB` (`4096 MB`).
    uint32_t vramTotalMb { 4096U };
};

static_assert(sizeof(NvidiaOpenClTopology) == 16U, "NvidiaOpenClTopology must be 16 bytes");

/// @brief Descriptor for one `NDRANGE` compute kernel launch lowered to `QMD` methods.
/// @satisfies VICTORIOS-DRV-GK107GL-005-01
struct OpenClDispatchDesc {
    /// @brief `256`-byte aligned 40-bit `GPU` virtual address of kernel code or `QMD`.
    uint64_t programGpuVa { 0ULL };
    /// @brief Global work-group count along X.
    uint32_t gridX { 0U };
    /// @brief Global work-group count along Y.
    uint32_t gridY { 1U };
    /// @brief Global work-group count along Z.
    uint32_t gridZ { 1U };
    /// @brief Local work-group size along X.
    uint32_t groupX { 32U };
    /// @brief Local work-group size along Y.
    uint32_t groupY { 1U };
    /// @brief Local work-group size along Z.
    uint32_t groupZ { 1U };
    /// @brief Dynamic shared memory bytes requested per work-group (`<= 48 kB`).
    uint32_t sharedMemoryBytes { 0U };
    /// @brief Generation-tagged buffer handles referenced by this dispatch.
    uint64_t boundHandles[4] {};
    /// @brief Count of valid entries inside `boundHandles` (`0..4`).
    uint8_t boundCount { 0U };
};

/// @brief Generation-tagged compute bridge lowering OpenCL launches to `KEPLER_COMPUTE_A`.
/// @satisfies VICTORIOS-DRV-GK107GL-005-02
class Gk107glOpenClBridge final {
public:
    /// @brief Construct an empty bridge with no allocated buffers.
    constexpr Gk107glOpenClBridge() noexcept = default;

    /// @brief Record the device `PCI` topology returned to `userspace/libs/opencl`.
    /// @param info Validated `GK107GL` device metadata.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
    void setTopology(const Gk107glDeviceInfo& info) noexcept
    {
        m_topology.domain      = 0U;
        m_topology.reserved    = 0U;
        m_topology.bus         = info.bus;
        m_topology.device      = info.device;
        m_topology.function    = info.function;
        m_topology.smMajor     = 3U;
        m_topology.smMinor     = 0U;
        m_topology.smCount     = 1U;
        m_topology.vramTotalMb = 4096U;
    }

    /// @brief Return the 16-byte `NVIDIA` `PCI` topology record.
    /// @return Copy of the configured topology descriptor.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
    [[nodiscard]] NvidiaOpenClTopology topology() const noexcept
    {
        return m_topology;
    }

    /// @brief Allocate a generation-tagged buffer handle bound to a `VRAM` offset.
    /// @param vramOffset `VRAM` offset representing the backing allocation.
    /// @param outHandle Receives the non-zero packed handle `(gen << 32) | slot`.
    /// @return True when a slot is available.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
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

    /// @brief Record the highest hardware-retired fence sequence number for buffer release gating.
    /// @param fence Retired fence sequence number.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
    void recordCompletedFence(uint64_t fence) noexcept
    {
        if (fence > m_completedFence)
            m_completedFence = fence;
    }

    /// @brief Release a live buffer handle when its last submitted fence has retired.
    /// @param handle Packed buffer handle to invalidate.
    /// @return True when the handle was live, retired, and released.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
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

    /// @brief Validate a dispatch, emit `QMD` launch methods to `DMA`, and ring `USERD`.
    /// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
    /// @param desc Dispatch program address, dimensions, shared memory, and handles.
    /// @param computeRing Hardware-bound Kepler compute pushbuffer ring.
    /// @param userdBase Mapped virtual base address of the channel `USERD` page.
    /// @param outFence Receives the allocated hardware semaphore fence sequence number.
    /// @return True when hardware backing is bound, packets fit, and `USERD` was rung.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
    template <victorios::hal::MmioDevice Mmio>
    bool submitDispatch(
        const OpenClDispatchDesc& desc, Gk107glPushRing& computeRing, uintptr_t userdBase, uint64_t& outFence) noexcept
    {
        outFence = 0ULL;
        if (!computeRing.isHardwareBound() || (userdBase == 0U) || !validateDispatch(desc))
            return false;
        recordCompletedFence(computeRing.pollHardwareFence());
        // Reserve worst-case method + wrap padding for SET_OBJECT(2), PCAS_A(2), PCAS_B(2), SEMAPHORE_A..D(5).
        if (!computeRing.canWrite(22U))
            return false;
        const uint32_t objPayload[1U] { kKeplerComputeAClass };
        const uint32_t pcasA[1U] { static_cast<uint32_t>(desc.programGpuVa >> 8U) };
        const uint32_t pcasB[1U] { 0x00000009U }; // INVALIDATE_COPY_TRUE | SCHEDULE_TRUE
        if (!computeRing.appendMethod(kSubchCompute, 0x0000U, victorios::types::Span<const uint32_t>(objPayload, 1U))
            || !computeRing.appendMethod(
                kSubchCompute, kMethodSendPcasA, victorios::types::Span<const uint32_t>(pcasA, 1U))
            || !computeRing.appendMethod(kSubchCompute, static_cast<uint16_t>(kMethodSendPcasA + 4U),
                victorios::types::Span<const uint32_t>(pcasB, 1U))
            || !computeRing.emitHardwareSemaphore(outFence)) {
            return false;
        }
        for (size_t i = 0U; i < static_cast<size_t>(desc.boundCount); ++i) {
            size_t slot = 0U;
            if (resolveLiveHandle(desc.boundHandles[i], slot))
                m_bufLastFence[slot] = outFence;
        }
#if !defined(__ESBMC__) && !defined(CPROVER)
        asm volatile("" ::: "memory");
#endif
        Mmio::write32(userdBase, kRegUserdGpPutOffset, computeRing.gpPutIndex());
        return true;
    }

private:
    /// @brief Check whether `handle` resolves to a live generation-matched buffer slot.
    /// @param handle Packed handle `(gen << 32) | slot`.
    /// @param outSlot Receives the resolved slot index on success.
    /// @return True when live and matching current generation.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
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

    /// @brief Validate grid dimensions, work-group product, and shared memory ceiling.
    /// @param desc Candidate OpenCL dispatch descriptor.
    /// @return True when launch geometry fits `SM` 3.0 limits.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
    static bool isValidDispatchDims(const OpenClDispatchDesc& desc) noexcept
    {
        if ((desc.sharedMemoryBytes > kKeplerMaxSharedMemBytes) || (desc.boundCount > 4U))
            return false;
        if ((desc.gridX == 0U) || (desc.gridY == 0U) || (desc.gridZ == 0U))
            return false;
        const uint64_t wg = static_cast<uint64_t>(desc.groupX) * static_cast<uint64_t>(desc.groupY)
            * static_cast<uint64_t>(desc.groupZ);
        return (wg > 0ULL) && (wg <= 1024ULL);
    }

    /// @brief Validate program alignment, grid, work-group, shared memory, and handles.
    /// @param desc Candidate OpenCL dispatch descriptor.
    /// @return True when the dispatch is safe to submit.
    /// @satisfies VICTORIOS-DRV-GK107GL-005-02
    bool validateDispatch(const OpenClDispatchDesc& desc) const noexcept
    {
        if ((desc.programGpuVa == 0ULL) || ((desc.programGpuVa & 0xFFULL) != 0ULL)
            || ((desc.programGpuVa & ~kKeplerGpuVaMask) != 0ULL)) {
            return false;
        }
        if (!isValidDispatchDims(desc))
            return false;
        for (size_t i = 0U; i < static_cast<size_t>(desc.boundCount); ++i) {
            size_t slot = 0U;
            if (!resolveLiveHandle(desc.boundHandles[i], slot))
                return false;
        }
        return true;
    }

    /// @brief Cached 16-byte `NVIDIA` `PCI` topology descriptor.
    NvidiaOpenClTopology m_topology {};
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

} // namespace gpu::nvidia::gk107gl
