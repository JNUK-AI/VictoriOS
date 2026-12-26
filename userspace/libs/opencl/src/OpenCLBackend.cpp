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

namespace opencl {

using detail::checkedMul;
using detail::floatBytes;
using detail::setArg;

namespace {

/// @brief Queries a string property from an OpenCL device.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] device Target OpenCL device.
/// @param[in] param Info parameter constant.
/// @return Device string value, or fallback `"unknown"`.
/// @throws std::bad_alloc when string allocation fails.
/// @satisfies OCL-003-03
[[nodiscard]] std::string queryDeviceString(const ApiTable& api, ClDeviceId device, ClDeviceInfo param)
{
    std::size_t size = 0;
    if ((api.getDeviceInfo(device, param, 0, nullptr, &size) != clSuccess) || (size == 0))
        return "unknown";
    std::string out(size, '\0');
    if (api.getDeviceInfo(device, param, size, out.data(), nullptr) != clSuccess)
        return "unknown";
    while (!out.empty() && (out.back() == '\0'))
        out.pop_back();
    return out;
}

/// @brief Enumerates devices across all OpenCL platforms matching `deviceType`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] deviceType Device mask (`CL_DEVICE_TYPE_GPU` or `CL_DEVICE_TYPE_ALL`).
/// @return Collected OpenCL device IDs.
/// @throws std::bad_alloc when vector growth fails.
/// @satisfies OCL-003-03
[[nodiscard]] std::vector<ClDeviceId> collectDevices(const ApiTable& api, ClDeviceType deviceType)
{
    std::vector<ClDeviceId> devices;
    ClUInt platformCount = 0;
    if ((api.getPlatformIDs(0, nullptr, &platformCount) != clSuccess) || (platformCount == 0))
        return devices;

    std::vector<ClPlatformId> platforms(platformCount, nullptr);
    if (api.getPlatformIDs(platformCount, platforms.data(), nullptr) != clSuccess)
        return devices;

    for (ClPlatformId platform : platforms) {
        ClUInt count = 0;
        if ((api.getDeviceIDs(platform, deviceType, 0, nullptr, &count) != clSuccess) || (count == 0))
            continue;
        const std::size_t oldSize = devices.size();
        devices.resize(oldSize + count, nullptr);
        if (api.getDeviceIDs(platform, deviceType, count, devices.data() + oldSize, nullptr) != clSuccess)
            devices.resize(oldSize);
    }
    return devices;
}

/// @brief Reads an unsigned 64-bit integer from a Linux `sysfs` attribute file.
/// @param[in] path Path to the `sysfs` file.
/// @return Parsed value, or `std::nullopt` when unreadable or malformed.
/// @throws None (noexcept).
/// @satisfies OCL-003-03
[[nodiscard]] std::optional<std::uint64_t> readSysfsU64(const std::filesystem::path& path) noexcept
{
    try {
        std::ifstream in(path);
        if (!in)
            return std::nullopt;
        std::uint64_t value = 0;
        if (!(in >> value))
            return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

/// @brief Reads a trimmed single-line string from a Linux `sysfs` attribute file.
/// @param[in] path Path to the `sysfs` file.
/// @return Trimmed string, or empty string when unreadable.
/// @throws None (noexcept).
/// @satisfies OCL-003-03
[[nodiscard]] std::string readSysfsString(const std::filesystem::path& path) noexcept
{
    try {
        std::ifstream in(path);
        if (!in)
            return {};
        std::string line;
        std::getline(in, line);
        while (!line.empty() && ((line.back() == '\n') || (line.back() == '\r') || (line.back() == ' ')))
            line.pop_back();
        return line;
    } catch (...) {
        return {};
    }
}

/// @brief Estimates effective PCIe unidirectional payload bandwidth (GB/s) from sysfs speed/width strings.
/// @details Applies `8b/10b` (`0.8`) encoding efficiency for Gen1/2 (2.5/5.0 GT/s) and `128b/130b`
///          (`128/130`) for Gen3+ (`>= 8.0 GT/s`).
/// @param[in] speedStr Contents of `current_link_speed` (such as `"16.0 GT/s PCIe"`).
/// @param[in] widthStr Contents of `current_link_width` (such as `"8"`).
/// @return Estimated effective bandwidth in GB/s, or `0.0` when unparseable.
/// @throws None (noexcept).
/// @satisfies OCL-003-03
[[nodiscard]] double parsePcieLinkBandwidthGBps(std::string_view speedStr, std::string_view widthStr) noexcept
{
    if (speedStr.empty() || widthStr.empty())
        return 0.0;
    double gts = 0.0;
    if ((std::sscanf(std::string(speedStr).c_str(), "%lf", &gts) != 1) || (gts <= 0.0))
        return 0.0;
    std::uint32_t lanes  = 0;
    const auto [ptr, ec] = std::from_chars(widthStr.data(), widthStr.data() + widthStr.size(), lanes);
    if ((ec != std::errc {}) || (lanes == 0))
        return 0.0;
    const double encodingEff = (gts < 7.5) ? 0.8 : (128.0 / 130.0);
    // gts is GT/s = 10^9 bits/s per lane; divide by 8 for GB/s (10^9 bytes/s).
    return (gts * static_cast<double>(lanes) * encodingEff) / 8.0;
}

/// @brief Walks parent PCI bridge directories up to the root port, returning the minimum link bandwidth.
/// @details Catches chipset switch bottlenecks (such as an endpoint reporting Gen4x8 behind a Gen3x4
///          chipset uplink). Stops when the parent directory leaves `/sys/bus/pci/devices` or lacks link files.
/// @param[in] bdf Canonical PCI slot name (`DDDD:BB:DD.F`).
/// @return Minimum effective upstream PCIe bandwidth (GB/s), or `0.0` when unavailable.
/// @throws None (noexcept).
/// @satisfies OCL-003-03
[[nodiscard]] double queryUpstreamPcieBandwidthGBps(std::string_view bdf) noexcept
{
    try {
        namespace fs         = std::filesystem;
        const fs::path start = fs::path("/sys/bus/pci/devices") / bdf;
        std::error_code ec;
        fs::path cur = fs::canonical(start, ec);
        if (ec)
            return 0.0;

        double minBw = std::numeric_limits<double>::max();
        for (int depth = 0; depth < 8; ++depth) {
            const std::string speed = readSysfsString(cur / "current_link_speed");
            const std::string width = readSysfsString(cur / "current_link_width");
            const double bw         = parsePcieLinkBandwidthGBps(speed, width);
            if (bw > 0.0)
                minBw = std::min(minBw, bw);
            const fs::path parent = cur.parent_path();
            if ((parent == cur) || !fs::exists(parent / "vendor", ec))
                break;
            cur = parent;
        }
        return (minBw < std::numeric_limits<double>::max()) ? minBw : 0.0;
    } catch (...) {
        return 0.0;
    }
}

/// @brief Matches a DRM sysfs `uevent` file against `targetSlot`.
/// @param[in] devDir Sysfs device directory path.
/// @param[in] targetSlot Expected `PCI_SLOT_NAME=...` line.
/// @return `true` when the device `uevent` matches `targetSlot`.
/// @throws std::bad_alloc when reading lines fails.
/// @satisfies OCL-003-03
[[nodiscard]] bool matchesPciSlotUevent(const std::filesystem::path& devDir, const std::string& targetSlot)
{
    std::ifstream uevent(devDir / "uevent");
    if (!uevent)
        return false;
    std::string line;
    while (std::getline(uevent, line)) {
        if (line == targetSlot)
            return true;
    }
    return false;
}

/// @brief Reads optional AMD DRM sysfs VRAM totals and free bytes into `info`.
/// @param[in,out] info Device topology structure carrying `pciBdf`.
/// @param[out] outVramUsedPath Optional output receiving the matched `mem_info_vram_used` path.
/// @throws None (noexcept).
/// @satisfies OCL-003-14
void populateSysfsVramInfo(compute::DeviceTopologyInfo& info, std::string* outVramUsedPath = nullptr) noexcept
{
    try {
        namespace fs                 = std::filesystem;
        const std::string targetSlot = "PCI_SLOT_NAME=" + info.pciBdf;
        std::error_code ec;
        for (const fs::directory_entry& entry : fs::directory_iterator("/sys/class/drm", ec)) {
            const std::string fname = entry.path().filename().string();
            if (!fname.starts_with("card") || (fname.find('-') != std::string::npos))
                continue;
            const fs::path devDir = entry.path() / "device";
            if (!matchesPciSlotUevent(devDir, targetSlot))
                continue;
            const fs::path vramUsedPath                  = devDir / "mem_info_vram_used";
            const std::optional<std::uint64_t> vramTotal = readSysfsU64(devDir / "mem_info_vram_total");
            const std::optional<std::uint64_t> vramUsed  = readSysfsU64(vramUsedPath);
            if (vramTotal.has_value() && (*vramTotal > 0))
                info.totalMemBytes = static_cast<std::size_t>(*vramTotal);
            if (vramTotal.has_value() && vramUsed.has_value()) {
                info.freeMemBytes = (*vramTotal > *vramUsed) ? static_cast<std::size_t>(*vramTotal - *vramUsed) : 1U;
                if (outVramUsedPath != nullptr)
                    *outVramUsedPath = vramUsedPath.string();
            }
            break;
        }
    } catch (...) {
        // Keep best-effort values gathered so far.
    }
}

/// @brief Queries free VRAM and upstream PCIe bandwidth via `CL_DEVICE_TOPOLOGY_AMD` + Linux `sysfs` (`OCL-001`).
/// @details Falls back gracefully to `totalMemBytes = globalMem` when `CL_DEVICE_TOPOLOGY_AMD` or
///          DRM `sysfs` attributes are unavailable (non-AMD or non-Linux hosts).
/// @param[in] api Resolved OpenCL API table.
/// @param[in] device Target OpenCL device.
/// @param[in] globalMem `CL_DEVICE_GLOBAL_MEM_SIZE` value in bytes.
/// @param[out] outVramUsedPath Optional output receiving the matched `mem_info_vram_used` path.
/// @return Populated `compute::DeviceTopologyInfo`.
/// @throws None (noexcept).
/// @satisfies OCL-003-14
[[nodiscard]] compute::DeviceTopologyInfo queryDeviceTopology(
    const ApiTable& api, ClDeviceId device, std::size_t globalMem, std::string* outVramUsedPath = nullptr) noexcept
{
    compute::DeviceTopologyInfo info;
    info.totalMemBytes = globalMem;
    ClDeviceTopologyAmd topo {};
    if ((api.getDeviceInfo(device, clDeviceTopologyAmd, sizeof(topo), &topo, nullptr) != clSuccess)
        || (topo.raw.type != clDeviceTopologyTypePcieAmd)) {
        return info;
    }

    char bdfBuf[32] {};
    std::snprintf(bdfBuf, sizeof(bdfBuf), "0000:%02x:%02x.%u", static_cast<unsigned>(topo.pcie.bus),
        static_cast<unsigned>(topo.pcie.device), static_cast<unsigned>(topo.pcie.function));
    info.pciBdf               = bdfBuf;
    info.estPcieBandwidthGBps = queryUpstreamPcieBandwidthGBps(info.pciBdf);
    populateSysfsVramInfo(info, outVramUsedPath);
    return info;
}

/// @brief Reads Linux `/proc/meminfo` `MemAvailable:` in bytes for safe pinned-host budgeting (`REQ-008`, `OCL-003`).
/// @return Available host RAM in bytes, or `0` when `/proc/meminfo` is unavailable.
/// @throws None (noexcept).
/// @satisfies OCL-003-14
[[nodiscard]] std::size_t queryMemAvailableBytes() noexcept
{
    try {
        std::ifstream in("/proc/meminfo");
        if (!in)
            return 0;
        std::string key;
        std::uint64_t valKiB = 0;
        std::string unit;
        while (in >> key >> valKiB >> unit) {
            if (key == "MemAvailable:")
                return static_cast<std::size_t>(valKiB * 1024ULL);
        }
        return 0;
    } catch (...) {
        return 0;
    }
}

/// @brief Collects candidate OpenCL devices respecting `selection.preferGpu`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] preferGpu Prefer GPU devices before falling back to all devices.
/// @return Collected device list.
/// @throws std::bad_alloc when device vector allocation fails.
/// @satisfies OCL-003-14
[[nodiscard]] std::vector<ClDeviceId> selectCandidateDevices(const ApiTable& api, bool preferGpu)
{
    std::vector<ClDeviceId> devices;
    if (preferGpu)
        devices = collectDevices(api, clDeviceTypeGpu);
    if (devices.empty())
        devices = collectDevices(api, clDeviceTypeAll);
    return devices;
}

/// @brief Resolves the active kernel profile name from selection hints and device strings.
/// @param[in] selection User device selection configuration.
/// @param[in] vendor OpenCL `CL_DEVICE_VENDOR` string.
/// @param[in] deviceName OpenCL `CL_DEVICE_NAME` string.
/// @return Active kernel profile identifier.
/// @throws None (noexcept).
/// @satisfies OCL-003-14
[[nodiscard]] std::string_view resolveKernelProfile(
    const DeviceSelection& selection, std::string_view vendor, std::string_view deviceName) noexcept
{
    if ((selection.kernelProfile == compute::KernelProfile::Generic) || (selection.profileOverride == "generic"))
        return "generic";
    return detectHardwareProfile(vendor, deviceName);
}

/// @brief Queries global memory size and topology metadata for `device`.
/// @param[in] api Resolved OpenCL API table.
/// @param[in] device Selected OpenCL device.
/// @param[out] outGlobalMem Global memory size in bytes.
/// @param[out] outVramUsedPath Optional output receiving the matched `mem_info_vram_used` path.
/// @return Populated `compute::DeviceTopologyInfo`.
/// @throws None (noexcept).
/// @satisfies OCL-003-14
[[nodiscard]] compute::DeviceTopologyInfo queryDeviceMemoryAndTopology(
    const ApiTable& api, ClDeviceId device, std::size_t& outGlobalMem, std::string* outVramUsedPath = nullptr) noexcept
{
    std::uint64_t globalMem = 0;
    if (api.getDeviceInfo(device, clDeviceGlobalMemSize, sizeof(globalMem), &globalMem, nullptr) == clSuccess)
        outGlobalMem = static_cast<std::size_t>(globalMem);
    return queryDeviceTopology(api, device, outGlobalMem, outVramUsedPath);
}

} // namespace

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static query method cannot be const-qualified
std::size_t OpenCLBackend::enumerateDeviceCount(const DeviceSelection& selection) noexcept
{
    try {
        const std::expected<Library, compute::ErrorCode> lib = Library::load(selection.libraryPath);
        if (!lib)
            return 0;
        return selectCandidateDevices(lib->api(), selection.preferGpu).size();
    } catch (...) {
        return 0;
    }
}

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<std::unique_ptr<OpenCLBackend>, compute::ErrorCode> OpenCLBackend::create(
    const DeviceSelection& selection)
{
    std::expected<Library, compute::ErrorCode> lib = Library::load(selection.libraryPath);
    if (!lib)
        return std::unexpected(lib.error());

    const std::vector<ClDeviceId> devices = selectCandidateDevices(lib->api(), selection.preferGpu);
    if (selection.deviceIndex >= devices.size())
        return std::unexpected(compute::ErrorCode::NotSupported);

    // misra-cpp23-exempt: MISRA-M23-004 (std-expected) - private constructor owned by std::unique_ptr
    std::unique_ptr<OpenCLBackend> backend(new OpenCLBackend(std::move(*lib)));
    const ApiTable& bApi = backend->m_lib.api();
    backend->m_device    = devices[selection.deviceIndex];

    ClInt err          = clSuccess;
    backend->m_context = bApi.createContext(nullptr, 1, &backend->m_device, nullptr, nullptr, &err);
    if ((err != clSuccess) || !(backend->m_context != nullptr))
        return std::unexpected(compute::ErrorCode::BackendFailure);

    backend->m_queue = bApi.createCommandQueue(backend->m_context, backend->m_device, 0, &err);
    if ((err != clSuccess) || !(backend->m_queue != nullptr))
        return std::unexpected(compute::ErrorCode::BackendFailure);

    ClInt xferErr            = clSuccess;
    backend->m_transferQueue = bApi.createCommandQueue(backend->m_context, backend->m_device, 0, &xferErr);
    if (xferErr != clSuccess)
        backend->m_transferQueue = nullptr;

    const std::string deviceVendor = queryDeviceString(bApi, backend->m_device, clDeviceVendor);
    const std::string deviceName   = queryDeviceString(bApi, backend->m_device, clDeviceName);
    backend->m_topology            = queryDeviceMemoryAndTopology(
        bApi, backend->m_device, backend->m_globalMemBytes, &backend->m_sysfsVramUsedPath);
    const std::string_view activeProfile                   = resolveKernelProfile(selection, deviceVendor, deviceName);
    const std::expected<void, compute::ErrorCode> buildRes = backend->buildProgram(activeProfile);
    if (!buildRes)
        return std::unexpected(buildRes.error());
    const std::expected<void, compute::ErrorCode> kernelRes = backend->initKernels(activeProfile);
    if (!kernelRes)
        return std::unexpected(kernelRes.error());
    const std::expected<void, compute::ErrorCode> scratchRes = backend->initScratchBuffers();
    if (!scratchRes)
        return std::unexpected(scratchRes.error());
    backend->initPinnedStaging();
    backend->m_info = compute::BackendInfo { compute::BackendKind::OpenCL, "opencl-1.2-dlopen", deviceName,
        std::string(activeProfile) };
    return backend;
}

std::expected<void, compute::ErrorCode> OpenCLBackend::initScratchBuffers() noexcept
{
    const ApiTable& api = m_lib.api();
    ClInt err           = clSuccess;
    auto allocBuf       = [&](ClMem& out, std::size_t bytes) -> bool {
        out = api.createBuffer(m_context, clMemReadWrite, bytes, nullptr, &err);
        return (err == clSuccess) && (out != nullptr);
    };
    if (!allocBuf(m_argmaxVals, 8U * 64U * sizeof(float)) || !allocBuf(m_argmaxIds, 8U * 64U * sizeof(ClUInt))
        || !allocBuf(m_topKStage1Vals, static_cast<unsigned long>(8U * 64U * 256U) * sizeof(float))
        || !allocBuf(m_topKStage1Ids, static_cast<unsigned long>(8U * 64U * 256U) * sizeof(ClUInt))
        || !allocBuf(m_gqaPartialOut, static_cast<unsigned long>(64 * 16 * 256) * sizeof(float))
        || !allocBuf(m_gqaPartialMax, static_cast<unsigned long>(64 * 16) * sizeof(float))
        || !allocBuf(m_gqaPartialDenom, static_cast<unsigned long>(64 * 16) * sizeof(float))) {
        return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    return {};
}

void OpenCLBackend::initPinnedStaging() noexcept
{
    const ApiTable& api = m_lib.api();
    if (!api.enqueueMapBuffer || !api.enqueueUnmapMemObject)
        return;
    // CL_MEM_ALLOC_HOST_PTR maps as uncached write-combining (WC) memory on AMDGPU; keep staging
    // capped at 64 KiB so larger uploads take the direct DMA path rather than slow CPU WC memcpy.
    constexpr std::size_t stagingBytes = 64ULL * 1024ULL;
    // Allocate and map a single 64 KiB pinned staging buffer.
    ClInt pinErr = clSuccess;
    ClMem pinBuf = api.createBuffer(m_context, clMemReadWrite | clMemAllocHostPtr, stagingBytes, nullptr, &pinErr);
    if ((pinErr != clSuccess) || (pinBuf == nullptr))
        return;
    void* mapped = api.enqueueMapBuffer(
        m_queue, pinBuf, clTrue, clMapRead | clMapWrite, 0, stagingBytes, 0, nullptr, nullptr, &pinErr);
    if ((pinErr == clSuccess) && (mapped != nullptr)) {
        m_pinnedBuf  = pinBuf;
        m_pinnedPtr  = static_cast<std::byte*>(mapped);
        m_pinnedSize = stagingBytes;
        return;
    }
    if (api.releaseMemObject)
        (void)api.releaseMemObject(pinBuf);
}

void OpenCLBackend::waitAndResetPinnedWriteEvent() const noexcept
{
    if (m_pinnedWriteEvent == nullptr)
        return;
    const ApiTable& api = m_lib.api();
    if (api.waitForEvents != nullptr) {
        (void)api.waitForEvents(1, &m_pinnedWriteEvent);
    } else if ((m_queue != nullptr) && (api.finish != nullptr)) {
        (void)api.finish(m_queue);
    } else {
        // No active wait or finish entry point; release event directly.
    }
    if (api.releaseEvent != nullptr)
        (void)api.releaseEvent(m_pinnedWriteEvent);
    m_pinnedWriteEvent = nullptr;
}

void OpenCLBackend::releaseScratchBuffers() noexcept
{
    const ApiTable& api = m_lib.api();
    waitAndResetPinnedWriteEvent();
    if ((m_qsaScoresBuf != nullptr) && api.releaseMemObject)
        (void)api.releaseMemObject(m_qsaScoresBuf);
    m_qsaScoresBuf = nullptr;
    m_qsaScoresCap = 0;

    if ((m_pinnedBuf != nullptr)) {
        if ((m_pinnedPtr != nullptr) && api.enqueueUnmapMemObject && (m_queue != nullptr))
            (void)api.enqueueUnmapMemObject(m_queue, m_pinnedBuf, m_pinnedPtr, 0, nullptr, nullptr);
        if ((m_queue != nullptr) && api.finish)
            (void)api.finish(m_queue);
        if (api.releaseMemObject)
            (void)api.releaseMemObject(m_pinnedBuf);
        m_pinnedBuf  = nullptr;
        m_pinnedPtr  = nullptr;
        m_pinnedSize = 0;
    }

    auto relBuf = [&](ClMem& buf) {
        if ((buf != nullptr) && api.releaseMemObject) {
            (void)api.releaseMemObject(buf);
            buf = nullptr;
        }
    };
    relBuf(m_argmaxVals);
    relBuf(m_argmaxIds);
    relBuf(m_topKStage1Vals);
    relBuf(m_topKStage1Ids);
    relBuf(m_gqaPartialOut);
    relBuf(m_gqaPartialMax);
    relBuf(m_gqaPartialDenom);
}

void OpenCLBackend::releaseBuffersAndFences() noexcept
{
    const ApiTable& api = m_lib.api();
    if ((m_queue != nullptr) && api.finish)
        (void)api.finish(m_queue);
    if ((m_transferQueue != nullptr) && api.finish)
        (void)api.finish(m_transferQueue);
    for (FenceEntry& fe : m_fences) {
        if ((fe.event != nullptr) && api.releaseEvent) {
            (void)api.releaseEvent(fe.event);
            fe.event = nullptr;
        }
    }
    m_fences.clear();
    m_freeFenceSlots.clear();
    for (BufferEntry& entry : m_buffers) {
        if ((entry.handle != nullptr) && api.releaseMemObject) {
            (void)api.releaseMemObject(entry.handle);
            entry.handle = nullptr;
        }
    }
    m_buffers.clear();
    m_freeSlots.clear();
    m_liveBuffers          = 0;
    m_deviceAllocatedBytes = 0;
    m_pinnedAllocatedBytes = 0;
}

compute::DeviceTopologyInfo OpenCLBackend::deviceTopology() const noexcept
{
    compute::DeviceTopologyInfo info = m_topology;
    // Preserve the 0 sentinel when free-VRAM telemetry was genuinely unavailable at init.
    if (m_topology.freeMemBytes == 0U)
        return info;
    // Track live remaining DeviceLocal budget so KV growth detects tight VRAM instead of spilling GTT.
    std::size_t liveFree
        = (m_topology.freeMemBytes > m_deviceAllocatedBytes) ? (m_topology.freeMemBytes - m_deviceAllocatedBytes) : 1U;
    if (!m_sysfsVramUsedPath.empty() && (m_topology.totalMemBytes > 0U)) {
        const std::optional<std::uint64_t> used = readSysfsU64(m_sysfsVramUsedPath);
        if (used.has_value()) {
            const auto usedBytes = static_cast<std::size_t>(*used);
            const std::size_t sysfsFree
                = (m_topology.totalMemBytes > usedBytes) ? (m_topology.totalMemBytes - usedBytes) : 1U;
            liveFree = std::min(liveFree, sysfsFree);
        }
    }
    // Clamp to >= 1 byte so exhausted VRAM triggers spill guards rather than matching the 0 sentinel.
    info.freeMemBytes = std::max<std::size_t>(1U, liveFree);
    return info;
}

OpenCLBackend::~OpenCLBackend() noexcept
{
    releaseBuffersAndFences();
    releaseKernels();
    releaseScratchBuffers();

    const ApiTable& api = m_lib.api();
    if ((m_program != nullptr) && api.releaseProgram)
        (void)api.releaseProgram(m_program);
    if ((m_transferQueue != nullptr) && api.releaseCommandQueue)
        (void)api.releaseCommandQueue(m_transferQueue);
    if ((m_queue != nullptr) && api.releaseCommandQueue)
        (void)api.releaseCommandQueue(m_queue);
    if ((m_context != nullptr) && api.releaseContext)
        (void)api.releaseContext(m_context);
}

std::expected<compute::BufferId, compute::ErrorCode> OpenCLBackend::allocate(std::size_t byteSize)
{
    return allocateTiered(byteSize, compute::MemoryTier::DeviceLocal, false);
}

std::expected<compute::BufferId, compute::ErrorCode> OpenCLBackend::allocateTiered(
    std::size_t byteSize, compute::MemoryTier tier, bool readOnly)
{
    if (byteSize == 0)
        return std::unexpected(compute::ErrorCode::InvalidSize);
    const bool isPinned = (tier == compute::MemoryTier::PinnedHostZeroCopy);
    if (isPinned) {
        const std::size_t memAvail = queryMemAvailableBytes();
        // Guard host RAM safety invariant: cap total pinned allocations at 50% of MemAvailable.
        if ((memAvail > 0) && (byteSize > memAvail / 2))
            return std::unexpected(compute::ErrorCode::BackendFailure);
    }
    const ClMemFlags baseFlags = readOnly ? clMemReadOnly : clMemReadWrite;
    const ClMemFlags flags     = isPinned ? (baseFlags | clMemAllocHostPtr) : baseFlags;
    ClInt err                  = clSuccess;
    ClMem mem                  = m_lib.api().createBuffer(m_context, flags, byteSize, nullptr, &err);
    if ((err != clSuccess) || !(mem != nullptr))
        return std::unexpected(compute::ErrorCode::BackendFailure);

    if (isPinned)
        m_pinnedAllocatedBytes += byteSize;
    else
        m_deviceAllocatedBytes += byteSize;

    std::uint32_t slot = 0;
    if (!m_freeSlots.empty()) {
        slot = m_freeSlots.back();
        m_freeSlots.pop_back();
        BufferEntry& entry = m_buffers[slot];
        entry.handle       = mem;
        entry.byteSize     = byteSize;
        entry.isPinned     = isPinned;
        ++m_liveBuffers;
        return packBufferId(slot, entry.generation);
    }
    slot = static_cast<std::uint32_t>(m_buffers.size());
    m_buffers.push_back(BufferEntry { .handle = mem, .byteSize = byteSize, .generation = 1, .isPinned = isPinned });
    ++m_liveBuffers;
    return packBufferId(slot, 1);
}

// misra-cpp23-exempt: MISRA-M23-004 (std-expected) - virtual buffer free method returns std::expected
std::expected<void, compute::ErrorCode> OpenCLBackend::free(compute::BufferId id) noexcept
{
    BufferEntry* entry = findBuffer(id);
    if (!(entry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    // Ensure queued kernels finish using this cl_mem before releasing it (OCL-003).
    if ((m_queue != nullptr) && m_lib.api().finish)
        (void)m_lib.api().finish(m_queue);
    (void)m_lib.api().releaseMemObject(entry->handle);
    if (entry->isPinned) {
        m_pinnedAllocatedBytes
            = (m_pinnedAllocatedBytes >= entry->byteSize) ? (m_pinnedAllocatedBytes - entry->byteSize) : 0U;
    } else {
        m_deviceAllocatedBytes
            = (m_deviceAllocatedBytes >= entry->byteSize) ? (m_deviceAllocatedBytes - entry->byteSize) : 0U;
    }
    entry->handle   = nullptr;
    entry->byteSize = 0;
    entry->isPinned = false;
    entry->generation
        = (entry->generation == std::numeric_limits<std::uint32_t>::max()) ? 1U : (entry->generation + 1U);
    const auto slot = static_cast<std::uint32_t>(id.value & 0xFFFFFFFFULL);
    try {
        m_freeSlots.push_back(slot);
    } catch (...) {
        // Slot remains permanently retired on OOM; no leak or stale-handle hazard.
    }
    --m_liveBuffers;
    return {};
}

std::expected<std::size_t, compute::ErrorCode> OpenCLBackend::bufferSize(compute::BufferId id) const noexcept
{
    const BufferEntry* entry = findBuffer(id);
    if (!(entry != nullptr))
        return std::unexpected(compute::ErrorCode::InvalidBuffer);
    return entry->byteSize;
}

} // namespace opencl
