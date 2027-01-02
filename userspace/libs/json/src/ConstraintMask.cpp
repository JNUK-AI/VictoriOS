// REQ-007, REQ-010, REQ-011, REQ-015 / JSON-005.
#include "json/Constraint.hpp"

#include <algorithm>
#include <utility>

/// @brief JSON object stepping and token-masking interface implementation.
namespace json {

/// @brief Object-frame and branch-dispatch transition functions.
namespace detail {

/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-04
void stepObjectExpectKey(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    if (byte != '"')
        return;
    const JsonConstraint::Frame& top = state.stack.back();
    const bool allowAddl             = (nodePtr != nullptr) ? nodePtr->allowAdditional : true;
    if (!allowAddl && (nodePtr != nullptr)) {
        std::uint64_t matchMask = 0;
        for (std::size_t i = 0; i < nodePtr->properties.size(); ++i) {
            const bool seen = (top.seenMask & (std::uint64_t { 1 } << i)) != 0;
            if (!seen && (nodePtr->properties[i].keyJson.size() > 1))
                matchMask |= (std::uint64_t { 1 } << i);
        }
        if (matchMask == 0)
            return;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().objPhase    = ObjPhase::KeyLiteral;
        copy.stack.back().pos         = 1;
        copy.stack.back().litMask     = matchMask;
        ctx.out.push_back(std::move(copy));
        return;
    }
    JsonConstraint::PdaState copy = state;
    copy.wsCount                  = 0;
    copy.stack.back().objPhase    = ObjPhase::KeyBodyStr;
    copy.stack.back().keyBuf.clear();
    copy.stack.back().utf8Rem = 0;
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances an `Object` frame in `KeyLiteral` phase for closed schemas.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node.
/// @param[in] byte Candidate key byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-04
void stepObjectKeyLiteral(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    if (nodePtr == nullptr)
        return;
    const JsonConstraint::Frame& top = state.stack.back();
    std::uint64_t nextMask           = 0;
    std::optional<std::size_t> completedIdx;
    for (std::size_t i = 0; i < nodePtr->properties.size(); ++i) {
        if ((top.litMask & (std::uint64_t { 1 } << i)) == 0)
            continue;
        const std::string& keyJson = nodePtr->properties[i].keyJson;
        if ((top.pos >= keyJson.size()) || (static_cast<unsigned char>(keyJson[top.pos]) != byte))
            continue;
        if (top.pos + 1 == keyJson.size())
            completedIdx = i;
        else
            nextMask |= (std::uint64_t { 1 } << i);
    }
    if (completedIdx) {
        JsonConstraint::PdaState copy   = state;
        copy.wsCount                    = 0;
        copy.stack.back().objPhase      = ObjPhase::ExpectColon;
        copy.stack.back().activePropIdx = *completedIdx;
        copy.stack.back().seenMask |= (std::uint64_t { 1 } << *completedIdx);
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

/// @brief Advances an `Object` frame in `KeyEscape` or `KeyUnicodeHex` phase.
/// @param[in] state Current PDA branch.
/// @param[in] byte Candidate escape or hex byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-04
void stepObjectKeyEscapeOrHex(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx)
{
    if (state.stack.back().objPhase == ObjPhase::KeyEscape) {
        if (byte == 'u') {
            JsonConstraint::PdaState copy = state;
            copy.stack.back().keyBuf.push_back('u');
            copy.stack.back().objPhase = ObjPhase::KeyUnicodeHex;
            copy.stack.back().hexRem   = 4;
            ctx.out.push_back(std::move(copy));
            return;
        }
        if (isSimpleEscapeByte(byte)) {
            JsonConstraint::PdaState copy = state;
            copy.stack.back().keyBuf.push_back(static_cast<char>(byte));
            copy.stack.back().objPhase = ObjPhase::KeyBodyStr;
            ctx.out.push_back(std::move(copy));
        }
        return;
    }
    if (!isHexDigit(byte))
        return;
    JsonConstraint::PdaState copy = state;
    JsonConstraint::Frame& frame  = copy.stack.back();
    frame.keyBuf.push_back(static_cast<char>(byte));
    if (--frame.hexRem == 0)
        frame.objPhase = ObjPhase::KeyBodyStr;
    ctx.out.push_back(std::move(copy));
}

/// @brief Closes an open-object key string and resolves any matching declared property.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when decoding key escapes or cloning state fails.
/// @satisfies JSON-005-04
void stepObjectKeyBodyClose(const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    std::size_t propIdx              = (nodePtr != nullptr) ? nodePtr->properties.size() : 0;
    if ((nodePtr != nullptr) && !nodePtr->properties.empty()) {
        std::string decoded;
        if (!decodeKeyEscapes(top.keyBuf, decoded))
            return;
        for (std::size_t i = 0; i < nodePtr->properties.size(); ++i) {
            if (nodePtr->properties[i].key != decoded)
                continue;
            if ((i < maxClosedObjectProps) && ((top.seenMask & (std::uint64_t { 1 } << i)) != 0))
                return;
            propIdx = i;
            break;
        }
    }
    JsonConstraint::PdaState copy   = state;
    copy.wsCount                    = 0;
    copy.stack.back().objPhase      = ObjPhase::ExpectColon;
    copy.stack.back().activePropIdx = propIdx;
    if ((nodePtr != nullptr) && (propIdx < nodePtr->properties.size()) && (propIdx < maxClosedObjectProps))
        copy.stack.back().seenMask |= (std::uint64_t { 1 } << propIdx);
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances an `Object` frame in `KeyBodyStr` phase.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate key byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-04
void stepObjectKeyBody(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    if (top.utf8Rem > 0) {
        if ((byte & 0xC0U) != 0x80U)
            return;
        JsonConstraint::PdaState copy = state;
        copy.stack.back().keyBuf.push_back(static_cast<char>(byte));
        --copy.stack.back().utf8Rem;
        ctx.out.push_back(std::move(copy));
        return;
    }
    if (byte == '"') {
        stepObjectKeyBodyClose(state, nodePtr, ctx);
        return;
    }
    if (byte == '\\') {
        JsonConstraint::PdaState copy = state;
        copy.stack.back().keyBuf.push_back('\\');
        copy.stack.back().objPhase = ObjPhase::KeyEscape;
        ctx.out.push_back(std::move(copy));
        return;
    }
    if (byte < 0x20U)
        return;
    if (byte < 0x80U) {
        JsonConstraint::PdaState copy = state;
        copy.stack.back().keyBuf.push_back(static_cast<char>(byte));
        ctx.out.push_back(std::move(copy));
        return;
    }
    const std::uint8_t rem = utf8ContinuationCount(byte);
    if (rem == 0)
        return;
    JsonConstraint::PdaState copy = state;
    copy.stack.back().keyBuf.push_back(static_cast<char>(byte));
    copy.stack.back().utf8Rem = rem;
    ctx.out.push_back(std::move(copy));
}

/// @brief Advances an `Object` frame in `AfterValue` phase.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate delimiter (`}` or `,`).
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-04
void stepObjectAfterValue(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    const bool allowAddl             = (nodePtr != nullptr) ? nodePtr->allowAdditional : true;
    const std::uint64_t reqMask      = (nodePtr != nullptr) ? nodePtr->requiredMask : 0;
    const std::uint64_t allMask      = (nodePtr != nullptr) ? nodePtr->allPropsMask : 0;
    const bool hasRemainingDeclared  = (nodePtr != nullptr) && ((top.seenMask & allMask) != allMask);
    if (byte == '}') {
        if ((top.seenMask & reqMask) != reqMask)
            return;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        finishTopFrame(copy);
        ctx.out.push_back(std::move(copy));
        return;
    }
    if ((byte == ',') && (allowAddl || hasRemainingDeclared)) {
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().objPhase    = ObjPhase::ExpectKey;
        ctx.out.push_back(std::move(copy));
    }
}

/// @brief Advances an `Object` frame in `ExpectColon` or `ExpectValue` phase.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning or spawning states fails.
/// @satisfies JSON-005-04
void stepObjectColonOrValue(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    const JsonConstraint::Frame& top = state.stack.back();
    if (top.objPhase == ObjPhase::ExpectColon) {
        if (byte != ':')
            return;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        copy.stack.back().objPhase    = ObjPhase::ExpectValue;
        ctx.out.push_back(std::move(copy));
        return;
    }
    std::size_t containerDepth = 0U;
    for (const JsonConstraint::Frame& frame : state.stack) {
        if ((frame.kind == FrameKind::Object) || (frame.kind == FrameKind::Array))
            ++containerDepth;
    }
    if (containerDepth >= ctx.maxDepth)
        return;
    NodeId valNode = invalidNode;
    if (nodePtr != nullptr) {
        valNode = (top.activePropIdx < nodePtr->properties.size()) ? nodePtr->properties[top.activePropIdx].schemaNode
                                                                   : nodePtr->additionalNode;
    }
    std::vector<JsonConstraint::PdaState> spawned;
    StepContext spawnCtx { .schema = ctx.schema, .maxDepth = ctx.maxDepth, .out = spawned };
    pushNodeStates(valNode, state.stack, 0, spawnCtx);
    for (const JsonConstraint::PdaState& spawnedState : spawned)
        stepBranchByte(spawnedState, byte, ctx);
}

/// @brief Advances an `Object` frame in `ExpectOpen` or `FirstOrClose` phase.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning the PDA state fails.
/// @satisfies JSON-005-04
void stepObjectOpenOrFirst(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    if (state.stack.back().objPhase == ObjPhase::ExpectOpen) {
        if (byte == '{') {
            JsonConstraint::PdaState copy = state;
            copy.wsCount                  = 0;
            copy.stack.back().objPhase    = ObjPhase::FirstOrClose;
            ctx.out.push_back(std::move(copy));
        }
        return;
    }
    if (byte == '}') {
        if ((nodePtr != nullptr) && (nodePtr->requiredMask != 0))
            return;
        JsonConstraint::PdaState copy = state;
        copy.wsCount                  = 0;
        finishTopFrame(copy);
        ctx.out.push_back(std::move(copy));
        return;
    }
    stepObjectExpectKey(state, nodePtr, byte, ctx);
}

/// @brief Advances an `Object` frame by one byte.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning or spawning states fails.
/// @satisfies JSON-005-04
void stepObjectFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    switch (state.stack.back().objPhase) {
    case ObjPhase::ExpectOpen:
    case ObjPhase::FirstOrClose:
        stepObjectOpenOrFirst(state, nodePtr, byte, ctx);
        return;
    case ObjPhase::AfterValue:
        stepObjectAfterValue(state, nodePtr, byte, ctx);
        return;
    case ObjPhase::ExpectKey:
        stepObjectExpectKey(state, nodePtr, byte, ctx);
        return;
    case ObjPhase::KeyLiteral:
        stepObjectKeyLiteral(state, nodePtr, byte, ctx);
        return;
    case ObjPhase::KeyEscape:
    case ObjPhase::KeyUnicodeHex:
        stepObjectKeyEscapeOrHex(state, byte, ctx);
        return;
    case ObjPhase::KeyBodyStr:
        stepObjectKeyBody(state, nodePtr, byte, ctx);
        return;
    case ObjPhase::ExpectColon:
    case ObjPhase::ExpectValue:
        stepObjectColonOrValue(state, nodePtr, byte, ctx);
        return;
    default:
        return;
    }
}

/// @brief Dispatches a non-whitespace byte to the active top frame handler.
/// @param[in] state Current PDA branch.
/// @param[in] nodePtr Associated schema node, or `nullptr`.
/// @param[in] byte Candidate byte.
/// @param[in,out] ctx Shared step context.
/// @throws std::bad_alloc when cloning or spawning states fails.
/// @satisfies JSON-005-04
void stepBranchDispatch(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx)
{
    switch (state.stack.back().kind) {
    case FrameKind::Any:
        stepAnyFrame(state, byte, ctx);
        return;
    case FrameKind::Literal:
        stepLiteralFrame(state, nodePtr, byte, ctx);
        return;
    case FrameKind::String:
        stepStringFrame(state, nodePtr, byte, ctx);
        return;
    case FrameKind::Number:
        stepNumberFrame(state, nodePtr, byte, ctx);
        return;
    case FrameKind::Array:
        stepArrayFrame(state, nodePtr, byte, ctx);
        return;
    case FrameKind::Object:
        stepObjectFrame(state, nodePtr, byte, ctx);
        return;
    default:
        return;
    }
}

/// @satisfies JSON-005-08
void stepBranchByte(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx)
{
    if (ctx.out.size() >= maxLiveBranches)
        return;

    if (state.done) {
        if (isJsonWs(byte) && (state.wsCount < maxConsecutiveWs)) {
            JsonConstraint::PdaState copy = state;
            ++copy.wsCount;
            ctx.out.push_back(std::move(copy));
        }
        return;
    }
    if (state.stack.empty())
        return;

    const JsonConstraint::Frame& top = state.stack.back();
    if (isJsonWs(byte) && isExpectingValueStart(top)) {
        if (state.wsCount < maxConsecutiveWs) {
            JsonConstraint::PdaState copy = state;
            ++copy.wsCount;
            ctx.out.push_back(std::move(copy));
        }
        return;
    }

    const SchemaNode* nodePtr = ((top.nodeId != invalidNode) && (top.nodeId < ctx.schema.nodes.size()))
        ? &ctx.schema.nodes[top.nodeId]
        : nullptr;
    stepBranchDispatch(state, nodePtr, byte, ctx);
}

} // namespace detail

JsonConstraint::JsonConstraint(std::shared_ptr<const CompiledSchema> schema, std::size_t maxDepth)
    : m_schema(std::move(schema))
    , m_maxDepth(std::max<std::size_t>(1, maxDepth))
{
    reset();
}

JsonConstraint::~JsonConstraint() noexcept                           = default;
JsonConstraint::JsonConstraint(const JsonConstraint&)                = default;
JsonConstraint& JsonConstraint::operator=(const JsonConstraint&)     = default;
JsonConstraint::JsonConstraint(JsonConstraint&&) noexcept            = default;
JsonConstraint& JsonConstraint::operator=(JsonConstraint&&) noexcept = default;

void JsonConstraint::reset()
{
    m_states.clear();
    const std::vector<Frame> empty;
    detail::StepContext ctx { .schema = *m_schema, .maxDepth = m_maxDepth, .out = m_states };
    detail::pushNodeStates(m_schema->rootNode, empty, 0, ctx);
}

bool JsonConstraint::canFeed(std::string_view bytes) const
{
    if (bytes.empty())
        return !m_states.empty();
    std::vector<PdaState> current = m_states;
    std::vector<PdaState> next;
    for (const char raw : bytes) {
        next.clear();
        const auto byte = static_cast<unsigned char>(raw);
        detail::StepContext ctx { .schema = *m_schema, .maxDepth = m_maxDepth, .out = next };
        for (const PdaState& st : current) {
            detail::stepBranchByte(st, byte, ctx);
            if (next.size() >= detail::maxLiveBranches)
                break;
        }
        if (next.empty())
            return false;
        current.swap(next);
    }
    return !current.empty();
}

bool JsonConstraint::feed(std::string_view bytes)
{
    if (bytes.empty())
        return !m_states.empty();
    std::vector<PdaState> current = m_states;
    std::vector<PdaState> next;
    for (const char raw : bytes) {
        next.clear();
        const auto byte = static_cast<unsigned char>(raw);
        detail::StepContext ctx { .schema = *m_schema, .maxDepth = m_maxDepth, .out = next };
        for (const PdaState& st : current) {
            detail::stepBranchByte(st, byte, ctx);
            if (next.size() >= detail::maxLiveBranches)
                break;
        }
        if (next.empty())
            return false;
        current.swap(next);
    }
    m_states.swap(current);
    return true;
}

bool JsonConstraint::isComplete() const noexcept
{
    for (const PdaState& st : m_states) {
        if (st.done)
            return true;
        if ((st.stack.size() == 1) && (st.stack.back().kind == detail::FrameKind::Number)) {
            const Frame& frame = st.stack.back();
            const detail::SchemaNode dummyNum { .kind = detail::NodeKind::Number };

            const detail::SchemaNode& numNode
                = ((frame.nodeId != detail::invalidNode) && (frame.nodeId < m_schema->nodes.size()))
                ? m_schema->nodes[frame.nodeId]
                : dummyNum;
            if (detail::isNumberComplete(frame, numNode))
                return true;
        }
    }
    return false;
}

std::array<std::uint64_t, 4> JsonConstraint::allowedFirstBytes() const
{
    std::array<std::uint64_t, 4> mask {};
    std::vector<PdaState> probe;
    probe.reserve(detail::maxLiveBranches);
    detail::StepContext ctx { .schema = *m_schema, .maxDepth = m_maxDepth, .out = probe };
    for (std::size_t b = 0; b < 256; ++b) {
        probe.clear();
        const auto byte = static_cast<unsigned char>(b);
        bool ok         = false;
        for (const PdaState& st : m_states) {
            detail::stepBranchByte(st, byte, ctx);
            if (!probe.empty()) {
                ok = true;
                break;
            }
        }
        if (ok)
            mask[b >> 6U] |= (std::uint64_t { 1 } << (b & 63U));
    }
    return mask;
}

/// @satisfies JSON-005-08
std::string_view describeConstraintError(ConstraintErrorCode code) noexcept
{
    switch (code) {
    case ConstraintErrorCode::InvalidSchema:
        return "Invalid JSON Schema definition for constrained decoding";
    case ConstraintErrorCode::UnsupportedSchema:
        return "JSON Schema exceeds bounded constrained decoding limits";
    case ConstraintErrorCode::MaxDepthExceeded:
        return "JSON Schema nesting or $ref depth exceeded limit";
    default:
        return "Unknown JSON Schema constraint error";
    }
}

/// @satisfies JSON-005-08
JsonConstraint makeJsonObjectConstraint(std::size_t maxDepth)
{
    auto compiled = std::make_shared<JsonConstraint::CompiledSchema>();
    detail::SchemaNode root;
    root.kind            = detail::NodeKind::Object;
    root.allowAdditional = true;
    root.additionalNode  = detail::invalidNode;
    compiled->rootNode   = 0;
    compiled->nodes.push_back(std::move(root));
    return JsonConstraint(std::move(compiled), maxDepth);
}

} // namespace json
