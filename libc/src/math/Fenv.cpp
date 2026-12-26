#include "victorios/libc/FenvOps.hpp"

#include <complex.h>
#include <errno.h>
#include <fenv.h>
#include <math.h>

#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wpedantic"

namespace {

/// @brief Layout of the 28-byte x87 environment saved by `fnstenv`.
/// @satisfies POSIX-2024-C17-001-111
struct X87Env {
    /// @brief Control word.
    uint16_t cw;
    /// @brief Reserved.
    uint16_t pad0;
    /// @brief Status word (exception flags in bits 0 to 5).
    uint16_t sw;
    /// @brief Reserved.
    uint16_t pad1;
    /// @brief Tag word.
    uint16_t tw;
    /// @brief Reserved.
    uint16_t pad2;
    /// @brief Remaining instruction and operand pointer fields.
    uint32_t rest[4];
};

/// @brief Mask of the exception flag bits in the x87 status word and `MXCSR`.
constexpr uint32_t kFlagMask = 0x3DU;
/// @brief Bit offset of the `fenv_t` rounding field.
constexpr unsigned kEnvRoundShift = 8U;

/// @brief Read the `MXCSR` register.
/// @return Current `MXCSR` value.
/// @satisfies POSIX-2024-C17-001-111
uint32_t readMxcsr() noexcept
{
    uint32_t v = 0U;
    __asm__ volatile("stmxcsr %0" : "=m"(v));
    return v;
}

/// @brief Write the `MXCSR` register.
/// @param v New `MXCSR` value.
/// @satisfies POSIX-2024-C17-001-111
void writeMxcsr(uint32_t v) noexcept
{
    __asm__ volatile("ldmxcsr %0" : : "m"(v));
}

/// @brief Read the x87 status word.
/// @return Current status word.
/// @satisfies POSIX-2024-C17-001-111
uint16_t readX87Sw() noexcept
{
    uint16_t v = 0U;
    __asm__ volatile("fnstsw %0" : "=m"(v));
    return v;
}

/// @brief Read the x87 control word.
/// @return Current control word.
/// @satisfies POSIX-2024-C17-001-111
uint16_t readX87Cw() noexcept
{
    uint16_t v = 0U;
    __asm__ volatile("fnstcw %0" : "=m"(v));
    return v;
}

/// @brief Write the x87 control word.
/// @param v New control word.
/// @satisfies POSIX-2024-C17-001-111
void writeX87Cw(uint16_t v) noexcept
{
    __asm__ volatile("fldcw %0" : : "m"(v));
}

/// @brief Replace the exception flags of the x87 unit.
/// @param flags FE_* flags that remain raised.
/// @satisfies POSIX-2024-C17-001-111
void setX87Flags(uint32_t flags) noexcept
{
    X87Env env {};
    __asm__ volatile("fnstenv %0" : "=m"(env));
    env.sw = static_cast<uint16_t>((env.sw & ~kFlagMask) | (flags & kFlagMask));
    __asm__ volatile("fldenv %0" : : "m"(env));
}

} // namespace

