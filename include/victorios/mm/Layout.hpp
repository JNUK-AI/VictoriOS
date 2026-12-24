#pragma once

#include <stdint.h>

/// @brief Lightweight Ring-3 user address space layout constants shared by kernel and libc.
namespace victorios::mm {

/// @brief Default virtual base address for Ring-3 user executable code.
inline constexpr uint64_t kUserCodeBase = 0x0000000000400000ULL;

/// @brief Default exclusive virtual stack top address for Ring-3 user threads.
inline constexpr uint64_t kUserStackTop = 0x00007FFFFFFFE000ULL;

/// @brief Exclusive upper canonical virtual address bound for Ring-3 user space.
inline constexpr uint64_t kUserCanonicalLimit = 0x0000800000000000ULL;

/// @brief Inclusive virtual base address reserved for Ring-3 anonymous `mmap` allocations.
inline constexpr uint64_t kUserMmapBase = 0x0000200000000000ULL;

/// @brief Exclusive virtual upper bound reserved for Ring-3 anonymous `mmap` allocations.
inline constexpr uint64_t kUserMmapLimit = 0x0000600000000000ULL;

/// @brief Inclusive virtual base address reserved for Ring-3 shared MemoryFrame mappings.
inline constexpr uint64_t kUserIpcBufferBase = 0x0000700000000000ULL;

/// @brief Exclusive upper bound reserved for Ring-3 shared MemoryFrame mappings.
inline constexpr uint64_t kUserIpcBufferLimit = 0x0000700010000000ULL;

/// @brief Fixed read-only virtual page exposing kernel `vDSO` clock state to Ring 3.
inline constexpr uint64_t kUserVdsoPageAddr = 0x000070000FFFF000ULL;

/// @brief Fixed link address of the runtime linker interpreter binary.
/// @note Kept below 2 GB so 32-bit absolute relocations stay in range.
inline constexpr uint64_t kLoaderInterpreterBase = 0x0000000010000000ULL;

} // namespace victorios::mm
