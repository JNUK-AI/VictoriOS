#include "common.h"
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static jmp_buf g_jmp;
static volatile sig_atomic_t g_segvCount = 0;

static void segvHandler(int sig)
{
    (void)sig;
    ++g_segvCount;
    longjmp(g_jmp, 1);
}

int main(void)
{
    /* mprotect: PROT_READ makes writes fault with a catchable SIGSEGV. */
    char* page = mmap(NULL, 4096U, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(page != MAP_FAILED);
    page[0] = 'a';
    CHECK(mprotect(page, 4096U, PROT_READ) == 0);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = segvHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NODEFER; /* Keep SIGSEGV unblocked so longjmp leaves it deliverable. */
    CHECK(sigaction(SIGSEGV, &sa, NULL) == 0);
    if (setjmp(g_jmp) == 0) {
        volatile char* vp = page;
        *vp               = 'x'; /* Must fault. */
        CHECK(0 && "write to PROT_READ page did not fault");
    }
    CHECK(g_segvCount == 1);
    CHECK(mprotect(page, 4096U, PROT_READ | PROT_WRITE) == 0);
    page[0] = 'b';
    CHECK(page[0] == 'b');
    CHECK(mprotect(page, 4096U, PROT_NONE) == 0);
    if (setjmp(g_jmp) == 0) {
        volatile char c = page[0];
        (void)c; /* Must fault. */
        CHECK(0 && "read from PROT_NONE page did not fault");
    }
    CHECK(g_segvCount == 2);
    CHECK(mprotect(page, 4096U, PROT_READ | PROT_WRITE) == 0);
    CHECK(munmap(page, 4096U) == 0);

    /* shm_open + ftruncate + MAP_SHARED is visible across fork. */
    int shmFd = shm_open("/posix_m3_shm", O_CREAT | O_RDWR, 0600);
    CHECK(shmFd >= 0);
    CHECK(ftruncate(shmFd, 4096) == 0);
    char* shared = mmap(NULL, 4096U, PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
    CHECK(shared != MAP_FAILED);
    strcpy(shared, "before");
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        strcpy(shared, "from-child");
        _exit(0);
    }
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(strcmp(shared, "from-child") == 0);
    CHECK(munmap(shared, 4096U) == 0);
    CHECK(close(shmFd) == 0);
    CHECK(shm_unlink("/posix_m3_shm") == 0);
    errno = 0;
    CHECK(shm_open("/posix_m3_shm", O_RDWR, 0) == -1 && errno == ENOENT);

    /* File-backed MAP_SHARED + msync persists modifications to the file. */
    int fd = open("/tmp/msync.bin", O_CREAT | O_RDWR | O_TRUNC, 0600);
    CHECK(fd >= 0);
    CHECK(ftruncate(fd, 4096) == 0);
    char* fileMap = mmap(NULL, 4096U, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    CHECK(fileMap != MAP_FAILED);
    strcpy(fileMap, "persist-me");
    CHECK(msync(fileMap, 4096U, MS_SYNC) == 0);
    CHECK(munmap(fileMap, 4096U) == 0);
    CHECK(close(fd) == 0);
    fd = open("/tmp/msync.bin", O_RDONLY);
    CHECK(fd >= 0);
    char buf[32] = { 0 };
    CHECK(read(fd, buf, sizeof(buf) - 1) == 31);
    CHECK(strcmp(buf, "persist-me") == 0);
    CHECK(close(fd) == 0);
    CHECK(unlink("/tmp/msync.bin") == 0);

    return 0;
}
