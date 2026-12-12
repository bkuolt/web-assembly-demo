/**
 * @file test_text_rendering.cpp
 * @brief Unit tests for FontAtlas, FreeType SDF rasterization, FontLibrary, and HarfBuzz TextShaper.
 */
#include <ft2build.h>
#include <gtest/gtest.h>
#include FT_FREETYPE_H
#include "ui/font/UiEmbeddedFont.hpp"
#include "ui/font/UiFontAtlas.hpp"
#include "ui/font/UiFontLibrary.hpp"
#include "ui/font/UiTextShaper.hpp"
#include <array>
#include <filesystem>

using namespace bgl;
namespace font = bgl::ui::font;

TEST(TextRenderingTest, EmbeddedFontAvailable) {
    auto data = font::GetEmbeddedFontData();
    ASSERT_FALSE(data.empty());
    EXPECT_GT(data.size(), 100000); // Liberation Mono is ~319 KB
}

TEST(TextRenderingTest, FontAtlasInitialization) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    auto res = atlas.InitializeFromMemory(data, 18, 1024);
    ASSERT_TRUE(res.has_value()) << "Failed to init FontAtlas: " << res.error();

    EXPECT_EQ(atlas.GetPixelSize(), 18u);
    EXPECT_GT(atlas.GetLineHeight(), 18.0f);
    EXPECT_GT(atlas.GetAscender(), 0.0f);
    EXPECT_LT(atlas.GetDescender(), 0.0f);
    EXPECT_NE(atlas.GetFTFace(), nullptr);
    EXPECT_NE(atlas.GetHarfBuzzFont(), nullptr);
}

TEST(TextRenderingTest, GlyphRasterization) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 20, 1024).has_value());

    // Space character (glyph index should exist, advance > 0)
    const auto& glyphA = atlas.GetGlyph(FT_Get_Char_Index(atlas.GetFTFace(), 'A'));
    EXPECT_GT(glyphA.size.x, 0.0f);
    EXPECT_GT(glyphA.size.y, 0.0f);
    EXPECT_GT(glyphA.advance, 0.0f);
    EXPECT_GT(glyphA.uvMax.x, glyphA.uvMin.x);
    EXPECT_GT(glyphA.uvMax.y, glyphA.uvMin.y);

    // Number '7'
    const auto& glyph7 = atlas.GetGlyph(FT_Get_Char_Index(atlas.GetFTFace(), '7'));
    EXPECT_GT(glyph7.size.x, 0.0f);
    EXPECT_GT(glyph7.advance, 0.0f);
}

TEST(TextRenderingTest, HarfBuzzTextShaping) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    std::string textToShape = "bgl Engine v0.6.8 [WebGPU]";
    auto layout = font::TextShaper::Shape(atlas, textToShape, 10.0f, 10.0f, glm::vec4(1.0f));

    EXPECT_FALSE(layout.quads.empty());
    EXPECT_GT(layout.bounds.x, 50.0f);
    EXPECT_GT(layout.bounds.y, 10.0f);

    for (const auto& q : layout.quads) {
        EXPECT_GT(q.posMax.x, q.posMin.x);
        EXPECT_GT(q.posMax.y, q.posMin.y);
        EXPECT_GE(q.uvMax.x, q.uvMin.x);
        EXPECT_GE(q.uvMax.y, q.uvMin.y);
    }
}

TEST(TextRenderingTest, MultiLineTextShaping) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    std::string multiLine = "Line 1: Performance 60 FPS\nLine 2: Camera [0, 0, 0]\nLine 3: Quadtree Visible";
    auto layout = font::TextShaper::Shape(atlas, multiLine, 0.0f, 0.0f);

    EXPECT_GT(layout.quads.size(), 30u);
    // Height should span at least 3 lines
    EXPECT_GE(layout.bounds.y, atlas.GetLineHeight() * 2.5f);
}

TEST(TextRenderingTest, EmptyStringReturnsZeroQuads) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    auto layout = font::TextShaper::Shape(atlas, "", 0.0f, 0.0f);
    EXPECT_TRUE(layout.quads.empty());
    EXPECT_FLOAT_EQ(layout.bounds.x, 0.0f);
    EXPECT_FLOAT_EQ(layout.bounds.y, 0.0f);
}

