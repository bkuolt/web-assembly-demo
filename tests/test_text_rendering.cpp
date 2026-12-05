/**
 * @file test_text_rendering.cpp
 * @brief Unit tests for FontAtlas, FreeType rasterization, and HarfBuzz text shaping.
 */
#include <ft2build.h>
#include <gtest/gtest.h>
#include FT_FREETYPE_H
#include "rhi/Device.hpp"
#include "ui/UiContext.hpp"
#include "ui/font/UiEmbeddedFont.hpp"
#include "ui/font/UiFontAtlas.hpp"
#include "ui/font/UiTextShaper.hpp"
#include <array>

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

TEST(RetainedUITest, EmbeddedShaderAndHsvRoundtrip) {
    const std::string_view shaderSrc{ui::UiContext::GetEmbeddedShaderSource()};
    EXPECT_FALSE(shaderSrc.empty());
    EXPECT_NE(shaderSrc.find("UiUniforms"), std::string_view::npos);
    EXPECT_NE(shaderSrc.find("sdRoundedBox"), std::string_view::npos);
    EXPECT_NE(shaderSrc.find("hsv2rgb"), std::string_view::npos);
    EXPECT_NE(shaderSrc.find("backdropTexture"), std::string_view::npos);

    const glm::vec3 samples[] = {
        {1.0f, 0.0f, 0.0f},
        {0.18f, 0.65f, 0.92f},
        {0.85f, 0.72f, 0.25f},
        {0.4f, 0.4f, 0.4f},
    };
    for (const glm::vec3& rgb : samples) {
        const glm::vec3 hsv{ui::UiContext::RgbToHsv(rgb)};
        const glm::vec3 back{ui::UiContext::HsvToRgb(hsv)};
        EXPECT_NEAR(back.r, rgb.r, 1e-4f);
        EXPECT_NEAR(back.g, rgb.g, 1e-4f);
        EXPECT_NEAR(back.b, rgb.b, 1e-4f);
    }
}

TEST(RetainedUITest, WidgetHandleLifecycleAndAbaSafety) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("Panel", 10.0f, 10.0f, 280.0f)};
    auto lbl{win.AddLabel("Hello")};
    auto btn{win.AddButton("Click")};
    EXPECT_TRUE(win.IsValid());
    EXPECT_TRUE(lbl.IsValid());
    EXPECT_TRUE(btn.IsValid());
    EXPECT_EQ(ui.GetNodeCount(), 3u);

    // Removing a child invalidates its handle even if the slot is immediately reused
    auto staleBtn{btn};
    btn.Remove();
    EXPECT_FALSE(btn.IsValid());
    EXPECT_FALSE(staleBtn.IsValid());
    auto replacementBtn{win.AddButton("Replacement")};
    EXPECT_TRUE(replacementBtn.IsValid());
    EXPECT_FALSE(staleBtn.IsValid());
    EXPECT_NE(staleBtn, replacementBtn);

    // ClearChildren destroys children while preserving the window
    win.ClearChildren();
    EXPECT_TRUE(win.IsValid());
    EXPECT_FALSE(lbl.IsValid());
    EXPECT_FALSE(replacementBtn.IsValid());
    EXPECT_EQ(ui.GetNodeCount(), 1u);

    // Clear destroys everything
    ui.Clear();
    EXPECT_FALSE(win.IsValid());
    EXPECT_EQ(ui.GetNodeCount(), 0u);
}

TEST(RetainedUITest, DirtyFlagCachingSkipsIdleRebuild) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("Static", 20.0f, 20.0f, 260.0f)};
    auto lbl{win.AddLabel("FPS: 60")};
    win.AddButton("Apply");

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    const uint64_t rebuildsAfterInit{ui.GetRebuildCount()};
    EXPECT_EQ(rebuildsAfterInit, 1u);
    EXPECT_GT(ui.GetVertexCount(), 0u);

    // Identical idle frames must NOT rebuild geometry
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), rebuildsAfterInit);

    // Setting identical text is also a no-op
    lbl.SetText("FPS: 60");
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), rebuildsAfterInit);

    // Mutating text triggers exactly one geometry rebuild
    lbl.SetText("FPS: 120");
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), rebuildsAfterInit + 1u);
}

TEST(RetainedUITest, WindowDragSliderSectionScrollAreaAndBindingSync) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    float sliderVal{0.0f};
    float callbackVal{-1.0f};
    auto win{ui.CreateWindow("Controls", 20.0f, 20.0f, 300.0f)};
    auto sec{win.AddSection("Bloom Settings", true)};
    auto slider{sec.AddSlider({
        .label = "Threshold",
        .min = 0.0f,
        .max = 2.0f,
        .value = 0.0f,
        .bind = &sliderVal,
        .onChange = [&](float v) { callbackVal = v; },
    })};
    auto scroll{sec.AddScrollArea(80.0f)};
    for (int i{0}; i < 8; ++i) {
        scroll.AddLabel("Node Item");
    }

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_FLOAT_EQ(win.Rect().x, 20.0f);
    EXPECT_FLOAT_EQ(win.Rect().y, 20.0f);
    EXPECT_GE(ui.GetDrawCommandCount(), 2u); // ScrollArea splits scissor batch

    // Drag slider track to ~75% width
    const ui::UiRect slRect{slider.Rect()};
    const float dragX{slRect.x + slRect.w * 0.75f};
    const float dragY{slRect.y + slRect.h - 6.0f};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = dragX, .mouseY = dragY, .mouseDown = true, .mousePressed = true});
    EXPECT_GT(sliderVal, 1.3f);
    EXPECT_NEAR(callbackVal, sliderVal, 1e-4f);
    EXPECT_TRUE(ui.WantsMouse());

    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = dragX, .mouseY = dragY, .mouseReleased = true});

    // External variable mutation automatically syncs into retained slider
    sliderVal = 0.5f;
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_NEAR(slider.GetFloat(), 0.5f, 1e-4f);

    // Click section header to collapse and shrink window
    const float openWinH{win.Rect().h};
    const ui::UiRect secRect{sec.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = secRect.x + 40.0f, .mouseY = secRect.y + 10.0f, .mouseReleased = true});
    EXPECT_FALSE(sec.GetBool());
    EXPECT_LT(win.Rect().h, openWinH);

    // Drag window title bar (+120, +60)
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = 100.0f, .mouseY = 34.0f, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 220.0f, .mouseY = 94.0f, .mouseDown = true});
    EXPECT_NEAR(win.Rect().x, 140.0f, 0.5f);
    EXPECT_NEAR(win.Rect().y, 80.0f, 0.5f);
}

