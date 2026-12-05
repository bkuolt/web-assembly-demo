/**
 * @file UiTextShaper.hpp
 * @brief Unicode text shaping, measurement, and word wrapping via HarfBuzz and FontAtlas.
 */
#ifndef BGL_UI_FONT_UITEXTSHAPER_HPP
#define BGL_UI_FONT_UITEXTSHAPER_HPP

#include "ui/font/UiFontAtlas.hpp"
#include <glm/glm.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace bgl::ui::font {

/**
 * @enum TextAlign
 * @brief Horizontal text alignment within a layout box.
 */
enum class TextAlign : uint8_t {
    Left = 0,   ///< Align lines to the left edge.
    Center = 1, ///< Center each line horizontally.
    Right = 2,  ///< Align lines to the right edge.
};

/**
 * @struct TextShapeOptions
 * @brief Optional styling, alignment, wrapping, and rich-text flags for `TextShaper::ShapeStyled()`.
 */
struct TextShapeOptions {
    TextAlign align{TextAlign::Left}; ///< Horizontal alignment.
    bool wordWrap{false};             ///< Enables word wrapping at `maxWidth`.
    float maxWidth{0.0f};             ///< Maximum line width for wrapping/alignment (`<= 0` disables).
    uint32_t maxLines{0};             ///< Maximum line count (`0` = unlimited).
    float lineHeightScale{1.0f};      ///< Multiplier applied to the font's line height.
    float letterSpacing{0.0f};        ///< Extra horizontal advance added between glyphs in pixels.
    bool richText{false};             ///< Enables `<b>`, `<i>`, and `<#RRGGBB>` inline markup.
};

/**
 * @struct RichTextSpan
 * @brief Parsed inline rich-text segment with resolved color and style flags.
 */
struct RichTextSpan {
    std::string text{};    ///< Plain text content of this span.
    glm::vec4 color{1.0f}; ///< Resolved RGBA color.
    bool bold{false};      ///< True when inside `<b>...</b>`.
    bool italic{false};    ///< True when inside `<i>...</i>`.
};

/**
 * @struct TextQuad
 * @brief 2D Quad representing a single shaped glyph or solid rect to be rendered.
 */
struct TextQuad {
    glm::vec2 posMin{0.0f}; ///< Top-left corner in screen pixel coordinates
    glm::vec2 posMax{0.0f}; ///< Bottom-right corner in screen pixel coordinates
    glm::vec2 uvMin{0.0f};  ///< Top-left UV coordinates in font atlas
    glm::vec2 uvMax{0.0f};  ///< Bottom-right UV coordinates in font atlas
    glm::vec4 color{1.0f};  ///< Quad RGBA tint
    uint8_t fontVariant{0}; ///< 0 = primary, 1 = bold, 2 = italic
};

/**
 * @struct TextLayout
 * @brief Output of text shaping containing layout quads and text bounding box.
 */
struct TextLayout {
    std::vector<TextQuad> quads;
    glm::vec2 bounds{0.0f}; ///< Bounding size (width, height in pixels)
};

/**
 * @class TextShaper
 * @brief High-level Unicode text shaper orchestrating HarfBuzz shaping, measurement, and word wrapping.
 */
class TextShaper {
public:
    TextShaper() = default;
    ~TextShaper() = default;

    /**
     * @brief Shapes a UTF-8 string into positioned glyph quads ready for GPU vertex buffer generation.
     * @param fontAtlas The active font atlas containing glyph rasterizations and metrics.
     * @param text UTF-8 string (may contain multi-line newlines `\n`).
     * @param startX Starting X coordinate on screen in pixels.
     * @param startY Starting Y coordinate on screen in pixels (top of first line).
     * @param color RGBA color tint.
     * @param scale Uniform scale factor (default 1.0f).
     * @return Shaped TextLayout with quads and dimensions.
     */
    [[nodiscard]] static TextLayout Shape(FontAtlas& fontAtlas, std::string_view text, float startX, float startY,
                                          const glm::vec4& color = glm::vec4(1.0f), float scale = 1.0f);

    /**
     * @brief Shapes UTF-8 text with alignment, word-wrapping, letter-spacing, and optional rich-text markup.
     * @param primaryAtlas Primary font atlas.
     * @param text UTF-8 input string.
     * @param startX Starting X coordinate in pixels.
     * @param startY Starting Y coordinate in pixels.
     * @param color Base RGBA color tint.
     * @param scale Uniform scale factor.
     * @param options Styling, wrapping, and alignment options.
     * @param boldAtlas Optional bold font atlas used for `<b>...</b>` spans when `richText` is true.
     * @param italicAtlas Optional italic font atlas used for `<i>...</i>` spans when `richText` is true.
     * @return Shaped `TextLayout` with positioned quads and total bounds.
     */
    [[nodiscard]] static TextLayout ShapeStyled(FontAtlas& primaryAtlas, std::string_view text, float startX,
                                                float startY, const glm::vec4& color = glm::vec4(1.0f),
                                                float scale = 1.0f, const TextShapeOptions& options = {},
                                                FontAtlas* boldAtlas = nullptr, FontAtlas* italicAtlas = nullptr);

    /**
     * @brief Parses inline `<b>`, `<i>`, and `<#RRGGBB>` rich-text tags into styled spans.
     */
    [[nodiscard]] static std::vector<RichTextSpan> ParseRichText(std::string_view text, const glm::vec4& baseColor);

    /**
     * @brief Computes layout width and height in pixels without allocating glyph quads.
     */
    [[nodiscard]] static glm::vec2 Measure(FontAtlas& fontAtlas, std::string_view text, float scale = 1.0f);

    /**
     * @brief Wraps multi-line UTF-8 text cleanly to fit within `maxWidth` pixels.
     */
    [[nodiscard]] static std::vector<std::string> WrapText(FontAtlas& fontAtlas, std::string_view text, float maxWidth,
                                                           float scale = 1.0f);
};

} // namespace bgl::ui::font

#endif // BGL_UI_FONT_UITEXTSHAPER_HPP