TEST(TextRenderingTest, WhitespaceOnlyHandling) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    // Spaces advance cursor position without generating visible textured quads
    auto layout = font::TextShaper::Shape(atlas, "     ", 0.0f, 0.0f);
    EXPECT_TRUE(layout.quads.empty());
    EXPECT_GT(layout.bounds.x, 0.0f); // Cursor advanced
}

TEST(TextRenderingTest, UnicodeUtf8SpecialSymbols) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 18, 1024).has_value());

    // UTF-8 string with accented characters and symbols
    std::string unicodeText = "Temp: 24.5°C | Alpha: α | Beta: β";
    auto layout = font::TextShaper::Shape(atlas, unicodeText, 0.0f, 0.0f);
    EXPECT_FALSE(layout.quads.empty());
    EXPECT_GT(layout.bounds.x, 100.0f);
}

TEST(TextRenderingTest, CustomColorTintPreserved) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    const glm::vec4 customColor(0.2f, 0.8f, 1.0f, 0.75f);
    auto layout = font::TextShaper::Shape(atlas, "TintedTest", 0.0f, 0.0f, customColor);
    ASSERT_FALSE(layout.quads.empty());

    for (const auto& quad : layout.quads) {
        EXPECT_FLOAT_EQ(quad.color.r, 0.2f);
        EXPECT_FLOAT_EQ(quad.color.g, 0.8f);
        EXPECT_FLOAT_EQ(quad.color.b, 1.0f);
        EXPECT_FLOAT_EQ(quad.color.a, 0.75f);
    }
}

TEST(TextRenderingTest, SdfFontAtlasInitializationAndGlyphRasterization) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    auto res = atlas.InitializeFromMemory(data, 24, 1024, true);
    ASSERT_TRUE(res.has_value()) << (res.has_value() ? "" : res.error());
    EXPECT_TRUE(atlas.IsSdf());
    EXPECT_EQ(atlas.GetPixelSize(), 24u);

    const uint32_t glyphIdx = FT_Get_Char_Index(atlas.GetFTFace(), 'A');
    const auto& glyph = atlas.GetGlyph(glyphIdx);
    EXPECT_GT(glyph.size.x, 0.0f);
    EXPECT_GT(glyph.size.y, 0.0f);
    EXPECT_GT(glyph.uvMax.x, glyph.uvMin.x);
    EXPECT_GT(glyph.uvMax.y, glyph.uvMin.y);
}

TEST(TextRenderingTest, CrlfLineEndingsShapeWithoutExtraCrGlyph) {
    auto data = font::GetEmbeddedFontData();
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    const auto lfLayout = font::TextShaper::Shape(atlas, "Hello\nWorld", 0.0f, 0.0f);
    const auto crlfLayout = font::TextShaper::Shape(atlas, "Hello\r\nWorld", 0.0f, 0.0f);
    EXPECT_EQ(lfLayout.quads.size(), crlfLayout.quads.size());
    EXPECT_FLOAT_EQ(lfLayout.bounds.x, crlfLayout.bounds.x);
    EXPECT_FLOAT_EQ(lfLayout.bounds.y, crlfLayout.bounds.y);
}

TEST(UiFontLibraryTest, FallbackChainAndFontconfigDiscovery) {
    EXPECT_NE(bgl::ui::font::SharedFreeTypeLibrary(), nullptr);
    const auto chain{bgl::ui::font::FontLibrary::FindFallbackChain("sans", bgl::ui::font::FontWeight::Regular,
                                                                   bgl::ui::font::FontStyle::Normal, 4)};
    EXPECT_FALSE(chain.empty());
    EXPECT_LE(chain.size(), 4u);
    for (const auto& desc : chain) {
        EXPECT_FALSE(desc.family.empty());
        EXPECT_FALSE(desc.path.empty());
    }
}

