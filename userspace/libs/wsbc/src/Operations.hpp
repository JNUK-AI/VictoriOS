#pragma once

#include "Numeric.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// @brief Subtract one unit from the shared budget or trap with budget_exhausted.
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
inline void vmCharge(std::int64_t& budgetLeft)
{
    if (budgetLeft <= 0) {
        throw std::runtime_error("budget_exhausted");
    }
    --budgetLeft;
}

/// @brief Subtract count units from the shared budget without underflow.
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
/// @param count Count.
inline void vmChargeN(std::int64_t& budgetLeft, std::uint64_t count)
{
    if (count > static_cast<std::uint64_t>(budgetLeft)) {
        throw std::runtime_error("budget_exhausted");
    }
    budgetLeft = budgetLeft - static_cast<std::int64_t>(count);
}

/// @brief Build an Option value with tag 0 for None or tag 1 for Some.
/// @satisfies VICTORIOS-WSBC-123
/// @param hasVal Has val.
/// @param payload Payload.
/// @return Build an option value with tag 0 for none or tag 1 for some.
inline VmValue vmMakeOption(bool hasVal, const VmValue& payload)
{
    const std::uint64_t enc { hasVal ? ((1ULL << 32U) | 1ULL) : 0ULL };
    return VmValue { VmStorage { 8, static_cast<std::int64_t>(enc), 0.0, hasVal ? u"Some" : u"None", {},
        hasVal ? std::vector<VmValue> { payload } : std::vector<VmValue> {} } };
}

/// @brief Execute one pure `UTF-16` text slice or code-unit lookup operation.
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
/// @param s Input sequence.
/// @param start Start.
/// @param end End.
/// @return Execute one pure `utf-16` text slice or code-unit lookup operation.
inline VmValue vmTextSlice(std::int64_t& budgetLeft, const VmValue& s, std::int64_t start, std::int64_t end)
{
    const std::int64_t len { static_cast<std::int64_t>(std::get<3>(s.storage()).size()) };
    if ((start < 0) || (end < start) || (end > len)) {
        return vmMakeOption(false, VmValue {});
    }
    const std::uint64_t span { static_cast<std::uint64_t>(end - start) };
    if (span == 0ULL) {
        return vmMakeOption(true, makeVmText(u""));
    }
    vmChargeN(budgetLeft, span);
    return vmMakeOption(true,
        makeVmText(std::get<3>(s.storage()).substr(static_cast<std::size_t>(start), static_cast<std::size_t>(span))));
}

/// @brief Execute one `UTF-16` text contains, starts_with, or ends_with query.
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param s Input sequence.
/// @param pat Pat.
/// @return Execute one `utf-16` text contains, starts_with, or ends_with query.
inline VmValue vmTextMatch(std::int64_t& budgetLeft, std::uint32_t id, const VmValue& s, const VmValue& pat)
{
    const std::size_t sl { std::get<3>(s.storage()).size() };
    const std::size_t pl { std::get<3>(pat.storage()).size() };
    if ((pl == 0U) || (pl > sl)) {
        return VmValue { VmStorage { 3, (pl == 0U) ? 1 : 0, 0.0, {}, {}, {} } };
    }
    if (id == 18U) {
        vmChargeN(budgetLeft, static_cast<std::uint64_t>(sl));
        const bool hit { std::get<3>(s.storage()).find(std::get<3>(pat.storage())) != std::u16string::npos };
        return VmValue { VmStorage { 3, hit ? 1 : 0, 0.0, {}, {}, {} } };
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(pl));
    const std::size_t off { (id == 19U) ? 0U : (sl - pl) };
    const bool hit { std::get<3>(s.storage()).compare(off, pl, std::get<3>(pat.storage())) == 0 };
    return VmValue { VmStorage { 3, hit ? 1 : 0, 0.0, {}, {}, {} } };
}

