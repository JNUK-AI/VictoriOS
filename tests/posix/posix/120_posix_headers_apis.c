#include "common.h"
#include <complex.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <fmtmsg.h>
#include <ftw.h>
#include <iconv.h>
#include <monetary.h>
#include <mqueue.h>
#include <nl_types.h>
#include <pthread.h>
#include <search.h>
#include <semaphore.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utmpx.h>
#include <wordexp.h>

static int g_ftwCount = 0;

static int ftwCb(const char* path, const struct stat* sb, int typeflag)
{
    (void)path;
    (void)sb;
    (void)typeflag;
    ++g_ftwCount;
    return 0;
}

static int cmpInt(const void* a, const void* b)
{
    return *(const int*)a - *(const int*)b;
}

int main(void)
{
    /* _POSIX_VERSION and confstr/sysconf report POSIX.1-2024. */
    CHECK(_POSIX_VERSION == 202405L);
    CHECK(sysconf(_SC_VERSION) == 202405L);
    CHECK(sysconf(_SC_PAGESIZE) == 4096L);
    CHECK(pathconf("/tmp", _PC_PATH_MAX) == 256L);
    int fd0 = open("/tmp/p120", O_CREAT | O_RDWR | O_TRUNC, 0644);
    CHECK(fd0 >= 0);
    CHECK(fpathconf(fd0, _PC_NAME_MAX) == 255L);
    CHECK(posix_fadvise(fd0, 0, 0, POSIX_FADV_NORMAL) == 0);
    CHECK(posix_madvise(NULL, 0, POSIX_MADV_NORMAL) == 0);
    CHECK(posix_fallocate(fd0, 0, 8192) == 0);
    struct stat fst;
    CHECK(fstat(fd0, &fst) == 0);
    CHECK(fst.st_size == 8192);
    CHECK(close(fd0) == 0);
    CHECK(unlink("/tmp/p120") == 0);

    /* fenv: rounding modes and exception flags round-trip. */
    CHECK(fegetround() == FE_TONEAREST);
    CHECK(fesetround(FE_UPWARD) == 0);
    CHECK(fegetround() == FE_UPWARD);
    CHECK(fesetround(FE_TONEAREST) == 0);
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    CHECK(feraiseexcept(FE_DIVBYZERO) == 0);
    CHECK((fetestexcept(FE_DIVBYZERO) & FE_DIVBYZERO) != 0);
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == 0);
    fenv_t env;
    CHECK(fegetenv(&env) == 0);
    CHECK(fesetenv(&env) == 0);

    /* complex: cabs/carg of 3+4i. */
    double complex z = 3.0 + 4.0 * I;
    CHECK(cabs(z) == 5.0);
    double a = carg(z);
    CHECK(a > 0.92 && a < 0.93);
    CHECK(creal(z) == 3.0);
    CHECK(cimag(z) == 4.0);

    /* search: hsearch + tsearch + lsearch. */
    CHECK(hcreate(64) != 0);
    ENTRY e1 = { (char*)"key1", (void*)11 };
    ENTRY e2 = { (char*)"key2", (void*)22 };
    CHECK(hsearch(e1, ENTER) != NULL);
    CHECK(hsearch(e2, ENTER) != NULL);
    ENTRY q   = { (char*)"key1", NULL };
    ENTRY* qe = hsearch(q, FIND);
    CHECK(qe != NULL && qe->data == (void*)11);
    hdestroy();
    void* root = NULL;
    CHECK(tsearch("b", &root, cmpInt) != NULL);
    CHECK(tsearch("a", &root, cmpInt) != NULL);
    int akey = 0;
    CHECK(tfind(&akey, &root, cmpInt) == NULL); /* 0 not inserted */
    int bkey = 1;
    CHECK(tsearch(&bkey, &root, cmpInt) != NULL);
    int arr[4] = { 5, 6, 7, 0 };
    size_t n   = 3;
    int key6   = 6;
    CHECK(*(int*)lsearch(&key6, arr, &n, sizeof(int), cmpInt) == 6);
    int key9 = 9;
    CHECK(*(int*)lsearch(&key9, arr, &n, sizeof(int), cmpInt) == 9);
    CHECK(n == 4);

    /* ftw walks a created directory tree. */
    CHECK(mkdir("/tmp/w120", 0755) == 0);
    int wf = open("/tmp/w120/file.txt", O_CREAT | O_WRONLY, 0644);
    CHECK(wf >= 0);
    CHECK(write(wf, "x", 1) == 1);
    CHECK(close(wf) == 0);
    g_ftwCount = 0;
    CHECK(ftw("/tmp/w120", ftwCb, 4) == 0);
    CHECK(g_ftwCount == 2); /* dir + file */
    CHECK(unlink("/tmp/w120/file.txt") == 0);
    CHECK(rmdir("/tmp/w120") == 0);

    /* wordexp expands $VAR and splits words. */
    CHECK(setenv("W120", "hello", 1) == 0);
    wordexp_t we;
    CHECK(wordexp("$W120 world", &we, 0) == 0);
    CHECK(we.we_wordc == 2);
    CHECK(strcmp(we.we_wordv[0], "hello") == 0);
    CHECK(strcmp(we.we_wordv[1], "world") == 0);
    CHECK(wordexp("`echo hi`", &we, WRDE_NOCMD) == WRDE_CMDSUB);
    wordfree(&we);

    /* iconv converts UTF-8 <-> Latin-1. */
    iconv_t toLatin = iconv_open("ISO-8859-1", "UTF-8");
    CHECK(toLatin != (iconv_t)-1);
    char in[8]  = { 'c', 'a', 'f', (char)0xC3, (char)0xA9, 0 };
    char out[8] = { 0 };
    char* ip    = in;
    char* op    = out;
    size_t il = 5, ol = 8;
    CHECK(iconv(toLatin, &ip, &il, &op, &ol) != (size_t)-1);
    CHECK(ol == 4); /* 5 UTF-8 bytes in, 4 Latin-1 bytes out -> 8-4 */
    CHECK(il == 0);
    CHECK((unsigned char)out[3] == 0xE9);
    CHECK(iconv_close(toLatin) == 0);
    CHECK(iconv_open("UTF-16", "UTF-8") == (iconv_t)-1);

    /* mqueue: open, send prioritized, receive, attrs, unlink. */
    struct mq_attr mattr;
    mattr.mq_flags   = 0;
    mattr.mq_maxmsg  = 4;
    mattr.mq_msgsize = 32;
    mqd_t mq         = mq_open("/q120", O_CREAT | O_RDWR, 0644, &mattr);
    CHECK(mq != (mqd_t)-1);
    CHECK(mq_send(mq, "low", 3, 1) == 0);
    CHECK(mq_send(mq, "high", 4, 9) == 0);
    char rbuf[32] = { 0 };
    unsigned prio = 0;
    CHECK(mq_receive(mq, rbuf, sizeof(rbuf), &prio) == 4);
    CHECK(prio == 9);
    CHECK(memcmp(rbuf, "high", 4) == 0);
    struct mq_attr got;
    CHECK(mq_getattr(mq, &got) == 0);
    CHECK(got.mq_curmsgs == 1);
    CHECK(mq_close(mq) == 0);
    CHECK(mq_unlink("/q120") == 0);

    /* sem_open / sem_wait / sem_post / sem_unlink across the process boundary. */
    sem_t* sem = sem_open("/s120", O_CREAT, 0644, 1);
    CHECK(sem != SEM_FAILED);
    int sv = -1;
    CHECK(sem_getvalue(sem, &sv) == 0);
    CHECK(sv == 1);
    CHECK(sem_wait(sem) == 0);
    CHECK(sem_trywait(sem) == -1 && errno == EAGAIN);
    CHECK(sem_post(sem) == 0);
    CHECK(sem_getvalue(sem, &sv) == 0);
    CHECK(sv == 1);
    CHECK(sem_close(sem) == 0);
    CHECK(sem_unlink("/s120") == 0);

    /* posix_spawn runs /bin/echo with file actions. */
    posix_spawn_file_actions_t fa;
    CHECK(posix_spawn_file_actions_init(&fa) == 0);
    int pipefd[2];
    CHECK(pipe(pipefd) == 0);
    CHECK(posix_spawn_file_actions_adddup2(&fa, pipefd[1], 1) == 0);
    CHECK(posix_spawn_file_actions_addclose(&fa, pipefd[0]) == 0);
    pid_t child         = -1;
    char* const cargv[] = { (char*)"echo", (char*)"spawned", NULL };
    CHECK(posix_spawn(&child, "/bin/echo", &fa, NULL, cargv, environ) == 0);
    CHECK(child > 0);
    CHECK(posix_spawn_file_actions_destroy(&fa) == 0);
    CHECK(close(pipefd[1]) == 0);
    char pbuf[64] = { 0 };
    ssize_t pn    = read(pipefd[0], pbuf, sizeof(pbuf) - 1);
    CHECK(pn > 0);
    CHECK(strstr(pbuf, "spawned") != NULL);
    CHECK(close(pipefd[0]) == 0);
    int wst = 0;
    CHECK(waitpid(child, &wst, 0) == child);
    CHECK(WIFEXITED(wst) && WEXITSTATUS(wst) == 0);

    /* utmpx, nl_types, fmtmsg, dlfcn, monetary smoke. */
    struct utmpx ux;
    memset(&ux, 0, sizeof(ux));
    ux.ut_type = USER_PROCESS;
    strcpy(ux.ut_user, "root");
    strcpy(ux.ut_line, "tty1");
    CHECK(pututxline(&ux) != NULL);
    setutxent();
    CHECK(getutxent() != NULL);
    endutxent();
    nl_catd cat = nl_catopen("posix", 0);
    CHECK(cat != (nl_catd)-1);
    CHECK(strcmp(nl_catgets(cat, 1, 1, "fallback"), "fallback") == 0);
    CHECK(nl_catclose(cat) == 0);
    CHECK(fmtmsg(MM_SOFT | MM_ERROR, "t", MM_ERROR, "msg", "act", "tag") == MM_OK);
    CHECK(dlopen(NULL, RTLD_NOW) != NULL);
    CHECK(dlopen("/lib/x.so", RTLD_NOW) == NULL);
    CHECK(dlerror() != NULL);
    CHECK(dlclose((void*)1) == 0);
    char mbuf[64];
    CHECK(strfmon(mbuf, sizeof(mbuf), "%n", 12.5) > 0);

    return 0;
}
