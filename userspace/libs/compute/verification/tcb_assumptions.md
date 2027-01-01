# Trusted Computing Base (TCB) Assumptions — `compute`

This document records the hardware SIMD and thread-pool boundary files for `userspace/libs/compute`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.cpp` | `AVX2`, `FMA3`, and `F16C` intrinsic kernels for Zen 3 processors. |
| `userspace/libs/compute/kernels/amd/zen3/Zen3QuantKernels.cpp` | Zen 3 `AVX2` and `FMA3` quantised dot-product kernel routines. |
| `userspace/libs/compute/kernels/amd/zen3/Zen3GemmKernels.cpp` | Zen 3 register-blocked `Q8_0` GEMM and parallel `AVX2` kernels. |
| `userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.hpp` | Declarations for Zen 3 intrinsic kernel overrides. |
| `userspace/libs/compute/kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.cpp` | Zen 3 intrinsic kernels for Qwen3.5 operators. |
| `userspace/libs/compute/kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.hpp` | Declarations for Zen 3 Qwen3.5 intrinsic kernels. |
| `userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.cpp` | Baseline `SSE2` intrinsic kernels for `x86_64` processors. |
| `userspace/libs/compute/kernels/x86_64/generic/X8664QuantKernels.cpp` | Baseline `x86_64` `SSE2` quantised dot-product kernel routines. |
| `userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.hpp` | Declarations for baseline `x86_64` intrinsic kernels. |
| `userspace/libs/compute/kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.cpp` | Baseline `x86_64` Qwen3.5 intrinsic kernels. |
| `userspace/libs/compute/kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp` | Declarations for baseline `x86_64` Qwen3.5 intrinsic kernels. |
| `userspace/libs/compute/kernels/x86_64/generic/ThreadPool.cpp` | Hosted `C++23` worker thread-pool execution wrapper. |
| `userspace/libs/compute/kernels/x86_64/generic/ThreadPool.hpp` | Declarations for the hosted `C++23` worker thread pool. |
