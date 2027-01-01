#include "../../../json/src/Parser.cpp"
#include "../../../json/src/Schema.cpp"
#include "../../../json/src/Serializer.cpp"
#include "../../../json/src/Value.cpp"
#include "../../src/Completion.cpp"
#include "../../src/Editor.cpp"
#include "../../src/EnvGuard.cpp"
#include "../../src/History.cpp"
#include "../../src/SafeIo.cpp"
#include "../../src/Sha256.cpp"
#include "../../src/Vt100.cpp"

#include "lineedit/Completion.hpp"
#include "lineedit/Editor.hpp"
#include "lineedit/EnvGuard.hpp"
#include "lineedit/History.hpp"
#include "lineedit/SafeIo.hpp"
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

    const std::string sanitised { lineedit::sanitiseTerminalText(input) };
    for (const char ch : sanitised) {
        const std::uint8_t byte { static_cast<std::uint8_t>(ch) };
        if ((byte < 0x20U) || (byte == 0x7FU)) {
            std::abort();
        }
    }

    const std::vector<std::string> menu { std::string(input) };
    const lineedit::RenderFrame frame { "> ", input, size / 2U, input, nullptr, &menu, 0U, 0U };
    const std::size_t cols { static_cast<std::size_t>(data[0] % 160U) };
    const std::string rendered { lineedit::Vt100Renderer::renderFrame(frame, cols) };
    if (rendered.empty()) {
        std::abort();
    }
    return 0;
}
