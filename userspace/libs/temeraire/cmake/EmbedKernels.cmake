# Embeds portable OpenCL C 1.2 tile kernels for userspace/libs/temeraire/.

if(NOT DEFINED INPUT_FILE OR NOT DEFINED OUTPUT_FILE)
    message(FATAL_ERROR "EmbedKernels.cmake requires -DINPUT_FILE=... and -DOUTPUT_FILE=...")
endif()

get_filename_component(OUTPUT_DIR "${OUTPUT_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${OUTPUT_DIR}")

file(READ "${INPUT_FILE}" CL_SOURCE)
string(FIND "${CL_SOURCE}" ")TEM_CL_EMBED\"" DELIM_POS)
if(NOT DELIM_POS EQUAL -1)
    message(FATAL_ERROR "OpenCL source contains reserved delimiter ')TEM_CL_EMBED\"'")
endif()

set(GENERATED "#pragma once

/// @brief Embedded portable OpenCL C 1.2 tile kernel source.
namespace temeraire::detail {

/// @brief Source literal from `kernels/generic/TemeraireTiles.cl`.
inline constexpr char kTemeraireTilesCl[] = R\"TEM_CL_EMBED(
${CL_SOURCE}
)TEM_CL_EMBED\";

} // namespace temeraire::detail
")

file(WRITE "${OUTPUT_FILE}" "${GENERATED}")