TEST(RetainedUITest, ContainerGridWrappingToggleAndOptions) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    bool toggleState{false};
    size_t segIdx{1};
    int btnClicks{0};

    auto panel{ui.CreatePanel({.title = "Inspector", .x = 20.0f, .y = 20.0f, .width = 300.0f})};
    auto grid{panel.AddContainer(
        {.horizontal = true, .columns = 2, .showBackground = true, .showBorder = true, .hoverable = true})};
    auto b0{grid.AddButton("One", [&] { ++btnClicks; })};
    auto b1{grid.AddButton("Two")};
    auto b2{grid.AddButton("Three")};
    auto b3{grid.AddButton("Four")};

    auto grp{panel.AddGroup("Display", true)};
    auto toggle{grp.AddToggle("Bloom", toggleState, "Enable HDR post-processing bloom")};
    auto optGrp{panel.AddOptionGroup({.label = "Shading",
                                      .options = {"Lit", "Wire", "Norm"},
                                      .selectedIndex = segIdx,
                                      .bind = &segIdx,
                                      .horizontal = true})};

    ui.Update(0.016f, 1024, 768, ui::UiInputState{});
    EXPECT_NEAR(b0.Rect().y, b1.Rect().y, 1.0f);
    EXPECT_GT(b1.Rect().x, b0.Rect().x);
    EXPECT_GT(b2.Rect().y, b0.Rect().y + 4.0f);
    EXPECT_NEAR(b2.Rect().y, b3.Rect().y, 1.0f);
    EXPECT_GT(panel.Rect().h, 120.0f);

    // Click Toggle
    const ui::UiRect tgR{toggle.Rect()};
    ui.Update(0.016f, 1024, 768,
              ui::UiInputState{.mouseX = tgR.x + tgR.w * 0.5f, .mouseY = tgR.y + tgR.h * 0.5f, .mouseReleased = true});
    EXPECT_TRUE(toggleState);
    EXPECT_TRUE(toggle.GetBool());
    EXPECT_TRUE(toggle.IsHovered());

    // Click first horizontal option ("Lit")
    const ui::UiRect ogR{optGrp.Rect()};
    ui.Update(0.016f, 1024, 768,
              ui::UiInputState{.mouseX = ogR.x + 15.0f, .mouseY = ogR.y + ogR.h - 8.0f, .mouseReleased = true});
    EXPECT_EQ(segIdx, 0u);
    EXPECT_EQ(optGrp.GetSelectedIndex(), 0u);

    // Click b0
    const ui::UiRect b0R{b0.Rect()};
    ui.Update(
        0.016f, 1024, 768,
        ui::UiInputState{
            .mouseX = b0R.x + b0R.w * 0.5f, .mouseY = b0R.y + b0R.h * 0.5f, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1024, 768,
              ui::UiInputState{.mouseX = b0R.x + b0R.w * 0.5f, .mouseY = b0R.y + b0R.h * 0.5f, .mouseReleased = true});
    EXPECT_EQ(btnClicks, 1);
}

TEST(RetainedUITest, ScrollableDropdownAndColorPickerHsvAndEscapeClose) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    std::vector<std::string> manyModels = {
        "ToyCar (5.1 MB)",         "Sponza (52.6 MB)",        "RobotExpressive (0.5 MB)", "Soldier (2.1 MB)",
        "DamagedHelmet (3.6 MB)",  "AntiqueCamera (16.7 MB)", "BoomBox (10.1 MB)",        "WaterBottle (8.6 MB)",
        "Shoe (7.5 MB)",           "Avocado (7.7 MB)",        "BarramundiFish (11.9 MB)", "Lantern (1.2 MB)",
        "Corset (0.3 MB)",         "Fox (0.16 MB)",           "CesiumMan (0.42 MB)",      "BrainStem (3.05 MB)",
        "ClearCoatTest (0.25 MB)", "MorphTest (0.05 MB)",     "Duck (0.11 MB)",           "ExtraCustomModel (1.0 MB)",
    };
    size_t selectedModel{0};
    bool blockedCheck{false};
    glm::vec3 color{1.0f, 0.0f, 0.0f};

    auto win{ui.CreateWindow("Browser", 10.0f, 10.0f, 320.0f)};
    auto dd{win.AddDropdown({.label = "glTF Model", .options = std::move(manyModels), .bind = &selectedModel})};
    auto bgCheck{win.AddCheckbox("Underneath", blockedCheck)};
    auto cp{win.AddColorPicker({.label = "Tint", .color = color, .bind = &color})};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    const ui::UiRect ddRect{dd.Rect()};
    const float anchorX{ddRect.x + ddRect.w * 0.5f};
    const float anchorY{ddRect.y + ddRect.h - 10.0f};

    // Open dropdown
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = anchorX, .mouseY = anchorY, .mouseReleased = true});
    EXPECT_TRUE(ui.WantsMouse());

    // Wheel down to bottom items inside popup
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = anchorX, .mouseY = anchorY + 60.0f, .wheelDelta = -5.0f});

    // Click last scrolled item (at bottom of popup) without triggering checkbox underneath
    const ui::UiRect bgR{bgCheck.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = bgR.x + 20.0f, .mouseY = ddRect.y + ddRect.h + 250.0f, .mouseReleased = true});
    EXPECT_EQ(selectedModel, 19u);
    EXPECT_FALSE(blockedCheck);

    // Open ColorPicker swatch (on right edge of cp.Rect())
    const ui::UiRect cpR{cp.Rect()};
    const float swX{cpR.x + cpR.w - 24.0f};
    const float swY{cpR.y + cpR.h * 0.5f};
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = swX, .mouseY = swY, .mouseReleased = true});
    EXPECT_TRUE(ui.WantsMouse());

    // Click Hue bar midpoint (~0.5 = cyan)
    const float hueX{cpR.x + cpR.w - 17.0f};
    const float hueY{cpR.y + cpR.h + 4.0f + 8.0f + 66.0f};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = hueX, .mouseY = hueY, .mouseDown = true, .mousePressed = true});
    EXPECT_GT(color.g, 0.5f);
    EXPECT_GT(color.b, 0.5f);
    EXPECT_LT(color.r, 0.25f);

    // Escape closes color popup cleanly
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.escapePressed = true});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 900.0f, .mouseY = 500.0f});
    EXPECT_FALSE(ui.WantsMouse());
}

