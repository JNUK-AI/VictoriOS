#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern int __cxa_thread_atexit_impl(void (*func)(void*), void* obj, void* dsoToken);

struct PhdrWalkState {
    int sawMain;
    int sawLibc;
    int sawPlugin;
    unsigned long long adds;
    unsigned long long subs;
};

static int visitPhdr(struct dl_phdr_info* info, size_t size, void* data)
{
    struct PhdrWalkState* st = (struct PhdrWalkState*)data;
    if (size < sizeof(*info) || info->dlpi_phdr == NULL || info->dlpi_phnum == 0U)
        return 1;
    st->adds = info->dlpi_adds;
    st->subs = info->dlpi_subs;
    if (info->dlpi_name[0] == '\0')
        st->sawMain = 1;
    else if (strstr(info->dlpi_name, "libc.so") != NULL)
        st->sawLibc = 1;
    else if (strstr(info->dlpi_name, "libhello.so") != NULL)
        st->sawPlugin = 1;
    return 0;
}

static int stopEarlyCb(struct dl_phdr_info* info, size_t size, void* data)
{
    (void)info;
    (void)size;
    (void)data;
    return 77;
}

static void recordPluginTlsDtor(void* raw)
{
    int* counter = (int*)raw;
    if (counter != NULL)
        ++(*counter);
}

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
    void* libcByPath = dlopen("/lib/libc.so", RTLD_NOW);
    if (libcByPath != libcHandle)
        return 26;
    if (dlclose(libcByPath) != 0)
        return 27;
    void* strlenSym = dlsym(libcHandle, "strlen");
    if (strlenSym == NULL)
        return 4;
    size_t (*strlenFn)(const char*) = (size_t (*)(const char*))strlenSym;
    if (strlenFn("victorios") != 9U)
        return 5;

    void* plugin = dlopen("/usr/libexec/tests/libhello.so", RTLD_NOW);
    if (plugin == NULL)
        return 6;
    int (*answerFn)(void) = (int (*)(void))dlsym(plugin, "dlfcn_answer");
    if (answerFn == NULL || answerFn() != 42)
        return 7;

    struct PhdrWalkState walk = { 0, 0, 0, 0ULL, 0ULL };
    if (dl_iterate_phdr(visitPhdr, &walk) != 0 || !walk.sawMain || !walk.sawLibc || !walk.sawPlugin)
        return 18;
    if (dl_iterate_phdr(stopEarlyCb, NULL) != 77)
        return 19;

    int pluginTlsDrained = 0;
    if (__cxa_thread_atexit_impl(recordPluginTlsDtor, &pluginTlsDrained, (void*)answerFn) != 0)
        return 20;
    const unsigned long long subsBefore = walk.subs;

    if (dlclose(plugin) != 0)
        return 8;
    if (pluginTlsDrained != 1)
        return 21;

    struct PhdrWalkState walkAfter = { 0, 0, 0, 0ULL, 0ULL };
    if (dl_iterate_phdr(visitPhdr, &walkAfter) != 0 || walkAfter.subs <= subsBefore)
        return 22;

    void* page = mmap(NULL, 4096U, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED)
        return 23;
    if (madvise(page, 4096U, MADV_RANDOM) != 0) {
        munmap(page, 4096U);
        return 24;
    }
    errno = 0;
    if (madvise((char*)page + 1, 4096U, MADV_RANDOM) != -1 || errno != EINVAL) {
        munmap(page, 4096U);
        return 25;
    }
    munmap(page, 4096U);

    void* pluginAgain = dlopen("/usr/libexec/tests/libhello.so", RTLD_NOW);
    if (pluginAgain == NULL)
        return 9;
    if (dlclose(pluginAgain) != 0)
        return 10;

    if (symlink("/usr/libexec/tests/libhello.so", "/usr/lib/libhello_usr.so") != 0)
        return 28;
    void* usrPlug = dlopen("libhello_usr.so", RTLD_NOW);
    if (usrPlug == NULL)
        return 29;
    int (*usrAns)(void) = (int (*)(void))dlsym(usrPlug, "dlfcn_answer");
    if (usrAns == NULL || usrAns() != 42 || dlclose(usrPlug) != 0 || unlink("/usr/lib/libhello_usr.so") != 0)
        return 30;

    if (symlink("/usr/libexec/tests/libhello.so", "/usr/local/lib/libhello_local.so") != 0)
        return 31;
    void* locPlug = dlopen("libhello_local.so", RTLD_NOW);
    if (locPlug == NULL)
        return 32;
    int (*locAns)(void) = (int (*)(void))dlsym(locPlug, "dlfcn_answer");
    if (locAns == NULL || locAns() != 42 || dlclose(locPlug) != 0 || unlink("/usr/local/lib/libhello_local.so") != 0)
        return 33;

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
