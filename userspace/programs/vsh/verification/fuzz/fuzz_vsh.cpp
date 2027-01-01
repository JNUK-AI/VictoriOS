#include "../../../libs/json/src/Parser.cpp"
#include "../../../libs/json/src/Serializer.cpp"
#include "../../../libs/json/src/Value.cpp"
#include "../../../libs/lineedit/src/SafeIo.cpp"
#include "../../src/Evaluator.cpp"
#include "../../src/Lexer.cpp"
#include "../../src/Parser.cpp"
#include "../../src/Value.cpp"

#include "vsh/Evaluator.hpp"
#include "vsh/Lexer.hpp"
#include "vsh/Parser.hpp"
#include "vsh/Value.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

/// @brief Bounded libFuzzer target exercising vsh lexer, parser, highlighter, and JSON bridge.
/// @param[in] data Fuzzer byte buffer.
/// @param[in] size Buffer length in bytes.
/// @return Always zero per libFuzzer contract.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (data == nullptr) {
        return 0;
    }
    const std::string_view input(reinterpret_cast<const char*>(data), size);

    const auto tokens { vsh::tokenize(input) };
    if (tokens.has_value() && tokens->empty()) {
        std::abort();
    }

    const auto spans { vsh::classifyForHighlight(input, [](std::string_view) { return true; }) };
    for (const lineedit::HighlightSpan& span : spans) {
        if ((span.start + span.length) > size) {
            std::abort();
        }
    }

    const auto parsed { vsh::parse(input) };
    if (parsed.has_value()) {
        if (parsed->root >= parsed->nodes.size()) {
            std::abort();
        }
        vsh::Evaluator eval([](const std::vector<vsh::ResolvedStage>&, const vsh::Value& in) {
            return std::expected<vsh::Value, vsh::ShellError>(in);
        });
        const auto evalRes { eval.evalProgram(*parsed) };
        if ((!evalRes.has_value()) && evalRes.error().kind.empty()) {
            std::abort();
        }
    }

    const auto val { vsh::valueFromJson(input) };
    if (val.has_value()) {
        const auto encoded { vsh::valueToJson(*val) };
        if (!encoded.has_value()) {
            std::abort();
        }
        const std::string ttyOut { vsh::formatValueForTty(*val, (size % 120U) + 1U, true) };
        if (ttyOut.find('\r') != std::string::npos) {
            std::abort();
        }
    }
    return 0;
}
