// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/net/NicShmRing.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::net::NicShmRingBuffer<4U, 16U> ring {};
    const uint32_t badLen = 17U + (__VERIFIER_nondet_uint() & 15U);
    assert(!victorios::net::validateSlotBounds(ring, badLen));

    const uint8_t frame[4] { 0xDEU, 0xADU, 0xBEU, 0xEFU };
    assert(!victorios::net::ringPushFrame(ring, nullptr, 4U));
    assert(!victorios::net::ringPushFrame(ring, frame, 0U));
    assert(!victorios::net::ringPushFrame(ring, frame, 17U));
    assert(victorios::net::ringPushFrame(ring, frame, 4U));

    uint8_t out[8] {};
    uint32_t outLen       = 0U;
    const uint32_t symCap = __VERIFIER_nondet_uint() & 7U;
    const bool popped     = victorios::net::ringPopFrame(ring, out, symCap, outLen);
    if (symCap == 0U) {
        assert(!popped && (outLen == 0U));
        assert(victorios::net::ringPopFrame(ring, out, sizeof(out), outLen));
        assert((outLen == 4U) && (out[0] == 0xDEU) && (out[3] == 0xEFU));
    } else if (symCap < 4U) {
        assert(!popped && (outLen == 0U));
    } else {
        assert(popped && (outLen == 4U) && (out[0] == 0xDEU) && (out[3] == 0xEFU));
    }
    assert(!victorios::net::ringPopFrame(ring, out, sizeof(out), outLen));

    // Symbolic out-of-range cursor or slot length must always fail closed.
    victorios::net::NicShmRingBuffer<4U, 16U> badPushRing {};
    badPushRing.head = 4U + (__VERIFIER_nondet_uint() & 15U);
    assert(!victorios::net::ringPushFrame(badPushRing, frame, 4U));

    victorios::net::NicShmRingBuffer<4U, 16U> badPopRing {};
    badPopRing.tail = 4U + (__VERIFIER_nondet_uint() & 15U);
    uint8_t badOut[8] {};
    uint32_t badOutLen = 0U;
    assert(!victorios::net::ringPopFrame(badPopRing, badOut, sizeof(badOut), badOutLen));

    victorios::net::NicShmRingBuffer<4U, 16U> badLenRing {};
    badLenRing.head             = 1U;
    badLenRing.tail             = 0U;
    badLenRing.slots[0U].length = 17U + (__VERIFIER_nondet_uint() & 31U);
    uint8_t badLenOut[8] {};
    uint32_t badLenOutLen = 0U;
    assert(!victorios::net::ringPopFrame(badLenRing, badLenOut, sizeof(badLenOut), badLenOutLen));
    assert(badLenOutLen == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
