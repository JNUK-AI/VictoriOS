#include "victorios/net/DnssecResolver.hpp"

#include <gtest/gtest.h>

namespace {

TEST(DnssecResolverTest, ValidatesChainAndRejectsPlaintextOrBogusRrsig)
{
    const uint8_t rootSeed[32] { 0x01U };
    const uint8_t zoneSeed[32] { 0x02U };
    uint8_t rootPub[32] {};
    uint8_t rootSk[64] {};
    uint8_t zonePub[32] {};
    uint8_t zoneSk[64] {};
    victorios::crypto::ed25519Keypair(rootSeed, rootPub, rootSk);
    victorios::crypto::ed25519Keypair(zoneSeed, zonePub, zoneSk);

    uint8_t chainSig[64] {};
    victorios::crypto::ed25519Sign(rootSk, victorios::types::Span<const uint8_t>(zonePub, 32U), chainSig);

    const uint8_t rrset[4] { 0x0AU, 0x00U, 0x02U, 0x0FU };
    victorios::net::DnsRecordView rec {};
    rec.rrsetData          = rrset;
    rec.rrsetLen           = sizeof(rrset);
    rec.sigExpiry          = 500ULL;
    rec.encryptedTransport = true;
    victorios::crypto::ed25519Sign(zoneSk, victorios::types::Span<const uint8_t>(rrset, sizeof(rrset)), rec.rrsig);

    EXPECT_TRUE(victorios::net::resolveDoTDoh(rec, rootPub, zonePub, chainSig, 100ULL));
    EXPECT_FALSE(victorios::net::validateRrsig(rec, zonePub, 600ULL));

    rec.encryptedTransport = false;
    EXPECT_FALSE(victorios::net::resolveDoTDoh(rec, rootPub, zonePub, chainSig, 100ULL));

    rec.encryptedTransport = true;
    rec.rrsig[0] ^= 0xFFU;
    EXPECT_FALSE(victorios::net::resolveDoTDoh(rec, rootPub, zonePub, chainSig, 100ULL));

    EXPECT_FALSE(victorios::net::verifyDnskeyChain(nullptr, zonePub, chainSig));
    EXPECT_FALSE(victorios::net::validateRrsig(rec, nullptr, 100ULL));
}

} // namespace