TEST(RetainedUITest, DisabledTooltipHoverSuppressionAndSparklineCrosshair) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));
    ui.SetHoverEffects(true);

    const std::vector<float> samples{10.0f, 20.0f, 15.0f, 30.0f, 25.0f};
    int disabledClicks{0};

    auto win{ui.CreateWindow("HoverWin", 10.0f, 10.0f, 260.0f)};
    auto activeBtn{win.AddButton({.label = "ActionBtn", .tooltip = "Helpful button description"})};
    auto lockedBtn{win.AddButton({.label = "Locked", .onClick = [&] { ++disabledClicks; }, .enabled = false})};
    auto spark{
        win.AddSparkline({.label = "FPS", .values = samples, .minValue = 0.0f, .maxValue = 40.0f, .height = 40.0f})};

    ui.Update(0.05f, 800, 600, ui::UiInputState{});
    const size_t idleVerts{ui.GetVertexCount()};

    // Hover activeBtn -> triggers tooltip vertices
    const ui::UiRect btnR{activeBtn.Rect()};
    ui.Update(0.05f, 800, 600, ui::UiInputState{.mouseX = btnR.x + 20.0f, .mouseY = btnR.y + 10.0f});
    EXPECT_TRUE(activeBtn.IsHovered());
    const size_t hoveredVerts{ui.GetVertexCount()};
    EXPECT_GT(hoveredVerts, idleVerts);

    // Click disabled button -> must not fire onClick or report hovered
    const ui::UiRect lockR{lockedBtn.Rect()};
    ui.Update(0.05f, 800, 600,
              ui::UiInputState{.mouseX = lockR.x + 20.0f, .mouseY = lockR.y + 10.0f, .mouseReleased = true});
    EXPECT_FALSE(lockedBtn.IsHovered());
    EXPECT_EQ(disabledClicks, 0);

    // Suppress hover effects on activeBtn -> reduces geometry vs hover glow
    activeBtn.SetHoverEnabled(false);
    ui.Update(0.05f, 800, 600, ui::UiInputState{.mouseX = btnR.x + 20.0f, .mouseY = btnR.y + 10.0f});
    EXPECT_TRUE(activeBtn.IsHovered());

    // Hover sparkline -> draws crosshair indicator
    const ui::UiRect spR{spark.Rect()};
    ui.Update(0.05f, 800, 600, ui::UiInputState{.mouseX = spR.x + spR.w * 0.5f, .mouseY = spR.y + spR.h - 15.0f});
    EXPECT_TRUE(spark.IsHovered());
    EXPECT_GT(ui.GetVertexCount(), idleVerts);
}

TEST(RetainedUITest, MultiFontModalsAndLoadingScreen) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));
    EXPECT_TRUE(ui.LoadFont("mono18", "assets/fonts/LiberationMono-Regular.ttf", 18.0f).has_value());
    EXPECT_FALSE(ui.LoadFont("missing", "NonExistentFont_XYZ_404", 20.0f).has_value());

    auto win{ui.CreateWindow("FontTest", 10.0f, 10.0f, 260.0f)};
    win.AddLabel("Default Line");
    auto l2{win.AddLabel("Secondary Font Line")};
    l2.SetFont("mono18");
    win.AddLabel("Back To Default");

    ui.Update(0.016f, 800, 600, ui::UiInputState{});
    EXPECT_GE(ui.GetDrawCommandCount(), 3u);

    // Loading screen blocks background
    ui.ShowLoadingScreen("Loading World", -1.0f, "Streaming shaders...");
    EXPECT_TRUE(ui.HasOpenModal());
    ui.Update(0.1f, 800, 600, ui::UiInputState{});
    EXPECT_TRUE(ui.WantsMouse());
    ui.HideLoadingScreen();
    EXPECT_FALSE(ui.HasOpenModal());

    // Queued MessageBox blocks background button and invokes callback
    bool bgPressed{false};
    auto bgWin{ui.CreateWindow("BgWin", 10.0f, 10.0f, 240.0f)};
    auto bgBtn{bgWin.AddButton("BgButton", [&] { bgPressed = true; })};

    int resultBtn{-1};
    constexpr std::array<std::string_view, 2> kButtons{"Cancel", "OK"};
    ui.ShowMessageBox("confirm_modal", "Confirm Action", "Apply changes?", ui::MessageBoxType::Confirm, kButtons,
                      [&](int idx) { resultBtn = idx; });
    EXPECT_TRUE(ui.HasOpenModal());

    ui.Update(0.016f, 800, 600, ui::UiInputState{});
    const ui::UiRect bgBtnR{bgBtn.Rect()};
    ui.Update(0.016f, 800, 600,
              ui::UiInputState{.mouseX = bgBtnR.x + 10.0f, .mouseY = bgBtnR.y + 10.0f, .mouseReleased = true});
    EXPECT_FALSE(bgPressed);
    EXPECT_TRUE(ui.HasOpenModal());

    // Click "OK" button in centered modal (800x600: cardW=460 -> cardX=170, pad=18, innerW=424, btnGap=8, maxBtnW=128)
    // Rightmost button ("OK") center: x = 170 + 460 - 18 - 64 = 548, y = cardBottom - 18 - 13 + 2
    // Card height for 1 line: header(28) + 36 + body(24) + 14 + btn(26) = 128 -> cardY = 236, cardBottom = 364 -> okY =
    // 335
    const float okX{548.0f};
    const float okY{335.0f};
    ui.Update(0.016f, 800, 600,
              ui::UiInputState{.mouseX = okX, .mouseY = okY, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 800, 600, ui::UiInputState{.mouseX = okX, .mouseY = okY, .mouseReleased = true});
    EXPECT_EQ(resultBtn, 1);
    EXPECT_FALSE(ui.HasOpenModal());
}

