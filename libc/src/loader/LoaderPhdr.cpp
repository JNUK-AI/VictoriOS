#include "LoaderCore.hpp"

#include "victorios/elf/AuxVector.hpp"
#include "victorios/elf/PhdrWalkOps.hpp"
#include "victorios/libc/Runtime.hpp"

#include <link.h>
#include <stddef.h>
#include <stdint.h>

/// @brief Weak hook overridden by `LoaderDlopen.cpp` when dynamic loading is linked.
/// @param callback Type-erased `dl_iterate_phdr` callback pointer.
/// @param data Caller context pointer forwarded to `callback`.
/// @param outResult Output integer receiving the callback result when active.
/// @return `1` when dynamic loader handled traversal, or `0` when inactive.
/// @satisfies VICTORIOS-CXXABI-003-06
extern "C" __attribute__((weak)) int __victorios_loader_iterate_dynamic_phdrs(
    int (*callback)(void* info, size_t size, void* data), void* data, int* outResult) noexcept
{
    (void)callback;
    (void)data;
    (void)outResult;
    return 0;
}

namespace {

/// @brief Monotonic count of objects loaded since process startup.
uint64_t g_objectAdds = 0ULL;

/// @brief Monotonic count of objects unloaded since process startup.
uint64_t g_objectSubs = 0ULL;

/// @brief Callback signature accepted by `dl_iterate_phdr`.
using PhdrCallback = int (*)(struct dl_phdr_info* info, size_t size, void* data);

/// @brief Traverse the main static `PIE` executable headers from auxiliary vector entries.
/// @param callback Visitor callback invoked for the main executable.
/// @param data Caller context pointer forwarded to `callback`.
/// @return Callback return value, or zero when auxiliary headers are absent or invalid.
/// @satisfies VICTORIOS-CXXABI-003-06
int iterateStaticPhdrs(PhdrCallback callback, void* data) noexcept
{
    const victorios::libc::StartupStackInfo& startup = victorios::libc::detail::startupInfo();
    uint64_t phdrAddr                                = 0ULL;
    uint64_t phentSize                               = 0ULL;
    uint64_t phnum                                   = 0ULL;
    if (!startup.findAuxv(victorios::elf::kAtPhdr, phdrAddr) || !startup.findAuxv(victorios::elf::kAtPhent, phentSize)
        || !startup.findAuxv(victorios::elf::kAtPhnum, phnum)) {
        return 0;
    }
    if (!victorios::elf::isValidPhdrTable(phdrAddr, phentSize, phnum)) {
        return 0;
    }
    const auto* rawPhdrs
        = __builtin_bit_cast(const victorios::elf::Elf64ProgramHeader*, static_cast<uintptr_t>(phdrAddr));
    uint64_t loadBias = 0ULL;
    if (!victorios::elf::computeStaticPieLoadBias(phdrAddr, rawPhdrs, static_cast<uint16_t>(phnum), loadBias)) {
        return 0;
    }
    struct dl_phdr_info info {};
    info.dlpi_addr      = loadBias;
    info.dlpi_name      = "";
    info.dlpi_phdr      = __builtin_bit_cast(const Elf64_Phdr*, static_cast<uintptr_t>(phdrAddr));
    info.dlpi_phnum     = static_cast<Elf64_Half>(phnum);
    info.dlpi_adds      = 1ULL;
    info.dlpi_subs      = 0ULL;
    info.dlpi_tls_modid = 0U;
    info.dlpi_tls_data  = nullptr;
    return callback(&info, sizeof(info), data);
}

} // namespace

namespace victorios::libc::loader {

/// @brief Access the monotonic loaded-object addition counter.
uint64_t& objectAddsCounter() noexcept
{
    return g_objectAdds;
}

/// @brief Access the monotonic loaded-object removal counter.
uint64_t& objectSubsCounter() noexcept
{
    return g_objectSubs;
}

} // namespace victorios::libc::loader

/// @brief Traverse loaded object program headers for dynamic or static `PIE` binaries.
/// @satisfies VICTORIOS-CXXABI-003-06
extern "C" int dl_iterate_phdr(int (*callback)(struct dl_phdr_info* info, size_t size, void* data), void* data)
{
    if (callback == nullptr) {
        return 0;
    }
    using RawCallback = int (*)(void*, size_t, void*);
    int dynResult     = 0;
    if (__victorios_loader_iterate_dynamic_phdrs(__builtin_bit_cast(RawCallback, callback), data, &dynResult) != 0) {
        return dynResult;
    }
    return iterateStaticPhdrs(callback, data);
}
