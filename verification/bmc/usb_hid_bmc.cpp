// @esbmc-extra-flags: --unwind 10
#include "victorios/hal/UsbHidBoot.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for `UsbHidBoot.hpp`.
/// @return Zero when every assertion holds.
int main()
{
    using namespace victorios::hal;

    const uint8_t descType = __VERIFIER_nondet_uchar();
    const uint8_t descIdx  = __VERIFIER_nondet_uchar();
    const UsbSetupPacket g = makeGetDescriptorPacket(descType, descIdx, 18U);
    VICTORIOS_VERIFY_ASSERT(g.bmRequestType == 0x80U);
    VICTORIOS_VERIFY_ASSERT(g.bRequest == 0x06U);
    VICTORIOS_VERIFY_ASSERT((g.wValue >> 8U) == descType);
    VICTORIOS_VERIFY_ASSERT((g.wValue & 0xFFU) == descIdx);

    const uint8_t symAddr  = __VERIFIER_nondet_uchar();
    const UsbSetupPacket a = makeSetAddressPacket(symAddr);
    VICTORIOS_VERIFY_ASSERT(a.bRequest == 0x05U);
    VICTORIOS_VERIFY_ASSERT(a.wValue <= 0x7FU);

    const uint8_t symIface = __VERIFIER_nondet_uchar();
    const bool symBoot     = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const UsbSetupPacket p = makeHidSetProtocolPacket(symIface, symBoot);
    VICTORIOS_VERIFY_ASSERT(p.bmRequestType == 0x21U);
    VICTORIOS_VERIFY_ASSERT(p.bRequest == 0x0BU);
    VICTORIOS_VERIFY_ASSERT(p.wValue == (symBoot ? 0U : 1U));

    const uint8_t symDur     = __VERIFIER_nondet_uchar();
    const UsbSetupPacket idl = makeHidSetIdlePacket(symIface, symDur);
    VICTORIOS_VERIFY_ASSERT(idl.bRequest == 0x0AU);
    VICTORIOS_VERIFY_ASSERT((idl.wValue >> 8U) == symDur);

    const uint8_t bad[9] = { 0U, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    UsbBootHidEndpoint kbd {};
    UsbBootHidEndpoint mouse {};
    VICTORIOS_VERIFY_ASSERT(!parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(bad, 9U), kbd, mouse));

    const uint8_t cfg[25] = {
        9U,
        0x02U,
        25U,
        0U,
        1U,
        1U,
        0U,
        0x80U,
        50U,
        9U,
        0x04U,
        0U,
        0U,
        1U,
        0x03U,
        0x01U,
        0x01U,
        0U,
        7U,
        0x05U,
        0x81U,
        0x03U,
        8U,
        0U,
        10U,
    };
    VICTORIOS_VERIFY_ASSERT(parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(cfg, 25U), kbd, mouse));
    VICTORIOS_VERIFY_ASSERT(kbd.valid == 1U);
    VICTORIOS_VERIFY_ASSERT(kbd.endpointAddr == 0x81U);

    InputEventQueue kbdQueue;
    kbdQueue.reset();
    UsbBootKeyboardTracker kbdTracker;
    kbdTracker.reset();
    const uint8_t pressRep[8] { 0x02U, 0U, 0x04U, 0U, 0U, 0U, 0U, 0U };
    VICTORIOS_VERIFY_ASSERT(kbdTracker.decodeReport(pressRep, 7U, 1ULL, kbdQueue) == 0U);
    VICTORIOS_VERIFY_ASSERT(kbdTracker.decodeReport(nullptr, 8U, 1ULL, kbdQueue) == 0U);

    char ascii[8] {};
    const size_t kbdEv = kbdTracker.decodeReport(pressRep, sizeof(pressRep), 2ULL, kbdQueue, ascii);
    VICTORIOS_VERIFY_ASSERT(kbdEv == 2U);
    VICTORIOS_VERIFY_ASSERT(ascii[0] == 'A');
    InputEvent out {};
    VICTORIOS_VERIFY_ASSERT(kbdQueue.tryPop(out));

    InputEventQueue mouseQueue;
    mouseQueue.reset();
    UsbBootMouseDecoder mouseDecoder;
    mouseDecoder.reset();
    const uint8_t mrep[4] { 0x01U, 0x05U, 0xFBU, 0x01U };
    VICTORIOS_VERIFY_ASSERT(mouseDecoder.decodeReport(mrep, 2U, 3ULL, mouseQueue) == 0U);
    const size_t mEv = mouseDecoder.decodeReport(mrep, sizeof(mrep), 4ULL, mouseQueue);
    VICTORIOS_VERIFY_ASSERT(mEv == 5U);
    VICTORIOS_VERIFY_ASSERT(mouseQueue.tryPop(out));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