TEST(RetainedUITest, AnchoringAndDragClamping) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{
        ui.CreateWindow(ui::WindowDesc{.title = "BottomRight", .width = 240.0f, .anchor = ui::Anchor::BottomRight})};
    win.AddLabel("Line 1");
    win.AddLabel("Line 2");

    auto panel{ui.CreatePanel(ui::PanelDesc{.title = "Centered", .width = 200.0f, .anchor = ui::Anchor::Center})};
    panel.AddButton("CenteredBtn");

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    const ui::UiRect winRect{win.Rect()};
    EXPECT_NEAR(winRect.x + winRect.w, 1280.0f - 16.0f, 1.0f);
    EXPECT_NEAR(winRect.y + winRect.h, 720.0f - 16.0f, 1.0f);

    const ui::UiRect panelRect{panel.Rect()};
    EXPECT_NEAR(panelRect.x + panelRect.w * 0.5f, 640.0f, 1.0f);
    EXPECT_NEAR(panelRect.y + panelRect.h * 0.5f, 360.0f, 1.0f);

    // Drag window by its title bar far off-screen and ensure it remains clamped inside viewport.
    const float titleX{winRect.x + winRect.w * 0.5f};
    const float titleY{winRect.y + 10.0f};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = titleX, .mouseY = titleY, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 3000.0f, .mouseY = 3000.0f, .mouseDown = true});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 3000.0f, .mouseY = 3000.0f, .mouseReleased = true});

    const ui::UiRect draggedRect{win.Rect()};
    EXPECT_GE(draggedRect.x, 0.0f);
    EXPECT_GE(draggedRect.y, 0.0f);
    EXPECT_LE(draggedRect.x + draggedRect.w, 1280.0f);
    EXPECT_LE(draggedRect.y + draggedRect.h, 720.0f);
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, MultiWindowZOrderBringToFront) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    bool backClicked{false};
    bool frontClicked{false};
    auto winA{ui.CreateWindow("WinA", 40.0f, 40.0f, 220.0f)};
    auto btnA{winA.AddButton("BtnA", [&] { backClicked = true; })};

    auto winB{ui.CreateWindow("WinB", 40.0f, 40.0f, 220.0f)};
    auto btnB{winB.AddButton("BtnB", [&] { frontClicked = true; })};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_TRUE(ui.ValidateInvariants());

    // WinB was created second, so it is on top; clicking overlapping button hits BtnB.
    const ui::UiRect rectB{btnB.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{
                  .mouseX = rectB.x + 12.0f, .mouseY = rectB.y + 10.0f, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = rectB.x + 12.0f, .mouseY = rectB.y + 10.0f, .mouseReleased = true});
    EXPECT_TRUE(frontClicked);
    EXPECT_FALSE(backClicked);

    // Bring WinA to front and click overlapping region again; now BtnA receives click.
    frontClicked = false;
    ui.BringToFront(winA.Id());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_TRUE(ui.ValidateInvariants());

    const ui::UiRect rectA{btnA.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{
                  .mouseX = rectA.x + 12.0f, .mouseY = rectA.y + 10.0f, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = rectA.x + 12.0f, .mouseY = rectA.y + 10.0f, .mouseReleased = true});
    EXPECT_TRUE(backClicked);
    EXPECT_FALSE(frontClicked);
}

TEST(RetainedUITest, ViewportZeroAndTinyResizeClamping) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow(ui::WindowDesc{.title = "ResizeWin", .width = 240.0f, .anchor = ui::Anchor::BottomRight})};
    win.AddLabel("Status");
    win.AddButton("Action");

    ui.Update(0.016f, 3840, 2160, ui::UiInputState{});
    ui.Update(0.016f, 0, 0, ui::UiInputState{});
    ui.Update(0.016f, 100, 100, ui::UiInputState{});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    const ui::UiRect r{win.Rect()};
    EXPECT_TRUE(std::isfinite(r.x));
    EXPECT_TRUE(std::isfinite(r.y));
    EXPECT_TRUE(std::isfinite(r.w));
    EXPECT_TRUE(std::isfinite(r.h));
    EXPECT_NEAR(r.x + r.w, 1280.0f - 16.0f, 1.0f);
    EXPECT_NEAR(r.y + r.h, 720.0f - 16.0f, 1.0f);
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, StressRemoveAndSlotReuseWhileActive) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("StressWin", 20.0f, 20.0f, 300.0f)};
    float sliderVal{0.5f};
    auto slider{win.AddSlider({.label = "Val", .min = 0.0f, .max = 1.0f, .bind = &sliderVal})};
    std::vector<std::string> opts{"A", "B", "C"};
    auto dd{win.AddDropdown({.label = "Drop", .options = opts})};

    for (int i{0}; i < 1000; ++i) {
        auto lbl{win.AddLabel("Temp")};
        if (i % 2 == 0) {
            lbl.Remove();
        }
    }
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_TRUE(ui.ValidateInvariants());

    // Start dragging slider and remove it mid-drag
    const ui::UiRect sr{slider.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{
                  .mouseX = sr.x + sr.w * 0.5f, .mouseY = sr.y + sr.h - 8.0f, .mouseDown = true, .mousePressed = true});
    slider.Remove();
    EXPECT_FALSE(slider.IsValid());
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = sr.x + sr.w * 0.8f, .mouseY = sr.y + sr.h - 8.0f, .mouseReleased = true});
    EXPECT_TRUE(ui.ValidateInvariants());

    // Open dropdown and remove it while open
    const ui::UiRect dr{dd.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{
                  .mouseX = dr.x + 20.0f, .mouseY = dr.y + dr.h - 10.0f, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = dr.x + 20.0f, .mouseY = dr.y + dr.h - 10.0f, .mouseReleased = true});
    dd.Remove();
    EXPECT_FALSE(dd.IsValid());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_TRUE(ui.ValidateInvariants());

    ui.Clear();
    EXPECT_EQ(ui.GetNodeCount(), 0u);
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, ZeroFrameWantsMouseAndPopupCapture) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("HoverWin", 20.0f, 20.0f, 240.0f)};
    auto dd{win.AddDropdown({.label = "Mode", .options = {"One", "Two"}})};

    // Initial frame outside UI
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 900.0f, .mouseY = 500.0f});
    EXPECT_FALSE(ui.WantsMouse());

    // Press directly over dropdown without prior hover frame
    const ui::UiRect dr{dd.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{
                  .mouseX = dr.x + 20.0f, .mouseY = dr.y + dr.h - 10.0f, .mouseDown = true, .mousePressed = true});
    EXPECT_TRUE(ui.WantsMouse());

    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = dr.x + 20.0f, .mouseY = dr.y + dr.h - 10.0f, .mouseReleased = true});
    // Popup is open, so moving mouse outside still keeps WantsMouse() true
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 900.0f, .mouseY = 500.0f});
    EXPECT_TRUE(ui.WantsMouse());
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

