#include <unistd.h>

/// @brief Minimal static-PIE smoke test for the Phase 10 runtime linker.
/// @return Zero on success, or nonzero when the write fails.
int main(void)
{
    static const char message[] = "[VICTORIOS] dynamic hello: OK\n";
    const ssize_t written       = write(1, message, sizeof(message) - 1U);
    return written == (ssize_t)(sizeof(message) - 1U) ? 0 : 1;
}
