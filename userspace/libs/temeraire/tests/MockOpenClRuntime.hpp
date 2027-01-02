#pragma once

#include "opencl/Loader.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace opencl {

struct _cl_platform_id {
    int tag { 1 };
};

struct _cl_device_id {
    int tag { 2 };
};

struct _cl_context {
    int tag { 3 };
};

struct _cl_command_queue {
    int tag { 4 };
};

struct _cl_mem {
    std::vector<std::uint8_t> bytes;
};

struct _cl_program {
    std::string source;
    bool built { false };
    bool hasAllKernels { false };
};

struct _cl_kernel {
    std::string name;
    opencl::ClMem colourArg { nullptr };
    opencl::ClMem memArgs[4] {};
    float srcArg[4] {};
    opencl::ClUInt countArg { 0U };
    opencl::ClUInt samplesArg { 0U };
};

struct _cl_event {
    int tag { 7 };
};

} // namespace opencl

namespace temeraire::test {

/// @brief In-memory OpenCL 1.2 runtime used to test `OpenClTileBackend` without vendor GPUs.
struct MockOpenClState final {
    opencl::_cl_platform_id platform {};
    opencl::_cl_device_id device {};
    std::unordered_set<void*> liveContexts;
    std::unordered_set<void*> liveQueues;
    std::unordered_set<void*> livePrograms;
    std::unordered_set<void*> liveKernels;
    std::unordered_set<void*> liveMems;
    std::unordered_set<void*> liveEvents;

    bool failGetDevices { false };
    bool failBuildProgram { false };
    bool failAllocBuffer { false };
    int failAllocAfter { -1 };
    int allocCalls { 0 };
    bool failEnqueue { false };

    std::uint32_t kernelDispatches { 0U };
    std::uint32_t programBuildCount { 0U };
    bool lastProgramHadAllKernels { false };

    void reset() noexcept
    {
        liveContexts.clear();
        liveQueues.clear();
        livePrograms.clear();
        liveKernels.clear();
        liveMems.clear();
        liveEvents.clear();
        failGetDevices           = false;
        failBuildProgram         = false;
        failAllocBuffer          = false;
        failAllocAfter           = -1;
        allocCalls               = 0;
        failEnqueue              = false;
        kernelDispatches         = 0U;
        programBuildCount        = 0U;
        lastProgramHadAllKernels = false;
    }

