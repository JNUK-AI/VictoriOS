#include "victorios/net/DnssecResolver.hpp"

#include <gtest/gtest.h>

#include <cstring>

namespace {

TEST(DnssecResolverTest, ValidatesBoundChainBailiwickAndSignedMetadata)
{
    const uint8_t rootSeed[32] { 0x01U };
    const uint8_t zoneSeed[32] { 0x02U };
    uint8_t rootPub[32] {};
    uint8_t rootSk[64] {};
    uint8_t zonePub[32] {};
    uint8_t zoneSk[64] {};
    victorios::crypto::ed25519Keypair(rootSeed, rootPub, rootSk);
    victorios::crypto::ed25519Keypair(zoneSeed, zonePub, zoneSk);

    victorios::net::DnsDelegation del {};
    del.childZone = "example.com";
    del.keyFlags  = 0x0101U;
    del.inception = 50ULL;
    del.expiry    = 500ULL;
    std::memcpy(del.childKey, zonePub, 32U);
    uint8_t delPayload[128] {};
    size_t delLen = 0U;
    ASSERT_TRUE(del.buildSignedPayload(delPayload, delLen));
    victorios::crypto::ed25519Sign(rootSk, victorios::types::Span<const uint8_t>(delPayload, delLen), del.chainSig);

    const uint8_t rrset[4] { 0x0AU, 0x00U, 0x02U, 0x0FU };
    victorios::net::DnsRecordView rec {};
    rec.ownerName          = "www.example.com";
    rec.signerZone         = "example.com";
    rec.rrType             = 1U;
    rec.rrsetData          = rrset;
    rec.rrsetLen           = sizeof(rrset);
    rec.sigInception       = 50ULL;
    rec.sigExpiry          = 500ULL;
    rec.encryptedTransport = true;
    uint8_t rrPayload[768] {};
    size_t rrLen = 0U;
    ASSERT_TRUE(rec.buildSignedPayload(rrPayload, rrLen));
    victorios::crypto::ed25519Sign(zoneSk, victorios::types::Span<const uint8_t>(rrPayload, rrLen), rec.rrsig);

    EXPECT_TRUE(victorios::net::resolveDoTDoh(rec, rootPub, del, 100ULL));
    EXPECT_FALSE(victorios::net::validateRrsig(rec, zonePub, 600ULL));
    EXPECT_FALSE(victorios::net::validateRrsig(rec, zonePub, 40ULL));

    // Extending sigExpiry without re-signing must fail verification.
    victorios::net::DnsRecordView forgedExpiry = rec;
    forgedExpiry.sigExpiry                     = UINT64_MAX;
    EXPECT_FALSE(victorios::net::validateRrsig(forgedExpiry, zonePub, 600ULL));

    // Out-of-bailiwick owner must fail even with valid delegation.
    victorios::net::DnsRecordView crossZone = rec;
    crossZone.ownerName                     = "bank.org";
    EXPECT_FALSE(victorios::net::resolveDoTDoh(crossZone, rootPub, del, 100ULL));

    // Non-Zone-Key flag must fail delegation check.
    victorios::net::DnsDelegation badFlags = del;
    badFlags.keyFlags                      = 0x0001U;
    EXPECT_FALSE(victorios::net::verifyDnskeyChain(rootPub, badFlags, 100ULL));

    rec.encryptedTransport = false;
    EXPECT_FALSE(victorios::net::resolveDoTDoh(rec, rootPub, del, 100ULL));
    EXPECT_FALSE(victorios::net::verifyDnskeyChain(nullptr, del, 100ULL));
}

} // namespace
