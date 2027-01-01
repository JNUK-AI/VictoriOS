#pragma once

#include "audio/generic/hda/HdaDriver.hpp"

#include <stddef.h>
#include <stdint.h>

namespace audio::generic::hda {

/// @brief Total `DMA` pool size required by `HdaPcmEngine` (`16 kB`, 4 pages).
/// @satisfies VICTORIOS-DRV-HDA-003-06
inline constexpr size_t kHdaPcmDmaBytes = 16384U;

/// @brief Byte offset of the 2-entry Buffer Descriptor List inside `dmaVirt`.
/// @satisfies VICTORIOS-DRV-HDA-003-06
inline constexpr size_t kHdaPcmBdlOffset = 0x2000U;

/// @brief Byte offset of the `4 kB` cyclic `PCM` output ring inside `dmaVirt`.
/// @satisfies VICTORIOS-DRV-HDA-003-06
inline constexpr size_t kHdaPcmRingOffset = 0x3000U;

/// @brief Total byte capacity of the cyclic `PCM` output ring (`2 x 2048 B`).
/// @satisfies VICTORIOS-DRV-HDA-003-06
inline constexpr uint32_t kHdaPcmRingBytes = 4096U;
static_assert((kHdaPcmRingBytes & (kHdaPcmRingBytes - 1U)) == 0U, "kHdaPcmRingBytes must be a power of two");

/// @brief Byte size of each half-buffer `BDL` segment (`2048 B`).
/// @satisfies VICTORIOS-DRV-HDA-003-06
inline constexpr uint32_t kHdaPcmHalfBytes = 2048U;

/// @brief Default sample rate configured by `HdaPcmEngine` (`48 kHz`).
/// @satisfies VICTORIOS-DRV-HDA-003-06
inline constexpr uint32_t kHdaDefaultSampleRate = 48000U;

/// @brief Persistent stereo `16`-bit `48 kHz` `PCM` output engine built over `HdaDriver`.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations during codec verb queries.
/// @satisfies VICTORIOS-DRV-HDA-003-06
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit> class HdaPcmEngine final {
public:
    /// @brief Construct an uninitialised `HDA` `PCM` output engine.
    constexpr HdaPcmEngine() noexcept = default;

    /// @brief Discover an output codec path, populate the `BDL`, and arm output stream `DMA`.
    /// @param drv Initialised `HdaDriver` instance managing `CORB` and `RIRB`.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @param dmaVirt Virtual base address of the contiguous `16 kB` `DMA` pool.
    /// @param dmaPhys Physical base address of `dmaVirt` (`128 B` aligned).
    /// @param fallbackCodec Fallback codec address when soft-reset cleared `STATESTS`.
    /// @return `HdaStatus::Ok` when the output stream is configured and ready.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    HdaStatus configureDefaultOutputPath(HdaDriver<Mmio, PollLimit>& drv, uintptr_t mmioBase, uint8_t* dmaVirt,
        uint64_t dmaPhys, uint8_t fallbackCodec = 0U) noexcept
    {
        m_ready = false;
        if (!drv.isInitialized() || (mmioBase == 0U) || (dmaVirt == nullptr) || ((dmaPhys & 0x7FULL) != 0ULL))
            return HdaStatus::InvalidArgument;
        const uint32_t gcap = static_cast<uint32_t>(Mmio::read32(mmioBase, kRegGcap) & 0xFFFFU);
        if (!validateHdaDmaLayout(dmaPhys, kHdaPcmDmaBytes, gcap))
            return HdaStatus::DmaLayoutError;
        m_inputStreams = static_cast<uint8_t>((gcap >> 8U) & 0x0FU);
        m_codecAddr    = (drv.codecMask() != 0U) ? selectFirstCodec(drv.codecMask()) : fallbackCodec;
        m_dacNid       = 2U;
        m_pinNid       = 3U;
        discoverCodecNodes(drv);

        for (size_t i = kHdaPcmBdlOffset; i < kHdaPcmDmaBytes; ++i)
            dmaVirt[i] = 0U;
        auto* bdl            = static_cast<HdaBdlEntry*>(static_cast<void*>(dmaVirt + kHdaPcmBdlOffset));
        const uint64_t rPhys = dmaPhys + kHdaPcmRingOffset;
        bdl[0]               = HdaBdlEntry { rPhys, kHdaPcmHalfBytes, 1U };
        bdl[1]               = HdaBdlEntry { rPhys + kHdaPcmHalfBytes, kHdaPcmHalfBytes, 1U };

        uint16_t fmt = 0U;
        if (!encodePcmFormat(kHdaDefaultSampleRate, 2U, 16U, fmt))
            return HdaStatus::InvalidArgument;
        const HdaStatus st = drv.configureOutputStream(dmaPhys + kHdaPcmBdlOffset, kHdaPcmRingBytes, 1U, fmt);
        if (st != HdaStatus::Ok)
            return st;
        m_ringVirt        = dmaVirt + kHdaPcmRingOffset;
        m_writeOffset     = 0U;
        m_activeRingBytes = 0U;
        m_stashLen        = 0U;
        m_bytesSubmitted  = 0ULL;
        m_streamCompleted = 0ULL;
        m_ready           = true;
        return HdaStatus::Ok;
    }

