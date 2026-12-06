/**
 * @file WasmGltfScanner.hpp
 * @brief Freestanding, zero-libc glTF 2.0 / GLB v2 header validator and top-level JSON array counter.
 */
#ifndef BGL_WASM_GLTF_SCANNER_HPP
#define BGL_WASM_GLTF_SCANNER_HPP

#include "wasm/WasmAllocator.hpp"
#include <cstddef>
#include <cstdint>

namespace bgl::wasm_detail {

/** @brief Non-owning span over immutable glTF/JSON bytes inside WASM memory. */
struct ByteSpan {
    const uint8_t* ptr{nullptr};
    size_t len{0};
};

[[nodiscard]] inline uint32_t ReadU32LE(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) | (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

[[nodiscard]] inline bool IsJsonWhitespace(uint8_t ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r';
}

[[nodiscard]] inline bool SpanStartsWith(ByteSpan span, size_t pos, const char* lit, size_t litLen) noexcept {
    if (pos > span.len || litLen > (span.len - pos)) {
        return false;
    }
    for (size_t i = 0; i < litLen; ++i) {
        if (span.ptr[pos + i] != static_cast<uint8_t>(lit[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline size_t SkipWhitespace(ByteSpan span, size_t pos) noexcept {
    while (pos < span.len && IsJsonWhitespace(span.ptr[pos])) {
        ++pos;
    }
    return pos;
}

/** @brief Counts elements inside a JSON array starting at `openBracketPos` ('['). */
[[nodiscard]] inline int CountArrayAtBracket(ByteSpan json, size_t openBracketPos) noexcept {
    int elems = 0;
    size_t arrDepth = 1u;
    size_t objDepth = 0u;
    bool arrStr = false;
    bool arrEsc = false;
    bool sawContent = false;
    for (size_t k = openBracketPos + 1u; k < json.len; ++k) {
        const uint8_t c = json.ptr[k];
        if (arrStr) {
            if (arrEsc) {
                arrEsc = false;
            } else if (c == '\\') {
                arrEsc = true;
            } else if (c == '"') {
                arrStr = false;
            }
            continue;
        }
        if (c == '"') {
            arrStr = true;
            if (arrDepth == 1u && objDepth == 0u) {
                sawContent = true;
            }
        } else if (c == '[') {
            if (arrDepth == 1u && objDepth == 0u) {
                sawContent = true;
            }
            ++arrDepth;
        } else if (c == ']') {
            --arrDepth;
            if (arrDepth == 0u && objDepth == 0u) {
                return sawContent ? (elems + 1) : 0;
            }
            if (arrDepth == 0u) {
                return 0;
            }
        } else if (c == '{') {
            if (arrDepth == 1u && objDepth == 0u) {
                sawContent = true;
            }
            ++objDepth;
        } else if (c == '}') {
            if (objDepth == 0u) {
                return 0;
            }
            --objDepth;
        } else if (c == ',' && arrDepth == 1u && objDepth == 0u) {
            ++elems;
        } else if (arrDepth == 1u && objDepth == 0u && !IsJsonWhitespace(c)) {
            sawContent = true;
        }
    }
    return 0;
}

/** @brief Counts the elements of a root-level glTF JSON array property such as `"nodes"`. */
[[nodiscard]] inline int CountArrayElementsForKey(ByteSpan json, const char* quotedKey, size_t keyLen) noexcept {
    size_t depth = 0;
    bool inString = false;
    bool escaped = false;

    if (json.len <= keyLen + 2u) {
        return 0;
    }
    for (size_t i = 0; i < json.len - (keyLen + 2u); ++i) {
        const uint8_t ch = json.ptr[i];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                inString = false;
            }
            continue;
        }

        if (ch == '"') {
            if (depth == 1u && SpanStartsWith(json, i, quotedKey, keyLen)) {
                size_t j = SkipWhitespace(json, i + keyLen);
                if (j < json.len && json.ptr[j] == ':') {
                    j = SkipWhitespace(json, j + 1u);
                    if (j < json.len && json.ptr[j] == '[') {
                        return CountArrayAtBracket(json, j);
                    }
                }
            }
            inString = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
        } else if ((ch == '}' || ch == ']') && depth > 0u) {
            --depth;
        }
    }
    return 0;
}

/** @brief Validates and slices the JSON payload out of a GLB v2 container or plain glTF JSON buffer. */
[[nodiscard]] inline ByteSpan ExtractGltfJsonSlice(const uint8_t* data, size_t len) noexcept {
    if (!data || len < 4u || !IsRangeInWasmMemory(data, len)) {
        return {};
    }
    if (len >= 20u && ReadU32LE(data) == 0x46546C67u) {
        const uint32_t version = ReadU32LE(data + 4);
        const uint32_t totalLen = ReadU32LE(data + 8);
        if (version != 2u || totalLen < 20u || static_cast<size_t>(totalLen) > len) {
            return {};
        }
        const uint32_t chunkLen = ReadU32LE(data + 12);
        const uint32_t chunkType = ReadU32LE(data + 16);
        if (chunkType == 0x4E4F534Au && static_cast<size_t>(chunkLen) <= static_cast<size_t>(totalLen) - 20u) {
            return {data + 20, static_cast<size_t>(chunkLen)};
        }
        return {};
    }
    const size_t start = SkipWhitespace({data, len}, 0u);
    if (start >= len || data[start] != '{') {
        return {};
    }
    return {data + start, len - start};
}

} // namespace bgl::wasm_detail

#endif // BGL_WASM_GLTF_SCANNER_HPP
