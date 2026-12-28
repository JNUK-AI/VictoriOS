#pragma once
#include <wsbc/Value.hpp>
/// Warspite bytecode verification and execution.
namespace wsbc {
/// @brief Execute checked 32-bit division or remainder rejecting zero and minimum / -1.
/// @satisfies VICTORIOS-WSBC-121
/// @param op Operation code.
/// @param a First operand.
/// @param b Second operand.
/// @return Execute checked 32-bit division or remainder rejecting zero and minimum / -1.
inline std::int32_t vmI32DivRem(std::uint8_t op, std::int32_t a, std::int32_t b)
{
    const bool minDiv { (a == std::numeric_limits<std::int32_t>::min()) && (b == -1) };
    if ((b == 0) || minDiv) {
        throw std::range_error("int out of range");
    }
    return (op == 14U) ? (a / b) : (a % b);
}

/// @brief Execute one checked 32-bit signed integer arithmetic operation.
/// @satisfies VICTORIOS-WSBC-121
/// @param op Operation code.
/// @param a First operand.
/// @param b Second operand.
/// @return Execute one checked 32-bit signed integer arithmetic operation.
inline std::int32_t vmI32Op(std::uint8_t op, std::int32_t a, std::int32_t b)
{
    std::int32_t out { 0 };
    bool ov { false };
    if (op == 9U) {
        ov = __builtin_sub_overflow(0, a, &out);
    } else if (op == 11U) {
        ov = __builtin_add_overflow(a, b, &out);
    } else if (op == 12U) {
        ov = __builtin_sub_overflow(a, b, &out);
    } else if (op == 13U) {
        ov = __builtin_mul_overflow(a, b, &out);
    } else {
        return vmI32DivRem(op, a, b);
    }
    if (ov) {
        throw std::range_error("int out of range");
    }
    return out;
}

/// @brief Execute checked 64-bit division or remainder rejecting zero and minimum / -1.
/// @satisfies VICTORIOS-WSBC-121
/// @param op Operation code.
/// @param a First operand.
/// @param b Second operand.
/// @return Execute checked 64-bit division or remainder rejecting zero and minimum / -1.
inline std::int64_t vmI64DivRem(std::uint8_t op, std::int64_t a, std::int64_t b)
{
    const bool minDiv { (a == std::numeric_limits<std::int64_t>::min()) && (b == -1) };
    if ((b == 0) || minDiv) {
        throw std::range_error("i64 out of range");
    }
    return (op == 14U) ? (a / b) : (a % b);
}

/// @brief Execute one checked 64-bit signed integer arithmetic operation.
/// @satisfies VICTORIOS-WSBC-121
/// @param op Operation code.
/// @param a First operand.
/// @param b Second operand.
/// @return Execute one checked 64-bit signed integer arithmetic operation.
inline std::int64_t vmI64Op(std::uint8_t op, std::int64_t a, std::int64_t b)
{
    std::int64_t out { 0 };
    bool ov { false };
    if (op == 9U) {
        ov = __builtin_sub_overflow(static_cast<std::int64_t>(0), a, &out);
    } else if (op == 11U) {
        ov = __builtin_add_overflow(a, b, &out);
    } else if (op == 12U) {
        ov = __builtin_sub_overflow(a, b, &out);
    } else if (op == 13U) {
        ov = __builtin_mul_overflow(a, b, &out);
    } else {
        return vmI64DivRem(op, a, b);
    }
    if (ov) {
        throw std::range_error("i64 out of range");
    }
    return out;
}

/// @brief Narrow one signed 64-bit integer to signed 32-bit with bounds checking.
/// @satisfies VICTORIOS-WSBC-121
/// @param value Value.
/// @return Narrow one signed 64-bit integer to signed 32-bit with bounds checking.
inline std::int32_t vmIntFromI64(std::int64_t value)
{
    if ((value < -2147483648LL) || (value > 2147483647LL)) {
        throw std::range_error("int out of range");
    }
    return static_cast<std::int32_t>(value);
}

/// @brief Compare two signed 64-bit integers with relational opcode 16 to 19.
/// @satisfies VICTORIOS-WSBC-121
/// @param op Operation code.
/// @param a First operand.
/// @param b Second operand.
/// @return Compare two signed 64-bit integers with relational opcode 16 to 19.
inline bool vmIntCmp(std::uint8_t op, std::int64_t a, std::int64_t b)
{
    if (op == 16U) {
        return a < b;
    }
    if (op == 17U) {
        return a <= b;
    }
    if (op == 18U) {
        return a > b;
    }
    return a >= b;
}

/// @brief Reject non-finite doubles and normalise negative zero to positive zero.
/// @satisfies VICTORIOS-WSBC-122
/// @param value Value.
/// @return Reject non-finite doubles and normalise negative zero to positive zero.
inline double vmCanonF64(double value)
{
    if (!std::isfinite(value)) {
        throw std::range_error("f64 out of range");
    }
    if (std::fpclassify(value) == FP_ZERO) {
        return 0.0;
    }
    return value;
}

/// @brief Execute one finite `IEEE-754` arithmetic operation.
/// @satisfies VICTORIOS-WSBC-122
/// @param op Operation code.
/// @param a First operand.
/// @param b Second operand.
/// @return Execute one finite `ieee-754` arithmetic operation.
inline double vmF64Op(std::uint8_t op, double a, double b)
{
    if (op == 9U) {
        return vmCanonF64(-a);
    }
    if (op == 11U) {
        return vmCanonF64(a + b);
    }
    if (op == 12U) {
        return vmCanonF64(a - b);
    }
    if (op == 13U) {
        return vmCanonF64(a * b);
    }
    return vmCanonF64(a / b);
}

/// @brief Round one finite double to nearest integer using ties-to-even without fenv.
/// @satisfies VICTORIOS-WSBC-122
/// @param x Input value.
/// @return Round one finite double to nearest integer using ties-to-even without fenv.
inline double vmRne(double x)
{
    const double cx { vmCanonF64(x) };
    if (std::fpclassify(cx) == FP_ZERO) {
        return 0.0;
    }
    const double mag { std::abs(cx) };
    if (mag >= 4503599627370496.0) {
        return cx;
    }
    const double t { std::trunc(mag) };
    const double frac { mag - t };
    double r { t };
    if (frac > 0.5) {
        r = t + 1.0;
    } else if ((!(frac < 0.5)) && (!(frac > 0.5))) {
        if (std::fpclassify(std::fmod(t, 2.0)) != FP_ZERO) {
            r = t + 1.0;
        }
    } else {
        // Fraction strictly below one half keeps truncation.
    }
    return vmCanonF64(std::signbit(cx) ? -r : r);
}

/// @brief Evaluate tolerance comparison using Dekker magnitude-ordered two-sum.
/// @satisfies VICTORIOS-WSBC-122
/// @param a First operand.
/// @param b Second operand.
/// @param tol Tol.
/// @return Evaluate tolerance comparison using dekker magnitude-ordered two-sum.
inline bool vmNear(double a, double b, double tol)
{
    const double ca { vmCanonF64(a) };
    const double cb { vmCanonF64(b) };
    const double ct { vmCanonF64(tol) };
    if (ct < 0.0) {
        throw std::range_error("negative tolerance");
    }
    const std::uint64_t ba { std::bit_cast<std::uint64_t>(ca) };
    const std::uint64_t bb { std::bit_cast<std::uint64_t>(cb) };
    if (ba == bb) {
        return true;
    }
    const double x { (ca >= cb) ? ca : cb };
    const double y { (ca >= cb) ? -cb : -ca };
    const double s { x + y };
    if (!std::isfinite(s)) {
        return false;
    }
    const double e { (std::abs(x) >= std::abs(y)) ? (y - (s - x)) : (x - (s - y)) };
    if (s < ct) {
        return true;
    }
    if (s > ct) {
        return false;
    }
    return e <= 0.0;
}

/// @brief Convert one finite double to signed 32-bit integer after range checking.
/// @satisfies VICTORIOS-WSBC-122
/// @param r R.
/// @return Convert one finite double to signed 32-bit integer after range checking.
inline std::int32_t vmF64ToInt(double r)
{
    if (!std::isfinite(r) || (r < -2147483648.0) || (r > 2147483647.0)) {
        throw std::range_error("int out of range");
    }
    return static_cast<std::int32_t>(r);
}

/// @brief Convert one finite double to signed 64-bit integer after range checking.
/// @satisfies VICTORIOS-WSBC-122
/// @param r R.
/// @return Convert one finite double to signed 64-bit integer after range checking.
inline std::int64_t vmF64ToI64(double r)
{
    if (!std::isfinite(r) || (r < -9223372036854775808.0) || (r >= 9223372036854775808.0)) {
        throw std::range_error("i64 out of range");
    }
    return static_cast<std::int64_t>(r);
}

/// @brief Round one double according to numeric intrinsic mode 0 to 3.
/// @satisfies VICTORIOS-WSBC-122
/// @param mode Mode.
/// @param val Val.
/// @return Round one double according to numeric intrinsic mode 0 to 3.
inline double vmRoundMode(std::uint32_t mode, double val)
{
    if (mode == 0U) {
        return std::trunc(val);
    }
    if (mode == 1U) {
        return std::floor(val);
    }
    if (mode == 2U) {
        return std::ceil(val);
    }
    return vmRne(val);
}

/// @brief Execute one numeric intrinsic call (ids 1 to 14).
/// @satisfies VICTORIOS-WSBC-122
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Execute one numeric intrinsic call (ids 1 to 14).
inline VmValue vmNumericIntrinsic(std::uint32_t id, const std::vector<VmValue>& args)
{
    const double x { std::get<2>(args[0U].storage()) };
    if (id <= 2U) {
        if (id == 1U) {
            return VmValue { VmStorage { 2, 0, vmCanonF64(std::abs(x)), {}, {}, {} } };
        }
        return VmValue { VmStorage {
            3, vmNear(x, std::get<2>(args[1U].storage()), std::get<2>(args[2U].storage())) ? 1 : 0, 0.0, {}, {}, {} } };
    }
    if (id <= 6U) {
        const bool isToF64 { (id % 2U) == 0U };
        if (isToF64) {
            return VmValue { VmStorage {
                2, 0, vmCanonF64(static_cast<double>(std::get<1>(args[0U].storage()))), {}, {}, {} } };
        }
        const std::int64_t n { (id == 3U) ? std::get<1>(args[0U].storage())
                                          : vmIntFromI64(std::get<1>(args[0U].storage())) };
        return VmValue { VmStorage { (id == 3U) ? 1 : 0, n, 0.0, {}, {}, {} } };
    }
    const bool toI32 { id <= 10U };
    const double rounded { vmRoundMode(toI32 ? (id - 7U) : (id - 11U), x) };
    const std::int64_t out { toI32 ? static_cast<std::int64_t>(vmF64ToInt(rounded)) : vmF64ToI64(rounded) };
    return VmValue { VmStorage { toI32 ? 0 : 1, out, 0.0, {}, {}, {} } };
}

} // namespace wsbc
