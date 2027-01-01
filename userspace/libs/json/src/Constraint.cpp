// REQ-007, REQ-010, REQ-011, REQ-015 / JSON-005.
#include "json/Constraint.hpp"

#include <algorithm>
#include <utility>

/// @brief JSON pushdown-automaton value transition implementation.
namespace json {

/// @brief Shared pushdown-automaton primitive step transitions.
namespace detail {

/// @brief Reports whether `ch` is a single-character JSON escape letter.
/// @param[in] byte Candidate escape byte after backslash.
/// @return `true` for standard single-character JSON escapes.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isSimpleEscapeByte(unsigned char byte) noexcept
{
    return (byte == '"') || (byte == '\\') || (byte == '/') || (byte == 'b') || (byte == 'f') || (byte == 'n')
        || (byte == 'r') || (byte == 't');
}

/// @brief Returns the expected UTF-8 continuation byte count for a lead byte.
/// @param[in] byte Leading non-ASCII UTF-8 byte.
/// @return Continuation byte count in `[1, 3]`, or `0` for an invalid lead byte.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] std::uint8_t utf8ContinuationCount(unsigned char byte) noexcept
{
    if (((byte & 0xE0U) == 0xC0U) && (byte >= 0xC2U))
        return 1;
    if ((byte & 0xF0U) == 0xE0U)
        return 2;
    if (((byte & 0xF8U) == 0xF0U) && (byte <= 0xF4U))
        return 3;
    return 0;
}

/// @brief Reports whether an array frame accepts leading insignificant whitespace.
/// @param[in] phase Current array sub-state.
/// @return `true` when whitespace is valid before the next token.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isArrayWsPhase(ArrPhase phase) noexcept
{
    return (phase == ArrPhase::ExpectOpen) || (phase == ArrPhase::FirstOrClose) || (phase == ArrPhase::AfterItem)
        || (phase == ArrPhase::ExpectItem);
}

/// @brief Reports whether an object frame accepts leading insignificant whitespace.
/// @param[in] phase Current object sub-state.
/// @return `true` when whitespace is valid before the next token.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isObjectWsPhase(ObjPhase phase) noexcept
{
    return (phase == ObjPhase::ExpectOpen) || (phase == ObjPhase::FirstOrClose) || (phase == ObjPhase::AfterValue)
        || (phase == ObjPhase::ExpectKey) || (phase == ObjPhase::ExpectColon) || (phase == ObjPhase::ExpectValue);
}

/// @brief Reports whether the top frame accepts insignificant whitespace before its next token.
/// @param[in] top Top frame on the PDA branch stack.
/// @return `true` when leading whitespace is valid in this frame state.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isExpectingValueStart(const JsonConstraint::Frame& top) noexcept
{
    switch (top.kind) {
    case FrameKind::Any:
        return true;
    case FrameKind::Literal:
        return top.pos == 0;
    case FrameKind::String:
        return top.strPhase == StrPhase::ExpectOpen;
    case FrameKind::Number:
        return top.numPhase == NumPhase::Start;
    case FrameKind::Array:
        return isArrayWsPhase(top.arrPhase);
    case FrameKind::Object:
        return isObjectWsPhase(top.objPhase);
    default:
        return false;
    }
}

/// @brief Checks whether the sign of a number prefix is compatible with `[min, max]`.
/// @param[in] isNeg True when the prefix begins with a minus sign.
/// @param[in] node Compiled number schema node.
/// @return `true` when the sign is allowed.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isNumberSignAllowed(bool isNeg, const SchemaNode& node) noexcept
{
    if (isNeg)
        return !node.minimum || (*node.minimum < 0.0);
    return !node.maximum || (*node.maximum >= 0.0);
}

/// @brief Reports whether a `Number` prefix still permits at least one valid number in `[min, max]`.
/// @param[in] buf Current number prefix bytes.
/// @param[in] node Compiled number schema node.
/// @return `true` when valid continuation can exist, `false` to prune.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isNumberPrefixFeasible(std::string_view buf, const SchemaNode& node) noexcept
{
    if (buf.empty())
        return true;
    const bool isNeg = (buf.front() == '-');
    if (!isNumberSignAllowed(isNeg, node))
        return false;
    if ((buf == "-") || (buf.find_first_of(".eE") != std::string_view::npos))
        return true;
    const std::optional<double> val = parseNumberValue(buf);
    if (!val)
        return true;
    return isNeg ? (!node.minimum || (*val >= *node.minimum)) : (!node.maximum || (*val <= *node.maximum));
}

/// @brief Checks whether a finished `Number` literal satisfies schema bounds.
/// @param[in] frame Completed number frame.
/// @param[in] node Compiled number schema node.
/// @return `true` when syntactically complete and within `[minimum, maximum]`.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
[[nodiscard]] bool isNumberComplete(const JsonConstraint::Frame& frame, const SchemaNode& node) noexcept
{
    if ((frame.numPhase != NumPhase::Zero) && (frame.numPhase != NumPhase::IntDigits)
        && (frame.numPhase != NumPhase::FracDigits) && (frame.numPhase != NumPhase::ExpDigits)) {
        return false;
    }
    const std::optional<double> val = parseNumberValue(frame.numBuf);
    if (!val)
        return false;
    if (node.minimum.has_value() && (*val < *node.minimum))
        return false;
    if (node.maximum.has_value() && (*val > *node.maximum))
        return false;
    return true;
}

/// @brief Marks `state` complete when its stack is now empty, popping any finished container frames.
/// @param[in,out] state PDA branch whose top frame just finished.
/// @throws None (noexcept).
/// @satisfies JSON-005-02
void finishTopFrame(JsonConstraint::PdaState& state) noexcept
{
    state.stack.pop_back();
    if (state.stack.empty()) {
        state.done = true;
        return;
    }
    JsonConstraint::Frame& parent = state.stack.back();
    if (parent.kind == FrameKind::Array) {
        ++parent.itemCount;
        parent.arrPhase = ArrPhase::AfterItem;
    } else if (parent.kind == FrameKind::Object) {
        parent.objPhase = ObjPhase::AfterValue;
    }
    // else: intentionally unhandled
}

/// @brief Advances a generic `Any` frame by one leading token byte.
/// @param[in] state Current PDA branch.
/// @param[in] byte First byte of the value token.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning stack frames fails.
/// @satisfies JSON-005-02
void stepAnyFrame(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx)
{
    std::vector<JsonConstraint::Frame> prefix = state.stack;
    prefix.pop_back();
    JsonConstraint::Frame nextFrame;
    if (byte == '{') {
        nextFrame.kind     = FrameKind::Object;
        nextFrame.objPhase = ObjPhase::FirstOrClose;
    } else if (byte == '[') {
        nextFrame.kind     = FrameKind::Array;
        nextFrame.arrPhase = ArrPhase::FirstOrClose;
    } else if (byte == '"') {
        nextFrame.kind     = FrameKind::String;
        nextFrame.strPhase = StrPhase::Body;
    } else if ((byte == 't') || (byte == 'f') || (byte == 'n')) {
        nextFrame.kind   = FrameKind::Literal;
        nextFrame.nodeId = invalidNode;
        nextFrame.pos    = 1;
        nextFrame.keyBuf.push_back(static_cast<char>(byte));
        JsonConstraint::PdaState litState { .stack = std::move(prefix), .wsCount = 0, .done = false };
        litState.stack.push_back(std::move(nextFrame));
        ctx.out.push_back(std::move(litState));
        return;
    } else if ((byte == '-') || isAsciiDigit(byte)) {
        nextFrame.kind = FrameKind::Number;
        nextFrame.numBuf.push_back(static_cast<char>(byte));
        nextFrame.numPhase
            = (byte == '-') ? NumPhase::AfterMinus : (byte == '0' ? NumPhase::Zero : NumPhase::IntDigits);
    } else {
        return;
    }
    if (prefix.size() >= ctx.maxDepth)
        return;
    JsonConstraint::PdaState copy { .stack = std::move(prefix), .wsCount = 0, .done = false };
    copy.stack.push_back(std::move(nextFrame));
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances a generic `null`, `true`, or `false` literal frame.
/// @param[in] state Current PDA branch.
/// @param[in] byte Candidate literal byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-06
void stepAnyLiteral(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx)
{
    static constexpr std::array<std::string_view, 3> kAnyLits { "null", "true", "false" };
    const JsonConstraint::Frame& top = state.stack.back();
    for (const std::string_view lit : kAnyLits) {
        if ((lit.size() <= top.pos) || !lit.starts_with(top.keyBuf)
            || (static_cast<unsigned char>(lit[top.pos]) != byte))
            continue;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().keyBuf.push_back(static_cast<char>(byte));
        copy.stack.back().pos = top.pos + 1;
        if (copy.stack.back().pos == lit.size())
            finishTopFrame(copy);
        ctx.out.push_back(std::move(copy));
        return;
    }
}

/// @brief Advances a `Literal` frame against schema `const`/`enum` or generic literals.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr` for generic `Any`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-06
void stepLiteralFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    if (nodePtr == nullptr) {
        stepAnyLiteral(state, byte, ctx);
        return;
    }
    const JsonConstraint::Frame& top = state.stack.back();
    std::uint64_t nextMask           = 0;
    bool completed                   = false;
    const std::size_t count          = std::min<std::size_t>(nodePtr->literals.size(), 64);
    for (std::size_t i = 0; i < count; ++i) {
        const bool active      = (top.pos == 0) || ((top.litMask & (std::uint64_t { 1 } << i)) != 0);
        const std::string& lit = nodePtr->literals[i];
        if (!active || (top.pos >= lit.size()) || (static_cast<unsigned char>(lit[top.pos]) != byte))
            continue;
        if (top.pos + 1 == lit.size())
            completed = true;
        else
            nextMask |= (std::uint64_t { 1 } << i);
    }
    if (completed) {
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        finishTopFrame(copy);
        ctx.out.push_back(std::move(copy));
    } else if (nextMask != 0) {
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().pos         = top.pos + 1;
        copy.stack.back().litMask     = nextMask;
        ctx.out.push_back(std::move(copy));
    }
    // else: intentionally unhandled
}

/// @brief Advances `ExpectOpen`, `Escape`, or `UnicodeHex` phases of a `String` frame.
/// @param[in] state Current PDA branch.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-06
void stepStringControlPhase(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    if (top.strPhase == StrPhase::ExpectOpen) {
        if (byte != '"')
            return;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().strPhase    = StrPhase::Body;
        ctx.out.push_back(std::move(copy));
        return;
    }
    if (top.strPhase == StrPhase::Escape) {
        if (byte == 'u') {
            JsonConstraint::PdaState copy = state;
            copy.stack.back().strPhase    = StrPhase::UnicodeHex;
            copy.stack.back().hexRem      = 4;
            ctx.out.push_back(std::move(copy));
            return;
        }
        if (isSimpleEscapeByte(byte)) {
            JsonConstraint::PdaState copy = state;
            copy.stack.back().strPhase    = StrPhase::Body;
            ++copy.stack.back().codePoints;
            ctx.out.push_back(std::move(copy));
        }
        return;
    }
    if (!isHexDigit(byte))
        return;
    JsonConstraint::PdaState copy = state;
    JsonConstraint::Frame& frame  = copy.stack.back();
    if (--frame.hexRem == 0) {
        frame.strPhase = StrPhase::Body;
        ++frame.codePoints;
    }
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances a `String` frame body on a non-closing, non-continuation byte.
/// @param[in] state Current PDA branch.
/// @param[in] byte Candidate body byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-06
void stepStringBodyChar(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx)
{
    if (byte < 0x20U)
        return;
    if (byte == '\\') {
        JsonConstraint::PdaState copy = state;
        copy.stack.back().strPhase    = StrPhase::Escape;
        ctx.out.push_back(std::move(copy));
        return;
    }
    if (byte < 0x80U) {
        JsonConstraint::PdaState copy = state;
        ++copy.stack.back().codePoints;
        ctx.out.push_back(std::move(copy));
        return;
    }
    const std::uint8_t rem = utf8ContinuationCount(byte);
    if (rem == 0)
        return;
    JsonConstraint::PdaState copy = state;
    copy.stack.back().utf8Rem     = rem;
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances the `Body` phase of a `String` frame.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-06
void stepStringBody(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top        = state.stack.back();
    const std::size_t minLen                = (nodePtr != nullptr) ? nodePtr->minLen : 0;
    const std::optional<std::size_t> maxLen = (nodePtr != nullptr) ? nodePtr->maxLen : std::nullopt;
    if (top.utf8Rem > 0) {
        if ((byte & 0xC0U) != 0x80U)
            return;
        JsonConstraint::PdaState copy = state;
        if (--copy.stack.back().utf8Rem == 0)
            ++copy.stack.back().codePoints;
        ctx.out.push_back(std::move(copy));
        return;
    }
    if (byte == '"') {
        if (top.codePoints < minLen)
            return;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        finishTopFrame(copy);
        ctx.out.push_back(std::move(copy));
        return;
    }
    if (maxLen.has_value() && (top.codePoints >= *maxLen))
        return;
    stepStringBodyChar(state, byte, ctx);
}

/// @brief Advances a `String` frame by one byte.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-06
void stepStringFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    if (state.stack.back().strPhase == StrPhase::Body)
        stepStringBody(state, nodePtr, byte, ctx);
    else
        stepStringControlPhase(state, byte, ctx);
}

/// @brief Returns the optional transition from a digit-complete integer phase on `.` or `e`/`E`.
/// @param[in] integerOnly True when floating-point suffixes are disallowed.
/// @param[in] byte Candidate byte.
/// @return `Dot`, `ExpSign`, or `std::nullopt`.
/// @throws None (noexcept).
/// @satisfies JSON-005-06
[[nodiscard]] std::optional<NumPhase> nextIntSuffixPhase(bool integerOnly, unsigned char byte) noexcept
{
    if (integerOnly)
        return std::nullopt;
    if (byte == '.')
        return NumPhase::Dot;
    return ((byte == 'e') || (byte == 'E')) ? std::optional<NumPhase>(NumPhase::ExpSign) : std::nullopt;
}

/// @brief Computes the next `NumPhase` for integer-part phases (`Start`..`IntDigits`).
/// @param[in] phase Current number phase.
/// @param[in] integerOnly Whether fractional and exponent parts are forbidden.
/// @param[in] byte Candidate byte.
/// @return Next `NumPhase`, or `std::nullopt` when rejected.
/// @throws None (noexcept).
/// @satisfies JSON-005-06
[[nodiscard]] std::optional<NumPhase> nextNumberIntPhase(NumPhase phase, bool integerOnly, unsigned char byte) noexcept
{
    if ((phase == NumPhase::Start) && (byte == '-'))
        return NumPhase::AfterMinus;
    if ((phase == NumPhase::Start) || (phase == NumPhase::AfterMinus)) {
        if (byte == '0')
            return NumPhase::Zero;
        return ((byte >= '1') && (byte <= '9')) ? std::optional<NumPhase>(NumPhase::IntDigits) : std::nullopt;
    }
    if ((phase == NumPhase::IntDigits) && isAsciiDigit(byte))
        return NumPhase::IntDigits;
    if ((phase == NumPhase::Zero) || (phase == NumPhase::IntDigits))
        return nextIntSuffixPhase(integerOnly, byte);
    return std::nullopt;
}

/// @brief Computes the next `NumPhase` for fractional and exponent phases (`Dot`..`ExpDigits`).
/// @param[in] phase Current number phase.
/// @param[in] byte Candidate byte.
/// @return Next `NumPhase`, or `std::nullopt` when rejected.
/// @throws None (noexcept).
/// @satisfies JSON-005-06
[[nodiscard]] std::optional<NumPhase> nextNumberFracExpPhase(NumPhase phase, unsigned char byte) noexcept
{
    if (phase == NumPhase::FracDigits) {
        if (isAsciiDigit(byte))
            return NumPhase::FracDigits;
        return ((byte == 'e') || (byte == 'E')) ? std::optional<NumPhase>(NumPhase::ExpSign) : std::nullopt;
    }
    if ((phase == NumPhase::ExpSign) && ((byte == '+') || (byte == '-')))
        return NumPhase::ExpFirstDigit;
    if (phase == NumPhase::Dot)
        return isAsciiDigit(byte) ? std::optional<NumPhase>(NumPhase::FracDigits) : std::nullopt;
    return isAsciiDigit(byte) ? std::optional<NumPhase>(NumPhase::ExpDigits) : std::nullopt;
}

/// @brief Reports whether `phase` belongs to the integer part of a number literal.
/// @param[in] phase Current number phase.
/// @return `true` for `Start`, `AfterMinus`, `Zero`, or `IntDigits`.
/// @throws None (noexcept).
/// @satisfies JSON-005-06
[[nodiscard]] bool isNumberIntPhase(NumPhase phase) noexcept
{
    return (phase == NumPhase::Start) || (phase == NumPhase::AfterMinus) || (phase == NumPhase::Zero)
        || (phase == NumPhase::IntDigits);
}

/// @brief Handles a terminating delimiter byte after a completed `Number` frame.
/// @param[in] state Current PDA branch.
/// @param[in] numNode Compiled number schema node.
/// @param[in] byte Terminating delimiter or whitespace byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning or stepping states fails.
/// @satisfies JSON-005-07
void stepNumberTerminator(
    const JsonConstraint::PdaState& state, const SchemaNode& numNode, unsigned char byte, StepContext& ctx)
{
    if (!isNumberComplete(state.stack.back(), numNode))
        return;
    JsonConstraint::PdaState popped = state;
    popped.wsCount                  = 0;
    finishTopFrame(popped);
    if (isJsonWs(byte)) {
        ctx.out.push_back(std::move(popped));
        return;
    }
    stepBranchByte(popped, byte, ctx);
}

/// @brief Advances a `Number` frame by one byte, including delimiter re-consumption.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-07
void stepNumberFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    const SchemaNode dummyNum { .kind = NodeKind::Number };

    const SchemaNode& numNode = (nodePtr != nullptr) ? *nodePtr : dummyNum;

    if (isValueTerminator(byte)) {
        stepNumberTerminator(state, numNode, byte, ctx);
        return;
    }
    if (top.numBuf.size() >= maxNumberBytes)
        return;

    const std::optional<NumPhase> nextPhase = isNumberIntPhase(top.numPhase)
        ? nextNumberIntPhase(top.numPhase, numNode.integerOnly, byte)
        : nextNumberFracExpPhase(top.numPhase, byte);
    if (!nextPhase)
        return;

    JsonConstraint::PdaState copy = state;
    copy.wsCount                  = 0;
    copy.stack.back().numPhase    = *nextPhase;
    copy.stack.back().numBuf.push_back(static_cast<char>(byte));
    if (!isNumberPrefixFeasible(copy.stack.back().numBuf, numNode))
        return;
    if (numNode.integerOnly && (*nextPhase == NumPhase::Zero) && !isNumberComplete(copy.stack.back(), numNode))
        return;
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances an `Array` frame in `AfterItem` phase on `]` or `,`.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate delimiter byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-07
void stepArrayAfterItem(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top          = state.stack.back();
    const std::size_t minItems                = (nodePtr != nullptr) ? nodePtr->minLen : 0;
    const std::optional<std::size_t> maxItems = (nodePtr != nullptr) ? nodePtr->maxLen : std::nullopt;
    if ((byte == ']') && (top.itemCount >= minItems)) {
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        finishTopFrame(copy);
        ctx.out.push_back(std::move(copy));
    } else if ((byte == ',') && (!maxItems || (top.itemCount < *maxItems))) {
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().arrPhase    = ArrPhase::ExpectItem;
        ctx.out.push_back(std::move(copy));
    }
    // else: intentionally unhandled
}

/// @brief Spawns an array element frame and advances it by one byte.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte First byte of the new array element.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning or spawning states fails.
/// @satisfies JSON-005-07
void stepArraySpawnItem(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top          = state.stack.back();
    const std::optional<std::size_t> maxItems = (nodePtr != nullptr) ? nodePtr->maxLen : std::nullopt;
    if ((maxItems.has_value() && (top.itemCount >= *maxItems)) || (state.stack.size() >= ctx.maxDepth))
        return;
    std::vector<JsonConstraint::PdaState> spawned;
    StepContext spawnCtx { .schema = ctx.schema, .maxDepth = ctx.maxDepth, .out = spawned };
    pushNodeStates((nodePtr != nullptr) ? nodePtr->itemNode : invalidNode, state.stack, 0, spawnCtx);
    for (const JsonConstraint::PdaState& spawnedState : spawned)
        stepBranchByte(spawnedState, byte, ctx);
}

/// @brief Advances an `Array` frame by one byte.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning or spawning states fails.
/// @satisfies JSON-005-07
void stepArrayFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    if (top.arrPhase == ArrPhase::ExpectOpen) {
        if (byte == '[') {
            JsonConstraint::PdaState copy = state;
            copy.wsCount                  = 0;
            copy.stack.back().arrPhase    = ArrPhase::FirstOrClose;
            ctx.out.push_back(std::move(copy));
        }
        return;
    }
    if (top.arrPhase == ArrPhase::AfterItem) {
        stepArrayAfterItem(state, nodePtr, byte, ctx);
        return;
    }
    if ((top.arrPhase == ArrPhase::FirstOrClose) && (byte == ']')) {
        if ((nodePtr == nullptr) || (nodePtr->minLen == 0)) {
            JsonConstraint::PdaState copy = state;
            copy.wsCount                  = 0;
            finishTopFrame(copy);
            ctx.out.push_back(std::move(copy));
        }
        return;
    }
    stepArraySpawnItem(state, nodePtr, byte, ctx);
}

/// @brief Advances an `Object` frame when expecting a key opening quote.

/// @brief Maps a non-union `NodeKind` to its runtime `FrameKind`.
/// @param[in] kind Compiled schema node kind.
/// @return Corresponding runtime frame kind.
/// @throws None (noexcept).
/// @satisfies JSON-005-07
[[nodiscard]] FrameKind nodeKindToFrameKind(NodeKind kind) noexcept
{
    switch (kind) {
    case NodeKind::Literals:
        return FrameKind::Literal;
    case NodeKind::String:
        return FrameKind::String;
    case NodeKind::Number:
        return FrameKind::Number;
    case NodeKind::Array:
        return FrameKind::Array;
    case NodeKind::Object:
        return FrameKind::Object;
    case NodeKind::Any:
    case NodeKind::AnyOf:
        return FrameKind::Any;
    default:
        return FrameKind::Any;
    }
}

/// @brief Appends a single new PDA branch with one pushed frame to `outStates`.
/// @param[in] prefixStack Parent frame stack prefix.
/// @param[in] wsCount Current consecutive whitespace count.
/// @param[in] kind Frame kind to push.
/// @param[in] nodeId Associated compiled schema node ID.
/// @param[in,out] outStates Destination state list.
/// @throws std::bad_alloc when cloning the stack fails.
/// @satisfies JSON-005-07
void pushSingleFrame(const std::vector<JsonConstraint::Frame>& prefixStack, std::uint8_t wsCount, FrameKind kind,
    NodeId nodeId, std::vector<JsonConstraint::PdaState>& outStates)
{
    outStates.push_back(JsonConstraint::PdaState { .stack = prefixStack, .wsCount = wsCount, .done = false });
    outStates.back().stack.push_back(JsonConstraint::Frame { .kind = kind, .nodeId = nodeId });
}

/// @satisfies JSON-005-07
void pushNodeStates(
    NodeId nodeId, const std::vector<JsonConstraint::Frame>& prefixStack, std::uint8_t wsCount, StepContext& ctx)
{
    if ((ctx.out.size() >= maxLiveBranches) || (prefixStack.size() >= ctx.maxDepth))
        return;
    std::vector<NodeId> work;
    std::vector<bool> visited(ctx.schema.nodes.size(), false);
    work.push_back(nodeId);
    while (!work.empty() && (ctx.out.size() < maxLiveBranches)) {
        const NodeId curNodeId = work.back();
        work.pop_back();
        if ((curNodeId == invalidNode) || (curNodeId >= ctx.schema.nodes.size())) {
            pushSingleFrame(prefixStack, wsCount, FrameKind::Any, invalidNode, ctx.out);
            continue;
        }
        if (visited[curNodeId])
            continue;
        visited[curNodeId]     = true;
        const SchemaNode& node = ctx.schema.nodes[curNodeId];
        if (node.kind == NodeKind::AnyOf) {
            for (std::size_t idx = node.branches.size(); idx > 0; --idx)
                work.push_back(node.branches[idx - 1]);
            continue;
        }
        pushSingleFrame(prefixStack, wsCount, nodeKindToFrameKind(node.kind), curNodeId, ctx.out);
    }
}

} // namespace detail

} // namespace json
