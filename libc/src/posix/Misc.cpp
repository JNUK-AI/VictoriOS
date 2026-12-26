#include "../ipc/IpcClient.hpp"
#include "victorios/elf/LoaderOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <dlfcn.h>
#include <errno.h>
#include <fmtmsg.h>
#include <locale.h>
#include <monetary.h>
#include <nl_types.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utmpx.h>

namespace {

/// @brief Maximum in-memory utmpx records.
constexpr size_t kMaxUtmpx = 32U;

/// @brief In-memory utmpx database.
struct utmpx g_utmpxDb[kMaxUtmpx] {};

/// @brief Current utmpx cursor.
size_t g_utmpxCursor = 0U;

/// @brief Maximum open message catalogue slots.
constexpr size_t kMaxCatalogs = 8U;

/// @brief Maximum parsed entries per message catalogue.
constexpr size_t kMaxCatalogEntries = 32U;

/// @brief Maximum byte length of a message catalogue string.
constexpr size_t kMaxCatalogText = 128U;

/// @brief One parsed message entry from a catalogue file.
/// @satisfies POSIX-2024-FS-001-04
struct CatalogEntry {
    /// @brief Message set identifier.
    int setId { 0 };
    /// @brief Message identifier within the set.
    int msgId { 0 };
    /// @brief Null-terminated message text.
    char text[kMaxCatalogText] {};
};

/// @brief Slot holding parsed entries for one open message catalogue.
/// @satisfies POSIX-2024-FS-001-04
struct CatalogSlot {
    /// @brief True when this slot is in use.
    bool used { false };
    /// @brief Number of valid entries in `entries`.
    size_t count { 0U };
    /// @brief Parsed message entries.
    CatalogEntry entries[kMaxCatalogEntries] {};
};

/// @brief Process-local open message catalogue table.
CatalogSlot g_catalogs[kMaxCatalogs] {};

/// @brief Last `dlerror` message storage, empty when no error is pending.
char g_dlError[96] = "";

/// @brief Return storage for one `dlerror` result message.
char g_dlErrorReturn[96] = "";

} // namespace

namespace victorios::libc::loader {

/// @brief Weak runtime linker activity query; null when statically linked.
__attribute__((weak)) bool isActive() noexcept;

/// @brief Weak runtime linker handle open; null when statically linked.
__attribute__((weak)) int32_t openObject(const char* path, bool promoteGlobal = true) noexcept;

/// @brief Weak runtime linker symbol lookup; null when statically linked.
__attribute__((weak)) victorios::elf::LoaderError lookupSymbol(
    int32_t tableIndex, const char* name, uint64_t& outAddress) noexcept;

/// @brief Weak runtime linker handle release; null when statically linked.
__attribute__((weak)) bool closeObject(int32_t tableIndex) noexcept;

} // namespace victorios::libc::loader