    /// @brief Copy linear `PCM` bytes into the cyclic output ring, committing aligned 4-byte stereo frames.
    /// @param data Pointer to source `PCM` sample bytes.
    /// @param len Number of bytes requested for submission.
    /// @return Number of bytes accepted into staging or committed to the ring (capped at `kHdaPcmRingBytes`).
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    size_t submitPcmBytes(const uint8_t* data, size_t len) noexcept
    {
        if (!m_ready || (m_ringVirt == nullptr) || (data == nullptr) || (len == 0U))
            return 0U;
        const size_t bounded = (len > kHdaPcmRingBytes) ? kHdaPcmRingBytes : len;
        size_t pos           = 0U;
        while ((m_stashLen > 0U) && (pos < bounded)) {
            m_frameStash[m_stashLen++] = data[pos++];
            if (m_stashLen == 4U) {
                commitStereoFrame(m_frameStash);
                m_stashLen = 0U;
            }
        }
        const size_t alignedBytes = (bounded - pos) & ~static_cast<size_t>(3U);
        if (alignedBytes > 0U) {
            commitAlignedFrames(data + pos, alignedBytes);
            pos += alignedBytes;
        }
        while (pos < bounded)
            m_frameStash[m_stashLen++] = data[pos++];
        m_bytesSubmitted += static_cast<uint64_t>(bounded);
        return bounded;
    }

    /// @brief Acknowledge pending output stream buffer completion (`BCIS`) status bits.
    /// @param mmioBase Mapped virtual base address of `BAR0`.
    /// @return True when a completion status bit was latched and cleared.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    bool acknowledgeStreamIrq(uintptr_t mmioBase) noexcept
    {
        if (!m_ready || (mmioBase == 0U))
            return false;
        const uint32_t base = kRegStreamBase + (static_cast<uint32_t>(m_inputStreams) * kStreamStride);
        const uint32_t ctl  = Mmio::read32(mmioBase, base);
        const uint32_t sts  = (ctl >> 24U) & 0x1CU;
        if (sts == 0U)
            return false;
        Mmio::write32(mmioBase, base, (ctl & 0x00FFFFFFU) | (sts << 24U));
        if ((sts & 0x04U) != 0U) {
            ++m_streamCompleted;
            drainCompletedRingBytes();
        }
        return true;
    }

    /// @brief Report whether the `PCM` output engine completed configuration.
    /// @return True when ready to accept `PCM` samples.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    bool isReady() const noexcept
    {
        return m_ready;
    }

    /// @brief Return the selected codec address (`0..14`).
    /// @return Active codec address.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    uint8_t codecAddr() const noexcept
    {
        return m_codecAddr;
    }

    /// @brief Return the selected output `DAC` node identifier.
    /// @return Active `DAC` node identifier.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    uint8_t dacNid() const noexcept
    {
        return m_dacNid;
    }

