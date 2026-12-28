// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "OpenCLBackendInternal.hpp"

#include "opencl/Kernels.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

/// @brief OpenCL fence tracking, pinned staging transfers, and buffer copies.
namespace opencl {

namespace {

using detail::checkedMul;
using detail::floatBytes;
using detail::setArg;
/// @brief Max inline async upload payload size in bytes.
constexpr std::size_t kMaxInlineAsyncUploadBytes = 64ULL * 1024ULL;

/// @brief Checks whether `[offset, offset + size)` lies within `[0, total)`.
/// @param[in] total Total buffer capacity in bytes.
/// @param[in] offset Starting byte offset.
/// @param[in] size Requested span length in bytes.
/// @return `true` when the byte range is within bounds.
/// @throws None (noexcept).
/// @satisfies OCL-003-11
[[nodiscard]] bool isRangeInBounds(std::size_t total, std::size_t offset, std::size_t size) noexcept
{
    return (offset <= total) && (size <= total - offset);
}
/// @brief Checks whether dual-queue async System Direct Memory Access (SDMA) copy entry points exist.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] transferQueue Optional secondary transfer command queue.
/// @return `true` when the runtime supports enqueuing async transfer queue copies.
/// @throws None (noexcept).
/// @satisfies OCL-003-11
[[nodiscard]] bool hasAsyncTransferSupport(const ApiTable& api, ClCommandQueue transferQueue) noexcept
{
    return (transferQueue != nullptr) && (api.enqueueCopyBuffer != nullptr) && (api.releaseEvent != nullptr)
        && (api.waitForEvents != nullptr);
}
/// @brief Uploads host bytes into a pinned buffer via map/memcpy/unmap.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] handle Pinned `cl_mem` buffer handle.
/// @param[in] dstOffset Byte offset into the buffer.
/// @param[in] src Source host byte span.
/// @return `1` on success, `0` when map fallback is needed, or `-1` on unmap failure.
/// @throws None (noexcept).
/// @satisfies OCL-003-11
[[nodiscard]] int tryUploadMappedPinned(const ApiTable& api, ClCommandQueue queue, ClMem handle, std::size_t dstOffset,
    std::span<const std::byte> src) noexcept
{
    if (!api.enqueueMapBuffer || !api.enqueueUnmapMemObject)
        return 0;
    ClInt mapErr = clSuccess;
    void* mapped
        = api.enqueueMapBuffer(queue, handle, clTrue, clMapWrite, dstOffset, src.size(), 0, nullptr, nullptr, &mapErr);
    if ((mapErr != clSuccess) || !(mapped != nullptr))
        return 0;
    std::memcpy(mapped, src.data(), src.size());
    if (api.enqueueUnmapMemObject(queue, handle, mapped, 0, nullptr, nullptr) != clSuccess)
        return -1;
    if (api.finish)
        (void)api.finish(queue);
    return 1;
}
/// @brief Streams `src` to `handle` in `pinned.second`-byte chunks through mapped pinned host memory (`OCL-003`).
/// @param[in] api Resolved OpenCL API table.
/// @param[in] queue Active command queue.
/// @param[in] handle Destination `cl_mem` buffer handle.
/// @param[in] pinned `{pinnedPtr, pinnedSize}` host staging buffer.
/// @param[in] dstAndSrc `{dstOffset, src}` destination byte offset and source byte span.
/// @return `true` when every chunk write succeeds, else `false`.
/// @throws None (noexcept).
/// @satisfies OCL-003-11
[[nodiscard]] bool streamPinnedUpload(const ApiTable& api, ClCommandQueue queue, ClMem handle,
    std::pair<std::byte*, std::size_t> pinned, std::pair<std::size_t, std::span<const std::byte>> dstAndSrc) noexcept
{
    const std::span<const std::byte> src = dstAndSrc.second;
    for (std::size_t off = 0U; off < src.size(); off += pinned.second) {
        const std::size_t chunk = std::min(pinned.second, src.size() - off);
        std::memcpy(pinned.first, src.data() + off, chunk);
        if (api.enqueueWriteBuffer(
                queue, handle, clTrue, dstAndSrc.first + off, chunk, pinned.first, 0, nullptr, nullptr)
            != clSuccess)
            return false;
    }
    return true;
}
} // namespace

bool detail::StagedWrites::drain(const ApiTable& api) noexcept
{
    if (m_last == nullptr)
        return true;
    if (api.waitForEvents(1, &m_last) != clSuccess)
        return false;
    retireCompleted(api);
    return true;
}

void detail::StagedWrites::retireCompleted(const ApiTable& api) noexcept
{
    if (m_last != nullptr)
        (void)api.releaseEvent(m_last);
    m_last = nullptr;
    m_used = 0;
}

bool detail::StagedWrites::append(const ApiTable& api, ClCommandQueue queue, ClMem dst, std::span<std::byte> storage,
    std::span<const std::byte> src) noexcept
{
    if (src.empty() || (src.size() > storage.size()) || (m_used > storage.size()))
        return false;
    const bool wrap = src.size() > storage.size() - m_used;
    if (wrap && (api.waitForEvents(1, &m_last) != clSuccess))
        return false;
    const std::size_t start = wrap ? 0U : m_used;
    std::byte* target       = storage.subspan(start, src.size()).data();
    std::memcpy(target, src.data(), src.size());
    ClEvent next = nullptr;
    if (api.enqueueWriteBuffer(queue, dst, clFalse, 0, src.size(), target, 0, nullptr, &next) != clSuccess)
        return false;
    // OCL-003-26. A later event covers earlier writes only on this same in-order queue.
    if (m_last != nullptr)
        (void)api.releaseEvent(m_last);
    m_last = next;
    m_used = start + src.size();
    return true;
}

compute::FenceId OpenCLBackend::storeFence(ClEvent event) noexcept
{
    if (!(event != nullptr))
        return compute::invalidFenceId;
    try {
        std::uint32_t slot = 0;
        if (!m_freeFenceSlots.empty()) {
            slot = m_freeFenceSlots.back();
            m_freeFenceSlots.pop_back();
            FenceEntry& fe = m_fences[slot];
            fe.event       = event;
            return packFenceId(slot, fe.generation);
        }
        slot = static_cast<std::uint32_t>(m_fences.size());
        m_fences.push_back(FenceEntry { .event = event, .generation = 1 });
        return packFenceId(slot, 1);
    } catch (...) {
        if (m_lib.api().releaseEvent)
            (void)m_lib.api().releaseEvent(event);
        return compute::invalidFenceId;
    }
}

std::expected<compute::FenceId, compute::ErrorCode> OpenCLBackend::copyBufferAsyncOnTransferQueue(
    const compute::CopyBufferAsyncOnTransferQueueParams& params) noexcept
{
    compute::BufferId dst             = params.dst;
    compute::BufferId src             = params.src;
    std::size_t dstOffset             = params.dstOffset;
    std::size_t srcOffset             = params.srcOffset;
    std::size_t byteSize              = params.byteSize;
    compute::FenceId waitComputeFence = params.waitComputeFence;
    if (byteSize == 0)
        return compute::invalidFenceId;
    const ApiTable& api = m_lib.api();
    if (!hasAsyncTransferSupport(api, m_transferQueue)) {
        const std::expected<void, compute::ErrorCode> ok = copyBuffer(dst, src, byteSize, dstOffset, srcOffset);
        if (!ok)
            return std::unexpected(ok.error());
        return compute::invalidFenceId;
    }
    const BufferEntry* dEntry = findBuffer(dst);
    const BufferEntry* sEntry = findBuffer(src);
    if (!(dEntry != nullptr) || !(sEntry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    const bool inBounds = isRangeInBounds(dEntry->byteSize, dstOffset, byteSize)
        && isRangeInBounds(sEntry->byteSize, srcOffset, byteSize);
    if (!inBounds)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    const FenceEntry* fe = findFence(waitComputeFence);
    ClEvent waitEvent    = (fe != nullptr) ? fe->event : nullptr;
    ClEvent outEvent     = nullptr;
    const ClInt err      = api.enqueueCopyBuffer(m_transferQueue, sEntry->handle, dEntry->handle, srcOffset, dstOffset,
        byteSize, static_cast<ClUInt>(waitEvent != nullptr), (waitEvent != nullptr) ? &waitEvent : nullptr, &outEvent);
    if (err != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (api.flush)
        (void)api.flush(m_transferQueue);
    return storeFence(outEvent);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::enqueueComputeWait(compute::FenceId transferFence) noexcept
{
    if (transferFence == compute::invalidFenceId)
        return {};
    FenceEntry* fe = findFence(transferFence);
    if (!(fe != nullptr))
        return {};
    const ApiTable& api = m_lib.api();
    if (api.enqueueMarkerWithWaitList) {
        const ClInt err = api.enqueueMarkerWithWaitList(m_queue, 1, &fe->event, nullptr);
        if (err != clSuccess)
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return {};
    }
    // Fallback when driver omits clEnqueueMarkerWithWaitList.
    if (api.waitForEvents && (api.waitForEvents(1, &fe->event) != clSuccess))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<compute::FenceId, compute::ErrorCode> OpenCLBackend::recordComputeFence() noexcept
{
    const ApiTable& api = m_lib.api();
    if (!api.enqueueMarkerWithWaitList || !api.releaseEvent)
        return compute::invalidFenceId;
    ClEvent ev = nullptr;
    if (api.enqueueMarkerWithWaitList(m_queue, 0, nullptr, &ev) != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    if (api.flush)
        (void)api.flush(m_queue);
    return storeFence(ev);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::waitFence(compute::FenceId fence) noexcept
{
    if (fence == compute::invalidFenceId)
        return {};
    FenceEntry* fe = findFence(fence);
    if (!(fe != nullptr))
        return {};
    const ApiTable& api = m_lib.api();
    if (api.waitForEvents && (api.waitForEvents(1, &fe->event) != clSuccess))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

void OpenCLBackend::releaseFence(compute::FenceId fence) noexcept
{
    if (fence == compute::invalidFenceId)
        return;
    FenceEntry* fe = findFence(fence);
    if (!(fe != nullptr))
        return;
    if (m_lib.api().releaseEvent)
        (void)m_lib.api().releaseEvent(fe->event);
    fe->event       = nullptr;
    fe->generation  = (fe->generation == std::numeric_limits<std::uint32_t>::max()) ? 1U : (fe->generation + 1U);
    const auto slot = static_cast<std::uint32_t>(fence.value & 0xFFFFFFFFULL);
    try {
        m_freeFenceSlots.push_back(slot);
    } catch (...) {
        // Slot stays retired on OOM without leaking the event.
    }
}

std::expected<void, compute::ErrorCode> OpenCLBackend::upload(
    compute::BufferId dst, std::span<const std::byte> src, std::size_t dstOffset) noexcept
{
    const BufferEntry* entry = findBuffer(dst);
    if (!(entry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    if (!isRangeInBounds(entry->byteSize, dstOffset, src.size()))
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    if (src.empty())
        return {};
    const ApiTable& api = m_lib.api();
    if (entry->isPinned) {
        const int mappedRes = tryUploadMappedPinned(api, m_queue, entry->handle, dstOffset, src);
        if (mappedRes < 0)
            return std::unexpected(compute::ErrorCode::BackendFailure);
        if (mappedRes > 0)
            return {};
    }
    if ((m_pinnedPtr != nullptr) && (m_pinnedSize > 0U)) {
        if (!m_stagedWrites.drain(api))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        // Stream through pinned staging so the OpenCL runtime never pins caller mmap pages (e.g. GGUF shards).
        if (!streamPinnedUpload(api, m_queue, entry->handle, { m_pinnedPtr, m_pinnedSize }, { dstOffset, src }))
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return {};
    }
    if (api.enqueueWriteBuffer(m_queue, entry->handle, clTrue, dstOffset, src.size(), src.data(), 0, nullptr, nullptr)
        != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::uploadStaged(
    compute::BufferId dst, std::span<const std::byte> src) noexcept
{
    const BufferEntry* entry = findBuffer(dst);
    if (entry == nullptr)
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    if (src.size() > entry->byteSize)
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    if (src.empty())
        return {};
    const ApiTable& api = m_lib.api();
    if (entry->isPinned || (m_pinnedPtr == nullptr) || (src.size() > m_pinnedSize) || (api.waitForEvents == nullptr)
        || (api.releaseEvent == nullptr))
        return upload(dst, src);
    if (!m_stagedWrites.append(api, m_queue, entry->handle, { m_pinnedPtr, m_pinnedSize }, src))
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::uploadAsync(
    compute::BufferId dst, std::span<const std::byte> src, std::size_t dstOffset) noexcept
{
    const BufferEntry* entry = findBuffer(dst);
    if (!(entry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    if (!isRangeInBounds(entry->byteSize, dstOffset, src.size()))
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    if (src.empty())
        return {};
    const ApiTable& api = m_lib.api();
    // Caller keeps small host buffers (<= 64 kB) alive until queue completion so we skip staging copies.
    if (!entry->isPinned && (src.size() <= kMaxInlineAsyncUploadBytes)) {
        if (api.enqueueWriteBuffer(
                m_queue, entry->handle, clFalse, dstOffset, src.size(), src.data(), 0, nullptr, nullptr)
            != clSuccess)
            return std::unexpected(compute::ErrorCode::BackendFailure);
        return {};
    }
    return upload(dst, src, dstOffset);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::download(
    compute::BufferId src, std::span<std::byte> dst, std::size_t srcOffset) const noexcept
{
    const BufferEntry* entry = findBuffer(src);
    if (!(entry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    if ((srcOffset > entry->byteSize) || (dst.size() > entry->byteSize - srcOffset))
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    if (dst.empty())
        return {};
    const ApiTable& api = m_lib.api();
    // Pinned staging maps as uncached write-combining memory on x86-64; always read directly into cached host memory.
    if (api.enqueueReadBuffer(m_queue, entry->handle, clTrue, srcOffset, dst.size(), dst.data(), 0, nullptr, nullptr)
        != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    // OCL-003-26. The completed read already covers every preceding write on this in-order queue.
    m_stagedWrites.retireCompleted(api);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::copyBuffer(compute::BufferId dst, compute::BufferId src,
    std::size_t byteSize, std::size_t dstOffset, std::size_t srcOffset) noexcept
{
    if (byteSize == 0)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    if ((dstOffset > std::numeric_limits<std::size_t>::max() - byteSize)
        || (srcOffset > std::numeric_limits<std::size_t>::max() - byteSize)) {
        return std::unexpected(compute::ErrorCode::OutOfBounds);
    }
    std::expected<ClMem, compute::ErrorCode> dBuf = requireBuffer(dst, dstOffset + byteSize);
    std::expected<ClMem, compute::ErrorCode> sBuf = requireBuffer(src, srcOffset + byteSize);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!sBuf)
        return std::unexpected(sBuf.error());
    if (m_lib.api().enqueueCopyBuffer(m_queue, *sBuf, *dBuf, srcOffset, dstOffset, byteSize, 0, nullptr, nullptr)
        != clSuccess)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return {};
}

std::expected<void, compute::ErrorCode> OpenCLBackend::copyFloatSlice(
    compute::BufferId dst, compute::BufferId src, std::size_t srcOffsetElems, std::size_t count) noexcept
{
    if (count == 0)
        return std::unexpected(compute::ErrorCode::InvalidShape);
    if (srcOffsetElems > std::numeric_limits<std::size_t>::max() - count)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const std::optional<std::size_t> dBytes = floatBytes(count);
    const std::optional<std::size_t> sBytes = floatBytes(srcOffsetElems + count);
    if (!dBytes || !sBytes)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    std::expected<ClMem, compute::ErrorCode> dBuf = requireBuffer(dst, *dBytes);
    std::expected<ClMem, compute::ErrorCode> sBuf = requireBuffer(src, *sBytes);
    if (!dBuf)
        return std::unexpected(dBuf.error());
    if (!sBuf)
        return std::unexpected(sBuf.error());

    const ApiTable& api = m_lib.api();
    const auto off      = static_cast<ClUInt>(srcOffsetElems);
    const auto c        = static_cast<ClUInt>(count);
    if (!detail::setArgs(api, m_kCopyFloatSlice, 0, *dBuf, *sBuf, off, c)) {
        return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    return launch1D(m_kCopyFloatSlice, count);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::copyFloatSliceBatch(
    const compute::CopyFloatSliceBatchParams& params) noexcept
{
    compute::BufferId dst = params.dst;
    compute::BufferId src = params.src;
    std::size_t srcStride = params.srcStride;
    std::size_t srcOffset = params.srcOffset;
    std::size_t sliceLen  = params.sliceLen;
    std::size_t batch     = params.batch;
    if ((sliceLen == 0) || (batch == 0) || (srcOffset + sliceLen > srcStride))
        return std::unexpected(compute::ErrorCode::InvalidShape);
    std::expected<ClMem, compute::ErrorCode> dB = requireBuffer(dst, batch * sliceLen * sizeof(float));
    std::expected<ClMem, compute::ErrorCode> sB = requireBuffer(src, batch * srcStride * sizeof(float));
    if (!dB)
        return std::unexpected(dB.error());
    if (!sB)
        return std::unexpected(sB.error());
    const ApiTable& api = m_lib.api();
    const auto ss       = static_cast<ClUInt>(srcStride);
    const auto so       = static_cast<ClUInt>(srcOffset);
    const auto sl       = static_cast<ClUInt>(sliceLen);
    const auto bU       = static_cast<ClUInt>(batch);
    if (!detail::setArgs(api, m_kCopyFloatSliceBatch, 0, *dB, *sB, ss, so, sl, bU)) {
        return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    return launch1D(m_kCopyFloatSliceBatch, batch * sliceLen);
}

std::expected<void, compute::ErrorCode> OpenCLBackend::flush() noexcept
{
    if (!(m_queue != nullptr) || !m_lib.api().flush)
        return std::unexpected(compute::ErrorCode::BackendFailure);
    return (m_lib.api().flush(m_queue) == clSuccess) ? std::expected<void, compute::ErrorCode> {}
                                                     : std::unexpected(compute::ErrorCode::BackendFailure);
}

} // namespace opencl
