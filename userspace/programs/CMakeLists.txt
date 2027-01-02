cmake_minimum_required(VERSION 3.22)

# External hosted C++23 userspace programs (Herald, Bosun, vsh, and vtop).
add_subdirectory(herald)
add_subdirectory(bosun)
add_subdirectory(vsh)
add_subdirectory(vtop)
if(VICTORIOS_ENABLE_IRONDUKE)
    add_subdirectory(irondukectl)
endif()
