/**
 * @file UiTextShaper.cpp
 * @brief Unicode text shaping, measurement, and word wrapping via HarfBuzz and FontAtlas.
 */
#include "ui/font/UiTextShaper.hpp"
#include <algorithm>
#include <cstdint>
#include <harfbuzz/hb.h>
#include <span>

namespace bgl::ui::font {

namespace {

[[nodiscard]] uint32_t DecodeUtf8At(std::string_view text, size_t offset) noexcept {
    if (offset >= text.size()) {
        return 0;
    }
    const auto b0 = static_cast<unsigned char>(text[offset]);
    if (b0 < 0x80u) {
        return b0;
    }
    auto isCont = [&](size_t idx) noexcept -> bool {
        return idx < text.size() && (static_cast<unsigned char>(text[idx]) & 0xC0u) == 0x80u;
    };
    auto cont = [&](size_t idx) noexcept -> uint32_t { return static_cast<unsigned char>(text[idx]) & 0x3Fu; };
    if ((b0 & 0xE0u) == 0xC0u && isCont(offset + 1)) {
        const uint32_t cp = ((b0 & 0x1Fu) << 6u) | cont(offset + 1);
        return (cp >= 0x80u) ? cp : 0xFFFDu;
    }
    if ((b0 & 0xF0u) == 0xE0u && isCont(offset + 1) && isCont(offset + 2)) {
        const uint32_t cp = ((b0 & 0x0Fu) << 12u) | (cont(offset + 1) << 6u) | cont(offset + 2);
        return (cp >= 0x800u && (cp < 0xD800u || cp > 0xDFFFu)) ? cp : 0xFFFDu;
    }
    if ((b0 & 0xF8u) == 0xF0u && isCont(offset + 1) && isCont(offset + 2) && isCont(offset + 3)) {
        const uint32_t cp =
            ((b0 & 0x07u) << 18u) | (cont(offset + 1) << 12u) | (cont(offset + 2) << 6u) | cont(offset + 3);
        return (cp >= 0x10000u && cp <= 0x10FFFFu) ? cp : 0xFFFDu;
    }
    return 0xFFFDu;
}

[[nodiscard]] glm::vec2 ShapeInternal(FontAtlas& fontAtlas, std::string_view text, float startX, float startY,
                                      const glm::vec4& color, float scale, std::vector<TextQuad>* outQuads) {
    if (text.empty() || !fontAtlas.GetHarfBuzzFont()) {
        return glm::vec2{0.0f};
    }

    struct HbBufferGuard {
        hb_buffer_t* handle{nullptr};
        HbBufferGuard() noexcept : handle{hb_buffer_create()} {}
        ~HbBufferGuard() {
            if (handle) {
                hb_buffer_destroy(handle);
            }
        }
        HbBufferGuard(const HbBufferGuard&) = delete;
        HbBufferGuard& operator=(const HbBufferGuard&) = delete;
    };
    thread_local HbBufferGuard hbBuffer{};
    if (!hbBuffer.handle) {
        return glm::vec2{0.0f};
    }

    const float lineHeight{fontAtlas.GetLineHeight() * scale};
    const float ascender{fontAtlas.GetAscender() * scale};
    const bool hasFallbacks = fontAtlas.HasFallbackFaces();

    float currentY{startY};
    float maxLineWidth{0.0f};

    size_t lineStart{0};
    while (lineStart < text.size()) {
        size_t lineEnd{text.find('\n', lineStart)};
        if (lineEnd == std::string_view::npos) {
            lineEnd = text.size();
        }

        std::string_view line{text.substr(lineStart, lineEnd - lineStart)};
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lineStart = lineEnd + 1;

        if (!line.empty()) {
            hb_buffer_reset(hbBuffer.handle);
            hb_buffer_add_utf8(hbBuffer.handle, line.data(), static_cast<int>(line.size()), 0,
                               static_cast<int>(line.size()));
            hb_buffer_guess_segment_properties(hbBuffer.handle);
            hb_shape(fontAtlas.GetHarfBuzzFont(), hbBuffer.handle, nullptr, 0);

            unsigned int glyphCount{0};
            const std::span<const hb_glyph_info_t> glyphInfos{hb_buffer_get_glyph_infos(hbBuffer.handle, &glyphCount),
                                                              glyphCount};
            const std::span<const hb_glyph_position_t> glyphPositions{
                hb_buffer_get_glyph_positions(hbBuffer.handle, &glyphCount), glyphCount};

            float currentX{startX};
            float baselineY{currentY + ascender};

            for (size_t i{0}; i < glyphInfos.size(); ++i) {
                const uint32_t primaryGlyph{glyphInfos[i].codepoint};
                bool usedFallback = false;
                const uint32_t scalar =
                    (primaryGlyph == 0 && hasFallbacks) ? DecodeUtf8At(line, glyphInfos[i].cluster) : 0u;
                const GlyphInfo& info{fontAtlas.GetGlyphOrFallback(primaryGlyph, scalar, usedFallback)};

                const float xOffset{(static_cast<float>(glyphPositions[i].x_offset) / 64.0f) * scale};
                const float yOffset{(static_cast<float>(glyphPositions[i].y_offset) / 64.0f) * scale};
                const float xAdvance = usedFallback
                                           ? (info.advance * scale)
                                           : ((static_cast<float>(glyphPositions[i].x_advance) / 64.0f) * scale);
                const float yAdvance =
                    usedFallback ? 0.0f : ((static_cast<float>(glyphPositions[i].y_advance) / 64.0f) * scale);

                if (outQuads && info.size.x > 0.0f && info.size.y > 0.0f) {
                    const float qx0{currentX + xOffset + info.bearing.x * scale};
                    const float qy0{baselineY - yOffset - info.bearing.y * scale};
                    const float qx1{qx0 + info.size.x * scale};
                    const float qy1{qy0 + info.size.y * scale};

                    outQuads->push_back(TextQuad{.posMin = glm::vec2{qx0, qy0},
                                                 .posMax = glm::vec2{qx1, qy1},
                                                 .uvMin = info.uvMin,
                                                 .uvMax = info.uvMax,
                                                 .color = color});
                }

                currentX += xAdvance;
                baselineY += yAdvance;
            }

            maxLineWidth = std::max(maxLineWidth, currentX - startX);
        }

        currentY += lineHeight;
    }

    return glm::vec2{maxLineWidth, currentY - startY};
}

[[nodiscard]] int HexDigit(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

[[nodiscard]] bool ParseHexColorTag(std::string_view tag, glm::vec4& outColor, float defaultAlpha) noexcept {
    if (tag.size() != 7 && tag.size() != 9) {
        return false;
    }
    if (tag[0] != '#') {
        return false;
    }
    auto byteAt = [&](size_t idx, uint8_t& val) noexcept -> bool {
        const int hi{HexDigit(tag[idx])};
        const int lo{HexDigit(tag[idx + 1])};
        if (hi < 0 || lo < 0) {
            return false;
        }
        val = static_cast<uint8_t>((hi << 4) | lo);
        return true;
    };
    uint8_t r{0};
    uint8_t g{0};
    uint8_t b{0};
    uint8_t a{255};
    if (!byteAt(1, r) || !byteAt(3, g) || !byteAt(5, b)) {
        return false;
    }
    if (tag.size() == 9 && !byteAt(7, a)) {
        return false;
    }
    outColor = glm::vec4{static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f,
                         (tag.size() == 9) ? (static_cast<float>(a) / 255.0f) : defaultAlpha};
    return true;
}

float ShapeSingleSpan(FontAtlas& atlas, std::string_view spanText, float& cursorX, float baselineY,
                      const glm::vec4& color, float scale, float letterSpacing, uint8_t fontVariant, hb_buffer_t* hbBuf,
                      std::vector<TextQuad>& outQuads) {
    if (spanText.empty() || !atlas.GetHarfBuzzFont() || !hbBuf) {
        return 0.0f;
    }
    hb_buffer_reset(hbBuf);
    hb_buffer_add_utf8(hbBuf, spanText.data(), static_cast<int>(spanText.size()), 0, static_cast<int>(spanText.size()));
    hb_buffer_guess_segment_properties(hbBuf);
    hb_shape(atlas.GetHarfBuzzFont(), hbBuf, nullptr, 0);

    unsigned int glyphCount{0};
    const std::span<const hb_glyph_info_t> glyphInfos{hb_buffer_get_glyph_infos(hbBuf, &glyphCount), glyphCount};
    const std::span<const hb_glyph_position_t> glyphPositions{hb_buffer_get_glyph_positions(hbBuf, &glyphCount),
                                                              glyphCount};
    const bool hasFallbacks{atlas.HasFallbackFaces()};
    const float startX{cursorX};

    for (size_t i{0}; i < glyphInfos.size(); ++i) {
        const uint32_t primaryGlyph{glyphInfos[i].codepoint};
        bool usedFallback{false};
        const uint32_t scalar{(primaryGlyph == 0 && hasFallbacks) ? DecodeUtf8At(spanText, glyphInfos[i].cluster) : 0u};
        const GlyphInfo& info{atlas.GetGlyphOrFallback(primaryGlyph, scalar, usedFallback)};

        const float xOffset{(static_cast<float>(glyphPositions[i].x_offset) / 64.0f) * scale};
        const float yOffset{(static_cast<float>(glyphPositions[i].y_offset) / 64.0f) * scale};
        const float xAdvance{usedFallback ? (info.advance * scale)
                                          : ((static_cast<float>(glyphPositions[i].x_advance) / 64.0f) * scale)};
        const float yAdvance{usedFallback ? 0.0f : ((static_cast<float>(glyphPositions[i].y_advance) / 64.0f) * scale)};

        if (info.size.x > 0.0f && info.size.y > 0.0f) {
            const float qx0{cursorX + xOffset + info.bearing.x * scale};
            const float qy0{baselineY - yOffset - info.bearing.y * scale};
            outQuads.push_back(TextQuad{
                .posMin = glm::vec2{qx0, qy0},
                .posMax = glm::vec2{qx0 + info.size.x * scale, qy0 + info.size.y * scale},
                .uvMin = info.uvMin,
                .uvMax = info.uvMax,
                .color = color,
                .fontVariant = fontVariant,
            });
        }
        cursorX += xAdvance + letterSpacing;
        baselineY += yAdvance;
    }
    return cursorX - startX;
}

} // namespace

TextLayout TextShaper::Shape(FontAtlas& fontAtlas, std::string_view text, float startX, float startY,
                             const glm::vec4& color, float scale) {
    TextLayout layout{};
    layout.bounds = ShapeInternal(fontAtlas, text, startX, startY, color, scale, &layout.quads);
    return layout;
}

std::vector<RichTextSpan> TextShaper::ParseRichText(std::string_view text, const glm::vec4& baseColor) {
    std::vector<RichTextSpan> spans;
    if (text.empty()) {
        return spans;
    }
    if (text.find('<') == std::string_view::npos) {
        spans.push_back(RichTextSpan{.text = std::string{text}, .color = baseColor});
        return spans;
    }

    std::vector<glm::vec4> colorStack{baseColor};
    bool bold{false};
    bool italic{false};
    size_t pos{0};

    auto pushPlain = [&](std::string_view chunk) {
        if (chunk.empty()) {
            return;
        }
        const glm::vec4 curColor{colorStack.back()};
        if (!spans.empty() && spans.back().bold == bold && spans.back().italic == italic &&
            spans.back().color == curColor) {
            spans.back().text.append(chunk);
        } else {
            spans.push_back(RichTextSpan{
                .text = std::string{chunk},
                .color = curColor,
                .bold = bold,
                .italic = italic,
            });
        }
    };

    while (pos < text.size()) {
        const size_t open{text.find('<', pos)};
        if (open == std::string_view::npos) {
            pushPlain(text.substr(pos));
            break;
        }
        if (open > pos) {
            pushPlain(text.substr(pos, open - pos));
        }
        const size_t close{text.find('>', open + 1)};
        if (close == std::string_view::npos) {
            pushPlain(text.substr(open));
            break;
        }
        const std::string_view tag{text.substr(open + 1, close - open - 1)};
        if (tag == "b") {
            bold = true;
        } else if (tag == "/b") {
            bold = false;
        } else if (tag == "i") {
            italic = true;
        } else if (tag == "/i") {
            italic = false;
        } else if (tag == "/#") {
            if (colorStack.size() > 1u) {
                colorStack.pop_back();
            }
        } else {
            glm::vec4 parsedColor{baseColor};
            if (ParseHexColorTag(tag, parsedColor, baseColor.a)) {
                colorStack.push_back(parsedColor);
            } else {
                pushPlain(text.substr(open, close - open + 1));
            }
        }
        pos = close + 1;
    }
    return spans;
}

TextLayout TextShaper::ShapeStyled(FontAtlas& primaryAtlas, std::string_view text, float startX, float startY,
                                   const glm::vec4& color, float scale, const TextShapeOptions& options,
                                   FontAtlas* boldAtlas, FontAtlas* italicAtlas) {
    TextLayout layout{};
    if (text.empty() || !primaryAtlas.GetHarfBuzzFont()) {
        return layout;
    }

    // Fast path when no special styling/alignment/wrapping/rich-text is requested
    if (!options.wordWrap && options.maxLines == 0 && options.align == TextAlign::Left &&
        std::abs(options.lineHeightScale - 1.0f) < 1e-4f && std::abs(options.letterSpacing) < 1e-4f &&
        !options.richText) {
        return Shape(primaryAtlas, text, startX, startY, color, scale);
    }

    struct HbBufHolder {
        hb_buffer_t* handle{nullptr};
        HbBufHolder() noexcept : handle{hb_buffer_create()} {}
        ~HbBufHolder() {
            if (handle) {
                hb_buffer_destroy(handle);
            }
        }
        HbBufHolder(const HbBufHolder&) = delete;
        HbBufHolder& operator=(const HbBufHolder&) = delete;
    };
    thread_local HbBufHolder hbBuf{};
    if (!hbBuf.handle) {
        return layout;
    }

    std::vector<std::string> lines;
    if (options.wordWrap && options.maxWidth > 0.0f) {
        lines = WrapText(primaryAtlas, text, options.maxWidth, scale);
    } else {
        size_t start{0};
        while (start <= text.size()) {
            const size_t end{text.find('\n', start)};
            std::string_view raw{(end == std::string_view::npos) ? text.substr(start)
                                                                 : text.substr(start, end - start)};
            if (!raw.empty() && raw.back() == '\r') {
                raw.remove_suffix(1);
            }
            lines.emplace_back(raw);
            if (end == std::string_view::npos) {
                break;
            }
            start = end + 1;
        }
    }

    if (options.maxLines > 0 && lines.size() > options.maxLines) {
        lines.resize(options.maxLines);
    }

    const float lineHeight{primaryAtlas.GetLineHeight() * scale * std::max(0.5f, options.lineHeightScale)};
    const float ascender{primaryAtlas.GetAscender() * scale};
    float currentY{startY};
    float maxLineW{0.0f};

    std::vector<std::pair<size_t, float>> lineRanges;
    lineRanges.reserve(lines.size());

    for (const auto& line : lines) {
        const size_t quadBegin{layout.quads.size()};
        float cursorX{startX};
        const float baselineY{currentY + ascender};

        if (options.richText) {
            const auto spans{ParseRichText(line, color)};
            for (const auto& sp : spans) {
                FontAtlas* targetAtlas{&primaryAtlas};
                uint8_t variant{0};
                if (sp.bold && boldAtlas && boldAtlas->GetHarfBuzzFont()) {
                    targetAtlas = boldAtlas;
                    variant = 1;
                } else if (sp.italic && italicAtlas && italicAtlas->GetHarfBuzzFont()) {
                    targetAtlas = italicAtlas;
                    variant = 2;
                }
                ShapeSingleSpan(*targetAtlas, sp.text, cursorX, baselineY, sp.color, scale, options.letterSpacing,
                                variant, hbBuf.handle, layout.quads);
            }
        } else {
            ShapeSingleSpan(primaryAtlas, line, cursorX, baselineY, color, scale, options.letterSpacing, 0,
                            hbBuf.handle, layout.quads);
        }

        const float lineW{std::max(0.0f, cursorX - startX)};
        maxLineW = std::max(maxLineW, lineW);
        lineRanges.emplace_back(quadBegin, lineW);
        currentY += lineHeight;
    }

    if (options.align != TextAlign::Left) {
        const float boxW{(options.maxWidth > 0.0f) ? options.maxWidth : maxLineW};
        for (size_t i{0}; i < lineRanges.size(); ++i) {
            const size_t qStart{lineRanges[i].first};
            const size_t qEnd{(i + 1 < lineRanges.size()) ? lineRanges[i + 1].first : layout.quads.size()};
            const float lineW{lineRanges[i].second};
            const float dx{(options.align == TextAlign::Center) ? (boxW - lineW) * 0.5f : (boxW - lineW)};
            if (std::abs(dx) > 0.01f) {
                for (size_t q{qStart}; q < qEnd; ++q) {
                    layout.quads[q].posMin.x += dx;
                    layout.quads[q].posMax.x += dx;
                }
            }
        }
    }

    layout.bounds = glm::vec2{maxLineW, currentY - startY};
    return layout;
}

glm::vec2 TextShaper::Measure(FontAtlas& fontAtlas, std::string_view text, float scale) {
    return ShapeInternal(fontAtlas, text, 0.0f, 0.0f, glm::vec4{1.0f}, scale, nullptr);
}

std::vector<std::string> TextShaper::WrapText(FontAtlas& fontAtlas, std::string_view text, float maxWidth,
                                              float scale) {
    std::vector<std::string> lines;
    if (text.empty()) {
        return lines;
    }
    if (maxWidth <= 0.0f || !fontAtlas.GetHarfBuzzFont()) {
        size_t start = 0;
        while (start <= text.size()) {
            const size_t end = text.find('\n', start);
            std::string_view raw =
                (end == std::string_view::npos) ? text.substr(start) : text.substr(start, end - start);
            if (!raw.empty() && raw.back() == '\r') {
                raw.remove_suffix(1);
            }
            lines.emplace_back(raw);
            if (end == std::string_view::npos) {
                break;
            }
            start = end + 1;
        }
        return lines;
    }

    size_t paraStart = 0;
    while (paraStart <= text.size()) {
        const size_t paraEnd = text.find('\n', paraStart);
        std::string_view para =
            (paraEnd == std::string_view::npos) ? text.substr(paraStart) : text.substr(paraStart, paraEnd - paraStart);
        if (!para.empty() && para.back() == '\r') {
            para.remove_suffix(1);
        }

        if (para.empty()) {
            lines.emplace_back();
        } else {
            std::string current;
            size_t pos = 0;
            while (pos < para.size()) {
                while (pos < para.size() && (para[pos] == ' ' || para[pos] == '\t')) {
                    ++pos;
                }
                if (pos >= para.size()) {
                    break;
                }
                size_t wordEnd = pos;
                while (wordEnd < para.size() && para[wordEnd] != ' ' && para[wordEnd] != '\t') {
                    ++wordEnd;
                }
                const std::string_view word = para.substr(pos, wordEnd - pos);

                std::string candidate = current.empty() ? std::string{word} : (current + " " + std::string{word});
                if (Measure(fontAtlas, candidate, scale).x <= maxWidth) {
                    current = std::move(candidate);
                } else if (!current.empty()) {
                    lines.push_back(std::move(current));
                    current.assign(word);
                } else {
                    // Break oversized single token cleanly along UTF-8 codepoint boundaries
                    std::string_view rem = word;
                    while (!rem.empty()) {
                        if (Measure(fontAtlas, rem, scale).x <= maxWidth) {
                            current.assign(rem);
                            break;
                        }
                        size_t cut = 0;
                        while (cut < rem.size()) {
                            size_t nextCut = cut + 1;
                            while (nextCut < rem.size() &&
                                   (static_cast<unsigned char>(rem[nextCut]) & 0xC0u) == 0x80u) {
                                ++nextCut;
                            }
                            if (cut > 0 && Measure(fontAtlas, rem.substr(0, nextCut), scale).x > maxWidth) {
                                break;
                            }
                            cut = nextCut;
                        }
                        if (cut >= rem.size()) {
                            current.assign(rem);
                            break;
                        }
                        lines.emplace_back(rem.substr(0, cut));
                        rem.remove_prefix(cut);
                    }
                }
                pos = wordEnd;
            }
            if (!current.empty()) {
                lines.push_back(std::move(current));
            }
        }

        if (paraEnd == std::string_view::npos) {
            break;
        }
        paraStart = paraEnd + 1;
    }
    return lines;
}

} // namespace bgl::ui::font