/// @brief Execute List::concat or List::slice intrinsic operations.
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Execute list::concat or list::slice intrinsic operations.
inline VmValue vmListConcatOrSlice(std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args)
{
    const VmValue& xs { args[0U] };
    const std::size_t len { std::get<5>(xs.storage()).size() };
    if (id == 38U) {
        const std::uint64_t total { static_cast<std::uint64_t>(len)
            + static_cast<std::uint64_t>(std::get<5>(args[1U].storage()).size()) };
        if (total == 0ULL) {
            return xs;
        }
        vmChargeN(budgetLeft, total);
        VmStorage storage { 6, 0, 0.0, {}, {}, std::get<5>(xs.storage()) };
        std::get<5>(storage).insert(
            std::get<5>(storage).end(), std::get<5>(args[1U].storage()).begin(), std::get<5>(args[1U].storage()).end());
        return VmValue { std::move(storage) };
    }
    const std::int64_t s { std::get<1>(args[1U].storage()) };
    const std::int64_t e { std::get<1>(args[2U].storage()) };
    if ((s < 0) || (e < s) || (static_cast<std::size_t>(e) > len)) {
        return vmMakeOption(false, VmValue {});
    }
    VmStorage storage { 6, 0, 0.0, {}, {}, {} };
    if (e > s) {
        vmChargeN(budgetLeft, static_cast<std::uint64_t>(e - s));
        std::get<5>(storage).assign(std::get<5>(xs.storage()).begin() + s, std::get<5>(xs.storage()).begin() + e);
    }
    return vmMakeOption(true, VmValue { std::move(storage) });
}

/// @brief Execute one pure List intrinsic (ids 34 to 39) with exact budget charging.
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Execute one pure list intrinsic (ids 34 to 39) with exact budget charging.
inline VmValue vmListOp(std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args)
{
    const VmValue& xs { args[0U] };
    const std::size_t len { std::get<5>(xs.storage()).size() };
    if (id <= 35U) {
        const std::int64_t n { (id == 34U) ? static_cast<std::int64_t>(len) : ((len == 0U) ? 1 : 0) };
        return VmValue { VmStorage { (id == 34U) ? 0 : 3, n, 0.0, {}, {}, {} } };
    }
    if (id == 36U) {
        const std::int64_t idx { std::get<1>(args[1U].storage()) };
        const bool oob { (idx < 0) || (static_cast<std::size_t>(idx) >= len) };
        return oob ? vmMakeOption(false, VmValue {})
                   : vmMakeOption(true, std::get<5>(xs.storage())[static_cast<std::size_t>(idx)]);
    }
    if (id == 37U) {
        vmChargeN(budgetLeft, static_cast<std::uint64_t>(len + 1U));
        VmStorage storage { 6, 0, 0.0, {}, {}, std::get<5>(xs.storage()) };
        std::get<5>(storage).push_back(args[1U]);
        return VmValue { std::move(storage) };
    }
    return vmListConcatOrSlice(budgetLeft, id, args);
}

/// @brief Convert a list of integers into bytes with pre-scan budget charging.
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param xs Xs.
/// @return Convert a list of integers into bytes with pre-scan budget charging.
inline VmValue vmBytesFromList(std::int64_t& budgetLeft, const VmValue& xs)
{
    const std::size_t n { std::get<5>(xs.storage()).size() };
    if (n == 0U) {
        return vmMakeOption(true, makeVmBytes({}));
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(n));
    std::vector<std::uint8_t> raw;
    raw.reserve(n);
    for (const VmValue& item : std::get<5>(xs.storage())) {
        if ((std::get<1>(item.storage()) < 0) || (std::get<1>(item.storage()) > 255)) {
            return vmMakeOption(false, VmValue {});
        }
        raw.push_back(static_cast<std::uint8_t>(std::get<1>(item.storage())));
    }
    return vmMakeOption(true, makeVmBytes(raw));
}

/// @brief Convert bytes into a list of integers in range 0 to 255.
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param bs Bs.
/// @return Convert bytes into a list of integers in range 0 to 255.
inline VmValue vmBytesToList(std::int64_t& budgetLeft, const VmValue& bs)
{
    const std::size_t n { std::get<4>(bs.storage()).size() };
    VmStorage storage { 6, 0, 0.0, {}, {}, {} };
    if (n == 0U) {
        return VmValue { std::move(storage) };
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(n));
    std::get<5>(storage).reserve(n);
    for (const std::uint8_t byte : std::get<4>(bs.storage())) {
        std::get<5>(storage).push_back(VmValue { VmStorage { 0, static_cast<std::int64_t>(byte), 0.0, {}, {}, {} } });
    }
    return VmValue { std::move(storage) };
}