    [[nodiscard]] std::size_t liveObjects() const noexcept
    {
        return liveContexts.size() + liveQueues.size() + livePrograms.size() + liveKernels.size() + liveMems.size()
            + liveEvents.size();
    }
};

inline MockOpenClState& mockOpenClState() noexcept
{
    static MockOpenClState state {};
    return state;
}

inline opencl::ClInt mockGetPlatformIDs(
    opencl::ClUInt numEntries, opencl::ClPlatformId* platforms, opencl::ClUInt* numPlatforms)
{
    if (numPlatforms != nullptr) {
        *numPlatforms = 1U;
    }
    if ((platforms != nullptr) && (numEntries >= 1U)) {
        platforms[0] = &mockOpenClState().platform;
    }
    return opencl::clSuccess;
}

inline opencl::ClInt mockGetPlatformInfo(
    opencl::ClPlatformId, opencl::ClPlatformInfo, std::size_t size, void* value, std::size_t* retSize)
{
    static constexpr char kName[] = "TemeraireMockOpenCL";
    if (retSize != nullptr) {
        *retSize = sizeof(kName);
    }
    if ((value != nullptr) && (size >= sizeof(kName))) {
        std::memcpy(value, kName, sizeof(kName));
    }
    return opencl::clSuccess;
}

inline opencl::ClInt mockGetDeviceIDs(opencl::ClPlatformId, opencl::ClDeviceType, opencl::ClUInt numEntries,
    opencl::ClDeviceId* devices, opencl::ClUInt* numDevices)
{
    if (mockOpenClState().failGetDevices) {
        return -1;
    }
    if (numDevices != nullptr) {
        *numDevices = 1U;
    }
    if ((devices != nullptr) && (numEntries >= 1U)) {
        devices[0] = &mockOpenClState().device;
    }
    return opencl::clSuccess;
}

inline opencl::ClInt mockGetDeviceInfo(
    opencl::ClDeviceId, opencl::ClDeviceInfo, std::size_t size, void* value, std::size_t* retSize)
{
    static constexpr char kDev[] = "MockTileDevice";
    if (retSize != nullptr) {
        *retSize = sizeof(kDev);
    }
    if ((value != nullptr) && (size >= sizeof(kDev))) {
        std::memcpy(value, kDev, sizeof(kDev));
    }
    return opencl::clSuccess;
}

inline opencl::ClContext mockCreateContext(const opencl::ClContextProperties*, opencl::ClUInt,
    const opencl::ClDeviceId*, opencl::ContextNotifyFn, void*, opencl::ClInt* err)
{
    std::unique_ptr<opencl::_cl_context> ctx { std::make_unique<opencl::_cl_context>() };
    mockOpenClState().liveContexts.insert(ctx.get());
    if (err != nullptr) {
        *err = opencl::clSuccess;
    }
    return ctx.release();
}

inline opencl::ClInt mockReleaseContext(opencl::ClContext ctx)
{
    if (mockOpenClState().liveContexts.erase(ctx) == 0U) {
        return -34;
    }
    delete ctx;
    return opencl::clSuccess;
}

inline opencl::ClCommandQueue mockCreateCommandQueue(
    opencl::ClContext, opencl::ClDeviceId, opencl::ClQueueProperties, opencl::ClInt* err)
{
    std::unique_ptr<opencl::_cl_command_queue> q { std::make_unique<opencl::_cl_command_queue>() };
    mockOpenClState().liveQueues.insert(q.get());
    if (err != nullptr) {
        *err = opencl::clSuccess;
    }
    return q.release();
}

inline opencl::ClInt mockReleaseCommandQueue(opencl::ClCommandQueue q)
{
    if (mockOpenClState().liveQueues.erase(q) == 0U) {
        return -36;
    }
    delete q;
    return opencl::clSuccess;
}

inline opencl::ClInt mockFlush(opencl::ClCommandQueue)
{
    return opencl::clSuccess;
}

inline opencl::ClInt mockFinish(opencl::ClCommandQueue)
{
    return opencl::clSuccess;
}

inline opencl::ClMem mockCreateBuffer(
    opencl::ClContext, opencl::ClMemFlags, std::size_t size, void* hostPtr, opencl::ClInt* err)
{
    MockOpenClState& st { mockOpenClState() };
    const int idx { st.allocCalls };
    ++st.allocCalls;
    if (st.failAllocBuffer || ((st.failAllocAfter >= 0) && (idx >= st.failAllocAfter))) {
        if (err != nullptr) {
            *err = -61;
        }
        return nullptr;
    }
    std::unique_ptr<opencl::_cl_mem> mem { std::make_unique<opencl::_cl_mem>() };
    mem->bytes.resize(size, 0U);
    if ((hostPtr != nullptr) && (size > 0U)) {
        std::memcpy(mem->bytes.data(), hostPtr, size);
    }
    st.liveMems.insert(mem.get());
    if (err != nullptr) {
        *err = opencl::clSuccess;
    }
    return mem.release();
}

inline opencl::ClInt mockReleaseMemObject(opencl::ClMem mem)
{
    if (mockOpenClState().liveMems.erase(mem) == 0U) {
        return -38;
    }
    delete mem;
    return opencl::clSuccess;
}

inline opencl::ClInt mockEnqueueReadBuffer(opencl::ClCommandQueue, opencl::ClMem mem, opencl::ClBool,
    std::size_t offset, std::size_t size, void* ptr, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent*)
{
    if ((mem == nullptr) || (ptr == nullptr) || ((offset + size) > mem->bytes.size())) {
        return -30;
    }
    std::memcpy(ptr, mem->bytes.data() + offset, size);
    return opencl::clSuccess;
}

inline opencl::ClInt mockEnqueueWriteBuffer(opencl::ClCommandQueue, opencl::ClMem mem, opencl::ClBool,
    std::size_t offset, std::size_t size, const void* ptr, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent*)
{
    if (mockOpenClState().failEnqueue) {
        return -5;
    }
    if ((mem == nullptr) || (ptr == nullptr) || ((offset + size) > mem->bytes.size())) {
        return -30;
    }
    std::memcpy(mem->bytes.data() + offset, ptr, size);
    return opencl::clSuccess;
}

inline opencl::ClInt mockEnqueueCopyBuffer(opencl::ClCommandQueue, opencl::ClMem src, opencl::ClMem dst,
    std::size_t srcOff, std::size_t dstOff, std::size_t size, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent*)
{
    if ((src == nullptr) || (dst == nullptr) || ((srcOff + size) > src->bytes.size())
        || ((dstOff + size) > dst->bytes.size())) {
        return -30;
    }
    std::memcpy(dst->bytes.data() + dstOff, src->bytes.data() + srcOff, size);
    return opencl::clSuccess;
}

inline void* mockEnqueueMapBuffer(opencl::ClCommandQueue, opencl::ClMem mem, opencl::ClBool, opencl::ClMapFlags,
    std::size_t offset, std::size_t size, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent*, opencl::ClInt* err)
{
    if ((mem == nullptr) || ((offset + size) > mem->bytes.size())) {
        if (err != nullptr) {
            *err = -30;
        }
        return nullptr;
    }
    if (err != nullptr) {
        *err = opencl::clSuccess;
    }
    return mem->bytes.data() + offset;
}

inline opencl::ClInt mockEnqueueUnmapMemObject(
    opencl::ClCommandQueue, opencl::ClMem, void*, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent*)
{
    return opencl::clSuccess;
}

inline opencl::ClProgram mockCreateProgramWithSource(
    opencl::ClContext, opencl::ClUInt count, const char** strings, const std::size_t* lengths, opencl::ClInt* err)
{
    std::unique_ptr<opencl::_cl_program> prog { std::make_unique<opencl::_cl_program>() };
    for (opencl::ClUInt i { 0U }; i < count; ++i) {
        if (strings[i] == nullptr) {
            continue;
        }
        if ((lengths != nullptr) && (lengths[i] > 0U)) {
            prog->source.append(strings[i], lengths[i]);
        } else {
            prog->source.append(strings[i]);
        }
    }
    prog->hasAllKernels = (prog->source.find("temeraire_shade_tile2d") != std::string::npos)
        && (prog->source.find("temeraire_resolve_pick") != std::string::npos)
        && (prog->source.find("temeraire_encode_srgb") != std::string::npos);
    mockOpenClState().livePrograms.insert(prog.get());
    mockOpenClState().lastProgramHadAllKernels = prog->hasAllKernels;
    if (err != nullptr) {
        *err = opencl::clSuccess;
    }
    return prog.release();
}

inline opencl::ClInt mockBuildProgram(
    opencl::ClProgram prog, opencl::ClUInt, const opencl::ClDeviceId*, const char*, opencl::BuildProgramNotifyFn, void*)
{
    MockOpenClState& st { mockOpenClState() };
    ++st.programBuildCount;
    if (st.failBuildProgram || (prog == nullptr) || (!prog->hasAllKernels)) {
        return -11;
    }
    prog->built = true;
    return opencl::clSuccess;
}

inline opencl::ClInt mockGetProgramBuildInfo(opencl::ClProgram, opencl::ClDeviceId, opencl::ClProgramBuildInfo,
    std::size_t size, void* value, std::size_t* retSize)
{
    if (retSize != nullptr) {
        *retSize = 1U;
    }
    if ((value != nullptr) && (size >= 1U)) {
        std::memset(value, 0, 1U);
    }
    return opencl::clSuccess;
}

inline opencl::ClInt mockReleaseProgram(opencl::ClProgram prog)
{
    if (mockOpenClState().livePrograms.erase(prog) == 0U) {
        return -44;
    }
    delete prog;
    return opencl::clSuccess;
}

inline opencl::ClKernel mockCreateKernel(opencl::ClProgram prog, const char* name, opencl::ClInt* err)
{
    if ((prog == nullptr) || (!prog->built) || (name == nullptr) || (prog->source.find(name) == std::string::npos)) {
        if (err != nullptr) {
            *err = -46;
        }
        return nullptr;
    }
    std::unique_ptr<opencl::_cl_kernel> kern { std::make_unique<opencl::_cl_kernel>() };
    kern->name = name;
    mockOpenClState().liveKernels.insert(kern.get());
    if (err != nullptr) {
        *err = opencl::clSuccess;
    }
    return kern.release();
}

inline opencl::ClInt mockReleaseKernel(opencl::ClKernel kern)
{
    if (mockOpenClState().liveKernels.erase(kern) == 0U) {
        return -48;
    }
    delete kern;
    return opencl::clSuccess;
}

inline opencl::ClInt mockSetKernelArg(opencl::ClKernel kern, opencl::ClUInt idx, std::size_t size, const void* value)
{
    if ((kern == nullptr) || (value == nullptr)) {
        return -49;
    }
    if ((size == sizeof(opencl::ClMem)) && (idx < 4U)) {
        std::memcpy(&kern->memArgs[idx], value, sizeof(opencl::ClMem));
        if (idx == 0U) {
            kern->colourArg = kern->memArgs[0];
        }
        return opencl::clSuccess;
    }
    if ((idx == 1U) && (size == sizeof(float) * 4U)) {
        std::memcpy(kern->srcArg, value, sizeof(float) * 4U);
        return opencl::clSuccess;
    }
    if ((idx == 2U) && (size == sizeof(opencl::ClUInt))) {
        std::memcpy(&kern->countArg, value, sizeof(opencl::ClUInt));
        return opencl::clSuccess;
    }
    if ((idx == 4U) && (size == sizeof(opencl::ClUInt))) {
        std::memcpy(&kern->samplesArg, value, sizeof(opencl::ClUInt));
        return opencl::clSuccess;
    }
    if ((idx == 5U) && (size == sizeof(opencl::ClUInt))) {
        std::memcpy(&kern->countArg, value, sizeof(opencl::ClUInt));
        return opencl::clSuccess;
    }
    return -51;
}

inline std::uint8_t mockLinearToSrgb8(float linear) noexcept
{
    const float c { (!std::isfinite(linear)) ? 0.0F : std::clamp(linear, 0.0F, 1.0F) };
    const float enc { (c <= 0.0031308F) ? (c * 12.92F) : ((1.055F * std::pow(c, 1.0F / 2.4F)) - 0.055F) };
    const float s { (std::clamp(enc, 0.0F, 1.0F) * 255.0F) + 0.5F };
    return (s >= 255.0F) ? static_cast<std::uint8_t>(255U) : static_cast<std::uint8_t>(s);
}

inline opencl::ClInt mockDispatchResolvePick(opencl::ClKernel kern, std::size_t globalN)
{
    const std::size_t n { std::min<std::size_t>(globalN, kern->countArg) };
    const std::uint32_t samples { kern->samplesArg };
    if ((samples == 0U) || (kern->memArgs[0] == nullptr) || (kern->memArgs[1] == nullptr)
        || (kern->memArgs[2] == nullptr) || (kern->memArgs[3] == nullptr)) {
        return -30;
    }
    for (std::size_t p { 0U }; p < n; ++p) {
        const std::size_t base { p * static_cast<std::size_t>(samples) };
        float bestDepth { -1.0F };
        std::uint32_t bestId { 0U };
        for (std::uint32_t s { 0U }; s < samples; ++s) {
            const std::size_t idx { base + static_cast<std::size_t>(s) };
            float dep { 0.0F };
            float col[4] {};
            std::uint32_t sid { 0U };
            std::memcpy(&dep, kern->memArgs[0]->bytes.data() + (idx * sizeof(float)), sizeof(float));
            std::memcpy(col, kern->memArgs[1]->bytes.data() + (idx * sizeof(col)), sizeof(col));
            std::memcpy(&sid, kern->memArgs[2]->bytes.data() + (idx * sizeof(sid)), sizeof(sid));
            if ((sid != 0U) && (col[3] > 0.0F) && (dep > bestDepth)) {
                bestDepth = dep;
                bestId    = sid;
            }
        }
        std::memcpy(kern->memArgs[3]->bytes.data() + (p * sizeof(bestId)), &bestId, sizeof(bestId));
    }
    ++mockOpenClState().kernelDispatches;
    return opencl::clSuccess;
}

inline opencl::ClInt mockDispatchEncodeSrgb(opencl::ClKernel kern, std::size_t globalN)
{
    const std::size_t n { std::min<std::size_t>(globalN, kern->countArg) };
    if ((kern->memArgs[0] == nullptr) || (kern->memArgs[1] == nullptr)) {
        return -30;
    }
    for (std::size_t p { 0U }; p < n; ++p) {
        float col[4] {};
        std::memcpy(col, kern->memArgs[0]->bytes.data() + (p * sizeof(col)), sizeof(col));
        const float ca { (!std::isfinite(col[3])) ? 0.0F : std::clamp(col[3], 0.0F, 1.0F) };
        const std::uint32_t word { static_cast<std::uint32_t>(mockLinearToSrgb8(col[0]))
            | (static_cast<std::uint32_t>(mockLinearToSrgb8(col[1])) << 8U)
            | (static_cast<std::uint32_t>(mockLinearToSrgb8(col[2])) << 16U)
            | (static_cast<std::uint32_t>((ca * 255.0F) + 0.5F) << 24U) };
        std::memcpy(kern->memArgs[1]->bytes.data() + (p * sizeof(word)), &word, sizeof(word));
    }
    ++mockOpenClState().kernelDispatches;
    return opencl::clSuccess;
}

inline opencl::ClInt mockEnqueueNDRangeKernel(opencl::ClCommandQueue, opencl::ClKernel kern, opencl::ClUInt workDim,
    const std::size_t*, const std::size_t* globalSize, const std::size_t*, opencl::ClUInt, const opencl::ClEvent*,
    opencl::ClEvent*)
{
    if (mockOpenClState().failEnqueue) {
        return -5;
    }
    if ((kern == nullptr) || (workDim != 1U) || (globalSize == nullptr) || (kern->colourArg == nullptr)) {
        return -53;
    }
    if (kern->name == "temeraire_resolve_pick") {
        return mockDispatchResolvePick(kern, globalSize[0]);
    }
    if (kern->name == "temeraire_encode_srgb") {
        return mockDispatchEncodeSrgb(kern, globalSize[0]);
    }
    if (kern->name != "temeraire_shade_tile2d") {
        return -46;
    }
    const std::size_t n { std::min<std::size_t>(globalSize[0], kern->countArg) };
    const std::size_t reqBytes { n * sizeof(float) * 4U };
    if (reqBytes > kern->colourArg->bytes.size()) {
        return -30;
    }
    float srcA { kern->srcArg[3] };
    if ((!std::isfinite(srcA)) || (srcA < 0.0F)) {
        srcA = 0.0F;
    } else if (srcA > 1.0F) {
        srcA = 1.0F;
    }
    const float invA { 1.0F - srcA };
    for (std::size_t i { 0U }; i < n; ++i) {
        float px[4] {};
        std::memcpy(px, kern->colourArg->bytes.data() + (i * sizeof(px)), sizeof(px));
        px[0] = kern->srcArg[0] + (px[0] * invA);
        px[1] = kern->srcArg[1] + (px[1] * invA);
        px[2] = kern->srcArg[2] + (px[2] * invA);
        px[3] = srcA + (px[3] * invA);
        std::memcpy(kern->colourArg->bytes.data() + (i * sizeof(px)), px, sizeof(px));
    }
    ++mockOpenClState().kernelDispatches;
    return opencl::clSuccess;
}

inline opencl::ClInt mockWaitForEvents(opencl::ClUInt, const opencl::ClEvent*)
{
    return opencl::clSuccess;
}

inline opencl::ClInt mockReleaseEvent(opencl::ClEvent ev)
{
    if (mockOpenClState().liveEvents.erase(ev) == 0U) {
        return -58;
    }
    delete ev;
    return opencl::clSuccess;
}

inline opencl::ClInt mockEnqueueMarkerWithWaitList(
    opencl::ClCommandQueue, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent* ev)
{
    if (ev != nullptr) {
        std::unique_ptr<opencl::_cl_event> created { std::make_unique<opencl::_cl_event>() };
        mockOpenClState().liveEvents.insert(created.get());
        *ev = created.release();
    }
    return opencl::clSuccess;
}

inline const opencl::ApiTable& mockApiTable() noexcept
{
    static const opencl::ApiTable kTable {
        &mockGetPlatformIDs,
        &mockGetPlatformInfo,
        &mockGetDeviceIDs,
        &mockGetDeviceInfo,
        &mockCreateContext,
        &mockReleaseContext,
        &mockCreateCommandQueue,
        &mockReleaseCommandQueue,
        &mockFlush,
        &mockFinish,
        &mockCreateBuffer,
        &mockReleaseMemObject,
        &mockEnqueueReadBuffer,
        &mockEnqueueWriteBuffer,
        &mockEnqueueCopyBuffer,
        &mockEnqueueMapBuffer,
        &mockEnqueueUnmapMemObject,
        &mockCreateProgramWithSource,
        &mockBuildProgram,
        &mockGetProgramBuildInfo,
        &mockReleaseProgram,
        &mockCreateKernel,
        &mockReleaseKernel,
        &mockSetKernelArg,
        &mockEnqueueNDRangeKernel,
        &mockWaitForEvents,
        &mockReleaseEvent,
        &mockEnqueueMarkerWithWaitList,
    };
    return kTable;
}

} // namespace temeraire::test
