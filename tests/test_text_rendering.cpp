/**
 * @file test_text_rendering.cpp
 * @brief Unit tests for FontAtlas, FreeType rasterization, and HarfBuzz text shaping.
 */
#include <ft2build.h>
#include <gtest/gtest.h>
#include FT_FREETYPE_H
#include "text/EmbeddedFont.hpp"
#include "text/FontAtlas.hpp"
#include "text/TextShaper.hpp"
#include "ui/UiContext.hpp"
#include <array>

using namespace bgl;

TEST(TextRenderingTest, EmbeddedFontAvailable) {
    auto data = text::GetEmbeddedFontData();
    ASSERT_FALSE(data.empty());
    EXPECT_GT(data.size(), 100000); // Liberation Mono is ~319 KB
}

TEST(TextRenderingTest, FontAtlasInitialization) {
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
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
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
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
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    std::string textToShape = "bgl Engine v0.6.8 [WebGPU]";
    auto layout = text::TextShaper::Shape(atlas, textToShape, 10.0f, 10.0f, glm::vec4(1.0f));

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
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    std::string multiLine = "Line 1: Performance 60 FPS\nLine 2: Camera [0, 0, 0]\nLine 3: Quadtree Visible";
    auto layout = text::TextShaper::Shape(atlas, multiLine, 0.0f, 0.0f);

    EXPECT_GT(layout.quads.size(), 30u);
    // Height should span at least 3 lines
    EXPECT_GE(layout.bounds.y, atlas.GetLineHeight() * 2.5f);
}

TEST(TextRenderingTest, EmptyStringReturnsZeroQuads) {
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    auto layout = text::TextShaper::Shape(atlas, "", 0.0f, 0.0f);
    EXPECT_TRUE(layout.quads.empty());
    EXPECT_FLOAT_EQ(layout.bounds.x, 0.0f);
    EXPECT_FLOAT_EQ(layout.bounds.y, 0.0f);
}

TEST(TextRenderingTest, WhitespaceOnlyHandling) {
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    // Spaces advance cursor position without generating visible textured quads
    auto layout = text::TextShaper::Shape(atlas, "     ", 0.0f, 0.0f);
    EXPECT_TRUE(layout.quads.empty());
    EXPECT_GT(layout.bounds.x, 0.0f); // Cursor advanced
}

TEST(TextRenderingTest, UnicodeUtf8SpecialSymbols) {
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 18, 1024).has_value());

    // UTF-8 string with accented characters and symbols
    std::string unicodeText = "Temp: 24.5°C | Alpha: α | Beta: β";
    auto layout = text::TextShaper::Shape(atlas, unicodeText, 0.0f, 0.0f);
    EXPECT_FALSE(layout.quads.empty());
    EXPECT_GT(layout.bounds.x, 100.0f);
}

TEST(TextRenderingTest, CustomColorTintPreserved) {
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    const glm::vec4 customColor(0.2f, 0.8f, 1.0f, 0.75f);
    auto layout = text::TextShaper::Shape(atlas, "TintedTest", 0.0f, 0.0f, customColor);
    ASSERT_FALSE(layout.quads.empty());

    for (const auto& quad : layout.quads) {
        EXPECT_FLOAT_EQ(quad.color.r, 0.2f);
        EXPECT_FLOAT_EQ(quad.color.g, 0.8f);
        EXPECT_FLOAT_EQ(quad.color.b, 1.0f);
        EXPECT_FLOAT_EQ(quad.color.a, 0.75f);
    }
}

TEST(TextRenderingTest, SdfFontAtlasInitializationAndGlyphRasterization) {
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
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
    auto data = text::GetEmbeddedFontData();
    text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(data, 16, 1024).has_value());

    const auto lfLayout = text::TextShaper::Shape(atlas, "Hello\nWorld", 0.0f, 0.0f);
    const auto crlfLayout = text::TextShaper::Shape(atlas, "Hello\r\nWorld", 0.0f, 0.0f);
    EXPECT_EQ(lfLayout.quads.size(), crlfLayout.quads.size());
    EXPECT_FLOAT_EQ(lfLayout.bounds.x, crlfLayout.bounds.x);
    EXPECT_FLOAT_EQ(lfLayout.bounds.y, crlfLayout.bounds.y);
}

#include "text/TextRenderer.hpp"