/// @brief Append one validated Unicode scalar code point as `UTF-8` bytes.
/// @satisfies VICTORIOS-WSBC-124
/// @param out Destination.
/// @param cp Cp.
inline void vmPushUtf8Cp(std::vector<std::uint8_t>& out, std::uint32_t cp)
{
    if (cp <= 0x7FU) {
        out.push_back(static_cast<std::uint8_t>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<std::uint8_t>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<std::uint8_t>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<std::uint8_t>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<std::uint8_t>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<std::uint8_t>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<std::uint8_t>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<std::uint8_t>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<std::uint8_t>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<std::uint8_t>(0x80U | (cp & 0x3FU)));
    }
}

/// @brief Encode `UTF-16` text into strict `RFC 3629` `UTF-8` bytes.
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param s Input sequence.
/// @return Encode `utf-16` text into strict `rfc 3629` `utf-8` bytes.
inline VmValue vmBytesFromUtf8(std::int64_t& budgetLeft, const VmValue& s)
{
    const std::size_t n { std::get<3>(s.storage()).size() };
    if (n == 0U) {
        return vmMakeOption(true, makeVmBytes({}));
    }
    if (static_cast<std::uint64_t>(n) > static_cast<std::uint64_t>(budgetLeft)) {
        throw std::runtime_error("budget_exhausted");
    }
    std::vector<std::uint8_t> out;
    for (std::size_t i { 0U }; i < n; ++i) {
        const std::uint32_t u { static_cast<std::uint16_t>(std::get<3>(s.storage())[i]) };
        if ((u >= 0xDC00U) && (u <= 0xDFFFU)) {
            vmChargeN(budgetLeft, static_cast<std::uint64_t>(n));
            return vmMakeOption(false, VmValue {});
        }
        if ((u >= 0xD800U) && (u <= 0xDBFFU)) {
            const bool badTrail { ((i + 1U) >= n)
                || (static_cast<std::uint16_t>(std::get<3>(s.storage())[i + 1U]) < 0xDC00U)
                || (static_cast<std::uint16_t>(std::get<3>(s.storage())[i + 1U]) > 0xDFFFU) };
            if (badTrail) {
                vmChargeN(budgetLeft, static_cast<std::uint64_t>(n));
                return vmMakeOption(false, VmValue {});
            }
            const std::uint32_t u2 { static_cast<std::uint16_t>(std::get<3>(s.storage())[i + 1U]) };
            vmPushUtf8Cp(out, 0x10000U + (((u - 0xD800U) << 10U) | (u2 - 0xDC00U)));
            i += 1U;
        } else {
            vmPushUtf8Cp(out, u);
        }
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(out.size()));
    return vmMakeOption(true, makeVmBytes(out));
}

/// @brief Decode one strict `RFC 3629` `UTF-8` sequence at index pos.
/// @satisfies VICTORIOS-WSBC-124
/// @param raw Raw input.
/// @param pos Pos.
/// @param cp Cp.
/// @return Decode one strict `rfc 3629` `utf-8` sequence at index pos.
inline bool vmDecodeOneUtf8(const std::vector<std::uint8_t>& raw, std::size_t& pos, std::uint32_t& cp)
{
    const std::uint32_t b0 { static_cast<std::uint32_t>(raw[pos]) };
    if (b0 <= 0x7FU) {
        cp = b0;
        pos += 1U;
        return true;
    }
    if ((b0 < 0xC2U) || (b0 > 0xF4U)) {
        return false;
    }
    const std::size_t len { 2U + static_cast<std::size_t>(b0 >= 0xE0U) + static_cast<std::size_t>(b0 >= 0xF0U) };
    if ((raw.size() - pos) < len) {
        return false;
    }
    static constexpr std::uint32_t kMasks[5] { 0U, 0U, 0x1FU, 0x0FU, 0x07U };
    static constexpr std::uint32_t kMinCp[5] { 0U, 0U, 0x80U, 0x800U, 0x10000U };
    std::uint32_t acc { b0 & kMasks[len] };
    for (std::size_t k { 1U }; k < len; ++k) {
        const std::uint32_t bx { static_cast<std::uint32_t>(raw[pos + k]) };
        if ((bx & 0xC0U) != 0x80U) {
            return false;
        }
        acc = (acc << 6U) | (bx & 0x3FU);
    }
    const bool badSurrogate { (acc >= 0xD800U) && (acc <= 0xDFFFU) };
    if ((acc < kMinCp[len]) || (acc > 0x10FFFFU) || badSurrogate) {
        return false;
    }
    cp = acc;
    pos += len;
    return true;
}