TEST(RetainedUITest, TextCacheHitSkipsReshape) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("CacheWin", 10.0f, 10.0f, 260.0f)};
    auto lbl1{win.AddLabel("Identical Label Text")};
    auto lbl2{win.AddLabel("Identical Label Text")};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_GE(ui.GetShaperCacheHits(), 1u);

    const uint64_t missesBefore{ui.GetShaperCacheMisses()};
    lbl1.SetText("Temp");
    lbl1.SetText("Identical Label Text");
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetShaperCacheMisses(), missesBefore);
}

TEST(RetainedUITest, WidgetStyleMergeFindByTagAndSliderReset) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("StyleWin", 10.0f, 10.0f, 280.0f)};
    bool clicked{false};
    auto btn{win.AddButton("Apply")};
    btn.SetTag("apply_btn");
    btn.SetOnClick([&] { clicked = true; });
    btn.SetStyle({.backgroundColor = glm::vec4{0.8f, 0.2f, 0.2f, 1.0f}, .cornerRadius = 8.0f});

    // Sparse patch must preserve previously set backgroundColor while updating cornerRadius
    btn.SetStyle({.cornerRadius = 12.0f});
    const auto found{win.FindByTag("apply_btn")};
    EXPECT_EQ(found, btn);

    float val{0.75f};
    auto sl{
        win.AddSlider({.label = "Gain", .min = 0.0f, .max = 2.0f, .value = 0.75f, .defaultValue = 0.5f, .bind = &val})};
    sl.SetRange(0.0f, 4.0f, 0.25f);
    sl.SetFormat("{:.1f}");

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    const ui::UiRect br{btn.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = br.x + 10.0f, .mouseY = br.y + 8.0f, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = br.x + 10.0f, .mouseY = br.y + 8.0f, .mouseReleased = true});
    EXPECT_TRUE(clicked);

    // Double-click on slider track resets to defaultValue (0.5f)
    const ui::UiRect sr{sl.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = sr.x + sr.w * 0.8f,
                               .mouseY = sr.y + sr.h - 8.0f,
                               .mouseDown = true,
                               .mousePressed = true,
                               .leftDoubleClick = true});
    EXPECT_NEAR(val, 0.5f, 1e-4f);

    btn.ResetStyle();
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, ContainerFlowPanelResizeToggleAndOptionGroup) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto panel{ui.CreatePanel(ui::PanelDesc{.title = "Resizable",
                                            .x = 20.0f,
                                            .y = 20.0f,
                                            .width = 240.0f,
                                            .height = 160.0f,
                                            .resizable = true,
                                            .accentBar = true})};
    auto row{panel.AddContainer({.horizontal = true, .columns = 0, .itemWidth = 90.0f, .wrap = true})};
    row.AddButton("A");
    row.AddButton("B");
    row.AddButton("C");

    bool tVal{false};
    auto tg{panel.AddToggle(
        {.label = "Wireframe", .bind = &tVal, .style = ui::ToggleStyle::CheckBox, .icon = ui::UiIcon::Cube})};
    auto og{panel.AddOptionGroup(
        {.label = "Modes", .options = {"M0", "M1", "M2"}, .horizontal = true, .allowDeselect = true})};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    const ui::UiRect pr{panel.Rect()};
    const float handleX{pr.x + pr.w - 6.0f};
    const float handleY{pr.y + pr.h - 6.0f};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = handleX, .mouseY = handleY, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = handleX + 60.0f, .mouseY = handleY + 40.0f, .mouseDown = true});
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = handleX + 60.0f, .mouseY = handleY + 40.0f, .mouseReleased = true});
    EXPECT_GT(panel.Rect().w, pr.w + 40.0f);
    EXPECT_TRUE(tg.IsValid());
    EXPECT_EQ(og.GetSelectedIndex(), 0u);
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, KeyboardTabFocusRingAndHoverDelay) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("FocusWin", 20.0f, 20.0f, 260.0f)};
    bool b1Hit{false};
    auto b1{win.AddButton({.label = "First", .onClick = [&] { b1Hit = true; }, .tooltip = "Tip 1"})};
    auto b2{win.AddButton("Second")};
    float sv{0.5f};
    auto sl{win.AddSlider({.label = "Step", .min = 0.0f, .max = 1.0f, .step = 0.25f, .value = 0.5f, .bind = &sv})};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_FALSE(ui.IsFocusRingVisible());

    // Tab focuses first focusable widget and shows focus ring
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.tabPressed = true});
    EXPECT_TRUE(b1.IsFocused());
    EXPECT_TRUE(ui.IsFocusRingVisible());

    // Space activates focused button
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.spacePressed = true});
    EXPECT_TRUE(b1Hit);

    // Tab twice to reach slider, then Right arrow steps slider
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.tabPressed = true});
    EXPECT_TRUE(b2.IsFocused());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.tabPressed = true});
    EXPECT_TRUE(sl.IsFocused());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.rightPressed = true});
    EXPECT_NEAR(sv, 0.75f, 1e-4f);

    // Hover delay accumulates before tooltipDelaySec (0.35s)
    const ui::UiRect br1{b1.Rect()};
    ui.Update(0.10f, 1280, 720, ui::UiInputState{.mouseX = br1.x + 10.0f, .mouseY = br1.y + 8.0f});
    EXPECT_LT(ui.GetHoverDurationSec(), ui.Style().tooltipDelaySec);
    ui.Update(0.20f, 1280, 720, ui::UiInputState{.mouseX = br1.x + 10.0f, .mouseY = br1.y + 8.0f});
    EXPECT_LT(ui.GetHoverDurationSec(), ui.Style().tooltipDelaySec);
    ui.Update(0.20f, 1280, 720, ui::UiInputState{.mouseX = br1.x + 10.0f, .mouseY = br1.y + 8.0f});
    EXPECT_GE(ui.GetHoverDurationSec(), ui.Style().tooltipDelaySec);
}

