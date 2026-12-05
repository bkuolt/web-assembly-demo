/**
 * @file UiEmbeddedFont.hpp
 * @brief Built-in TrueType font data for zero-dependency standalone text rendering.
 */
#ifndef BGL_UI_FONT_UIEMBEDDEDFONT_HPP
#define BGL_UI_FONT_UIEMBEDDEDFONT_HPP

#include <cstdint>
#include <span>

namespace bgl::ui::font {

/**
 * @brief Retrieves the embedded TrueType font binary data (Liberation Mono Regular).
 * @return Read-only span over the font bytes.
 */
[[nodiscard]] std::span<const uint8_t> GetEmbeddedFontData() noexcept;

} // namespace bgl::ui::font

#endif // BGL_UI_FONT_UIEMBEDDEDFONT_HPP
