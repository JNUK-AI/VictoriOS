# Trusted Computing Base (TCB) Assumptions — `opencl`

This document records the dynamic loader, OpenCL C API wrapper, and GPU device kernel boundary files for `userspace/libs/opencl`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/libs/opencl/src/Loader.cpp` | Dynamic `dlopen` and `dlsym` loader for the host OpenCL ICD library. |
| `userspace/libs/opencl/src/Kernels.cpp` | Embedded OpenCL kernel source registration and build dispatch. |
| `userspace/libs/opencl/src/OpenCLBackend.cpp` | OpenCL device context, command queue, and buffer lifecycle wrappers. |
| `userspace/libs/opencl/src/OpenCLBackendTransfer.cpp` | OpenCL pinned staging buffer transfer and event release wrappers. |
| `userspace/libs/opencl/src/OpenCLBackendAttention.cpp` | OpenCL API dispatch wrappers for attention kernels. |
| `userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp` | OpenCL API dispatch wrappers for batched attention kernels. |
| `userspace/libs/opencl/src/OpenCLBackendKernels.cpp` | OpenCL program compilation and kernel handle cache wrappers. |
| `userspace/libs/opencl/src/OpenCLBackendMatMul.cpp` | OpenCL API dispatch wrappers for matrix multiplication kernels. |
| `userspace/libs/opencl/src/OpenCLBackendMoe.cpp` | OpenCL API dispatch wrappers for sparse MoE kernels. |
| `userspace/libs/opencl/src/OpenCLBackendOps.cpp` | OpenCL API dispatch wrappers for elementwise and norm kernels. |
| `userspace/libs/opencl/src/OpenCLBackendNormRope.cpp` | OpenCL API dispatch wrappers for `RMSNorm`, `RoPE`, and activation kernels. |
| `userspace/libs/opencl/src/OpenCLBackendQwen35.cpp` | OpenCL API dispatch wrappers for Qwen3.5 kernels. |
| `userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl` | GPU OpenCL C kernel source for AMD `gfx1200` hardware. |
| `userspace/libs/opencl/kernels/generic/Common.cl` | Shared OpenCL C helper macros and math primitives for GPU execution. |
| `userspace/libs/opencl/kernels/generic/Core.cl` | Generic OpenCL C tensor operator kernels. |
| `userspace/libs/opencl/kernels/generic/Quant.cl` | Generic OpenCL C quantised matvec kernels. |
| `userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl` | Generic OpenCL C Qwen3.5 hybrid operator kernels. |