/// @brief Decode strict `RFC 3629` `UTF-8` bytes into `UTF-16` text code units.
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param bs Bs.
/// @return Decode strict `rfc 3629` `utf-8` bytes into `utf-16` text code units.
inline VmValue vmBytesToUtf8(std::int64_t& budgetLeft, const VmValue& bs)
{
    const std::size_t n { std::get<4>(bs.storage()).size() };
    if (n == 0U) {
        return vmMakeOption(true, makeVmText(u""));
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(n));
    std::u16string out;
    std::size_t i { 0U };
    while (i < n) {
        std::uint32_t cp { 0U };
        if (!vmDecodeOneUtf8(std::get<4>(bs.storage()), i, cp)) {
            return vmMakeOption(false, VmValue {});
        }
        if (cp <= 0xFFFFU) {
            out.push_back(static_cast<char16_t>(cp));
        } else {
            const std::uint32_t adj { cp - 0x10000U };
            out.push_back(static_cast<char16_t>(0xD800U | (adj >> 10U)));
            out.push_back(static_cast<char16_t>(0xDC00U | (adj & 0x3FFU)));
        }
    }
    return vmMakeOption(true, makeVmText(out));
}

/// @brief Slice one byte sequence after bounds checking.
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param bs Bs.
/// @param s Input sequence.
/// @param e E.
/// @return Slice one byte sequence after bounds checking.
inline VmValue vmBytesSlice(std::int64_t& budgetLeft, const VmValue& bs, std::int64_t s, std::int64_t e)
{
    const std::int64_t len { static_cast<std::int64_t>(std::get<4>(bs.storage()).size()) };
    if ((s < 0) || (e < s) || (e > len)) {
        return vmMakeOption(false, VmValue {});
    }
    if (e == s) {
        return vmMakeOption(true, makeVmBytes({}));
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(e - s));
    return vmMakeOption(true,
        makeVmBytes(
            std::vector<std::uint8_t>(std::get<4>(bs.storage()).begin() + s, std::get<4>(bs.storage()).begin() + e)));
}

/// @brief Execute direct byte inspection and mutation intrinsics (ids 23 to 27, 30).
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Execute direct byte inspection and mutation intrinsics (ids 23 to 27, 30).
inline VmValue vmBytesSimpleOp(std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args)
{
    if (id == 23U) {
        return makeVmBytes({});
    }
    const VmValue& bs { args[0U] };
    const std::size_t n { std::get<4>(bs.storage()).size() };
    if (id == 24U) {
        return VmValue { VmStorage { 0, static_cast<std::int64_t>(n), 0.0, {}, {}, {} } };
    }
    if (id == 25U) {
        return VmValue { VmStorage { 3, static_cast<std::int64_t>(n == 0U), 0.0, {}, {}, {} } };
    }
    if (id == 26U) {
        const std::int64_t idx { std::get<1>(args[1U].storage()) };
        if ((idx < 0) || (static_cast<std::size_t>(idx) >= n)) {
            return vmMakeOption(false, VmValue {});
        }
        return vmMakeOption(true,
            VmValue {
                VmStorage { 0, static_cast<std::int64_t>(std::get<4>(bs.storage())[static_cast<std::size_t>(idx)]), 0.0,
                    {}, {}, {} } });
    }
    if (id == 27U) {
        if ((std::get<1>(args[1U].storage()) < 0) || (std::get<1>(args[1U].storage()) > 255)) {
            return vmMakeOption(false, VmValue {});
        }
        vmChargeN(budgetLeft, static_cast<std::uint64_t>(n + 1U));
        std::vector<std::uint8_t> out { std::get<4>(bs.storage()) };
        out.push_back(static_cast<std::uint8_t>(std::get<1>(args[1U].storage())));
        return vmMakeOption(true, makeVmBytes(out));
    }
    const std::uint64_t total { static_cast<std::uint64_t>(n)
        + static_cast<std::uint64_t>(std::get<4>(args[1U].storage()).size()) };
    if (total == 0ULL) {
        return bs;
    }
    vmChargeN(budgetLeft, total);
    std::vector<std::uint8_t> out { std::get<4>(bs.storage()) };
    out.insert(out.end(), std::get<4>(args[1U].storage()).begin(), std::get<4>(args[1U].storage()).end());
    return makeVmBytes(out);
}

