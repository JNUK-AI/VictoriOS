// REQ-007, REQ-009, REQ-010, REQ-011.
#include "../../src/Quant.cpp"
#include "../../src/QuantIq.cpp"
#include "../../src/Reader.cpp"
#include "../../src/ReaderMetadata.cpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>

/// @brief Bounded `libFuzzer` entry point for `lib/gguf` binary parser and block dequantizers.
/// @details Exercises `gguf::FileView::parse` and all four Herald quantization block decoders
///          (`Q8_0`, `Q4_K`, `Q5_K`, `Q6_K`) under `ASan`/`UBSan` to enforce version, power-of-two
///          alignment, and tensor bounds safety (`REQ-009`, `GGUF v3`, `GgufLoader.tla`).
/// @param[in] data Pointer to fuzzer-supplied byte buffer.
/// @param[in] size Number of bytes in `data`.
/// @return Always `0` per the `libFuzzer` contract.
/// @throws None (aborts on invariant violation).
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const auto bytes = std::as_bytes(std::span<const std::uint8_t>(data, size));

    if (const auto view = gguf::FileView::parse(bytes); view.has_value()) {
        if (view->version() != gguf::supportedVersion)
            std::abort();
        const std::uint64_t align = view->alignment();
        if (align == 0 || (align & (align - 1)) != 0)
            std::abort();

        const std::byte* base = bytes.data();
        const std::byte* end  = base + bytes.size();
        for (const auto& tensor : view->tensors()) {
            const auto slice = view->tensorData(tensor);
            if (!slice.empty()) {
                if (slice.data() < base || slice.data() > end
                    || slice.size() > static_cast<std::size_t>(end - slice.data())) {
                    std::abort();
                }
            }
        }
    }

    if (size >= sizeof(gguf::BlockQ40)) {
        gguf::BlockQ40 blk {};
        std::memcpy(&blk, data, sizeof(blk));
        std::array<float, gguf::q40BlockElements> out {};
        gguf::dequantizeQ40(blk, out);
        gguf::BlockQ40 re {};
        gguf::quantizeQ40(out, re);
        gguf::dequantizeQ40(re, out);
    }
    if (size >= sizeof(gguf::BlockQ80)) {
        gguf::BlockQ80 blk {};
        std::memcpy(&blk, data, sizeof(blk));
        std::array<float, gguf::q80BlockElements> out {};
        gguf::dequantizeQ80(blk, out);
        gguf::BlockQ80 re {};
        gguf::quantizeQ80(out, re);
        gguf::dequantizeQ80(re, out);
    }
    if (size >= sizeof(gguf::BlockQ4K)) {
        gguf::BlockQ4K blk {};
        std::memcpy(&blk, data, sizeof(blk));
        std::array<float, gguf::superBlockElements> out {};
        gguf::dequantizeQ4K(blk, out);
    }
    if (size >= sizeof(gguf::BlockQ5K)) {
        gguf::BlockQ5K blk {};
        std::memcpy(&blk, data, sizeof(blk));
        std::array<float, gguf::superBlockElements> out {};
        gguf::dequantizeQ5K(blk, out);
    }
    if (size >= sizeof(gguf::BlockQ6K)) {
        gguf::BlockQ6K blk {};
        std::memcpy(&blk, data, sizeof(blk));
        std::array<float, gguf::superBlockElements> out {};
        gguf::dequantizeQ6K(blk, out);
    }

    return 0;
}