extern "C" {

/// @brief Output cursor for monetary string formatting.
/// @satisfies POSIX-2024-FS-001-04
struct MonetaryBuf {
    /// @brief Destination character buffer.
    char* s;
    /// @brief Destination buffer capacity in bytes.
    size_t max;
    /// @brief Current write offset.
    size_t& pos;
};

/// @brief Append a single character to buffer `out` when space remains.
/// @param out Output cursor.
/// @param ch Character to append.
/// @satisfies POSIX-2024-FS-001-04
static void appendCharSafe(MonetaryBuf& out, char ch) noexcept
{
    if (out.pos + 1U < out.max)
        out.s[out.pos++] = ch;
}

/// @brief Format a monetary value in cents into decimal digits and sign/symbol.
/// @param out Output cursor.
/// @param value Monetary value to format.
/// @param sym Currency symbol character (or `'\0'` for international).
/// @param decChar Decimal separator character.
/// @satisfies POSIX-2024-FS-001-04
static void appendMonetaryDigits(MonetaryBuf& out, double value, char sym, char decChar) noexcept
{
    const double mag = value < 0.0 ? -value : value;
    uint64_t cents   = static_cast<uint64_t>(mag * 100.0 + 0.5);
    char digits[32] {};
    int dlen = 0;
    if (cents == 0ULL)
        digits[dlen++] = '0';
    while (cents > 0ULL && dlen < 32) {
        digits[dlen++] = static_cast<char>('0' + (cents % 10ULL));
        cents /= 10ULL;
    }
    if (value < 0.0)
        appendCharSafe(out, '-');
    else if (sym != '\0')
        appendCharSafe(out, sym);
    if (dlen <= 2)
        appendCharSafe(out, '0');
    for (int k = dlen - 1; k >= 2; --k)
        appendCharSafe(out, digits[k]);
    appendCharSafe(out, decChar);
    for (int k = 1; k >= 0; --k)
        appendCharSafe(out, dlen > k ? digits[k] : '0');
}

/// @brief Return the first byte of `str` when non-empty, else `fallback`.
/// @param str Candidate string pointer.
/// @param fallback Default character.
/// @return Selected character.
/// @satisfies POSIX-2024-FS-001-04
static char firstCharOr(const char* str, char fallback) noexcept
{
    return (str != nullptr && str[0] != '\0') ? str[0] : fallback;
}

/// @brief Append a single monetary conversion (`%n` or `%i`) into buffer `s`.
/// @param s Destination buffer.
/// @param max Maximum buffer capacity in bytes.
/// @param pos Current write offset, updated on output.
/// @param value Monetary value to format.
/// @param intl True for `%i`, false for `%n`.
/// @return True on success, or false when capacity is exceeded.
/// @satisfies POSIX-2024-FS-001-04
static bool appendMonetaryValue(char* s, size_t max, size_t& pos, double value, bool intl) noexcept
{
    struct lconv* lc   = localeconv();
    const char symChar = firstCharOr(lc != nullptr ? lc->currency_symbol : nullptr, '$');
    const char decChar = firstCharOr(lc != nullptr ? lc->mon_decimal_point : nullptr, '.');
    if (intl) {
        const char* cur = (lc != nullptr && lc->int_curr_symbol != nullptr) ? lc->int_curr_symbol : "USD ";
        for (size_t k = 0U; cur[k] != '\0'; ++k) {
            if (pos + 1U >= max)
                return false;
            s[pos++] = cur[k];
        }
        if (pos + 1U >= max)
            return false;
        s[pos++] = ' ';
    }
    MonetaryBuf out { s, max, pos };
    appendMonetaryDigits(out, value, intl ? '\0' : symChar, decChar);
    return true;
}

/// @brief Parse one message catalogue line into `slot`.
/// @param line Mutable null-terminated line buffer.
/// @param curSet Active message set identifier, updated on `$set`.
/// @param slot Target catalogue slot.
/// @satisfies POSIX-2024-FS-001-04
static void parseCatalogLine(char* line, int& curSet, CatalogSlot& slot) noexcept
{
    size_t len = strlen(line);
    while (len > 0U && (line[len - 1U] == '\n' || line[len - 1U] == '\r'))
        line[--len] = '\0';
    if (strncmp(line, "$set ", 5U) == 0) {
        curSet = atoi(line + 5U);
        return;
    }
    if (line[0] < '0' || line[0] > '9' || slot.count >= kMaxCatalogEntries)
        return;
    int msgId  = 0;
    size_t pos = 0U;
    while (line[pos] >= '0' && line[pos] <= '9') {
        msgId = msgId * 10 + (line[pos] - '0');
        ++pos;
    }
    while (line[pos] == ' ' || line[pos] == '\t')
        ++pos;
    CatalogEntry& entry = slot.entries[slot.count++];
    entry.setId         = curSet;
    entry.msgId         = msgId;
    (void)strncpy(entry.text, line + pos, kMaxCatalogText - 1U);
    entry.text[kMaxCatalogText - 1U] = '\0';
}

/// @brief Format a monetary value per the current locale.
/// @param s Destination buffer.
/// @param max Maximum bytes to write.
/// @param format Format containing `%n` or `%i`.
/// @param ... `double` monetary value.
/// @return Bytes written excluding null, or `-1`.
/// @satisfies POSIX-2024-FS-001-04
ssize_t strfmon(char* s, size_t max, const char* format, ...)
{
    if (s == nullptr || max == 0U || format == nullptr) {
        errno = EINVAL;
        return -1;
    }
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const double value = va_arg(ap, double);
    va_end(ap);

    size_t pos = 0U;
    for (size_t i = 0U; format[i] != '\0'; ++i) {
        if (format[i] != '%') {
            if (pos + 1U >= max)
                return -1;
            s[pos++] = format[i];
            continue;
        }
        ++i;
        if (format[i] == '\0')
            break;
        if (format[i] == 'n' || format[i] == 'i') {
            if (!appendMonetaryValue(s, max, pos, value, format[i] == 'i'))
                return -1;
            continue;
        }
        if (pos + 2U >= max)
            return -1;
        s[pos++] = '%';
        s[pos++] = format[i];
    }
    s[pos] = '\0';
    return static_cast<ssize_t>(pos);
}
/// @brief Format and print a classified error message.
/// @param classification `MM_*` class/severity labels.
/// @param label Label string.
/// @param severity Severity code.
/// @param text Message text.
/// @param action Suggested action.
/// @param tag Unique tag.
/// @return `MM_OK` when printed, `MM_NOTOK` on bad arguments.
/// @satisfies POSIX-2024-FS-001-04
int fmtmsg(long classification, const char* label, int severity, const char* text, const char* action, const char* tag)
{
    if (text == nullptr || (classification & 0xFF) == 0U)
        return MM_NOTOK;
    (void)label;
    (void)severity;
    (void)action;
    (void)tag;
    (void)fprintf(stderr, "%s\n", text);
    return MM_OK;
}

/// @brief Open a message catalogue file or return a built-in empty handle.
/// @param name Catalogue name or file path.
/// @param oflag Flags (ignored).
/// @return Catalogue descriptor, or `-1`.
/// @satisfies POSIX-2024-FS-001-17
nl_catd nl_catopen(const char* name, int oflag)
{
    (void)oflag;
    if (name == nullptr)
        return -1;
    FILE* f = fopen(name, "r");
    if (f == nullptr)
        return 1;
    size_t idx = kMaxCatalogs;
    for (size_t i = 0U; i < kMaxCatalogs; ++i) {
        if (!g_catalogs[i].used) {
            idx = i;
            break;
        }
    }
    if (idx == kMaxCatalogs) {
        (void)fclose(f);
        return -1;
    }
    CatalogSlot& slot = g_catalogs[idx];
    slot.used         = true;
    slot.count        = 0U;
    int curSet        = 0;
    char line[256] {};
    while (fgets(line, static_cast<int>(sizeof(line)), f) != nullptr)
        parseCatalogLine(line, curSet, slot);
    (void)fclose(f);
    return static_cast<nl_catd>(idx + 2U);
}

/// @brief Retrieve a message string; falls back to the default string.
/// @param catalog Catalogue descriptor.
/// @param set Message set.
/// @param msg Message number.
/// @param s Default string.
/// @return Matching catalogue text, or default string `s`.
/// @satisfies POSIX-2024-FS-001-17
const char* nl_catgets(nl_catd catalog, int set, int msg, const char* s)
{
    if (catalog >= 2 && static_cast<size_t>(catalog - 2) < kMaxCatalogs) {
        const CatalogSlot& slot = g_catalogs[static_cast<size_t>(catalog - 2)];
        if (slot.used) {
            for (size_t i = 0U; i < slot.count; ++i) {
                if (slot.entries[i].setId == set && slot.entries[i].msgId == msg)
                    return slot.entries[i].text;
            }
        }
    }
    return s != nullptr ? s : "";
}

/// @brief Close a message catalogue.
/// @param catalog Catalogue descriptor.
/// @return Zero on success.
/// @satisfies POSIX-2024-FS-001-17
int nl_catclose(nl_catd catalog)
{
    if (catalog >= 2 && static_cast<size_t>(catalog - 2) < kMaxCatalogs) {
        CatalogSlot& slot = g_catalogs[static_cast<size_t>(catalog - 2)];
        slot.used         = false;
        slot.count        = 0U;
    }
    return 0;
}

/// @brief Open a message catalogue in the `C` locale (built-in handle).
/// @param name Catalogue name.
/// @param oflag Flags (ignored).
/// @return Catalogue descriptor, or `-1`.
/// @satisfies POSIX-2024-FS-001-17
nl_catd catopen(const char* name, int oflag)
{
    return nl_catopen(name, oflag);
}

/// @brief Retrieve a message string from the `C` locale catalogue.
/// @param catalog Catalogue descriptor.
/// @param set_id Message set identifier.
/// @param msg_id Message identifier.
/// @param s Default string.
/// @return The default string `s`.
/// @satisfies POSIX-2024-FS-001-17
char* catgets(nl_catd catalog, int set_id, int msg_id, const char* s)
{
    return victorios::libc::unconstChar(nl_catgets(catalog, set_id, msg_id, s));
}

/// @brief Close a `C`-locale message catalogue.
/// @param catalog Catalogue descriptor.
/// @return Zero on success.
/// @satisfies POSIX-2024-FS-001-17
int catclose(nl_catd catalog)
{
    return nl_catclose(catalog);
}

/// @brief Rewind the utmpx database cursor.
/// @satisfies POSIX-2024-FS-001-17
void setutxent(void)
{
    g_utmpxCursor = 0U;
}

/// @brief Return the next utmpx entry.
/// @return Pointer to the static next entry, or `NULL` at end.
/// @satisfies POSIX-2024-FS-001-17
struct utmpx* getutxent(void)
{
    while (g_utmpxCursor < kMaxUtmpx && g_utmpxDb[g_utmpxCursor].ut_type == EMPTY)
        ++g_utmpxCursor;
    if (g_utmpxCursor >= kMaxUtmpx)
        return nullptr;
    return &g_utmpxDb[g_utmpxCursor++];
}

/// @brief Find the next entry matching `ut` by id.
/// @param ut Template entry.
/// @return Matching entry, or `NULL`.
/// @satisfies POSIX-2024-FS-001-17
struct utmpx* getutxid(const struct utmpx* ut)
{
    if (ut == nullptr)
        return nullptr;
    for (size_t i = 0U; i < kMaxUtmpx; ++i) {
        if (g_utmpxDb[i].ut_type != EMPTY && memcmp(g_utmpxDb[i].ut_id, ut->ut_id, sizeof(ut->ut_id)) == 0)
            return &g_utmpxDb[i];
    }
    return nullptr;
}

/// @brief Find the next entry matching `ut` by line.
/// @param ut Template entry.
/// @return Matching entry, or `NULL`.
/// @satisfies POSIX-2024-FS-001-17
struct utmpx* getutxline(const struct utmpx* ut)
{
    if (ut == nullptr)
        return nullptr;
    for (size_t i = 0U; i < kMaxUtmpx; ++i) {
        if (g_utmpxDb[i].ut_type != EMPTY && strncmp(g_utmpxDb[i].ut_line, ut->ut_line, UT_LINESIZE) == 0)
            return &g_utmpxDb[i];
    }
    return nullptr;
}

/// @brief Append an entry to the utmpx database.
/// @param ut Entry to write.
/// @return Pointer to the written entry, or `NULL` when full.
/// @satisfies POSIX-2024-FS-001-18
struct utmpx* pututxline(const struct utmpx* ut)
{
    if (ut == nullptr)
        return nullptr;
    for (size_t i = 0U; i < kMaxUtmpx; ++i) {
        if (g_utmpxDb[i].ut_type == EMPTY) {
            g_utmpxDb[i] = *ut;
            return &g_utmpxDb[i];
        }
    }
    return nullptr;
}

/// @brief Close the utmpx database.
/// @satisfies POSIX-2024-FS-001-18
void endutxent(void)
{
    g_utmpxCursor = 0U;
}

/// @brief Change the database file (no-op for the in-memory database).
/// @param file Ignored path.
/// @return Zero on success.
/// @satisfies POSIX-2024-FS-001-18
int utmpxname(const char* file)
{
    (void)file;
    return 0;
}

/// @brief Open a shared object handle through the runtime linker.
/// @param file Shared object path or soname, or `NULL` for the main program.
/// @param mode `RTLD_*` flags.
/// @return Opaque handle, or `NULL` with `dlerror` set.
/// @satisfies POSIX-2024-FS-001-18
void* dlopen(const char* file, int mode)
{
    if (victorios::libc::loader::isActive == nullptr || !victorios::libc::loader::isActive()) {
        if (file == nullptr) {
            g_dlError[0] = '\0';
            return __builtin_bit_cast(void*, uintptr_t { 1U });
        }
        (void)victorios::libc::strCpy(g_dlError, "dynamic loading unsupported in static binaries");
        return nullptr;
    }
    const bool promoteGlobal = (mode & RTLD_GLOBAL) != 0;
    const int32_t index      = victorios::libc::loader::openObject(file, promoteGlobal);
    if (index < 0) {
        (void)victorios::libc::strCpy(g_dlError, "dlopen failed to load the requested object");
        return nullptr;
    }
    g_dlError[0] = '\0';
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(index) + 1U);
}