TEST(RetainedUITest, StandaloneProgressBarModesAndSmoothing) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win{ui.CreateWindow("ProgressWin", 10.0f, 10.0f, 280.0f)};
    auto pb1{win.AddProgress({.fraction = 0.0f,
                              .statusText = "12 / 24 MB",
                              .label = "Upload",
                              .textMode = ui::ProgressTextMode::Ratio,
                              .showStripes = true,
                              .smoothAnimation = true})};
    auto pb2{win.AddProgress({.fraction = -1.0f,
                              .statusText = "Scanning...",
                              .label = "Scan",
                              .textMode = ui::ProgressTextMode::Custom,
                              .smoothAnimation = false})};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    pb1.SetProgress(1.0f, "24 / 24 MB");
    pb2.SetProgress(1.0f, "Done");
    for (int i{0}; i < 30; ++i) {
        ui.Update(0.05f, 1280, 720, ui::UiInputState{});
    }
    // After determinate bars settle at 1.0f, idle frames must not trigger geometry rebuilds
    const uint64_t settledRebuilds{ui.GetRebuildCount()};
    ui.Update(0.05f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), settledRebuilds);

    EXPECT_TRUE(pb2.IsValid());
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, LoadingScreenStagesCancelRetryAndAutoFade) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    bool cancelled{false};
    ui.ShowLoadingScreen(ui::LoadingScreenDesc{
        .mode = ui::LoadingMode::FullscreenModal,
        .title = "Loading Scene",
        .stageText = "Stage 1/4: Fetching",
        .detailText = "ToyCar.glb",
        .fraction = 0.25f,
        .showEta = true,
        .cancelable = true,
        .onCancel = [&] { cancelled = true; },
        .autoFadeOnComplete = true,
    });
    EXPECT_TRUE(ui.HasOpenModal());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    // Escape cancels when cancelable
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.escapePressed = true});
    EXPECT_TRUE(cancelled);
    EXPECT_FALSE(ui.HasOpenModal());

    // Error + Retry flow
    bool retried{false};
    ui.ShowLoadingScreen(ui::LoadingScreenDesc{.mode = ui::LoadingMode::FloatingBanner, .title = "Loading"});
    EXPECT_FALSE(ui.HasOpenModal()); // FloatingBanner is non-blocking
    ui.FailLoadingScreen("Load Failed", "Network timeout", [&] { retried = true; });
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.escapePressed = true});
    EXPECT_FALSE(retried);

    // Auto-fade on completion
    ui.ShowLoadingScreen(ui::LoadingScreenDesc{.title = "Completing", .fraction = 1.0f, .autoFadeOnComplete = true});
    for (int i{0}; i < 30; ++i) {
        ui.Update(0.05f, 1280, 720, ui::UiInputState{});
    }
    EXPECT_FALSE(ui.HasOpenModal());
}

TEST(RetainedUITest, MessageBoxDetailsCheckboxAndKeyboard) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    bool dontAsk{false};
    int resultBtn{-1};
    ui.ShowMessageBox(ui::MessageBoxDesc{
        .id = "err_detail_modal",
        .title = "Load Error",
        .message = "Could not load asset.",
        .details = "Line 1: HTTP 404\nLine 2: Check path\nLine 3: Fallback failed\nLine 4: Trace end\nLine 5: Extra",
        .type = ui::MessageBoxType::Error,
        .buttons = {"Cancel", "Retry"},
        .defaultButtonIndex = 1,
        .cancelButtonIndex = 0,
        .dontAskAgainLabel = "Don't ask again",
        .dontAskAgainBind = &dontAsk,
        .onResult = [&](int idx) { resultBtn = idx; },
    });
    EXPECT_TRUE(ui.HasOpenModal());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    // Enter triggers defaultButtonIndex (1 = Retry)
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.enterPressed = true});
    EXPECT_EQ(resultBtn, 1);
    EXPECT_FALSE(ui.HasOpenModal());

    // Esc triggers cancelButtonIndex (0 = Cancel)
    resultBtn = -1;
    ui.ShowMessageBox(ui::MessageBoxDesc{
        .id = "esc_modal",
        .title = "Confirm",
        .message = "Proceed?",
        .buttons = {"No", "Yes"},
        .defaultButtonIndex = 1,
        .cancelButtonIndex = 0,
        .onResult = [&](int idx) { resultBtn = idx; },
    });
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.escapePressed = true});
    EXPECT_EQ(resultBtn, 0);
    EXPECT_FALSE(ui.HasOpenModal());
}