/// @brief Execute one pure Bytes intrinsic (ids 23 to 33).
/// @satisfies VICTORIOS-WSBC-124
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Execute one pure bytes intrinsic (ids 23 to 33).
inline VmValue vmBytesOp(std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args)
{
    if ((id <= 27U) || (id == 30U)) {
        return vmBytesSimpleOp(budgetLeft, id, args);
    }
    const VmValue& bs { args[0U] };
    switch (id) {
    case 28U:
        return vmBytesFromList(budgetLeft, bs);
    case 29U:
        return vmBytesToList(budgetLeft, bs);
    case 31U:
        return vmBytesSlice(budgetLeft, bs, std::get<1>(args[1U].storage()), std::get<1>(args[2U].storage()));
    case 32U:
        return vmBytesFromUtf8(budgetLeft, bs);
    default:
        return vmBytesToUtf8(budgetLeft, bs);
    }
}

/// @brief Compare two scalar map keys without charging budget units.
/// @satisfies VICTORIOS-WSBC-125
/// @param a First operand.
/// @param c C.
/// @return Compare two scalar map keys without charging budget units.
inline int vmCmpKeyRaw(const VmValue& a, const VmValue& c)
{
    if (std::get<0>(a.storage()) == 4) {
        return (std::get<3>(a.storage()) < std::get<3>(c.storage()))
            ? -1
            : static_cast<int>(std::get<3>(a.storage()) > std::get<3>(c.storage()));
    }
    if (std::get<0>(a.storage()) != 5) {
        return (std::get<1>(a.storage()) < std::get<1>(c.storage()))
            ? -1
            : static_cast<int>(std::get<1>(a.storage()) > std::get<1>(c.storage()));
    }
    if (std::get<4>(a.storage()) == std::get<4>(c.storage())) {
        return 0;
    }
    return (std::get<4>(a.storage()) < std::get<4>(c.storage())) ? -1 : 1;
}

/// @brief Compare two scalar map keys while charging byte comparisons for bytes keys.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param a First operand.
/// @param c C.
/// @return Compare two scalar map keys while charging byte comparisons for bytes keys.
inline int vmCmpKey(std::int64_t& budgetLeft, const VmValue& a, const VmValue& c)
{
    if (std::get<0>(a.storage()) != 5) {
        return vmCmpKeyRaw(a, c);
    }
    const std::size_t minLen { (std::get<4>(a.storage()).size() < std::get<4>(c.storage()).size())
            ? std::get<4>(a.storage()).size()
            : std::get<4>(c.storage()).size() };
    for (std::size_t i { 0U }; i < minLen; ++i) {
        vmCharge(budgetLeft);
        if (std::get<4>(a.storage())[i] != std::get<4>(c.storage())[i]) {
            return (std::get<4>(a.storage())[i] < std::get<4>(c.storage())[i]) ? -1 : 1;
        }
    }
    return (std::get<4>(a.storage()).size() < std::get<4>(c.storage()).size())
        ? -1
        : ((std::get<4>(a.storage()).size() > std::get<4>(c.storage()).size()) ? 1 : 0);
}

