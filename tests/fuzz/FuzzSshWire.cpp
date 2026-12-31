#include "victorios/tls/SshTransportAuth.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 16U)) {
        return 0;
    }
    victorios::tls::SshKexState state {};
    uint8_t out[128] {};
    uint8_t tag[16] {};
    const size_t n = (size < sizeof(out)) ? size : sizeof(out);
    assert(!victorios::tls::sshChachaOpen(state, victorios::types::Span<const uint8_t>(data, n), tag, out));
    state.wipe();
    assert(!state.established);
    return 0;
}
