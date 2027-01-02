#include "MockOpenClRuntime.hpp"

extern "C" {

opencl::ClInt clGetPlatformIDs(opencl::ClUInt n, opencl::ClPlatformId* p, opencl::ClUInt* r)
{
    return temeraire::test::mockGetPlatformIDs(n, p, r);
}

opencl::ClInt clGetPlatformInfo(
    opencl::ClPlatformId p, opencl::ClPlatformInfo i, std::size_t s, void* v, std::size_t* r)
{
    return temeraire::test::mockGetPlatformInfo(p, i, s, v, r);
}

opencl::ClInt clGetDeviceIDs(
    opencl::ClPlatformId p, opencl::ClDeviceType t, opencl::ClUInt n, opencl::ClDeviceId* d, opencl::ClUInt* r)
{
    return temeraire::test::mockGetDeviceIDs(p, t, n, d, r);
}

opencl::ClInt clGetDeviceInfo(opencl::ClDeviceId d, opencl::ClDeviceInfo i, std::size_t s, void* v, std::size_t* r)
{
    return temeraire::test::mockGetDeviceInfo(d, i, s, v, r);
}

opencl::ClContext clCreateContext(const opencl::ClContextProperties* pr, opencl::ClUInt n, const opencl::ClDeviceId* d,
    opencl::ContextNotifyFn cb, void* u, opencl::ClInt* err)
{
    return temeraire::test::mockCreateContext(pr, n, d, cb, u, err);
}

opencl::ClInt clReleaseContext(opencl::ClContext c)
{
    return temeraire::test::mockReleaseContext(c);
}

opencl::ClCommandQueue clCreateCommandQueue(
    opencl::ClContext c, opencl::ClDeviceId d, opencl::ClQueueProperties p, opencl::ClInt* err)
{
    return temeraire::test::mockCreateCommandQueue(c, d, p, err);
}

opencl::ClInt clReleaseCommandQueue(opencl::ClCommandQueue q)
{
    return temeraire::test::mockReleaseCommandQueue(q);
}

opencl::ClInt clFlush(opencl::ClCommandQueue q)
{
    return temeraire::test::mockFlush(q);
}

opencl::ClInt clFinish(opencl::ClCommandQueue q)
{
    return temeraire::test::mockFinish(q);
}

opencl::ClMem clCreateBuffer(opencl::ClContext c, opencl::ClMemFlags f, std::size_t s, void* h, opencl::ClInt* err)
{
    return temeraire::test::mockCreateBuffer(c, f, s, h, err);
}

opencl::ClInt clReleaseMemObject(opencl::ClMem m)
{
    return temeraire::test::mockReleaseMemObject(m);
}

opencl::ClInt clEnqueueReadBuffer(opencl::ClCommandQueue q, opencl::ClMem m, opencl::ClBool b, std::size_t o,
    std::size_t s, void* p, opencl::ClUInt n, const opencl::ClEvent* w, opencl::ClEvent* e)
{
    return temeraire::test::mockEnqueueReadBuffer(q, m, b, o, s, p, n, w, e);
}

opencl::ClInt clEnqueueWriteBuffer(opencl::ClCommandQueue q, opencl::ClMem m, opencl::ClBool b, std::size_t o,
    std::size_t s, const void* p, opencl::ClUInt n, const opencl::ClEvent* w, opencl::ClEvent* e)
{
    return temeraire::test::mockEnqueueWriteBuffer(q, m, b, o, s, p, n, w, e);
}

opencl::ClInt clEnqueueCopyBuffer(opencl::ClCommandQueue q, opencl::ClMem a, opencl::ClMem b, std::size_t ao,
    std::size_t bo, std::size_t s, opencl::ClUInt n, const opencl::ClEvent* w, opencl::ClEvent* e)
{
    return temeraire::test::mockEnqueueCopyBuffer(q, a, b, ao, bo, s, n, w, e);
}

void* clEnqueueMapBuffer(opencl::ClCommandQueue q, opencl::ClMem m, opencl::ClBool b, opencl::ClMapFlags f,
    std::size_t o, std::size_t s, opencl::ClUInt n, const opencl::ClEvent* w, opencl::ClEvent* e, opencl::ClInt* err)
{
    return temeraire::test::mockEnqueueMapBuffer(q, m, b, f, o, s, n, w, e, err);
}

opencl::ClInt clEnqueueUnmapMemObject(
    opencl::ClCommandQueue q, opencl::ClMem m, void* p, opencl::ClUInt n, const opencl::ClEvent* w, opencl::ClEvent* e)
{
    return temeraire::test::mockEnqueueUnmapMemObject(q, m, p, n, w, e);
}

opencl::ClProgram clCreateProgramWithSource(
    opencl::ClContext c, opencl::ClUInt n, const char** s, const std::size_t* l, opencl::ClInt* err)
{
    return temeraire::test::mockCreateProgramWithSource(c, n, s, l, err);
}

opencl::ClInt clBuildProgram(opencl::ClProgram p, opencl::ClUInt n, const opencl::ClDeviceId* d, const char* o,
    opencl::BuildProgramNotifyFn cb, void* u)
{
    return temeraire::test::mockBuildProgram(p, n, d, o, cb, u);
}

opencl::ClInt clGetProgramBuildInfo(
    opencl::ClProgram p, opencl::ClDeviceId d, opencl::ClProgramBuildInfo i, std::size_t s, void* v, std::size_t* r)
{
    return temeraire::test::mockGetProgramBuildInfo(p, d, i, s, v, r);
}

opencl::ClInt clReleaseProgram(opencl::ClProgram p)
{
    return temeraire::test::mockReleaseProgram(p);
}

opencl::ClKernel clCreateKernel(opencl::ClProgram p, const char* name, opencl::ClInt* err)
{
    return temeraire::test::mockCreateKernel(p, name, err);
}

opencl::ClInt clReleaseKernel(opencl::ClKernel k)
{
    return temeraire::test::mockReleaseKernel(k);
}

opencl::ClInt clSetKernelArg(opencl::ClKernel k, opencl::ClUInt idx, std::size_t s, const void* v)
{
    return temeraire::test::mockSetKernelArg(k, idx, s, v);
}

opencl::ClInt clEnqueueNDRangeKernel(opencl::ClCommandQueue q, opencl::ClKernel k, opencl::ClUInt wd,
    const std::size_t* go, const std::size_t* gs, const std::size_t* ls, opencl::ClUInt n, const opencl::ClEvent* w,
    opencl::ClEvent* e)
{
    return temeraire::test::mockEnqueueNDRangeKernel(q, k, wd, go, gs, ls, n, w, e);
}

opencl::ClInt clWaitForEvents(opencl::ClUInt n, const opencl::ClEvent* e)
{
    return temeraire::test::mockWaitForEvents(n, e);
}

opencl::ClInt clReleaseEvent(opencl::ClEvent e)
{
    return temeraire::test::mockReleaseEvent(e);
}

opencl::ClInt clEnqueueMarkerWithWaitList(
    opencl::ClCommandQueue q, opencl::ClUInt n, const opencl::ClEvent* w, opencl::ClEvent* e)
{
    return temeraire::test::mockEnqueueMarkerWithWaitList(q, n, w, e);
}

std::uint32_t temeraire_mock_opencl_dispatch_count()
{
    return temeraire::test::mockOpenClState().kernelDispatches;
}

std::size_t temeraire_mock_opencl_live_objects()
{
    return temeraire::test::mockOpenClState().liveObjects();
}

void temeraire_mock_opencl_reset()
{
    temeraire::test::mockOpenClState().reset();
}

} // extern "C"
