#ifndef _VICTORIOS_ICONV_H
#define _VICTORIOS_ICONV_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Opaque conversion descriptor.
typedef void* iconv_t;

/// @brief Open a conversion descriptor from `tocode` to `fromcode`.
/// @param tocode Destination codeset name (for example `UTF-8`).
/// @param fromcode Source codeset name.
/// @return Conversion descriptor, or `(iconv_t)-1` on unsupported pairs.
iconv_t iconv_open(const char* tocode, const char* fromcode);

/// @brief Convert bytes through a descriptor.
/// @param cd Conversion descriptor from `iconv_open`.
/// @param inbuf Pointer to input buffer pointer (advanced past consumed bytes).
/// @param inbytesleft Pointer to remaining input bytes (decremented).
/// @param outbuf Pointer to output buffer pointer (advanced past written bytes).
/// @param outbytesleft Pointer to remaining output bytes (decremented).
/// @return Count of non-reversible conversions, or `(size_t)-1` on error.
size_t iconv(iconv_t cd, char** inbuf, size_t* inbytesleft, char** outbuf,
    size_t* outbytesleft);

/// @brief Close a conversion descriptor.
/// @param cd Conversion descriptor.
/// @return Zero on success, or `-1`.
int iconv_close(iconv_t cd);

#ifdef __cplusplus
}
#endif

#endif
