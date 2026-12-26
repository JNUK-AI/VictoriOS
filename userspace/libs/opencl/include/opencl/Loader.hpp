#pragma once

#include "compute/Backend.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

/// @brief Reusable, zero-SDK `dlopen` OpenCL 1.2/3.0 compute backend (`REQ-007`, `REQ-008`, `REQ-010`, `REQ-011`).
/// @details Declares ABI-compatible OpenCL 1.2 C types and loads `libOpenCL.so.1` / `libOpenCL.so`
///          at runtime via POSIX.1-2024 `dlopen`/`dlsym` (`OCL-001`). Portable across AMD `gfx1200`,
///          Polaris, NVIDIA Kepler, and NVIDIA Maxwell without link-time SDK dependencies.
namespace opencl {

/// @brief OpenCL signed 32-bit status code (`cl_int`).
using ClInt = std::int32_t;
/// @brief OpenCL unsigned 32-bit integer (`cl_uint`).
using ClUInt = std::uint32_t;
/// @brief OpenCL unsigned 64-bit integer (`cl_ulong`).
using ClULong = std::uint64_t;
/// @brief OpenCL boolean flag (`cl_bool`).
using ClBool = ClUInt;
/// @brief OpenCL bitfield type (`cl_bitfield`).
using ClBitfield = ClULong;
/// @brief OpenCL device type bitmask (`cl_device_type`).
using ClDeviceType = ClBitfield;
/// @brief OpenCL memory flags bitmask (`cl_mem_flags`).
using ClMemFlags = ClBitfield;
/// @brief OpenCL buffer map flags bitmask (`cl_map_flags`).
using ClMapFlags = ClBitfield;
/// @brief OpenCL command-queue properties bitmask (`cl_command_queue_properties`).
using ClQueueProperties = ClBitfield;
/// @brief OpenCL platform info enum (`cl_platform_info`).
using ClPlatformInfo = ClUInt;
/// @brief OpenCL device info enum (`cl_device_info`).
using ClDeviceInfo = ClUInt;
/// @brief OpenCL program build info enum (`cl_program_build_info`).
using ClProgramBuildInfo = ClUInt;
/// @brief OpenCL context properties word (`cl_context_properties`).
using ClContextProperties = std::intptr_t;

/// @brief Opaque OpenCL platform handle (`cl_platform_id`).
using ClPlatformId = struct _cl_platform_id*;
/// @brief Opaque OpenCL device handle (`cl_device_id`).
using ClDeviceId = struct _cl_device_id*;
/// @brief Opaque OpenCL context handle (`cl_context`).
using ClContext = struct _cl_context*;
/// @brief Opaque OpenCL command queue handle (`cl_command_queue`).
using ClCommandQueue = struct _cl_command_queue*;
/// @brief Opaque OpenCL memory object handle (`cl_mem`).
using ClMem = struct _cl_mem*;
/// @brief Opaque OpenCL program handle (`cl_program`).
using ClProgram = struct _cl_program*;
/// @brief Opaque OpenCL kernel handle (`cl_kernel`).
using ClKernel = struct _cl_kernel*;
/// @brief Opaque OpenCL event handle (`cl_event`).
using ClEvent = struct _cl_event*;

/// @brief OpenCL success status code (`CL_SUCCESS`).
inline constexpr ClInt clSuccess { 0 };
/// @brief OpenCL boolean false (`CL_FALSE`).
inline constexpr ClBool clFalse { 0 };
/// @brief OpenCL boolean true (`CL_TRUE`).
inline constexpr ClBool clTrue { 1 };
/// @brief OpenCL GPU device type mask (`CL_DEVICE_TYPE_GPU`).
inline constexpr ClDeviceType clDeviceTypeGpu { 1ULL << 2U };
/// @brief OpenCL all-devices mask (`CL_DEVICE_TYPE_ALL`).
inline constexpr ClDeviceType clDeviceTypeAll { 0xFFFFFFFFULL };
/// @brief OpenCL read/write buffer flag (`CL_MEM_READ_WRITE`).
inline constexpr ClMemFlags clMemReadWrite { 1ULL << 0U };
/// @brief OpenCL read-only buffer flag (`CL_MEM_READ_ONLY`, `OCL-003`).
inline constexpr ClMemFlags clMemReadOnly { 1ULL << 2U };
/// @brief OpenCL host-accessible pinned buffer flag (`CL_MEM_ALLOC_HOST_PTR`).
inline constexpr ClMemFlags clMemAllocHostPtr { 1ULL << 4U };
/// @brief OpenCL map-for-read flag (`CL_MAP_READ`).
inline constexpr ClMapFlags clMapRead { 1ULL << 0U };
/// @brief OpenCL map-for-write flag (`CL_MAP_WRITE`).
inline constexpr ClMapFlags clMapWrite { 1ULL << 1U };
/// @brief OpenCL platform name query constant (`CL_PLATFORM_NAME`).
inline constexpr ClPlatformInfo clPlatformName { 0x0902U };
/// @brief OpenCL device global memory size query constant (`CL_DEVICE_GLOBAL_MEM_SIZE`).
inline constexpr ClDeviceInfo clDeviceGlobalMemSize { 0x101FU };
/// @brief OpenCL device name query constant (`CL_DEVICE_NAME`).
inline constexpr ClDeviceInfo clDeviceName { 0x102BU };
/// @brief OpenCL device vendor query constant (`CL_DEVICE_VENDOR`, `OCL-005`).
inline constexpr ClDeviceInfo clDeviceVendor { 0x102CU };
/// @brief AMD OpenCL 1.2 device topology query constant (`CL_DEVICE_TOPOLOGY_AMD`, `OCL-001`).
inline constexpr ClDeviceInfo clDeviceTopologyAmd { 0x4037U };
/// @brief AMD PCIe topology discriminator (`CL_DEVICE_TOPOLOGY_TYPE_PCIE_AMD`, `OCL-001`).
inline constexpr ClUInt clDeviceTopologyTypePcieAmd { 1U };
/// @brief OpenCL program build log query constant (`CL_PROGRAM_BUILD_LOG`).
inline constexpr ClProgramBuildInfo clProgramBuildLog { 0x1183U };

/// @brief 24-byte AMD `cl_device_topology_amd` union returned by `clGetDeviceInfo(CL_DEVICE_TOPOLOGY_AMD)`.
/// @details Pure OpenCL 1.2 extension struct (no SDK header required, `REQ-007`, `OCL-001`).
union ClDeviceTopologyAmd {
    /// @brief Raw 6-word layout.
    struct {
        ClUInt type; ///< Topology discriminator (`clDeviceTopologyTypePcieAmd == 1`).
        ClUInt data[5]; ///< Raw topology payload words.
    } raw; ///< Raw 6-word topology view.
    /// @brief PCIe bus/device/function layout when `raw.type == clDeviceTopologyTypePcieAmd`.
    struct {
        ClUInt type; ///< Topology discriminator (`1` for PCIe).
        std::uint8_t unused[17]; ///< Reserved padding bytes.
        std::uint8_t bus; ///< PCI bus number.
        std::uint8_t device; ///< PCI device number.
        std::uint8_t function; ///< PCI function number.
    } pcie; ///< Decoded PCIe bus, device, and function view.
};

/// @brief Function-pointer type for `clGetPlatformIDs`.
using GetPlatformIdsFn = ClInt (*)(ClUInt, ClPlatformId*, ClUInt*);
/// @brief Function-pointer type for `clGetPlatformInfo`.
using GetPlatformInfoFn = ClInt (*)(ClPlatformId, ClPlatformInfo, std::size_t, void*, std::size_t*);
/// @brief Function-pointer type for `clGetDeviceIDs`.
using GetDeviceIdsFn = ClInt (*)(ClPlatformId, ClDeviceType, ClUInt, ClDeviceId*, ClUInt*);
/// @brief Function-pointer type for `clGetDeviceInfo`.
using GetDeviceInfoFn = ClInt (*)(ClDeviceId, ClDeviceInfo, std::size_t, void*, std::size_t*);
/// @brief Context notification callback type for `clCreateContext`.
using ContextNotifyFn = void (*)(const char*, const void*, std::size_t, void*);
/// @brief Function-pointer type for `clCreateContext`.
using CreateContextFn
    = ClContext (*)(const ClContextProperties*, ClUInt, const ClDeviceId*, ContextNotifyFn, void*, ClInt*);
/// @brief Function-pointer type for `clReleaseContext`.
using ReleaseContextFn = ClInt (*)(ClContext);
/// @brief Function-pointer type for `clCreateCommandQueue`.
using CreateCommandQueueFn = ClCommandQueue (*)(ClContext, ClDeviceId, ClQueueProperties, ClInt*);
/// @brief Function-pointer type for `clReleaseCommandQueue`.
using ReleaseCommandQueueFn = ClInt (*)(ClCommandQueue);
/// @brief Function-pointer type for `clFlush`.
using FlushFn = ClInt (*)(ClCommandQueue);
/// @brief Function-pointer type for `clFinish`.
using FinishFn = ClInt (*)(ClCommandQueue);
/// @brief Function-pointer type for `clCreateBuffer`.
using CreateBufferFn = ClMem (*)(ClContext, ClMemFlags, std::size_t, void*, ClInt*);
/// @brief Function-pointer type for `clReleaseMemObject`.
using ReleaseMemObjectFn = ClInt (*)(ClMem);
/// @brief Function-pointer type for `clEnqueueReadBuffer`.
using EnqueueReadBufferFn
    = ClInt (*)(ClCommandQueue, ClMem, ClBool, std::size_t, std::size_t, void*, ClUInt, const ClEvent*, ClEvent*);
/// @brief Function-pointer type for `clEnqueueWriteBuffer`.
using EnqueueWriteBufferFn
    = ClInt (*)(ClCommandQueue, ClMem, ClBool, std::size_t, std::size_t, const void*, ClUInt, const ClEvent*, ClEvent*);
/// @brief Function-pointer type for `clEnqueueCopyBuffer`.
using EnqueueCopyBufferFn
    = ClInt (*)(ClCommandQueue, ClMem, ClMem, std::size_t, std::size_t, std::size_t, ClUInt, const ClEvent*, ClEvent*);
/// @brief Function-pointer type for `clEnqueueMapBuffer`.
using EnqueueMapBufferFn = void* (*)(ClCommandQueue, ClMem, ClBool, ClMapFlags, std::size_t, std::size_t, ClUInt,
    const ClEvent*, ClEvent*, ClInt*);
/// @brief Function-pointer type for `clEnqueueUnmapMemObject`.
using EnqueueUnmapMemObjectFn = ClInt (*)(ClCommandQueue, ClMem, void*, ClUInt, const ClEvent*, ClEvent*);
/// @brief Function-pointer type for `clCreateProgramWithSource`.
using CreateProgramWithSourceFn = ClProgram (*)(ClContext, ClUInt, const char**, const std::size_t*, ClInt*);
/// @brief Program build callback type for `clBuildProgram`.
using BuildProgramNotifyFn = void (*)(ClProgram, void*);
/// @brief Function-pointer type for `clBuildProgram`.
using BuildProgramFn = ClInt (*)(ClProgram, ClUInt, const ClDeviceId*, const char*, BuildProgramNotifyFn, void*);
/// @brief Function-pointer type for `clGetProgramBuildInfo`.
using GetProgramBuildInfoFn = ClInt (*)(ClProgram, ClDeviceId, ClProgramBuildInfo, std::size_t, void*, std::size_t*);
/// @brief Function-pointer type for `clReleaseProgram`.
using ReleaseProgramFn = ClInt (*)(ClProgram);
/// @brief Function-pointer type for `clCreateKernel`.
using CreateKernelFn = ClKernel (*)(ClProgram, const char*, ClInt*);
/// @brief Function-pointer type for `clReleaseKernel`.
using ReleaseKernelFn = ClInt (*)(ClKernel);
/// @brief Function-pointer type for `clSetKernelArg`.
using SetKernelArgFn = ClInt (*)(ClKernel, ClUInt, std::size_t, const void*);
/// @brief Function-pointer type for `clEnqueueNDRangeKernel`.
using EnqueueNdRangeKernelFn = ClInt (*)(ClCommandQueue, ClKernel, ClUInt, const std::size_t*, const std::size_t*,
    const std::size_t*, ClUInt, const ClEvent*, ClEvent*);
/// @brief Function-pointer type for `clWaitForEvents`.
using WaitForEventsFn = ClInt (*)(ClUInt, const ClEvent*);
/// @brief Function-pointer type for `clReleaseEvent`.
using ReleaseEventFn = ClInt (*)(ClEvent);
/// @satisfies OCL-001-01
/// @brief Function-pointer type for `clEnqueueMarkerWithWaitList`.
using EnqueueMarkerWithWaitListFn = ClInt (*)(ClCommandQueue, ClUInt, const ClEvent*, ClEvent*);

/// @brief Table of OpenCL 1.2 C API function pointers resolved via `dlsym` (`OCL-001`).
/// @satisfies OCL-001-01
struct ApiTable {
    GetPlatformIdsFn getPlatformIDs { nullptr }; ///< Pointer to `clGetPlatformIDs`.
    GetPlatformInfoFn getPlatformInfo { nullptr }; ///< Pointer to `clGetPlatformInfo`.
    GetDeviceIdsFn getDeviceIDs { nullptr }; ///< Pointer to `clGetDeviceIDs`.
    GetDeviceInfoFn getDeviceInfo { nullptr }; ///< Pointer to `clGetDeviceInfo`.
    CreateContextFn createContext { nullptr }; ///< Pointer to `clCreateContext`.
    ReleaseContextFn releaseContext { nullptr }; ///< Pointer to `clReleaseContext`.
    CreateCommandQueueFn createCommandQueue { nullptr }; ///< Pointer to `clCreateCommandQueue` (OpenCL 1.2).
    ReleaseCommandQueueFn releaseCommandQueue { nullptr }; ///< Pointer to `clReleaseCommandQueue`.
    FlushFn flush { nullptr }; ///< Pointer to `clFlush`.
    FinishFn finish { nullptr }; ///< Pointer to `clFinish`.
    CreateBufferFn createBuffer { nullptr }; ///< Pointer to `clCreateBuffer`.
    ReleaseMemObjectFn releaseMemObject { nullptr }; ///< Pointer to `clReleaseMemObject`.
    EnqueueReadBufferFn enqueueReadBuffer { nullptr }; ///< Pointer to `clEnqueueReadBuffer`.
    EnqueueWriteBufferFn enqueueWriteBuffer { nullptr }; ///< Pointer to `clEnqueueWriteBuffer`.
    EnqueueCopyBufferFn enqueueCopyBuffer { nullptr }; ///< Pointer to `clEnqueueCopyBuffer`.
    EnqueueMapBufferFn enqueueMapBuffer { nullptr }; ///< Pointer to `clEnqueueMapBuffer`.
    EnqueueUnmapMemObjectFn enqueueUnmapMemObject { nullptr }; ///< Pointer to `clEnqueueUnmapMemObject`.
    CreateProgramWithSourceFn createProgramWithSource { nullptr }; ///< Pointer to `clCreateProgramWithSource`.
    BuildProgramFn buildProgram { nullptr }; ///< Pointer to `clBuildProgram`.
    GetProgramBuildInfoFn getProgramBuildInfo { nullptr }; ///< Pointer to `clGetProgramBuildInfo`.
    ReleaseProgramFn releaseProgram { nullptr }; ///< Pointer to `clReleaseProgram`.
    CreateKernelFn createKernel { nullptr }; ///< Pointer to `clCreateKernel`.
    ReleaseKernelFn releaseKernel { nullptr }; ///< Pointer to `clReleaseKernel`.
    SetKernelArgFn setKernelArg { nullptr }; ///< Pointer to `clSetKernelArg`.
    EnqueueNdRangeKernelFn enqueueNDRangeKernel { nullptr }; ///< Pointer to `clEnqueueNDRangeKernel`.
    WaitForEventsFn waitForEvents { nullptr }; ///< Pointer to `clWaitForEvents` (`OCL-003`).
    ReleaseEventFn releaseEvent { nullptr }; ///< Pointer to `clReleaseEvent` (`OCL-003`).
    /// @brief Pointer to `clEnqueueMarkerWithWaitList` (`OCL-003`).
    EnqueueMarkerWithWaitListFn enqueueMarkerWithWaitList { nullptr };
};

/// @satisfies OCL-001-01

/// @brief Move-only RAII wrapper around a dynamically loaded OpenCL ICD library (`OCL-001`, `OCL-003`).
/// @details Uses POSIX.1-2024 `dlopen`/`dlsym`/`dlclose` and calls `dlclose` deterministically
///          on destruction (`ClosedReleasesAllInv`).
class Library {
public:
    /// @brief Dynamically loads OpenCL and resolves all 25 OpenCL 1.2 entry points.
    /// @param[in] customPath Optional explicit shared-library path; empty searches `libOpenCL.so.1` and `libOpenCL.so`.
    /// @return Loaded `Library` on success, or `compute::ErrorCode::NotSupported` when unavailable.
    /// @throws std::bad_alloc when copying `customPath` fails.
    [[nodiscard]] static std::expected<Library, compute::ErrorCode> load(std::string_view customPath = {});