TEST(RetainedUITest, CustomDialogModalFocusTrapAndChildren) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    bool bgClicked{false};
    auto bgWin{ui.CreateWindow("Bg", 10.0f, 10.0f, 220.0f)};
    auto bgBtn{bgWin.AddButton("BgBtn", [&] { bgClicked = true; })};

    bool closedCb{false};
    auto dlg{ui.CreateDialog(ui::DialogDesc{
        .title = "Custom Dialog",
        .modal = true,
        .closeable = true,
        .width = 360.0f,
        .onClose = [&] { closedCb = true; },
    })};
    bool dlgAction{false};
    auto dBtn1{dlg.AddButton("Ok", [&] { dlgAction = true; })};
    auto dBtn2{dlg.AddButton("Cancel")};

    EXPECT_TRUE(ui.HasOpenBlockingDialog());
    EXPECT_TRUE(ui.HasOpenModal());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    // Background button click must be blocked by modal dialog
    const ui::UiRect br{bgBtn.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = br.x + 10.0f, .mouseY = br.y + 8.0f, .mouseReleased = true});
    EXPECT_FALSE(bgClicked);

    // Tab must trap focus exclusively inside dialog children (never bgBtn)
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.tabPressed = true});
    EXPECT_TRUE(dBtn1.IsFocused());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.tabPressed = true});
    EXPECT_TRUE(dBtn2.IsFocused());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.tabPressed = true});
    EXPECT_TRUE(dBtn1.IsFocused());
    EXPECT_FALSE(bgBtn.IsFocused());

    // Esc closes dialog and invokes onClose
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.escapePressed = true});
    EXPECT_TRUE(closedCb);
    EXPECT_FALSE(dlg.IsValid());
    EXPECT_FALSE(ui.HasOpenBlockingDialog());
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, ToastQueueAutoExpireAndMaxCap) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    for (int i{0}; i < 6; ++i) {
        ui.ShowToast("Toast " + std::to_string(i), ui::MessageBoxType::Info, 1.0f);
    }
    EXPECT_EQ(ui.GetToastCount(), 4u);

    // Advance past fade-in (0.2s) into hold state (0.4s..0.6s) -> 0 rebuilds during hold
    for (int i{0}; i < 5; ++i) {
        ui.Update(0.08f, 1280, 720, ui::UiInputState{});
    }
    const uint64_t holdRebuilds{ui.GetRebuildCount()};
    ui.Update(0.05f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), holdRebuilds);

    // Advance past 1.0s duration -> all toasts expire
    for (int i{0}; i < 15; ++i) {
        ui.Update(0.08f, 1280, 720, ui::UiInputState{});
    }
    EXPECT_EQ(ui.GetToastCount(), 0u);
}

TEST(RetainedUITest, TabsSwitchAndBindingSync) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    size_t activeTab{0};
    auto win{ui.CreateWindow("TabWin", 10.0f, 10.0f, 300.0f)};
    auto tabs{win.AddTabs({.activeTab = 0, .bind = &activeTab})};
    auto tab0{tabs.AddTab("Camera")};
    auto tab1{tabs.AddTab("Post")};
    auto btn0{tab0.AddButton("Reset Cam")};
    auto btn1{tab1.AddButton("Toggle Bloom")};

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_GT(btn0.Rect().h, 0.0f);

    // Sync external binding to tab 1
    activeTab = 1;
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(tabs.GetSelectedIndex(), 1u);
    EXPECT_GT(btn1.Rect().h, 0.0f);

    // Click first tab header to switch back to 0
    const ui::UiRect tr{tabs.Rect()};
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = tr.x + 20.0f, .mouseY = tr.y + 12.0f, .mouseReleased = true});
    EXPECT_EQ(activeTab, 0u);
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, TextInputUtf8ClipboardAndIdleBlink) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    std::string clipStore{};
    ui.SetClipboardCallbacks([&]() { return clipStore; }, [&](std::string_view s) { clipStore = std::string{s}; });

    std::string textVal{};
    auto win{ui.CreateWindow("InputWin", 10.0f, 10.0f, 300.0f)};
    auto ti{win.AddSearchBox("Search...", textVal)};
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    // Unfocused: idle frames produce 0 rebuilds (no caret blink)
    const uint64_t unfocusedRebuilds{ui.GetRebuildCount()};
    ui.Update(0.25f, 1280, 720, ui::UiInputState{});
    ui.Update(0.25f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), unfocusedRebuilds);

    // Focus and type UTF-8 ("café")
    ti.Focus();
    EXPECT_TRUE(ui.WantsKeyboard());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.textInputUtf8 = "caf\xC3\xA9"});
    EXPECT_EQ(textVal, "caf\xC3\xA9");

    // Backspace deletes entire 2-byte UTF-8 'é' cleanly (leaving "caf")
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.backspacePressed = true});
    EXPECT_EQ(textVal, "caf");

    // Copy & Paste
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.copyPressed = true});
    EXPECT_EQ(clipStore, "caf");
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.pasteTextUtf8 = "_bar"});
    EXPECT_EQ(textVal, "caf_bar");
}

