#include "../../libc/include/stdalign.h"
#include "../../libc/include/stdnoreturn.h"

#include <assert.h>
#include <stdint.h>

static_assert(__alignas_is_defined == 1, "stdalign.h must define __alignas_is_defined");
static_assert(__alignof_is_defined == 1, "stdalign.h must define __alignof_is_defined");
static_assert(sizeof(char16_t) == 2U, "char16_t must be 16 bits");
static_assert(sizeof(char32_t) == 4U, "char32_t must be 32 bits");

int main()
{
    assert(__alignas_is_defined == 1);
    assert(__alignof_is_defined == 1);
    assert(sizeof(char16_t) == 2U);
    assert(sizeof(char32_t) == 4U);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