    /// @brief Closes the dynamic library handle when loaded.
    /// @throws None (noexcept).
    ~Library() noexcept;

    /// @brief Deleted copy constructor (library owns unique `dlopen` handle).
    Library(const Library&) = delete;
    /// @brief Deleted copy assignment operator (library owns unique `dlopen` handle).
    Library& operator=(const Library&) = delete;

    /// @brief Transfers ownership of the loaded library handle and API table.
    /// @param[in,out] other Source handle (left unloaded after move).
    /// @throws None (noexcept).
    Library(Library&& other) noexcept;

    /// @brief Replaces this handle with `other`, closing any previously loaded library.
    /// @param[in,out] other Source handle (left unloaded after move).
    /// @return Reference to `*this`.
    /// @throws None (noexcept).
    Library& operator=(Library&& other) noexcept;

    /// @brief Returns the resolved OpenCL 1.2 API function-pointer table.
    /// @return Const reference to `ApiTable`.
    /// @throws None (noexcept).
    [[nodiscard]] const ApiTable& api() const noexcept
    {
        return m_api;
    }

private:
    /// @brief Constructs a `Library` owning `handle` and `api`.
    /// @param[in] handle Handle returned by `dlopen`.
    /// @param[in] api Resolved OpenCL 1.2 function-pointer table.
    /// @throws None (noexcept).
    Library(void* handle, ApiTable api) noexcept
        : m_handle(handle)
        , m_api(api)
    {
    }

    void* m_handle { nullptr }; ///< Handle returned by `dlopen`, or `nullptr` if closed.
    ApiTable m_api {}; ///< Resolved OpenCL 1.2 entry points.
};

} // namespace opencl