extern "C" {

/// @brief Clear the supported exception flags in both x87 and `SSE` state.
/// @param excepts FE_* flags to clear.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-111
int feclearexcept(int excepts)
{
    const uint32_t fe = static_cast<uint32_t>(excepts) & kFlagMask;
    if (fe == 0U)
        return 0;
    writeMxcsr(readMxcsr() & ~fe);
    setX87Flags(readX87Sw() & ~fe);
    return 0;
}

/// @brief Raise the supported exception flags.
/// @param excepts FE_* flags to raise.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-111
int feraiseexcept(int excepts)
{
    const uint32_t fe = static_cast<uint32_t>(excepts) & kFlagMask;
    writeMxcsr(readMxcsr() | fe);
    return 0;
}

/// @brief Test the current exception flags.
/// @param excepts FE_* flags to test.
/// @return Bitmask of currently raised flags.
/// @satisfies POSIX-2024-C17-001-111
int fetestexcept(int excepts)
{
    const uint32_t fe = static_cast<uint32_t>(excepts) & kFlagMask;
    return static_cast<int>((readMxcsr() | readX87Sw()) & fe);
}

/// @brief Get the current rounding mode.
/// @return FE_* rounding code.
/// @satisfies POSIX-2024-C17-001-127
int fegetround(void)
{
    return static_cast<int>(victorios::libc::fenvRoundFromMxcsr(readMxcsr()));
}

/// @brief Set the rounding mode.
/// @param round FE_* rounding code.
/// @return Zero on success, non-zero for an invalid code.
/// @satisfies POSIX-2024-C17-001-127
int fesetround(int round)
{
    if (round < FE_TONEAREST || round > FE_TOWARDZERO)
        return -1;
    writeMxcsr(victorios::libc::fenvSetRoundMxcsr(readMxcsr(), static_cast<uint32_t>(round)));
    uint16_t cw = readX87Cw();
    cw          = static_cast<uint16_t>((cw & ~(0x3U << victorios::libc::kX87RoundShift))
        | ((static_cast<uint32_t>(round) & 0x3U) << victorios::libc::kX87RoundShift));
    writeX87Cw(cw);
    return 0;
}

/// @brief Save the current floating-point environment.
/// @param envp Output environment.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-127
int fegetenv(fenv_t* envp)
{
    if (envp == nullptr)
        return -1;
    *envp = static_cast<fenv_t>(fetestexcept(FE_ALL_EXCEPT)) | (static_cast<uint32_t>(fegetround()) << kEnvRoundShift);
    return 0;
}

/// @brief Restore a saved floating-point environment.
/// @param envp Environment from `fegetenv`, or `FE_DFL_ENV`.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-127
int fesetenv(const fenv_t* envp)
{
    const uint32_t env = envp == nullptr ? 0U : *envp;
    (void)fesetround(static_cast<int>((env >> kEnvRoundShift) & 0x3U));
    writeMxcsr((readMxcsr() & ~kFlagMask) | (env & kFlagMask));
    setX87Flags(0U);
    return 0;
}

/// @brief Save the environment and clear all flags.
/// @param envp Output environment.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-127
int feholdexcept(fenv_t* envp)
{
    if (envp == nullptr)
        return -1;
    (void)fegetenv(envp);
    (void)feclearexcept(FE_ALL_EXCEPT);
    return 0;
}

/// @brief Restore a held environment and raise its saved flags.
/// @param envp Environment from `feholdexcept`.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-127
int feupdateenv(const fenv_t* envp)
{
    if (envp == nullptr)
        return -1;
    const int pending = fetestexcept(FE_ALL_EXCEPT);
    (void)fesetenv(envp);
    (void)feraiseexcept(pending);
    return 0;
}

/// @brief Save the current exception flags into `flagp`.
/// @param flagp Output flag storage.
/// @param excepts `FE_*` flags to save.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-127
int fegetexceptflag(fexcept_t* flagp, int excepts)
{
    if (flagp == nullptr)
        return -1;
    *flagp = static_cast<fexcept_t>(fetestexcept(excepts));
    return 0;
}

/// @brief Restore exception flags from `flagp`.
/// @param flagp Flags saved by `fegetexceptflag`.
/// @param excepts `FE_*` flags to restore.
/// @return Zero on success.
/// @satisfies POSIX-2024-C17-001-127
int fesetexceptflag(const fexcept_t* flagp, int excepts)
{
    if (flagp == nullptr)
        return -1;
    (void)feclearexcept(excepts);
    (void)feraiseexcept(static_cast<int>(*flagp & static_cast<uint32_t>(excepts)));
    return 0;
}

/// @brief Magnitude of a double complex value.
/// @param z Complex value.
/// @return Absolute value.
/// @satisfies POSIX-2024-C17-001-127
double cabs(double complex z)
{
    const double re = __builtin_creal(z);
    const double im = __builtin_cimag(z);
    return sqrt(re * re + im * im);
}

/// @brief Magnitude of a float complex value.
/// @param z Complex value.
/// @return Absolute value.
/// @satisfies POSIX-2024-C17-001-127
float cabsf(float complex z)
{
    const float re = __builtin_crealf(z);
    const float im = __builtin_cimagf(z);
    return sqrtf(re * re + im * im);
}

/// @brief Magnitude of a long double complex value.
/// @param z Complex value.
/// @return Absolute value.
/// @satisfies POSIX-2024-C17-001-128
long double cabsl(long double complex z)
{
    const long double re = __builtin_creall(z);
    const long double im = __builtin_cimagl(z);
    return static_cast<long double>(sqrt(static_cast<double>(re * re + im * im)));
}

/// @brief Phase angle of a double complex value.
/// @param z Complex value.
/// @return Argument in radians.
/// @satisfies POSIX-2024-C17-001-128
double carg(double complex z)
{
    return atan2(__builtin_cimag(z), __builtin_creal(z));
}

/// @brief Phase angle of a float complex value.
/// @param z Complex value.
/// @return Argument in radians.
/// @satisfies POSIX-2024-C17-001-128
float cargf(float complex z)
{
    return atan2f(__builtin_cimagf(z), __builtin_crealf(z));
}

/// @brief Phase angle of a long double complex value.
/// @param z Complex value.
/// @return Argument in radians.
/// @satisfies POSIX-2024-C17-001-128
long double cargl(long double complex z)
{
    return static_cast<long double>(
        atan2(static_cast<double>(__builtin_cimagl(z)), static_cast<double>(__builtin_creall(z))));
}

} // namespace