/// @brief Sort flattened map key-value pairs canonically and reject duplicate keys.
/// @satisfies VICTORIOS-WSBC-125
/// @param flatPairs Flat pairs.
inline void vmSortMap(std::vector<VmValue>& flatPairs)
{
    std::vector<std::pair<VmValue, VmValue>> pairs;
    const std::size_t count { flatPairs.size() / 2U };
    pairs.reserve(count);
    for (std::size_t i { 0U }; i < count; ++i) {
        pairs.emplace_back(std::move(flatPairs[i * 2U]), std::move(flatPairs[(i * 2U) + 1U]));
    }
    std::sort(
        pairs.begin(), pairs.end(), [](const std::pair<VmValue, VmValue>& x, const std::pair<VmValue, VmValue>& y) {
            return vmCmpKeyRaw(x.first, y.first) < 0;
        });
    for (std::size_t i { 1U }; i < pairs.size(); ++i) {
        if (vmCmpKeyRaw(pairs[i - 1U].first, pairs[i].first) == 0) {
            throw std::runtime_error("invalid_data");
        }
    }
    flatPairs.clear();
    for (std::pair<VmValue, VmValue>& kv : pairs) {
        flatPairs.push_back(std::move(kv.first));
        flatPairs.push_back(std::move(kv.second));
    }
}