TEST(FontLibraryTest, DiscoverInspectFindAndEmbeddedAliasWork) {
    bgl::ui::font::FontLibrary::ClearCache();
    const std::array<std::filesystem::path, 1> extraDirs{"assets/fonts"};
    const auto catalog = bgl::ui::font::FontLibrary::Discover(extraDirs);
    ASSERT_FALSE(catalog.empty());

    const auto inspectRes = bgl::ui::font::FontLibrary::InspectFile("assets/fonts/LiberationMono-Regular.ttf");
    ASSERT_TRUE(inspectRes.has_value()) << inspectRes.error();
    ASSERT_FALSE(inspectRes->empty());
    EXPECT_EQ(inspectRes->front().family, "Liberation Mono");
    EXPECT_TRUE(inspectRes->front().isMonospace);
    EXPECT_FALSE(inspectRes->front().isEmbedded);

    const auto byPath = bgl::ui::font::FontLibrary::Find("assets/fonts/LiberationMono-Regular.ttf");
    ASSERT_TRUE(byPath.has_value()) << byPath.error();
    EXPECT_EQ(byPath->family, "Liberation Mono");

    const auto byFamily = bgl::ui::font::FontLibrary::Find("Liberation Mono");
    ASSERT_TRUE(byFamily.has_value()) << byFamily.error();

    const auto embedded = bgl::ui::font::FontLibrary::Find("embedded");
    ASSERT_TRUE(embedded.has_value()) << embedded.error();
    EXPECT_TRUE(embedded->isEmbedded);

    const auto missing = bgl::ui::font::FontLibrary::Find("NonExistentFontFamily_XYZ_9999");
    EXPECT_FALSE(missing.has_value());

    bgl::ui::font::FontAtlas queryAtlas;
    EXPECT_FALSE(
        queryAtlas
            .InitializeWithQuery(bgl::ui::font::FontQuery{.nameOrPath = "NonExistentFont_XYZ"}, 20, 512, false, false)
            .has_value());
    EXPECT_TRUE(
        queryAtlas
            .InitializeWithQuery(bgl::ui::font::FontQuery{.nameOrPath = "NonExistentFont_XYZ"}, 20, 512, false, true)
            .has_value());
    EXPECT_FALSE(queryAtlas.GetFamilyName().empty());
}

TEST(TextShaperTest, MeasureAndWordWrappingProduceValidBounds) {
    bgl::ui::font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromFile("assets/fonts/LiberationMono-Regular.ttf", 24, 1024, true).has_value());

    EXPECT_FLOAT_EQ(bgl::ui::font::TextShaper::Measure(atlas, "").x, 0.0f);
    EXPECT_FLOAT_EQ(bgl::ui::font::TextShaper::Measure(atlas, "").y, 0.0f);

    const glm::vec2 singleMeasure = bgl::ui::font::TextShaper::Measure(atlas, "Hello World", 0.75f);
    const bgl::ui::font::TextLayout shaped =
        bgl::ui::font::TextShaper::Shape(atlas, "Hello World", 0.0f, 0.0f, glm::vec4{1.0f}, 0.75f);
    EXPECT_NEAR(singleMeasure.x, shaped.bounds.x, 0.05f);
    EXPECT_NEAR(singleMeasure.y, shaped.bounds.y, 0.05f);

    const glm::vec2 twoLineMeasure = bgl::ui::font::TextShaper::Measure(atlas, "Line One\nLine Two", 0.75f);
    EXPECT_GT(twoLineMeasure.y, singleMeasure.y * 1.5f);

    const auto wrapped = bgl::ui::font::TextShaper::WrapText(
        atlas, "The quick brown fox jumps over the lazy dog\n\nSecond paragraph here.", 110.0f, 0.65f);
    EXPECT_GE(wrapped.size(), 4u);

    const auto embeddedBytes = bgl::ui::font::GetEmbeddedFontData();
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_FALSE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
}