    /// @brief Return the selected output pin node identifier.
    /// @return Active pin node identifier.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    uint8_t pinNid() const noexcept
    {
        return m_pinNid;
    }

    /// @brief Return cumulative `PCM` bytes copied into the cyclic ring.
    /// @return Total submitted byte counter.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    uint64_t bytesSubmitted() const noexcept
    {
        return m_bytesSubmitted;
    }

    /// @brief Return cumulative output stream completion acknowledgements.
    /// @return Total completion interrupt counter.
    /// @satisfies VICTORIOS-DRV-HDA-003-06
    uint64_t streamCompletions() const noexcept
    {
        return m_streamCompleted;
    }

private:
    /// @brief Return the lowest set codec index from `STATESTS`, or zero when empty.
    /// @param mask Fifteen-bit `STATESTS` codec presence bitmap.
    /// @return Selected codec address (`0..14`).
    static constexpr uint8_t selectFirstCodec(uint16_t mask) noexcept
    {
        for (uint8_t c = 0U; c < 15U; ++c) {
            if ((static_cast<uint32_t>(mask) & (1U << static_cast<uint32_t>(c))) != 0U)
                return c;
        }
        return 0U;
    }

    /// @brief Locate the Audio Function Group (`AFG`) node under the root codec node.
    /// @param drv Initialised `HdaDriver` instance.
    /// @return Discovered `AFG` node identifier, or zero when unavailable.
    uint8_t findAudioFunctionGroup(HdaDriver<Mmio, PollLimit>& drv) const noexcept
    {
        uint64_t resp = 0ULL;
        if (drv.sendVerb(m_codecAddr, 0U, 0xF0004U, resp) != HdaStatus::Ok)
            return 0U;
        const uint8_t fgStart = static_cast<uint8_t>((resp >> 16U) & 0x7FU);
        const uint8_t fgCount = static_cast<uint8_t>(resp & 0xFFU);
        if ((fgCount == 0U) || (fgStart == 0U))
            return 0U;
        for (uint8_t i = 0U; (i < fgCount) && (i < 8U); ++i) {
            const uint8_t nid
                = static_cast<uint8_t>((static_cast<uint32_t>(fgStart) + static_cast<uint32_t>(i)) & 0x7FU);
            if ((drv.sendVerb(m_codecAddr, nid, 0xF0005U, resp) == HdaStatus::Ok) && ((resp & 0xFFU) == 0x01U))
                return nid;
        }
        return fgStart;
    }

    /// @brief Query `AFG`, `DAC`, and Pin nodes while falling back cleanly to `NID 2`/`3`.
    /// @param drv Initialised `HdaDriver` instance used for verb submission.
    void discoverCodecNodes(HdaDriver<Mmio, PollLimit>& drv) noexcept
    {
        const uint8_t afg = findAudioFunctionGroup(drv);
        uint64_t sub      = 0ULL;
        if ((afg == 0U) || (drv.sendVerb(m_codecAddr, afg, 0xF0004U, sub) != HdaStatus::Ok))
            return;
        const uint8_t wStart = static_cast<uint8_t>((sub >> 16U) & 0x7FU);
        const uint8_t wCount = static_cast<uint8_t>(sub & 0xFFU);
        bool foundDac        = false;
        bool foundPin        = false;
        for (uint8_t i = 0U; (i < wCount) && (i < 32U) && (!foundDac || !foundPin); ++i) {
            const uint8_t nid
                = static_cast<uint8_t>((static_cast<uint32_t>(wStart) + static_cast<uint32_t>(i)) & 0x7FU);
            uint64_t resp = 0ULL;
            if (drv.sendVerb(m_codecAddr, nid, 0xF0009U, resp) != HdaStatus::Ok)
                continue;
            const uint8_t wType = static_cast<uint8_t>((resp >> 20U) & 0x0FU);
            if (!foundDac && (wType == 0x00U)) {
                m_dacNid = nid;
                foundDac = true;
            } else if (!foundPin && (wType == 0x04U)) {
                m_pinNid = nid;
                foundPin = true;
            } else {
                // Keep first discovered DAC and output pin.
            }
        }
        uint64_t sink = 0ULL;
        if (drv.sendVerb(m_codecAddr, m_dacNid, 0x70610U, sink) != HdaStatus::Ok) {
            // Continue with default stream tag on non-responsive codecs.
        }
        if (drv.sendVerb(m_codecAddr, m_pinNid, 0x70740U, sink) != HdaStatus::Ok) {
            // Continue with default pin control on non-responsive codecs.
        }
    }

