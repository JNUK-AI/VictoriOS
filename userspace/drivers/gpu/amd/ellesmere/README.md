# `AMD` Ellesmere (`gpu/amd/ellesmere`)

Freestanding Ring-3 C++23 driver for the host `AMD` Ellesmere RX 480 `GPU` (`1002:67df` at `01:00.0`).

## Build and Verify

Configure with `-DBUILD_TESTING=ON` and `-DVICTORIOS_DRIVERS_BUILD_TESTS=ON`, then build and run `ellesmere_tests`.

Run local formal checks in `verification/smt/`, `verification/tla/`, and `verification/bmc/`.

## Reference Specifications

- [AMD Graphics Core Next 3 Instruction Set Architecture Reference Guide](https://www.amd.com/system/files/TechDocs/gcn3-instruction-set-architecture.pdf)
- [AMD GPU Architecture Documentation Hub](https://gpuopen.com/gpu-architecture-documentation/)
- [X.Org AMD Register Documentation Archive](https://www.x.org/docs/AMD/)
- [Khronos OpenCL 1.2 Specification](https://registry.khronos.org/OpenCL/specs/opencl-1.2.pdf)