TEST(RetainedUITest, ShowPromptSubmitsText) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    std::string submitted{};
    ui.ShowPrompt("Open URL", "Enter glTF URL:", "https://...", "https://example.com/a.glb",
                  [&](std::string_view s) { submitted = std::string{s}; });
    EXPECT_TRUE(ui.HasOpenBlockingDialog());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});

    // Enter submits focused TextInput inside prompt
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.enterPressed = true});
    EXPECT_EQ(submitted, "https://example.com/a.glb");
    EXPECT_FALSE(ui.HasOpenBlockingDialog());
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, HudPanelToggleAndThrottle) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto hud = ui.CreatePanel(ui::PanelDesc{
        .title = "Telemetry HUD [F3]",
        .x = 14.0f,
        .y = 14.0f,
        .width = 275.0f,
        .anchor = ui::Anchor::TopLeft,
        .accentBar = true,
        .visible = true,
    });
    auto lbl = hud.AddLabel(ui::LabelDesc{
        .text = "FPS: 60.0 (16.67 ms)",
        .style = ui::TextStyle{.outlineColor = glm::vec4{0.0f, 0.0f, 0.0f, 0.9f}, .outlineWidth = 1.5f},
    });

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    const uint64_t missesAfterFirst = ui.GetShaperCacheMisses();
    const uint64_t rebuildsAfterFirst = ui.GetRebuildCount();
    EXPECT_GT(missesAfterFirst, 0u);

    // Repeating identical telemetry text must not dirty/reshape
    lbl.SetText("FPS: 60.0 (16.67 ms)");
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_EQ(ui.GetRebuildCount(), rebuildsAfterFirst);

    // Toggling HUD panel off & on preserves invariants
    hud.SetVisible(false);
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    const uint64_t rebuildsAfterHide = ui.GetRebuildCount();
    EXPECT_GT(rebuildsAfterHide, rebuildsAfterFirst);

    hud.SetVisible(true);
    lbl.SetText("FPS: 120.0 (8.33 ms)");
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_GT(ui.GetRebuildCount(), rebuildsAfterHide);
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUITest, Vec3EditTreeNodeAndContextMenu) {
    ui::UiContext ui;
    ASSERT_TRUE(ui.SetDefaultFont("embedded", 24.0f));

    auto win = ui.CreateWindow("Inspector", 10.0f, 10.0f, 300.0f);
    glm::vec3 pos{1.0f, 2.0f, 3.0f};
    glm::vec3 lastChanged{0.0f};
    auto vec = win.AddVec3Edit(ui::Vec3EditDesc{
        .label = "Position",
        .step = 0.1f,
        .bind = &pos,
        .onChange = [&](const glm::vec3& v) { lastChanged = v; },
    });

    int syncCalls{0};
    vec.SetSyncCallback([&]() { ++syncCalls; });

    bool toggledExpanded{false};
    bool selectedCalled{false};
    auto tree = win.AddTreeNode(ui::TreeNodeDesc{
        .label = "RootMesh",
        .expanded = false,
        .selected = false,
        .onToggle = [&](bool exp) { toggledExpanded = exp; },
        .onSelect = [&]() { selectedCalled = true; },
    });
    auto childLbl = tree.AddLabel("Child Prim");

    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_GE(syncCalls, 1);

    // Collapsed TreeNode: child has zero/unlaid-out height until expanded
    tree.SetExpanded(true);
    ui.Update(0.016f, 1280, 720, ui::UiInputState{});
    EXPECT_TRUE(tree.IsExpanded());
    EXPECT_GT(ui.GetNodeRect(childLbl.Id()).h, 0.0f);

    // Click TreeNode label to select
    const ui::UiRect treeRect = ui.GetNodeRect(tree.Id());
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = treeRect.x + 36.0f, .mouseY = treeRect.y + 8.0f, .mousePressed = true});
    EXPECT_TRUE(tree.IsSelected());
    EXPECT_TRUE(selectedCalled);

    // Vec3Edit drag scrub on X axis (first third of widget)
    const ui::UiRect vRect = ui.GetNodeRect(vec.Id());
    const float axisY = vRect.y + vRect.h - 10.0f;
    const float axisX = vRect.x + 20.0f;
    ui.Update(0.016f, 1280, 720,
              ui::UiInputState{.mouseX = axisX, .mouseY = axisY, .mouseDown = true, .mousePressed = true});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = axisX + 10.0f, .mouseY = axisY, .mouseDown = true});
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = axisX + 10.0f, .mouseY = axisY, .mouseReleased = true});
    EXPECT_NEAR(pos.x, 2.0f, 0.01f);
    EXPECT_NEAR(lastChanged.x, 2.0f, 0.01f);

    // ContextMenu open & item click
    bool menuClicked{false};
    std::vector<ui::MenuItemDesc> items{
        {.label = "Reset Transform", .onClick = [&]() { menuClicked = true; }},
        {.separator = true},
        {.label = "Disabled", .enabled = false},
    };
    ui.ShowContextMenu(100.0f, 100.0f, items);
    EXPECT_TRUE(ui.HasOpenContextMenu());
    ui.Update(0.016f, 1280, 720, ui::UiInputState{.mouseX = 120.0f, .mouseY = 112.0f, .mousePressed = true});
    EXPECT_TRUE(menuClicked);
    EXPECT_FALSE(ui.HasOpenContextMenu());
    EXPECT_TRUE(ui.ValidateInvariants());
}

TEST(RetainedUiRenderSmokeTest, HeadlessVulkanBuildAndDraw) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::Vulkan,
        .width = 64,
        .height = 64,
        .nativeWindowHandle = nullptr,
        .enableValidation = true,
    })};
    if (!devRes) {
        GTEST_SKIP() << "Headless Vulkan RHI unavailable: " << devRes.error();
    }
    rhi::Device device{std::move(*devRes)};

    ui::UiContext ui;
    ASSERT_TRUE(ui.Initialize(&device, rhi::Format::BGRA8Unorm, 1).has_value());
    EXPECT_TRUE(ui.IsInitialized());
    EXPECT_TRUE(ui.IsSdfFontReady());

    auto win = ui.CreateWindow("Smoke", 12.0f, 12.0f, 260.0f);
    win.AddLabel("Hello Headless GPU");
    win.AddButton("Click");
    ui.Update(0.016f, 640, 480, ui::UiInputState{});
    EXPECT_GT(ui.GetVertexCount(), 0u);
    EXPECT_GT(ui.GetIndexCount(), 0u);
    EXPECT_GT(ui.GetDrawCommandCount(), 0u);

    auto texRes{device.CreateTexture({
        .label = "UiSmokeTarget",
        .size = {64, 64, 1},
        .format = rhi::Format::BGRA8Unorm,
        .usage = rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::CopySrc,
    })};
    ASSERT_TRUE(texRes.has_value()) << texRes.error();
    auto viewRes{device.CreateTextureView((*texRes).Get(), {
                                                               .label = "UiSmokeTargetView",
                                                               .format = rhi::Format::BGRA8Unorm,
                                                               .dimension = rhi::TextureViewDimension::View2D,
                                                           })};
    ASSERT_TRUE(viewRes.has_value()) << viewRes.error();

    rhi::CommandEncoder enc{"UiSmoke"};
    rhi::RenderPassColorAttachment att{.view = (*viewRes).Get(),
                                       .loadOp = rhi::LoadOp::Clear,
                                       .storeOp = rhi::StoreOp::Store,
                                       .clearValue = {0.1f, 0.1f, 0.1f, 1.0f}};
    {
        auto pass{enc.BeginRenderPass({.label = "UiSmokePass", .colorAttachments = {&att, 1}})};
        ui.Render(pass, 64, 64);
    }
    device.Submit(enc);
    device.WaitIdle();
    ui.Shutdown();
    EXPECT_FALSE(ui.IsInitialized());
}
