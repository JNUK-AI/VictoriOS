#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Lightweight System V AMD64 auxiliary vector constants and record type.
namespace victorios::elf {

/// @brief Auxiliary vector sentinel marking the end of `auxv` entries (`AT_NULL`).
inline constexpr uint64_t kAtNull = 0ULL;

/// @brief Auxiliary vector entry holding the program header virtual address (`AT_PHDR`).
inline constexpr uint64_t kAtPhdr = 3ULL;

/// @brief Auxiliary vector entry holding one program header byte size (`AT_PHENT`).
inline constexpr uint64_t kAtPhent = 4ULL;

/// @brief Auxiliary vector entry holding total program header count (`AT_PHNUM`).
inline constexpr uint64_t kAtPhnum = 5ULL;

/// @brief Auxiliary vector entry holding the system page size (`AT_PAGESZ`).
inline constexpr uint64_t kAtPagesz = 6ULL;

/// @brief Auxiliary vector tag for the interpreter load bias (`AT_BASE`).
inline constexpr uint64_t kAtBase = 7ULL;

/// @brief Auxiliary vector entry holding the program entry address (`AT_ENTRY`).
inline constexpr uint64_t kAtEntry = 9ULL;

/// @brief Auxiliary vector entry flagging privileged `setuid` or `setgid` execution (`AT_SECURE`).
inline constexpr uint64_t kAtSecure = 23ULL;

/// @brief Auxiliary vector entry holding 16 random seed bytes (`AT_RANDOM`).
inline constexpr uint64_t kAtRandom = 25ULL;

/// @brief Single System V AMD64 auxiliary vector tag-value pair.
/// @satisfies VICTORIOS-ELF-001-02
struct AuxEntry {
    /// @brief Auxiliary vector tag identifier such as `kAtPagesz` or `kAtPhdr`.
    uint64_t type { 0ULL };
    /// @brief Associated scalar value or virtual pointer.
    uint64_t value { 0ULL };
};

} // namespace victorios::elf
