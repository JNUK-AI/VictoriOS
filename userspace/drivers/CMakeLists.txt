# External freestanding Ring-3 C++23 userspace device drivers driven by lspci.log and Vanguard.
# Organised as <category>/<vendor>/<device>/ with local models/sysml/, verification/ proofs, and GTest suites.

option(VICTORIOS_DRIVERS_BUILD_TESTS "Build userspace driver GTest suites" ON)

# Register each driver leaf directory below:
# add_subdirectory(<category>/<vendor>/<device>)
