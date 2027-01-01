// REQ-007, REQ-008, REQ-010, REQ-011 / OCL-001, OCL-003.
#include "opencl/Loader.hpp"

#include <cstring>
#include <dlfcn.h>
#include <string>
#include <utility>

namespace opencl {

namespace {

/// @brief Resolves one OpenCL symbol from `handle` into a typed function pointer without `-Wpedantic` warnings.
/// @tparam Fn Function-pointer type.
/// @param[in] handle Shared-library handle returned by `dlopen`.
/// @param[in] name Exact exported symbol name.
/// @param[out] out Destination function pointer.
/// @return `true` when symbol resolved non-null, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies OCL-001-02
template <typename Fn> [[nodiscard]] bool resolveSymbol(void* handle, const char* name, Fn& out) noexcept
{
    void* sym = ::dlsym(handle, name);
    if (!(sym != nullptr))
        return false;
    static_assert(sizeof(Fn) == sizeof(void*));
    std::memcpy(&out, &sym, sizeof(Fn));
    return true;
}

/// @brief Resolves OpenCL platform, device, context, and queue symbols into `api`.
/// @param[in] handle Shared-library handle returned by `dlopen`.
/// @param[out] api Table to populate.
/// @return `true` when all symbols resolved.
/// @throws None (noexcept).
/// @satisfies OCL-001-02
[[nodiscard]] bool resolvePlatformAndQueueSymbols(void* handle, ApiTable& api) noexcept
{
    return resolveSymbol(handle, "clGetPlatformIDs", api.getPlatformIDs)
        && resolveSymbol(handle, "clGetPlatformInfo", api.getPlatformInfo)
        && resolveSymbol(handle, "clGetDeviceIDs", api.getDeviceIDs)
        && resolveSymbol(handle, "clGetDeviceInfo", api.getDeviceInfo)
        && resolveSymbol(handle, "clCreateContext", api.createContext)
        && resolveSymbol(handle, "clReleaseContext", api.releaseContext)
        && resolveSymbol(handle, "clCreateCommandQueue", api.createCommandQueue)
        && resolveSymbol(handle, "clReleaseCommandQueue", api.releaseCommandQueue)
        && resolveSymbol(handle, "clFlush", api.flush) && resolveSymbol(handle, "clFinish", api.finish);
}

/// @brief Resolves OpenCL buffer memory and program symbols into `api`.
/// @param[in] handle Shared-library handle returned by `dlopen`.
/// @param[out] api Table to populate.
/// @return `true` when all symbols resolved.
/// @throws None (noexcept).
/// @satisfies OCL-001-02
[[nodiscard]] bool resolveMemoryAndProgramSymbols(void* handle, ApiTable& api) noexcept
{
    return resolveSymbol(handle, "clCreateBuffer", api.createBuffer)
        && resolveSymbol(handle, "clReleaseMemObject", api.releaseMemObject)
        && resolveSymbol(handle, "clEnqueueReadBuffer", api.enqueueReadBuffer)
        && resolveSymbol(handle, "clEnqueueWriteBuffer", api.enqueueWriteBuffer)
        && resolveSymbol(handle, "clEnqueueCopyBuffer", api.enqueueCopyBuffer)
        && resolveSymbol(handle, "clEnqueueMapBuffer", api.enqueueMapBuffer)
        && resolveSymbol(handle, "clEnqueueUnmapMemObject", api.enqueueUnmapMemObject)
        && resolveSymbol(handle, "clCreateProgramWithSource", api.createProgramWithSource)
        && resolveSymbol(handle, "clBuildProgram", api.buildProgram)
        && resolveSymbol(handle, "clGetProgramBuildInfo", api.getProgramBuildInfo);
}

/// @brief Resolves OpenCL kernel lifecycle and dispatch symbols into `api`.
/// @param[in] handle Shared-library handle returned by `dlopen`.
/// @param[out] api Table to populate.
/// @return `true` when all symbols resolved.
/// @throws None (noexcept).
/// @satisfies OCL-001-02
[[nodiscard]] bool resolveKernelSymbols(void* handle, ApiTable& api) noexcept
{
    return resolveSymbol(handle, "clReleaseProgram", api.releaseProgram)
        && resolveSymbol(handle, "clCreateKernel", api.createKernel)
        && resolveSymbol(handle, "clReleaseKernel", api.releaseKernel)
        && resolveSymbol(handle, "clSetKernelArg", api.setKernelArg)
        && resolveSymbol(handle, "clEnqueueNDRangeKernel", api.enqueueNDRangeKernel);
}

/// @brief Resolves all 25 required OpenCL 1.2 entry points into `api`.
/// @param[in] handle Shared-library handle returned by `dlopen`.
/// @param[out] api Table to populate.
/// @return `true` when every required symbol resolved, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies OCL-001-02
[[nodiscard]] bool resolveApiTable(void* handle, ApiTable& api) noexcept
{
    if (!resolvePlatformAndQueueSymbols(handle, api) || !resolveMemoryAndProgramSymbols(handle, api)
        || !resolveKernelSymbols(handle, api)) {
        return false;
    }
    // Optional OpenCL 1.2 event sync symbols used by dual-queue async transfers (OCL-003).
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - optional symbol lookup; null pointer disables feature
    (void)resolveSymbol(handle, "clWaitForEvents", api.waitForEvents);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - optional symbol lookup; null pointer disables feature
    (void)resolveSymbol(handle, "clReleaseEvent", api.releaseEvent);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - optional symbol lookup; null pointer disables feature
    (void)resolveSymbol(handle, "clEnqueueMarkerWithWaitList", api.enqueueMarkerWithWaitList);
    return true;
}

} // namespace

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<Library, compute::ErrorCode> Library::load(std::string_view customPath)
{
    void* handle = nullptr;
    if (!customPath.empty()) {
        if (!customPath.starts_with('/') || (customPath.find('\0') != std::string_view::npos)
            || (customPath.find("..") != std::string_view::npos)) {
            return std::unexpected(compute::ErrorCode::NotSupported);
        }
        std::string pathStr(customPath);
        handle = ::dlopen(pathStr.c_str(), RTLD_NOW | RTLD_LOCAL);
    } else {
        static constexpr const char* kPinnedPaths[] = {
            "/usr/lib64/libOpenCL.so.1",
            "/usr/lib/x86_64-linux-gnu/libOpenCL.so.1",
            "/usr/lib/aarch64-linux-gnu/libOpenCL.so.1",
            "/usr/lib/libOpenCL.so.1",
            "/lib/x86_64-linux-gnu/libOpenCL.so.1",
            "/lib/libOpenCL.so.1",
        };
        for (const char* path : kPinnedPaths) {
            handle = ::dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (handle != nullptr)
                break;
        }
    }

    if (!(handle != nullptr))
        return std::unexpected(compute::ErrorCode::NotSupported);

    ApiTable api {};
    if (!resolveApiTable(handle, api)) {
        ::dlclose(handle);
        return std::unexpected(compute::ErrorCode::NotSupported);
    }

    return Library(handle, api);
}

Library::~Library() noexcept
{
    if ((m_handle != nullptr))
        ::dlclose(m_handle);
}

Library::Library(Library&& other) noexcept
    : m_handle(std::exchange(other.m_handle, nullptr))
    , m_api(std::exchange(other.m_api, ApiTable {}))
{
}

Library& Library::operator=(Library&& other) noexcept
{
    if (this != &other) {
        if ((m_handle != nullptr))
            ::dlclose(m_handle);
        m_handle = std::exchange(other.m_handle, nullptr);
        m_api    = std::exchange(other.m_api, ApiTable {});
    }
    return *this;
}

} // namespace opencl