TEST(UiFontAtlasTest, DirtyRowsIconsAndAutoGrowWithUvRescale) {
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(font::GetEmbeddedFontData(), 28, 128, true).has_value());

    // Built-in SDF icons must have valid distinct UV rects inside [0, 1]
    const auto checkUv{atlas.GetIconUV(font::UiIcon::Check)};
    const auto warnUv{atlas.GetIconUV(font::UiIcon::Warning)};
    EXPECT_GT(checkUv.uvMax.x, checkUv.uvMin.x);
    EXPECT_GT(checkUv.uvMax.y, checkUv.uvMin.y);
    EXPECT_NE(checkUv.uvMin, warnUv.uvMin);
    EXPECT_TRUE(atlas.IsDirty());
    EXPECT_LT(atlas.GetDirtyMinY(), atlas.GetDirtyMaxY());

    // Record initial UV of 'A' and force auto-grow by packing large glyphs
    const uint32_t dimBefore{atlas.GetAtlasDimension()};
    const uint64_t initialEpoch{atlas.GetAtlasEpoch()};
    const uint32_t glyphA{FT_Get_Char_Index(atlas.GetFTFace(), 'A')};
    const auto initialUvMin{atlas.GetGlyph(glyphA).uvMin};

    // Pack many distinct glyphs at 28px to trigger GrowAtlas()
    for (uint32_t c{0x00A0}; c <= 0x04FF; ++c) {
        const FT_UInt g{FT_Get_Char_Index(atlas.GetFTFace(), c)};
        if (g != 0) {
            (void)atlas.GetGlyph(g);
        }
    }
    EXPECT_GT(atlas.GetAtlasDimension(), dimBefore);
    EXPECT_GT(atlas.GetAtlasEpoch(), initialEpoch);

    // Existing glyph and icon UVs must be rescaled by 0.5 per doubling
    const float scaleRatio{static_cast<float>(dimBefore) / static_cast<float>(atlas.GetAtlasDimension())};
    const auto rescaledUvMin{atlas.GetGlyph(glyphA).uvMin};
    EXPECT_NEAR(rescaledUvMin.x, initialUvMin.x * scaleRatio, 1e-4f);
    EXPECT_NEAR(rescaledUvMin.y, initialUvMin.y * scaleRatio, 1e-4f);
    const auto rescaledCheckUv{atlas.GetIconUV(font::UiIcon::Check)};
    EXPECT_NEAR(rescaledCheckUv.uvMin.x, checkUv.uvMin.x * scaleRatio, 1e-4f);
}

TEST(UiTextShaperTest, WrapAlignLetterSpacingAndRichTextSpans) {
    font::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(font::GetEmbeddedFontData(), 24, 512, true).has_value());

    const auto base{font::TextShaper::ShapeStyled(atlas, "ABCD", 0.0f, 0.0f, glm::vec4{1.0f}, 1.0f)};
    const auto spaced{font::TextShaper::ShapeStyled(atlas, "ABCD", 0.0f, 0.0f, glm::vec4{1.0f}, 1.0f,
                                                    font::TextShapeOptions{.letterSpacing = 4.0f})};
    EXPECT_GT(spaced.bounds.x, base.bounds.x + 10.0f);

    const auto centered{
        font::TextShaper::ShapeStyled(atlas, "Hi", 0.0f, 0.0f, glm::vec4{1.0f}, 1.0f,
                                      font::TextShapeOptions{.align = font::TextAlign::Center, .maxWidth = 200.0f})};
    ASSERT_FALSE(centered.quads.empty());
    EXPECT_GT(centered.quads.front().posMin.x, 50.0f);

    const auto spans{
        font::TextShaper::ParseRichText("Normal <b>Bold</b> <#FF0000>Red</#> <i>Ital</i>", glm::vec4{1.0f})};
    ASSERT_GE(spans.size(), 4u);
    EXPECT_TRUE(spans[1].bold);
    EXPECT_NEAR(spans[3].color.r, 1.0f, 0.01f);
    EXPECT_NEAR(spans[3].color.g, 0.0f, 0.01f);
    EXPECT_TRUE(spans[5].italic);

    const auto richLayout{font::TextShaper::ShapeStyled(atlas, "<b>Hello</b> <#00FF00>World</#>", 0.0f, 0.0f,
                                                        glm::vec4{1.0f}, 1.0f,
                                                        font::TextShapeOptions{.richText = true})};
    EXPECT_FALSE(richLayout.quads.empty());
}
