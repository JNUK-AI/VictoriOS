#include <aio.h>
#include <arpa/inet.h>
#include <complex.h>
#include <cpio.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <fmtmsg.h>
#include <fnmatch.h>
#include <ftw.h>
#include <getopt.h>
#include <glob.h>
#include <iconv.h>
#include <langinfo.h>
#include <libgen.h>
#include <locale.h>
#include <math.h>
#include <monetary.h>
#include <mqueue.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <nl_types.h>
#include <poll.h>
#include <pthread.h>
#include <pty.h>
#include <pwd.h>
#include <regex.h>
#include <search.h>
#include <semaphore.h>
#include <setjmp.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <tar.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <utmpx.h>
#include <wchar.h>
#include <wctype.h>
#include <wordexp.h>

static int g_exitStep                       = 0;
static volatile sig_atomic_t g_sigusr1Fired = 0;
static pthread_mutex_t g_p5Mutex            = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_p5Cond              = PTHREAD_COND_INITIALIZER;
static pthread_once_t g_p5Once              = PTHREAD_ONCE_INIT;
static pthread_barrier_t g_p5Barrier;
static pthread_key_t g_p5Key = 0U;
static int g_p5Counter       = 0;
static int g_p5OnceCalls     = 0;
static int g_p5Ready         = 0;
static int g_p5TsdDtorCalls  = 0;
static int g_p5SerialCount   = 0;

static void p5OnceInit(void)
{
    ++g_p5OnceCalls;
}

static void p5TsdDtor(void* val)
{
    if (val != NULL)
        __atomic_fetch_add(&g_p5TsdDtorCalls, 1, __ATOMIC_RELAXED);
}

static void* p5Worker(void* arg)
{
    (void)pthread_once(&g_p5Once, p5OnceInit);
    (void)pthread_setspecific(g_p5Key, arg);
    if (pthread_getspecific(g_p5Key) != arg)
        return (void*)(intptr_t)-1;

    pthread_mutex_lock(&g_p5Mutex);
    ++g_p5Counter;
    if (g_p5Counter == 2) {
        g_p5Ready = 1;
        pthread_cond_signal(&g_p5Cond);
    }
    pthread_mutex_unlock(&g_p5Mutex);

    int barRc = pthread_barrier_wait(&g_p5Barrier);
    if (barRc == PTHREAD_BARRIER_SERIAL_THREAD)
        __atomic_fetch_add(&g_p5SerialCount, 1, __ATOMIC_RELAXED);
    else if (barRc != 0)
        return (void*)(intptr_t)-2;

    return (void*)(intptr_t)((intptr_t)arg + 10);
}

static void onSigUsr1(int sig)
{
    if (sig == SIGUSR1)
        g_sigusr1Fired = 1;
}

static int failStep(int code)
{
    fprintf(stderr, "[VICTORIOS] native libc smoke FAIL step=%d errno=%d\n", code, errno);
    fflush(stderr);
    return code;
}

static int cmpInts(const void* a, const void* b)
{
    int x = *(const int*)a;
    int y = *(const int*)b;
    return (x > y) - (x < y);
}

static void atexitSecond(void)
{
    if (g_exitStep != 1)
        _exit(11);
    static const char msg[] = "[VICTORIOS] native libc Phase 1 smoke: OK\n";
    if (write(STDOUT_FILENO, msg, sizeof(msg) - 1U) != (ssize_t)(sizeof(msg) - 1U))
        _exit(12);
}

static void atexitFirst(void)
{
    if (g_exitStep != 0)
        _exit(10);
    g_exitStep = 1;
}

