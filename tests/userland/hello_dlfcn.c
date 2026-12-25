#include <dlfcn.h>
#include <stddef.h>
#include <unistd.h>

/// @brief Smoke test for the Phase 10 `dlfcn` API in a dynamically linked process.
/// @return Zero on success, or a nonzero step code when a check fails.
int main(void)
{
    void* mainHandle = dlopen(NULL, RTLD_NOW);
    if (mainHandle == NULL)
        return 1;
    if (dlsym(RTLD_DEFAULT, "write") == NULL)
        return 2;

    void* libcHandle = dlopen("libc.so", RTLD_NOW);
    if (libcHandle == NULL)
        return 3;
    void* strlenSym = dlsym(libcHandle, "strlen");
    if (strlenSym == NULL)
        return 4;
    size_t (*strlenFn)(const char*) = (size_t (*)(const char*))strlenSym;
    if (strlenFn("victorios") != 9U)
        return 5;

    void* plugin = dlopen("libhello.so", RTLD_NOW);
    if (plugin == NULL)
        return 6;
    int (*answerFn)(void) = (int (*)(void))dlsym(plugin, "dlfcn_answer");
    if (answerFn == NULL || answerFn() != 42)
        return 7;
    if (dlclose(plugin) != 0)
        return 8;

    void* pluginAgain = dlopen("libhello.so", RTLD_NOW);
    if (pluginAgain == NULL)
        return 9;
    if (dlclose(pluginAgain) != 0)
        return 10;

    void* libcAgain = dlopen("libc.so", RTLD_NOW);
    if (libcAgain == NULL)
        return 11;
    if (dlclose(libcAgain) != 0)
        return 12;
    if (dlclose(libcHandle) != 0)
        return 13;
    if (dlclose(mainHandle) != 0)
        return 14;

    if (dlsym(RTLD_DEFAULT, "no_such_symbol") != NULL)
        return 15;
    if (dlerror() == NULL)
        return 16;

    static const char message[] = "[VICTORIOS] dlfcn: OK\n";
    const ssize_t written       = write(1, message, sizeof(message) - 1U);
    return written == (ssize_t)(sizeof(message) - 1U) ? 0 : 17;
}