TEST(FontLibraryTest, DiscoverInspectFindAndEmbeddedAliasWork) {
    bgl::text::FontLibrary::ClearCache();
    const std::array<std::filesystem::path, 1> extraDirs{"assets/fonts"};
    const auto catalog = bgl::text::FontLibrary::Discover(extraDirs);
    ASSERT_FALSE(catalog.empty());

    const auto inspectRes = bgl::text::FontLibrary::InspectFile("assets/fonts/LiberationMono-Regular.ttf");
    ASSERT_TRUE(inspectRes.has_value()) << inspectRes.error();
    ASSERT_FALSE(inspectRes->empty());
    EXPECT_EQ(inspectRes->front().family, "Liberation Mono");
    EXPECT_TRUE(inspectRes->front().isMonospace);
    EXPECT_FALSE(inspectRes->front().isEmbedded);

    const auto byPath = bgl::text::FontLibrary::Find("assets/fonts/LiberationMono-Regular.ttf");
    ASSERT_TRUE(byPath.has_value()) << byPath.error();
    EXPECT_EQ(byPath->family, "Liberation Mono");

    const auto byFamily = bgl::text::FontLibrary::Find("Liberation Mono");
    ASSERT_TRUE(byFamily.has_value()) << byFamily.error();

    const auto embedded = bgl::text::FontLibrary::Find("embedded");
    ASSERT_TRUE(embedded.has_value()) << embedded.error();
    EXPECT_TRUE(embedded->isEmbedded);

    const auto missing = bgl::text::FontLibrary::Find("NonExistentFontFamily_XYZ_9999");
    EXPECT_FALSE(missing.has_value());

    bgl::text::FontAtlas queryAtlas;
    EXPECT_FALSE(
        queryAtlas.InitializeWithQuery(bgl::text::FontQuery{.nameOrPath = "NonExistentFont_XYZ"}, 20, 512, false, false)
            .has_value());
    EXPECT_TRUE(
        queryAtlas.InitializeWithQuery(bgl::text::FontQuery{.nameOrPath = "NonExistentFont_XYZ"}, 20, 512, false, true)
            .has_value());
    EXPECT_FALSE(queryAtlas.GetFamilyName().empty());
}

TEST(TextShaperTest, MeasureAndWordWrappingProduceValidBounds) {
    bgl::text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromFile("assets/fonts/LiberationMono-Regular.ttf", 24, 1024, true).has_value());

    EXPECT_FLOAT_EQ(bgl::text::TextShaper::Measure(atlas, "").x, 0.0f);
    EXPECT_FLOAT_EQ(bgl::text::TextShaper::Measure(atlas, "").y, 0.0f);

    const glm::vec2 singleMeasure = bgl::text::TextShaper::Measure(atlas, "Hello World", 0.75f);
    const bgl::text::TextLayout shaped =
        bgl::text::TextShaper::Shape(atlas, "Hello World", 0.0f, 0.0f, glm::vec4{1.0f}, 0.75f);
    EXPECT_NEAR(singleMeasure.x, shaped.bounds.x, 0.05f);
    EXPECT_NEAR(singleMeasure.y, shaped.bounds.y, 0.05f);

    const glm::vec2 twoLineMeasure = bgl::text::TextShaper::Measure(atlas, "Line One\nLine Two", 0.75f);
    EXPECT_GT(twoLineMeasure.y, singleMeasure.y * 1.5f);

    const auto wrapped = bgl::text::TextShaper::WrapText(
        atlas, "The quick brown fox jumps over the lazy dog\n\nSecond paragraph here.", 110.0f, 0.65f);
    EXPECT_GE(wrapped.size(), 4u);

    const auto embeddedBytes = bgl::text::GetEmbeddedFontData();
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_TRUE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
    EXPECT_FALSE(atlas.AddFallbackFromMemory(embeddedBytes).has_value());
}

TEST(TextRendererTest, MeasureTextAndAlignedDrawWithoutGpu) {
    bgl::text::TextRenderer renderer;
    EXPECT_FLOAT_EQ(renderer.MeasureText("Hello").x, 0.0f);
    renderer.DrawTextAligned("SafeNoAtlas", 50.0f, 25.0f, 0.5f);
    EXPECT_EQ(renderer.GetQueuedVertexCount(), 0u);

    bgl::text::FontAtlas atlas;
    ASSERT_TRUE(atlas.InitializeFromMemory(bgl::text::GetEmbeddedFontData(), 24, 512, false).has_value());
    renderer.SetFontAtlas(atlas);
    const glm::vec2 sz = renderer.MeasureText("Hello Engine");
    EXPECT_GT(sz.x, 10.0f);
    EXPECT_GT(sz.y, 10.0f);

    renderer.DrawTextAligned("Centered", 100.0f, 50.0f, 0.5f);
    EXPECT_GT(renderer.GetQueuedVertexCount(), 0u);
    renderer.Shutdown();
    EXPECT_EQ(renderer.GetQueuedVertexCount(), 0u);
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
}