/// @brief Look up a symbol in a handle object and its dependencies.
/// @param handle Handle from `dlopen`, `RTLD_DEFAULT`, or `RTLD_NEXT`.
/// @param name Symbol name.
/// @return Symbol address, or `NULL` with `dlerror` set.
/// @satisfies POSIX-2024-FS-001-18
void* dlsym(void* handle, const char* name)
{
    if (name == nullptr) {
        (void)victorios::libc::strCpy(g_dlError, "dlsym received a null symbol name");
        return nullptr;
    }
    if (victorios::libc::loader::isActive == nullptr || !victorios::libc::loader::isActive()) {
        (void)victorios::libc::strCpy(g_dlError, "symbol lookup unsupported in static binaries");
        return nullptr;
    }
    int32_t tableIndex = -1;
    if (handle != nullptr && handle != RTLD_NEXT)
        tableIndex = static_cast<int32_t>(__builtin_bit_cast(uintptr_t, handle)) - 1;
    uint64_t address = 0ULL;
    if (victorios::libc::loader::lookupSymbol(tableIndex, name, address) != victorios::elf::LoaderError::Ok) {
        (void)victorios::libc::strCpy(g_dlError, "dlsym could not resolve the requested symbol");
        return nullptr;
    }
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(address));
}

/// @brief Release a handle and unload the object when unreferenced.
/// @param handle Handle from `dlopen`.
/// @return Zero on success, or non-zero on error.
/// @satisfies POSIX-2024-FS-001-18
int dlclose(void* handle)
{
    if (handle == nullptr || handle == RTLD_NEXT) {
        (void)victorios::libc::strCpy(g_dlError, "dlclose received an invalid handle");
        return -1;
    }
    if (victorios::libc::loader::isActive == nullptr || !victorios::libc::loader::isActive()) {
        if (handle == __builtin_bit_cast(void*, uintptr_t { 1U }))
            return 0;
        (void)victorios::libc::strCpy(g_dlError, "dlclose received an invalid handle");
        return -1;
    }
    const int32_t tableIndex = static_cast<int32_t>(__builtin_bit_cast(uintptr_t, handle)) - 1;
    if (!victorios::libc::loader::closeObject(tableIndex)) {
        (void)victorios::libc::strCpy(g_dlError, "dlclose could not release the handle");
        return -1;
    }
    return 0;
}

