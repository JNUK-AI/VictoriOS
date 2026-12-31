#include "lineedit/Completion.hpp"
#include "lineedit/Editor.hpp"
#include "lineedit/EnvGuard.hpp"
#include "lineedit/History.hpp"
#include "lineedit/Sha256.hpp"
#include "lineedit/Vt100.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

/// @brief Bounded libFuzzer target checking VT100 decoding, fuzzy scoring, hashing, and JSON env validation.
/// @param[in] data Fuzzer byte buffer.
/// @param[in] size Buffer length in bytes.
/// @return Always zero per libFuzzer contract.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if ((data == nullptr) || (size == 0U)) {
        return 0;
    }
    const std::string_view input(reinterpret_cast<const char*>(data), size);

    lineedit::Vt100Decoder decoder;
    lineedit::LineBuffer buffer;
    for (std::size_t i { 0U }; i < size; ++i) {
        const auto ev { decoder.feed(data[i]) };
        if (ev.has_value()) {
            if (ev->kind == lineedit::KeyKind::Char) {
                buffer.insertChar(ev->ch);
            } else if (ev->kind == lineedit::KeyKind::Backspace) {
                buffer.backspace();
            } else if (ev->kind == lineedit::KeyKind::Left) {
                buffer.moveLeft();
            } else if (ev->kind == lineedit::KeyKind::Right) {
                buffer.moveRight();
            }
        }
        if (buffer.cursor() > buffer.text().size()) {
            std::abort();
        }
    }

    const std::string digest { lineedit::sha256Hex(input) };
    if (digest.size() != lineedit::kSha256HexLength) {
        std::abort();
    }

    const auto score { lineedit::fuzzyScore(input.substr(0U, size / 2U), input) };
    if (score.has_value() && (*score <= 0)) {
        std::abort();
    }

    const auto patch { lineedit::parseEnvPatchJson(input) };
    if (patch.has_value() && (patch->setVars.size() > size)) {
        std::abort();
    }

    lineedit::CompletionRegistry registry;
    const auto registered { registry.registerSchemaJson(input) };
    if (registered.has_value() && (registry.size() != 1U)) {
        std::abort();
    }
    return 0;
}
