#include "../ipc/IpcClient.hpp"
#include "victorios/libc/IconvOps.hpp"

#include <errno.h>
#include <iconv.h>
#include <stddef.h>
#include <stdint.h>

namespace {

/// @brief Heap-free conversion descriptor: kind plus padding.
struct IconvHandle {
    /// @brief Conversion kind.
    victorios::libc::IconvKind kind { victorios::libc::IconvKind::Unsupported };
};

/// @brief Static pool size of conversion descriptors (no dynamic allocation).
constexpr size_t kMaxIconvHandles = 8U;
/// @brief Static pool of conversion descriptors.
IconvHandle g_iconvHandles[kMaxIconvHandles] { };

} // namespace

extern "C" {

/// @brief Open a conversion descriptor from `fromcode` to `tocode`.
/// @param tocode Destination codeset name.
/// @param fromcode Source codeset name.
/// @return Conversion descriptor, or `(iconv_t)-1` when unsupported.
iconv_t iconv_open(const char* tocode, const char* fromcode)
{
    const victorios::libc::IconvKind kind = victorios::libc::iconvPairKind(fromcode, tocode);
    if (kind == victorios::libc::IconvKind::Unsupported) {
        errno = EINVAL;
        return reinterpret_cast<iconv_t>(-1);
    }
    for (size_t i = 0U; i < kMaxIconvHandles; ++i) {
        if (g_iconvHandles[i].kind == victorios::libc::IconvKind::Unsupported) {
            g_iconvHandles[i].kind = kind;
            return reinterpret_cast<iconv_t>(&g_iconvHandles[i]);
        }
    }
    errno = EMFILE;
    return reinterpret_cast<iconv_t>(-1);
}

/// @brief Convert bytes through a descriptor.
/// @param cd Conversion descriptor from `iconv_open`.
/// @param inbuf Input buffer pointer (advanced).
/// @param inbytesleft Remaining input bytes (decremented).
/// @param outbuf Output buffer pointer (advanced).
/// @param outbytesleft Remaining output bytes (decremented).
/// @return Non-reversible conversion count (always zero here), or `(size_t)-1`.
size_t iconv(iconv_t cd, char** inbuf, size_t* inbytesleft, char** outbuf,
    size_t* outbytesleft)
{
    if (cd == reinterpret_cast<iconv_t>(-1) || inbuf == nullptr || *inbuf == nullptr
        || inbytesleft == nullptr || outbuf == nullptr || *outbuf == nullptr
        || outbytesleft == nullptr) {
        errno = EINVAL;
        return static_cast<size_t>(-1);
    }
    auto* h = static_cast<IconvHandle*>(cd);
    size_t produced = 0U;
    const int rc = victorios::libc::iconvConvert(h->kind,
        reinterpret_cast<const uint8_t*>(*inbuf), *inbytesleft,
        reinterpret_cast<uint8_t*>(*outbuf), *outbytesleft, produced);
    if (rc == 1) {
        errno = EILSEQ;
        return static_cast<size_t>(-1);
    }
    if (rc == 2) {
        errno = E2BIG;
        return static_cast<size_t>(-1);
    }
    const size_t consumed = *inbytesleft;
    *inbuf += consumed;
    *inbytesleft = 0U;
    *outbuf += produced;
    *outbytesleft -= produced;
    return 0U;
}

/// @brief Close a conversion descriptor.
/// @param cd Conversion descriptor.
/// @return Zero on success, or `-1`.
int iconv_close(iconv_t cd)
{
    if (cd == reinterpret_cast<iconv_t>(-1) || cd == nullptr) {
        errno = EBADF;
        return -1;
    }
    auto* h = static_cast<IconvHandle*>(cd);
    h->kind = victorios::libc::IconvKind::Unsupported;
    return 0;
}

} // namespace
