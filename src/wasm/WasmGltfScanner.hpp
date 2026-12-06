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

/** @brief Parses an ASCII JSON number at `pos`, advancing `outPos`. Returns false on invalid syntax. */
[[nodiscard]] inline bool ParseJsonFloat(ByteSpan json, size_t pos, float& outVal, size_t& outPos) noexcept {
    pos = SkipWhitespace(json, pos);
    if (pos >= json.len) {
        return false;
    }
    bool neg = false;
    if (json.ptr[pos] == '-') {
        neg = true;
        ++pos;
    } else if (json.ptr[pos] == '+') {
        ++pos;
    }
    if (pos >= json.len) {
        return false;
    }
    double val = 0.0;
    bool hasDigits = false;
    while (pos < json.len && json.ptr[pos] >= '0' && json.ptr[pos] <= '9') {
        hasDigits = true;
        val = val * 10.0 + static_cast<double>(json.ptr[pos] - '0');
        ++pos;
    }
    if (pos < json.len && json.ptr[pos] == '.') {
        ++pos;
        double frac = 0.1;
        while (pos < json.len && json.ptr[pos] >= '0' && json.ptr[pos] <= '9') {
            hasDigits = true;
            val += static_cast<double>(json.ptr[pos] - '0') * frac;
            frac *= 0.1;
            ++pos;
        }
    }
    if (!hasDigits) {
        return false;
    }
    if (pos < json.len && (json.ptr[pos] == 'e' || json.ptr[pos] == 'E')) {
        ++pos;
        bool expNeg = false;
        if (pos < json.len && json.ptr[pos] == '-') {
            expNeg = true;
            ++pos;
        } else if (pos < json.len && json.ptr[pos] == '+') {
            ++pos;
        }
        int exp = 0;
        bool hasExpDigits = false;
        while (pos < json.len && json.ptr[pos] >= '0' && json.ptr[pos] <= '9') {
            hasExpDigits = true;
            if (exp < 308) {
                exp = exp * 10 + (json.ptr[pos] - '0');
            }
            ++pos;
        }
        if (!hasExpDigits) {
            return false;
        }
        if (exp > 0) {
            double mul = 1.0;
            for (int e = 0; e < exp; ++e) {
                mul *= 10.0;
            }
            val = expNeg ? (val / mul) : (val * mul);
        }
    }
    const float fval = static_cast<float>(neg ? -val : val);
    if ((fval - fval) != 0.0f) {
        return false;
    }
    outVal = fval;
    outPos = pos;
    return true;
}

/** @brief Parses `[x, y, z]` JSON array starting at `[`, storing 3 floats. */
[[nodiscard]] inline bool ParseVec3ArrayAtBracket(ByteSpan json, size_t bracketPos, float out[3]) noexcept {
    if (bracketPos >= json.len || json.ptr[bracketPos] != '[') {
        return false;
    }
    size_t pos = bracketPos + 1u;
    for (int i = 0; i < 3; ++i) {
        if (!ParseJsonFloat(json, pos, out[i], pos)) {
            return false;
        }
        pos = SkipWhitespace(json, pos);
        if (i < 2) {
            if (pos >= json.len || json.ptr[pos] != ',') {
                return false;
            }
            ++pos;
        }
    }
    pos = SkipWhitespace(json, pos);
    return pos < json.len && json.ptr[pos] == ']';
}

/** @brief Parses a non-negative ASCII JSON integer at `pos`. */
[[nodiscard]] inline bool ParseJsonUint(ByteSpan json, size_t pos, int& outVal) noexcept {
    pos = SkipWhitespace(json, pos);
    if (pos >= json.len || json.ptr[pos] < '0' || json.ptr[pos] > '9') {
        return false;
    }
    int val = 0;
    while (pos < json.len && json.ptr[pos] >= '0' && json.ptr[pos] <= '9') {
        if (val < 1000000) {
            val = val * 10 + (json.ptr[pos] - '0');
        }
        ++pos;
    }
    outVal = val;
    return true;
}

/**
 * @brief Scans root `"accessors"` (`POSITION` indices if present, otherwise finite `VEC3`) and computes scene AABB.
 */