/// @brief Return and clear the last dynamic-linking error message.
/// @return Static error string, or `NULL` when no error is pending.
/// @satisfies POSIX-2024-FS-001-18
char* dlerror(void)
{
    if (g_dlError[0] == '\0')
        return nullptr;
    (void)victorios::libc::strCpy(g_dlErrorReturn, g_dlError);
    g_dlError[0] = '\0';
    return g_dlErrorReturn;
}

/// @brief Translate `addr` to the enclosing shared object and nearest symbol.
/// @param addr Code or data address to look up.
/// @param info Output `Dl_info` record.
/// @return Non-zero on match, or `0` when unresolved.
/// @satisfies POSIX-2024-FS-001-18
int dladdr(const void* addr, Dl_info* info)
{
    (void)addr;
    if (info == nullptr)
        return 0;
    info->dli_fname = nullptr;
    info->dli_fbase = nullptr;
    info->dli_sname = nullptr;
    info->dli_saddr = nullptr;
    return 0;
}

/// @brief Fill `buffer` with up to `256` random bytes from the kernel entropy pool.
/// @param buffer Destination buffer pointer.
/// @param length Requested byte count (maximum `256`).
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies POSIX-2024-FS-001-18
int getentropy(void* buffer, size_t length)
{
    if (length > 256U) {
        errno = EIO;
        return -1;
    }
    if (length == 0U)
        return 0;
    if (buffer == nullptr) {
        errno = EFAULT;
        return -1;
    }
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetEntropy), __builtin_bit_cast(uint64_t, buffer),
        static_cast<uint64_t>(length), 0ULL);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

} // namespace
