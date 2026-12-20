#ifndef _VICTORIOS_NETINET_IP_ICMP_H
#define _VICTORIOS_NETINET_IP_ICMP_H

#include <netinet/in.h>
#include <netinet/ip.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Minimum `ICMP` header byte length (`8`).
#define ICMP_MINLEN 8
/// @brief `ICMP` Echo Reply type (`0`).
#define ICMP_ECHOREPLY 0
/// @brief `ICMP` Destination Unreachable type (`3`).
#define ICMP_DEST_UNREACH 3
/// @brief `ICMP` Source Quench type (`4`).
#define ICMP_SOURCE_QUENCH 4
/// @brief `ICMP` Redirect type (`5`).
#define ICMP_REDIRECT 5
/// @brief `ICMP` Echo Request type (`8`).
#define ICMP_ECHO 8
/// @brief `ICMP` Time Exceeded type (`11`).
#define ICMP_TIME_EXCEEDED 11
/// @brief `ICMP` Parameter Problem type (`12`).
#define ICMP_PARAMETERPROB 12
/// @brief `ICMP` Timestamp Request type (`13`).
#define ICMP_TIMESTAMP 13
/// @brief `ICMP` Timestamp Reply type (`14`).
#define ICMP_TIMESTAMPREPLY 14
/// @brief `ICMP` Information Request type (`15`).
#define ICMP_INFO_REQUEST 15
/// @brief `ICMP` Information Reply type (`16`).
#define ICMP_INFO_REPLY 16
/// @brief `ICMP` Address Mask Request type (`17`).
#define ICMP_ADDRESS 17
/// @brief `ICMP` Address Mask Reply type (`18`).
#define ICMP_ADDRESSREPLY 18

/// @brief Linux-style `ICMP` message header.
struct icmphdr {
    /// @brief `ICMP` message type.
    uint8_t type;
    /// @brief `ICMP` subtype code.
    uint8_t code;
    /// @brief Ones-complement header and payload checksum.
    uint16_t checksum;
    /// @brief Type-specific union fields.
    union {
        /// @brief Echo request and reply identifier and sequence.
        struct {
            /// @brief Echo identifier.
            uint16_t id;
            /// @brief Echo sequence number.
            uint16_t sequence;
        } echo;
        /// @brief Gateway address for redirect messages.
        uint32_t gateway;
        /// @brief Path maximum transmission unit discovery fields.
        struct {
            /// @brief Unused padding.
            uint16_t __unused;
            /// @brief Next-hop maximum transmission unit.
            uint16_t mtu;
        } frag;
    } un;
};

/// @brief `BSD`-style `ICMP` header structure.
struct icmp {
    /// @brief `ICMP` message type.
    uint8_t icmp_type;
    /// @brief `ICMP` subtype code.
    uint8_t icmp_code;
    /// @brief Ones-complement checksum.
    uint16_t icmp_cksum;
    /// @brief Echo identifier and sequence fields.
    union {
        /// @brief Identifier and sequence pair.
        struct {
            /// @brief Echo identifier.
            uint16_t icd_id;
            /// @brief Echo sequence number.
            uint16_t icd_seq;
        } ih_idseq;
    } icmp_hun;
    /// @brief Payload data union following `ICMP` header.
    union {
        /// @brief Raw payload data bytes.
        uint8_t id_data[1];
        /// @brief Timestamp payload words.
        uint32_t id_ts[3];
    } icmp_dun;
};

/// @brief Echo identifier field alias.
#define icmp_id icmp_hun.ih_idseq.icd_id
/// @brief Echo sequence field alias.
#define icmp_seq icmp_hun.ih_idseq.icd_seq
/// @brief Payload byte array alias.
#define icmp_data icmp_dun.id_data

#ifdef __cplusplus
}
#endif

#endif
