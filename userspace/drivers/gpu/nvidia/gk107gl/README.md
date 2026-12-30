# `NVIDIA` `GK107GL` `GRID` `K1` (`gpu/nvidia/gk107gl`)

Freestanding Ring-3 C++23 driver for the quad-`GPU` `NVIDIA` `GK107GL` `GRID` `K1` (`10de:0ff2` at `05:00.0` through `08:00.0`).

## Build and Verify

Configure with `-DBUILD_TESTING=ON` and `-DVICTORIOS_DRIVERS_BUILD_TESTS=ON`, then build and run `gk107gl_tests`.

Run local formal checks in `verification/smt/`, `verification/tla/`, and `verification/bmc/`.

## Reference Specifications

- [NVIDIA Open GPU Documentation](https://download.nvidia.com/open-gpu-doc/)
- [PCI Express Base Specification](https://pcisig.com/specifications)
- [Khronos OpenCL 1.2 Specification](https://registry.khronos.org/OpenCL/specs/opencl-1.2.pdf)
