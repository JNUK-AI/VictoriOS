#include "common.h"
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>

static jmp_buf g_jmp;
static volatile sig_atomic_t g_segv = 0;

static void segvHandler(int sig)
{
    (void)sig;
    ++g_segv;
    longjmp(g_jmp, 1);
}

int main(void)
{
    char* p = mmap(NULL, 8192U, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(p != MAP_FAILED);
    memset(p, 0x5A, 8192U);

    /* An unaligned length rounds up to the page size. */
    CHECK(mprotect(p, 100U, PROT_READ) == 0);
    CHECK(p[0] == 0x5A);

    /* An unmapped address range fails with ENOMEM. */
    errno = 0;
    CHECK(mprotect((void*)0x10, 4096U, PROT_READ) == -1 && errno == ENOMEM);

    /* PROT_NONE access faults with a catchable SIGSEGV. */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = segvHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NODEFER;
    CHECK(sigaction(SIGSEGV, &sa, NULL) == 0);
    CHECK(mprotect(p, 4096U, PROT_NONE) == 0);
    if (setjmp(g_jmp) == 0) {
        volatile char c = p[0];
        (void)c;
        CHECK(0 && "PROT_NONE read did not fault");
    }
    CHECK(g_segv == 1);

    /* PROT_EXEC runs machine code from the page. */
    CHECK(mprotect(p, 4096U, PROT_READ | PROT_WRITE) == 0);
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 }; /* mov eax,42; ret */
    memcpy(p, code, sizeof(code));
    CHECK(mprotect(p, 4096U, PROT_READ | PROT_EXEC) == 0);
    int (*fn)(void) = (int (*)(void))p;
    CHECK(fn() == 42);

    /* POSIX munmap succeeds on an unmapped page-aligned range and returns EINVAL on unaligned addresses. */
    CHECK(munmap(p, 8192U) == 0);
    CHECK(munmap(p, 8192U) == 0);
    errno = 0;
    CHECK(munmap((char*)p + 1U, 4096U) == -1 && errno == EINVAL);
    return 0;
}
