#ifndef _VICTORIOS_LINK_H
#define _VICTORIOS_LINK_H

#include <elf.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Expand an `ELF` type suffix to its 64-bit structure name.
#define ElfW(type) Elf64_##type

/// @brief Shared-object program-header metadata passed to `dl_iterate_phdr` callbacks.
/// @satisfies VICTORIOS-CXXABI-003-04
struct dl_phdr_info {
    /// @brief Runtime load bias added to link-time virtual addresses.
    ElfW(Addr) dlpi_addr;
    /// @brief Null-terminated shared-object name, empty for the main executable.
    const char* dlpi_name;
    /// @brief Pointer to the object program-header table.
    const ElfW(Phdr) * dlpi_phdr;
    /// @brief Number of program-header entries in `dlpi_phdr`.
    ElfW(Half) dlpi_phnum;
    /// @brief Monotonic count of loaded objects added since process start.
    unsigned long long dlpi_adds;
    /// @brief Monotonic count of loaded objects removed since process start.
    unsigned long long dlpi_subs;
    /// @brief Thread-local storage module identifier, or zero.
    size_t dlpi_tls_modid;
    /// @brief Calling-thread `TLS` block pointer for this object, or `NULL`.
    void* dlpi_tls_data;
};

/// @brief Visit every loaded object program-header table until completion or non-zero return.
/// @satisfies VICTORIOS-CXXABI-003-04
/// @param callback Visitor invoked with object metadata, record size, and `data`.
/// @param data Caller context pointer forwarded to `callback`.
/// @return First non-zero return code from `callback`, or zero.
int dl_iterate_phdr(int (*callback)(struct dl_phdr_info* info, size_t size, void* data), void* data);

#ifdef __cplusplus
}
#endif

#endif