    /// @brief Write one complete 4-byte stereo `S16_LE` frame at an aligned ring offset.
    /// @param frame Four-byte stereo frame payload.
    void commitStereoFrame(const uint8_t (&frame)[4]) noexcept
    {
        commitAlignedFrames(frame, 4U);
    }

    /// @brief Copy aligned stereo frames into the cyclic ring using at most two contiguous slices.
    /// @param data Source buffer containing `alignedBytes` (`% 4 == 0`, `<= kHdaPcmRingBytes`).
    /// @param alignedBytes Number of frame-aligned bytes to copy.
    void commitAlignedFrames(const uint8_t* data, size_t alignedBytes) noexcept
    {
        const uint32_t bytes32 = static_cast<uint32_t>(alignedBytes);
        const uint32_t space   = kHdaPcmRingBytes - m_writeOffset;
        const uint32_t first   = (bytes32 <= space) ? bytes32 : space;
        __builtin_memcpy(m_ringVirt + m_writeOffset, data, first);
        const uint32_t second = bytes32 - first;
        if (second > 0U)
            __builtin_memcpy(m_ringVirt, data + first, second);
        m_writeOffset       = (m_writeOffset + bytes32) & (kHdaPcmRingBytes - 1U);
        const uint32_t room = kHdaPcmRingBytes - m_activeRingBytes;
        m_activeRingBytes   = (bytes32 >= room) ? kHdaPcmRingBytes : (m_activeRingBytes + bytes32);
    }

    /// @brief Drain one half-buffer of active samples and silence the ring when exhausted.
    void drainCompletedRingBytes() noexcept
    {
        if (m_activeRingBytes > kHdaPcmHalfBytes) {
            m_activeRingBytes -= kHdaPcmHalfBytes;
            return;
        }
        if ((m_activeRingBytes > 0U) && (m_ringVirt != nullptr)) {
            m_activeRingBytes = 0U;
            for (uint32_t i = 0U; i < kHdaPcmRingBytes; ++i)
                m_ringVirt[i] = 0U;
        }
    }

    /// @brief Virtual pointer to the `4 kB` cyclic `PCM` ring buffer.
    uint8_t* m_ringVirt { nullptr };
    /// @brief Current 4-byte-aligned write offset inside the cyclic `PCM` ring.
    uint32_t m_writeOffset { 0U };
    /// @brief Count of uncommitted active sample bytes waiting to drain across `BCIS` completions.
    uint32_t m_activeRingBytes { 0U };
    /// @brief Staging buffer holding partial trailing bytes of an unaligned write.
    uint8_t m_frameStash[4] {};
    /// @brief Valid byte count stored in `m_frameStash` (`0..3`).
    uint8_t m_stashLen { 0U };
    /// @brief Total `PCM` bytes copied via `submitPcmBytes()`.
    uint64_t m_bytesSubmitted { 0ULL };
    /// @brief Total output stream completions acknowledged via `acknowledgeStreamIrq()`.
    uint64_t m_streamCompleted { 0ULL };
    /// @brief Number of input streams preceding the first output stream.
    uint8_t m_inputStreams { 0U };
    /// @brief Active codec address (`0..14`).
    uint8_t m_codecAddr { 0U };
    /// @brief Active output `DAC` node identifier.
    uint8_t m_dacNid { 2U };
    /// @brief Active output pin node identifier.
    uint8_t m_pinNid { 3U };
    /// @brief Initialisation state flag.
    bool m_ready { false };
};

} // namespace audio::generic::hda