inline void ExtractSceneVec3Bounds(ByteSpan json, float outMin[3], float outMax[3], bool& outHasBounds) noexcept {
    outHasBounds = false;
    constexpr int kMaxPosIdxMask = 256;
    bool isPosAccessor[kMaxPosIdxMask]{};
    bool hasAnyPosIdx = false;

    // Pass 1: collect POSITION accessor indices declared in meshes[].primitives[].attributes.POSITION
    size_t depth = 0u;
    bool inString = false;
    bool escaped = false;
    for (size_t i = 0; i < json.len; ++i) {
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
            if (SpanStartsWith(json, i, "\"POSITION\"", 10u)) {
                size_t j = SkipWhitespace(json, i + 10u);
                if (j < json.len && json.ptr[j] == ':') {
                    int accIdx = -1;
                    if (ParseJsonUint(json, j + 1u, accIdx) && accIdx >= 0 && accIdx < kMaxPosIdxMask) {
                        isPosAccessor[accIdx] = true;
                        hasAnyPosIdx = true;
                    }
                }
            }
            inString = true;
        }
    }

    // Pass 2: aggregate min/max for POSITION accessors (or fallback to any valid VEC3 accessor)
    depth = 0u;
    inString = false;
    escaped = false;
    bool inAccessors = false;
    int accIndex = -1;
    size_t objDepth = 0u;
    bool hasMin = false;
    bool hasMax = false;
    bool isVec3 = false;
    float curMin[3]{0.0f, 0.0f, 0.0f};
    float curMax[3]{0.0f, 0.0f, 0.0f};

    for (size_t i = 0; i < json.len; ++i) {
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
            if (!inAccessors && depth == 1u && SpanStartsWith(json, i, "\"accessors\"", 11u)) {
                size_t j = SkipWhitespace(json, i + 11u);
                if (j < json.len && json.ptr[j] == ':') {
                    j = SkipWhitespace(json, j + 1u);
                    if (j < json.len && json.ptr[j] == '[') {
                        inAccessors = true;
                        i = j;
                        depth = 2u;
                        accIndex = -1;
                        continue;
                    }
                }
            } else if (inAccessors && depth == 3u && objDepth == 1u) {
                if (SpanStartsWith(json, i, "\"type\"", 6u)) {
                    size_t j = SkipWhitespace(json, i + 6u);
                    if (j < json.len && json.ptr[j] == ':') {
                        j = SkipWhitespace(json, j + 1u);
                        if (SpanStartsWith(json, j, "\"VEC3\"", 6u)) {
                            isVec3 = true;
                        }
                    }
                } else if (SpanStartsWith(json, i, "\"min\"", 5u)) {
                    size_t j = SkipWhitespace(json, i + 5u);
                    if (j < json.len && json.ptr[j] == ':') {
                        j = SkipWhitespace(json, j + 1u);
                        hasMin = ParseVec3ArrayAtBracket(json, j, curMin);
                    }
                } else if (SpanStartsWith(json, i, "\"max\"", 5u)) {
                    size_t j = SkipWhitespace(json, i + 5u);
                    if (j < json.len && json.ptr[j] == ':') {
                        j = SkipWhitespace(json, j + 1u);
                        hasMax = ParseVec3ArrayAtBracket(json, j, curMax);
                    }
                }
            }
            inString = true;
        } else if (ch == '{') {
            ++depth;
            if (inAccessors && depth == 3u) {
                objDepth = 1u;
                ++accIndex;
                hasMin = false;
                hasMax = false;
                isVec3 = false;
            } else if (inAccessors && objDepth > 0u) {
                ++objDepth;
            }
        } else if (ch == '}') {
            if (inAccessors && objDepth == 1u && depth == 3u) {
                const bool matchesPos =
                    !hasAnyPosIdx || (accIndex >= 0 && accIndex < kMaxPosIdxMask && isPosAccessor[accIndex]);
                if (matchesPos && isVec3 && hasMin && hasMax && curMin[0] <= curMax[0] && curMin[1] <= curMax[1] &&
                    curMin[2] <= curMax[2]) {
                    if (!outHasBounds) {
                        for (int k = 0; k < 3; ++k) {
                            outMin[k] = curMin[k];
                            outMax[k] = curMax[k];
                        }
                        outHasBounds = true;
                    } else {
                        for (int k = 0; k < 3; ++k) {
                            if (curMin[k] < outMin[k])
                                outMin[k] = curMin[k];
                            if (curMax[k] > outMax[k])
                                outMax[k] = curMax[k];
                        }
                    }
                }
                objDepth = 0u;
            } else if (inAccessors && objDepth > 1u) {
                --objDepth;
            }
            if (depth > 0u) {
                --depth;
            }
        } else if (ch == '[') {
            ++depth;
        } else if (ch == ']') {
            if (inAccessors && depth == 2u) {
                break;
            }
            if (depth > 0u) {
                --depth;
            }
        }
    }
}

} // namespace bgl::wasm_detail

#endif // BGL_WASM_GLTF_SCANNER_HPP