/// @brief Binary-search a canonical map for key with unsigned midpoint shifts.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param mapVal Map val.
/// @param key Key.
/// @param found Found.
/// @return Binary-search a canonical map for key with unsigned midpoint shifts.
inline std::size_t vmMapFind(std::int64_t& budgetLeft, const VmValue& mapVal, const VmValue& key, bool& found)
{
    std::size_t lo { 0U };
    std::size_t hi { std::get<5>(mapVal.storage()).size() / 2U };
    found = false;
    while (lo < hi) {
        const std::size_t mid { lo + ((hi - lo) >> 1U) };
        vmCharge(budgetLeft);
        const int cmp { vmCmpKey(budgetLeft, std::get<5>(mapVal.storage())[mid * 2U], key) };
        if (cmp == 0) {
            found = true;
            return mid;
        }
        if (cmp < 0) {
            lo = mid + 1U;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/// @brief Apply Map::set or Map::remove after binary search position lookup.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @param pos Pos.
/// @param found Found.
/// @return Apply map::set or map::remove after binary search position lookup.
inline VmValue vmMapMutate(
    std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args, std::size_t pos, bool found)
{
    const VmValue& m { args[0U] };
    const std::size_t len { std::get<5>(m.storage()).size() / 2U };
    VmStorage storage { 9, 0, 0.0, {}, {}, {} };
    if (id == 45U) {
        if (!found) {
            return m;
        }
        if (len > 1U) {
            vmChargeN(budgetLeft, static_cast<std::uint64_t>(len - 1U));
        }
        for (std::size_t i { 0U }; i < len; ++i) {
            if (i != pos) {
                std::get<5>(storage).push_back(std::get<5>(m.storage())[i * 2U]);
                std::get<5>(storage).push_back(std::get<5>(m.storage())[(i * 2U) + 1U]);
            }
        }
        return VmValue { std::move(storage) };
    }
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(found ? len : (len + 1U)));
    if (found) {
        std::get<5>(storage)                  = std::get<5>(m.storage());
        std::get<5>(storage)[(pos * 2U) + 1U] = args[2U];
        return VmValue { std::move(storage) };
    }
    for (std::size_t i { 0U }; i < pos; ++i) {
        std::get<5>(storage).push_back(std::get<5>(m.storage())[i * 2U]);
        std::get<5>(storage).push_back(std::get<5>(m.storage())[(i * 2U) + 1U]);
    }
    std::get<5>(storage).push_back(args[1U]);
    std::get<5>(storage).push_back(args[2U]);
    for (std::size_t i { pos }; i < len; ++i) {
        std::get<5>(storage).push_back(std::get<5>(m.storage())[i * 2U]);
        std::get<5>(storage).push_back(std::get<5>(m.storage())[(i * 2U) + 1U]);
    }
    return VmValue { std::move(storage) };
}

/// @brief Execute one pure Map intrinsic (ids 40 to 47) preserving canonical order.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Execute one pure map intrinsic (ids 40 to 47) preserving canonical order.
inline VmValue vmMapOp(std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args)
{
    const VmValue& m { args[0U] };
    const std::size_t len { std::get<5>(m.storage()).size() / 2U };
    if (id == 40U) {
        return VmValue { VmStorage { 0, static_cast<std::int64_t>(len), 0.0, {}, {}, {} } };
    }
    if (id == 41U) {
        return VmValue { VmStorage { 3, (len == 0U) ? 1 : 0, 0.0, {}, {}, {} } };
    }
    if (id >= 46U) {
        VmStorage storage { 6, 0, 0.0, {}, {}, {} };
        if (len > 0U) {
            vmChargeN(budgetLeft, static_cast<std::uint64_t>(len));
            for (std::size_t i { 0U }; i < len; ++i) {
                std::get<5>(storage).push_back(std::get<5>(m.storage())[(i * 2U) + (id - 46U)]);
            }
        }
        return VmValue { std::move(storage) };
    }
    bool found { false };
    const std::size_t pos { (len == 0U) ? 0U : vmMapFind(budgetLeft, m, args[1U], found) };
    if (id == 42U) {
        return VmValue { VmStorage { 3, found ? 1 : 0, 0.0, {}, {}, {} } };
    }
    if (id == 43U) {
        return vmMakeOption(found, found ? std::get<5>(m.storage())[(pos * 2U) + 1U] : VmValue {});
    }
    return vmMapMutate(budgetLeft, id, args, pos, found);
}

/// @brief Compare one scalar, text, or byte leaf with exact charges.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param a First operand.
/// @param c C.
/// @return Compare one scalar, text, or byte leaf with exact charges.
inline bool vmEqLeaf(std::int64_t& budgetLeft, const VmValue& a, const VmValue& c)
{
    if (std::get<0>(a.storage()) == 2) {
        throw std::runtime_error("invalid_data");
    }
    if (std::get<0>(a.storage()) == 4) {
        return std::get<3>(a.storage()) == std::get<3>(c.storage());
    }
    if (std::get<0>(a.storage()) != 5) {
        return std::get<1>(a.storage()) == std::get<1>(c.storage());
    }
    if (std::get<4>(a.storage()).size() != std::get<4>(c.storage()).size()) {
        return false;
    }
    for (std::size_t i { 0U }; i < std::get<4>(a.storage()).size(); ++i) {
        vmCharge(budgetLeft);
        if (std::get<4>(a.storage())[i] != std::get<4>(c.storage())[i]) {
            return false;
        }
    }
    return true;
}

/// @brief Compare one node and push its first cursor frame onto the worklist.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param a First operand.
/// @param c C.
/// @param stack Stack.
/// @return Compare one node and push its first cursor frame onto the worklist.
inline bool vmEqStep(std::int64_t& budgetLeft, const VmValue& a, const VmValue& c,
    std::vector<std::tuple<const VmValue*, const VmValue*, std::size_t, std::uint8_t, std::uint8_t>>& stack)
{
    if (std::get<0>(a.storage()) != std::get<0>(c.storage())) {
        return false;
    }
    if (std::get<0>(a.storage()) <= 5) {
        return vmEqLeaf(budgetLeft, a, c);
    }
    if (std::get<0>(a.storage()) == 8) {
        vmCharge(budgetLeft);
        if (std::get<1>(a.storage()) != std::get<1>(c.storage())) {
            return false;
        }
        if ((static_cast<std::uint64_t>(std::get<1>(a.storage())) >> 32U) != 0ULL) {
            stack.emplace_back(&std::get<5>(a.storage())[0U], &std::get<5>(c.storage())[0U], 0U, 0U, 0U);
        }
        return true;
    }
    if ((std::get<0>(a.storage()) != 6) && (std::get<0>(a.storage()) != 7) && (std::get<0>(a.storage()) != 9)) {
        throw std::runtime_error("invalid_data");
    }
    if (std::get<5>(a.storage()).size() != std::get<5>(c.storage()).size()) {
        return false;
    }
    if (!std::get<5>(a.storage()).empty()) {
        stack.emplace_back(&a, &c, 0U, (std::get<0>(a.storage()) == 9) ? 2U : 1U, 0U);
    }
    return true;
}

/// @brief Compare two equatable values with ascending index-cursor frames.
/// @satisfies VICTORIOS-WSBC-125
/// @param budgetLeft Budget left.
/// @param left Left.
/// @param right Right.
/// @return Compare two equatable values with ascending index-cursor frames.
inline bool vmEq(std::int64_t& budgetLeft, const VmValue& left, const VmValue& right)
{
    std::vector<std::tuple<const VmValue*, const VmValue*, std::size_t, std::uint8_t, std::uint8_t>> stack { { &left,
        &right, 0U, 0U, 0U } };
    while (!stack.empty()) {
        const decltype(stack)::value_type cur { stack.back() };
        stack.pop_back();
        const std::uint8_t kind { std::get<3>(cur) };
        if (kind == 0U) {
            if (!vmEqStep(budgetLeft, *std::get<0>(cur), *std::get<1>(cur), stack)) {
                return false;
            }
            continue;
        }
        const VmValue& a { *std::get<0>(cur) };
        const VmValue& c { *std::get<1>(cur) };
        const std::size_t index { std::get<2>(cur) };
        const std::size_t stride { (kind == 2U) ? 2U : 1U };
        if (index >= (std::get<5>(a.storage()).size() / stride)) {
            continue;
        }
        if (kind == 1U) {
            vmCharge(budgetLeft);
            stack.emplace_back(&a, &c, index + 1U, 1U, 0U);
            stack.emplace_back(&std::get<5>(a.storage())[index], &std::get<5>(c.storage())[index], 0U, 0U, 0U);
            continue;
        }
        if (std::get<4>(cur) == 0U) {
            vmCharge(budgetLeft);
            stack.emplace_back(&a, &c, index, 2U, 1U);
            stack.emplace_back(
                &std::get<5>(a.storage())[index * 2U], &std::get<5>(c.storage())[index * 2U], 0U, 0U, 0U);
        } else {
            stack.emplace_back(&a, &c, index + 1U, 2U, 0U);
            stack.emplace_back(
                &std::get<5>(a.storage())[(index * 2U) + 1U], &std::get<5>(c.storage())[(index * 2U) + 1U], 0U, 0U, 0U);
        }
    }
    return true;
}

/// @brief Dispatch one `UTF-16` text intrinsic call (ids 15 to 22).
/// @satisfies VICTORIOS-WSBC-123
/// @param budgetLeft Budget left.
/// @param id Operation identifier.
/// @param args Positional arguments.
/// @return Dispatch one `utf-16` text intrinsic call (ids 15 to 22).
inline VmValue vmTextOp(std::int64_t& budgetLeft, std::uint32_t id, const std::vector<VmValue>& args)
{
    const std::u16string& s { std::get<3>(args[0U].storage()) };
    if (id <= 16U) {
        return VmValue { VmStorage { (id == 15U) ? 0 : 3,
            (id == 15U) ? static_cast<std::int64_t>(s.size()) : (s.empty() ? 1 : 0), 0.0, {}, {}, {} } };
    }
    if (id == 17U) {
        const std::uint64_t total { static_cast<std::uint64_t>(s.size())
            + static_cast<std::uint64_t>(std::get<3>(args[1U].storage()).size()) };
        if (total > 2147483647ULL) {
            throw std::range_error("range_error");
        }
        if (total == 0ULL) {
            return args[0U];
        }
        vmChargeN(budgetLeft, total);
        return makeVmText(s + std::get<3>(args[1U].storage()));
    }
    if (id <= 20U) {
        return vmTextMatch(budgetLeft, id, args[0U], args[1U]);
    }
    if (id == 21U) {
        const std::int64_t idx { std::get<1>(args[1U].storage()) };
        return ((idx < 0) || (static_cast<std::size_t>(idx) >= s.size()))
            ? vmMakeOption(false, VmValue {})
            : vmMakeOption(true,
                  VmValue { VmStorage { 0,
                      static_cast<std::int64_t>(static_cast<std::uint16_t>(s[static_cast<std::size_t>(idx)])), 0.0, {},
                      {}, {} } });
    }
    return vmTextSlice(budgetLeft, args[0U], std::get<1>(args[1U].storage()), std::get<1>(args[2U].storage()));
}

} // namespace wsbc
