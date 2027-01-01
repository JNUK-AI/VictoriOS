#include "victorios/net/DnssecResolver.hpp"
#include "victorios/net/NtsClient.hpp"
#include "victorios/net/WireGuardNoise.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 16U)) {
        return 0;
    }
    victorios::net::DnsRecordView rec {};
    rec.ownerName          = "www.example.com";
    rec.signerZone         = "example.com";
    rec.rrsetData          = data;
    rec.rrsetLen           = size;
    rec.encryptedTransport = (data[0] & 1U) != 0U;
    uint8_t zeroKey[32] {};
    victorios::net::DnsDelegation del {};
    del.childZone = "example.com";
    if (!rec.encryptedTransport) {
        assert(!victorios::net::resolveDoTDoh(rec, zeroKey, del, 1ULL));
    }

    victorios::net::WgHandshake hs {};
    const uint64_t ctr = static_cast<uint64_t>(data[1]);
    (void)hs.acceptReplayCounter(ctr);
    assert(!hs.acceptReplayCounter(ctr));

    victorios::net::NtsCookieJar jar;
    jar.lastEpoch = 100ULL;
    assert(!jar.isMonotonic(static_cast<uint64_t>(data[2] % 100U)));
    return 0;
}
