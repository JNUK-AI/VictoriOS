#ifndef _VICTORIOS_RESOLV_H
#define _VICTORIOS_RESOLV_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Expand a compressed `DNS` domain name per `RFC` 1035.
/// @param msg Start of the `DNS` message packet.
/// @param eomorig End-of-message pointer (one past the last valid byte).
/// @param comp_dn Pointer to the compressed domain name inside `msg`.
/// @param exp_dn Destination buffer for the expanded dotted name.
/// @param length Capacity of `exp_dn` in bytes.
/// @return Bytes consumed from `comp_dn`, or `-1` on error.
int dn_expand(
    const unsigned char* msg, const unsigned char* eomorig, const unsigned char* comp_dn, char* exp_dn, int length);

#ifdef __cplusplus
}
#endif

#endif