int main(int argc, char* argv[])
{
    if (argc < 1 || argv == NULL || argv[0] == NULL || environ == NULL)
        return 1;

    /* Header smoke: reference base POSIX C library symbols. */
    {
        volatile int fe     = FE_ALL_EXCEPT;
        volatile int rt     = FE_TONEAREST;
        double complex z    = 1.0 + 2.0 * I;
        volatile double mag = cabs(z);
        volatile double arg = carg(z);
        (void)fe;
        (void)rt;
        (void)mag;
        (void)arg;
        volatile mqd_t mq   = (mqd_t)-1;
        volatile sem_t* sem = SEM_FAILED;
        (void)mq;
        (void)sem;
        ENTRY e = { "k", NULL };
        (void)e;
        struct FTW ftwinfo = { 0, 0 };
        (void)ftwinfo;
        wordexp_t we;
        (void)we;
        iconv_t cd = (iconv_t)-1;
        (void)cd;
        nl_catd cat = (nl_catd)-1;
        (void)cat;
        struct utmpx ux;
        (void)memset(&ux, 0, sizeof(ux));
        volatile int mm = MM_OK;
        (void)mm;
        struct posix_header tarhdr;
        (void)memset(&tarhdr, 0, sizeof(tarhdr));
        struct new_cpio_header cpiohdr;
        (void)memset(&cpiohdr, 0, sizeof(cpiohdr));
        volatile long pv = _POSIX_VERSION;
        volatile long sc = _SC_VERSION;
        (void)pv;
        (void)sc;
        posix_spawnattr_t sa;
        posix_spawn_file_actions_t fa;
        (void)posix_spawnattr_init(&sa);
        (void)posix_spawn_file_actions_init(&fa);
        (void)posix_spawnattr_destroy(&sa);
        (void)posix_spawn_file_actions_destroy(&fa);
        (void)dlopen(NULL, RTLD_NOW);
        (void)dlerror();
        char mbuf[64];
        (void)strfmon(mbuf, sizeof(mbuf), "%n", 12.5);
    }

    errno = ENOENT;
    if (errno != ENOENT)
        return 2;
    errno = 0;

    if (getpid() <= 0)
        return 3;

    jmp_buf env;
    volatile int state = 10;
    int jrc            = setjmp(env);
    if (jrc == 0) {
        state = 42;
        longjmp(env, 42);
    }
    if (jrc != 42 || state != 42)
        return 4;

    jmp_buf envZero;
    int zrc = setjmp(envZero);
    if (zrc == 0)
        longjmp(envZero, 0);
    if (zrc != 1)
        return 5;

    // Phase 2: Heap allocator (small, realloc, large direct-mapped).
    char* heap = (char*)malloc(64U);
    if (!heap)
        return 20;
    strcpy(heap, "phase2-ok");
    heap = (char*)realloc(heap, 256U);
    if (!heap || strcmp(heap, "phase2-ok") != 0)
        return 21;
    void* large = calloc(1U, 80000U);
    if (!large)
        return 22;
    free(large);
    free(heap);

    // Phase 2: String & strtok_r & strdup & strerror.
    char tokSrc[] = "alpha,beta,gamma";
    char* save    = NULL;
    char* t1      = strtok_r(tokSrc, ",", &save);
    char* t2      = strtok_r(NULL, ",", &save);
    if (!t1 || !t2 || strcmp(t1, "alpha") != 0 || strcmp(t2, "beta") != 0)
        return 23;
    char* dup = strdup(strstr("hello victorios", "victorios"));
    if (!dup || strcmp(dup, "victorios") != 0 || !strerror(ENOENT))
        return 24;
    free(dup);

    // Phase 2: Conversions, qsort/bsearch, environment.
    if (strtol(" -42", NULL, 10) != -42L || strtod("3.5", NULL) < 3.4)
        return 25;
    int arr[5] = { 5, 1, 4, 2, 3 };
    qsort(arr, 5U, sizeof(int), cmpInts);
    int key    = 4;
    int* found = (int*)bsearch(&key, arr, 5U, sizeof(int), cmpInts);
    if (!found || *found != 4)
        return 26;
    if (setenv("VICTORIOS_TEST", "yes", 1) != 0 || strcmp(getenv("VICTORIOS_TEST"), "yes") != 0)
        return 27;
    if (unsetenv("VICTORIOS_TEST") != 0 || getenv("VICTORIOS_TEST") != NULL)
        return 28;

    // Phase 2: snprintf, sscanf, fopen/fgets/fclose, printf.
    char fmtBuf[64];
    snprintf(fmtBuf, sizeof(fmtBuf), "%s:%.2f", "pi", 3.14159);
    if (strcmp(fmtBuf, "pi:3.14") != 0)
        return 29;
    int sv   = 0;
    char* sm = NULL;
    if (sscanf("99 42 native", "%*d %d %ms", &sv, &sm) != 2 || sv != 42 || !sm || strcmp(sm, "native") != 0)
        return 30;
    free(sm);

    FILE* motd = fopen("/etc/motd", "r");
    char line[64];
    if (!motd || !fgets(line, sizeof(line), motd) || !strstr(line, "victorios"))
        return 31;
    fclose(motd);

    printf("[VICTORIOS] native libc Phase 2 smoke: OK\n");
    fflush(stdout);

    // Phase 3: pipe + poll.
    int pfd[2] = { -1, -1 };
    if (pipe(pfd) != 0)
        return failStep(40);
    if (write(pfd[1], "p3", 2U) != 2)
        return failStep(41);
    struct pollfd pf = { pfd[0], POLLIN, 0 };
    if (poll(&pf, 1U, 100) != 1 || (pf.revents & POLLIN) == 0)
        return failStep(42);
    char pbuf[4] = { 0 };
    if (read(pfd[0], pbuf, 2U) != 2 || strcmp(pbuf, "p3") != 0)
        return failStep(43);
    close(pfd[0]);
    close(pfd[1]);

    // Phase 3: CoW mmap + fork + waitpid.
    int* cow = (int*)mmap(NULL, 4096U, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (cow == MAP_FAILED)
        return failStep(44);
    *cow        = 1234;
    pid_t child = fork();
    if (child < 0)
        return failStep(45);
    if (child == 0) {
        *cow = 5678;
        _exit(37);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child || !WIFEXITED(status) || WEXITSTATUS(status) != 37)
        return failStep(46);
    if (*cow != 1234)
        return failStep(47);
    if (munmap(cow, 4096U) != 0)
        return failStep(48);

    // Phase 3: *at ops, getcwd, opendir/readdir, statvfs.
    int tmpDir = open("/tmp", O_RDONLY | O_DIRECTORY);
    if (tmpDir < 0)
        return failStep(49);
    int atFd = openat(tmpDir, "nat_p3.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (atFd < 0 || write(atFd, "ok", 2U) != 2)
        return failStep(50);
    close(atFd);
    struct stat atSt;
    if (fstatat(tmpDir, "nat_p3.txt", &atSt, 0) != 0 || atSt.st_size != 2)
        return failStep(51);
    if (unlinkat(tmpDir, "nat_p3.txt", 0) != 0)
        return failStep(52);
    close(tmpDir);

    char cwdBuf[128];
    if (!getcwd(cwdBuf, sizeof(cwdBuf)) || cwdBuf[0] != '/')
        return failStep(53);
    DIR* rootDir = opendir("/");
    if (!rootDir || readdir(rootDir) == NULL)
        return failStep(54);
    closedir(rootDir);
    struct statvfs mntFs;
    if (statvfs("/mnt", &mntFs) != 0 || mntFs.f_bsize == 0UL)
        return failStep(55);

    // Phase 3: sigaction + kill.
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = onSigUsr1;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGUSR1, &sa, NULL) != 0 || kill(getpid(), SIGUSR1) != 0 || g_sigusr1Fired != 1)
        return failStep(56);

    // Phase 3: clock_gettime + gmtime_r + strftime + /dev/rtc0 ioctl.
    struct timespec ts;
    struct tm tmVal;
    char dateBuf[32];
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || gmtime_r(&ts.tv_sec, &tmVal) == NULL
        || strftime(dateBuf, sizeof(dateBuf), "%Y-%m-%d", &tmVal) == 0U)
        return failStep(57);
    int rtcFd = open("/dev/rtc0", O_RDONLY);
    if (rtcFd >= 0) {
        int rtcTm[9] = { 0 };
        if (ioctl(rtcFd, 0x80247009UL, rtcTm) != 0 || rtcTm[5] + 1900 < 2020)
            return failStep(58);
        close(rtcFd);
    }

    // Phase 3: PTY open/grant/unlock/ptsname_r/tcgetattr/canonical + raw round-trip.
    int ptyM = posix_openpt(O_RDWR | O_NOCTTY);
    char slaveName[64];
    if (ptyM < 0 || grantpt(ptyM) != 0 || unlockpt(ptyM) != 0 || ptsname_r(ptyM, slaveName, sizeof(slaveName)) != 0)
        return failStep(59);
    int ptyS = open(slaveName, O_RDWR | O_NOCTTY);
    struct termios tio;
    if (ptyS < 0 || tcgetattr(ptyS, &tio) != 0)
        return failStep(60);
    if (write(ptyM, "hi\r", 3U) != 3)
        return failStep(61);
    char sBuf[16] = { 0 };
    if (read(ptyS, sBuf, sizeof(sBuf) - 1U) != 3 || strcmp(sBuf, "hi\n") != 0)
        return failStep(62);
    cfmakeraw(&tio);
    if (tcsetattr(ptyS, TCSAFLUSH, &tio) != 0 || write(ptyM, "X", 1U) != 1)
        return failStep(64);
    char ptyCh = 0;
    if (read(ptyS, &ptyCh, 1U) != 1 || ptyCh != 'X')
        return failStep(65);
    close(ptyS);
    close(ptyM);

    // Phase 3: uname + sysinfo + sysconf.
    struct utsname un;
    struct sysinfo si;
    if (uname(&un) != 0 || strcmp(un.machine, "x86_64") != 0 || sysinfo(&si) != 0 || si.totalram == 0UL
        || sysconf(_SC_PAGESIZE) != 4096L)
        return failStep(63);

    printf("[VICTORIOS] native libc Phase 3 smoke: OK\n");
    fflush(stdout);

    // Phase 4: AF_UNIX socketpair round-trip.
    int sp[2] = { -1, -1 };
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sp) != 0)
        return failStep(70);
    if (send(sp[0], "unix", 4U, 0) != 4)
        return failStep(71);
    char uBuf[8] = { 0 };
    if (recv(sp[1], uBuf, 4U, 0) != 4 || strcmp(uBuf, "unix") != 0)
        return failStep(72);
    close(sp[0]);
    close(sp[1]);

    // Phase 4: Loopback AF_INET UDP sendto/recvfrom + inet_* + if_nametoindex + getaddrinfo.
    int uRx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int uTx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (uRx < 0 || uTx < 0)
        return failStep(73);
    struct sockaddr_in rxAddr;
    memset(&rxAddr, 0, sizeof(rxAddr));
    rxAddr.sin_family      = AF_INET;
    rxAddr.sin_port        = htons(18080U);
    rxAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(uRx, (const struct sockaddr*)&rxAddr, sizeof(rxAddr)) != 0)
        return failStep(74);
    if (sendto(uTx, "udp", 3U, 0, (const struct sockaddr*)&rxAddr, sizeof(rxAddr)) != 3)
        return failStep(75);
    char udpBuf[8] = { 0 };
    if (recvfrom(uRx, udpBuf, sizeof(udpBuf) - 1U, 0, NULL, NULL) != 3 || strcmp(udpBuf, "udp") != 0)
        return failStep(76);
    close(uTx);
    close(uRx);

    struct in_addr ina;
    char ipTxt[INET_ADDRSTRLEN] = { 0 };
    if (inet_aton("10.0.2.15", &ina) != 1 || strcmp(inet_ntoa(ina), "10.0.2.15") != 0
        || inet_pton(AF_INET, "127.0.0.1", &ina) != 1 || inet_ntop(AF_INET, &ina, ipTxt, sizeof(ipTxt)) == NULL
        || strcmp(ipTxt, "127.0.0.1") != 0 || if_nametoindex("lo") != 1U)
        return failStep(77);

    struct addrinfo hints;
    struct addrinfo* aiRes = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo("localhost", "80", &hints, &aiRes) != 0 || aiRes == NULL)
        return failStep(78);
    freeaddrinfo(aiRes);

    // Phase 4: getopt_long, fnmatch, glob, regex, dirname/basename, getpwuid.
    char g0[]             = "smoke";
    char g1[]             = "--mode=fast";
    char* gArgv[]         = { g0, g1, NULL };
    struct option gOpts[] = { { "mode", required_argument, NULL, 'm' }, { NULL, 0, NULL, 0 } };
    optind                = 1;
    if (getopt_long(2, gArgv, "m:", gOpts, NULL) != 'm' || strcmp(optarg, "fast") != 0)
        return failStep(79);
    if (fnmatch("*.conf", "resolv.conf", 0) != 0)
        return failStep(80);
    glob_t gl;
    memset(&gl, 0, sizeof(gl));
    if (glob("/etc/*", 0, NULL, &gl) != 0 || gl.gl_pathc == 0U)
        return failStep(81);
    globfree(&gl);

    regex_t re;
    regmatch_t rm[2];
    if (regcomp(&re, "vic([a-z]+)", REG_EXTENDED) != 0 || regexec(&re, "victorios", 2U, rm, 0) != 0 || rm[0].rm_so != 0
        || rm[0].rm_eo != 9)
        return failStep(82);
    regfree(&re);

    char pCopy1[] = "/etc/motd";
    char pCopy2[] = "/etc/motd";
    if (strcmp(dirname(pCopy1), "/etc") != 0 || strcmp(basename(pCopy2), "motd") != 0)
        return failStep(83);
    struct passwd* pw = getpwuid(0U);
    if (pw == NULL || strcmp(pw->pw_name, "root") != 0)
        return failStep(84);

    // Phase 4: libm functions.
    if (fabs(-3.5) != 3.5 || floor(2.9) != 2.0 || ceil(2.1) != 3.0 || fabs(sqrt(16.0) - 4.0) > 1e-9
        || fabs(pow(2.0, 5.0) - 32.0) > 1e-9 || fabs(log10(100.0) - 2.0) > 1e-9 || fabs(sin(0.0)) > 1e-9
        || fabs(cos(0.0) - 1.0) > 1e-9)
        return failStep(85);

    printf("[VICTORIOS] native libc Phase 4 smoke: OK\n");
    fflush(stdout);

    // Phase 5: pthreads (mutex, cond, once, TSD + dtor, barrier), sem_t, aio, and native UTF-8 locale.
    if (pthread_key_create(&g_p5Key, p5TsdDtor) != 0)
        return failStep(90);
    if (pthread_barrier_init(&g_p5Barrier, NULL, 2U) != 0)
        return failStep(91);

    pthread_t th1 = 0U;
    pthread_t th2 = 0U;
    if (pthread_create(&th1, NULL, p5Worker, (void*)(intptr_t)1) != 0
        || pthread_create(&th2, NULL, p5Worker, (void*)(intptr_t)2) != 0)
        return failStep(92);

    pthread_mutex_lock(&g_p5Mutex);
    while (g_p5Ready == 0)
        pthread_cond_wait(&g_p5Cond, &g_p5Mutex);
    pthread_mutex_unlock(&g_p5Mutex);

    void* ret1 = NULL;
    void* ret2 = NULL;
    if (pthread_join(th1, &ret1) != 0 || pthread_join(th2, &ret2) != 0)
        return failStep(93);
    if ((intptr_t)ret1 != 11 || (intptr_t)ret2 != 12 || g_p5OnceCalls != 1 || g_p5TsdDtorCalls != 2
        || g_p5SerialCount != 1)
        return failStep(94);
    pthread_barrier_destroy(&g_p5Barrier);
    pthread_key_delete(g_p5Key);

    sem_t sem;
    int semVal = -1;
    if (sem_init(&sem, 0, 0U) != 0 || sem_post(&sem) != 0 || sem_wait(&sem) != 0 || sem_getvalue(&sem, &semVal) != 0
        || semVal != 0)
        return failStep(95);
    sem_destroy(&sem);

    int aioFd = open("/tmp/aio_smoke.txt", O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (aioFd < 0)
        return failStep(96);
    char aioTx[] = "aio-ok";
    struct aiocb wcb;
    memset(&wcb, 0, sizeof(wcb));
    wcb.aio_fildes               = aioFd;
    wcb.aio_buf                  = aioTx;
    wcb.aio_nbytes               = 6U;
    wcb.aio_offset               = 0;
    const struct aiocb* wList[1] = { &wcb };
    if (aio_write(&wcb) != 0 || aio_suspend(wList, 1, NULL) != 0 || aio_error(&wcb) != 0 || aio_return(&wcb) != 6)
        return failStep(97);

    char aioRx[8] = { 0 };
    struct aiocb rcb;
    memset(&rcb, 0, sizeof(rcb));
    rcb.aio_fildes               = aioFd;
    rcb.aio_buf                  = aioRx;
    rcb.aio_nbytes               = 6U;
    rcb.aio_offset               = 0;
    const struct aiocb* rList[1] = { &rcb };
    if (aio_read(&rcb) != 0 || aio_suspend(rList, 1, NULL) != 0 || aio_error(&rcb) != 0 || aio_return(&rcb) != 6
        || strcmp(aioRx, "aio-ok") != 0)
        return failStep(98);
    close(aioFd);

    if (setlocale(LC_ALL, "en_US.utf8") == NULL || strcmp(nl_langinfo(CODESET), "UTF-8") != 0 || MB_CUR_MAX != 4U)
        return failStep(99);
    const char utf8Sample[] = "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
    mbstate_t mbs;
    memset(&mbs, 0, sizeof(mbs));
    wchar_t wcs[4]   = { 0 };
    const char* uPtr = utf8Sample;
    if (mbsrtowcs(wcs, &uPtr, 4U, &mbs) != 3U || wcs[0] != 0xE9 || wcs[1] != 0x20AC || wcs[2] != 0x1F600)
        return failStep(100);
    if (wcwidth(wcs[0]) != 1 || wcwidth(wcs[2]) != 2 || towupper((wint_t)wcs[0]) != 0xC9U)
        return failStep(101);
    char encBuf[8] = { 0 };
    memset(&mbs, 0, sizeof(mbs));
    if (wcrtomb(encBuf, wcs[2], &mbs) != 4U || memcmp(encBuf, "\xF0\x9F\x98\x80", 4U) != 0)
        return failStep(102);
    if (setlocale(LC_ALL, "C") == NULL || MB_CUR_MAX != 1U)
        return failStep(103);

    printf("[VICTORIOS] native libc Phase 5 smoke: OK\n");
    fflush(stdout);

    if (atexit(atexitSecond) != 0)
        return 6;
    if (atexit(atexitFirst) != 0)
        return 7;

    return 0;
}
