# External freestanding Ring-3 C++23 userspace device drivers driven by lspci.log and Vanguard.
# Organised as <category>/<vendor>/<device>/ with local models/sysml/, verification/ proofs, and GTest suites.

option(VICTORIOS_DRIVERS_BUILD_TESTS "Build userspace driver GTest suites" ON)

# Register each driver leaf directory below:
add_subdirectory(smbus/intel/i801)
add_subdirectory(storage/intel/c610_ahci)
add_subdirectory(net/intel/i210)
add_subdirectory(usb/generic/xhci)
add_subdirectory(usb/generic/ehci)
add_subdirectory(audio/generic/hda)
add_subdirectory(gpu/amd/ellesmere)
add_subdirectory(gpu/nvidia/gk107gl)
add_subdirectory(ras/intel/xeon_iio_ras)
add_subdirectory(ras/intel/xeon_imc_edac)
add_subdirectory(ras/intel/xeon_pcu_ras)
