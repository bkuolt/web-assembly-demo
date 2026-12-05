#include "bgl/bgl.hpp"
#include <array>
#include <cmath>
#include <fstream>
#include <gtest/gtest.h>
#include <type_traits>
#include <vector>

static_assert(std::is_same_v<bgl::Camera, bgl::core::Camera>);
static_assert(std::is_same_v<bgl::CameraMode, bgl::core::CameraMode>);

TEST(GuiPublicApi, CallsWithoutEngineAreSafeNoOps) {
    bool checked{true};

    bgl::gui::SetHoverEffects(true);
    EXPECT_TRUE(bgl::gui::AreHoverEffectsEnabled());
    EXPECT_FALSE(bgl::gui::WantsMouse());
    bgl::gui::SetAccentColor({0.2f, 0.7f, 0.9f});

    bgl::gui::Widget invalidWin = bgl::gui::CreateWindow("NoEngine");
    EXPECT_FALSE(invalidWin.IsValid());
    EXPECT_FALSE(static_cast<bool>(invalidWin));
    invalidWin.SetVisible(true);
    invalidWin.SetEnabled(false);
    invalidWin.SetText("Ignored");
    invalidWin.SetTooltip("Ignored");
    invalidWin.SetFloat(1.5f);
    invalidWin.SetBool(false);
    invalidWin.SetSelectedIndex(2);
    invalidWin.SetColor3({1.0f, 0.5f, 0.25f});
    EXPECT_FALSE(invalidWin.AddButton("Click").IsValid());
    EXPECT_FALSE(invalidWin.AddCheckbox("Toggle", checked).IsValid());
    EXPECT_FALSE(invalidWin.AddSlider({.label = "Slider", .min = 0.0f, .max = 2.0f}).IsValid());
    invalidWin.ClearChildren();
    invalidWin.Remove();

    EXPECT_FALSE(bgl::gui::CreatePanel({.title = "Panel"}).IsValid());
    EXPECT_FALSE(bgl::gui::CreateBadge({.x = 12.0f, .y = 12.0f, .text = "Tag"}).IsValid());
    EXPECT_FALSE(bgl::gui::CreateLoadingBanner({.title = "Loading"}).IsValid());
    bgl::gui::Clear();

    bgl::gui::ShowMessage("Title", "Message");
    bgl::gui::ShowConfirm("Confirm", "Sure?", {});
    bgl::gui::CloseMessageBox("id");
    bgl::gui::ShowLoadingScreen("Loading");
    bgl::gui::HideLoadingScreen();
    EXPECT_FALSE(bgl::gui::LoadFont("mono", "embedded"));
    EXPECT_FALSE(bgl::gui::SetDefaultFont("embedded"));

    EXPECT_TRUE(checked);
}

TEST(GuiPublicApi, DiscoverFontsReturnsAtLeastOneValidDescriptor) {
    const auto fonts{bgl::gui::DiscoverFonts()};
    EXPECT_FALSE(fonts.empty());
    bool foundNonEmpty{false};
    for (const auto& f : fonts) {
        if (!f.family.empty()) {
            foundNonEmpty = true;
            break;
        }
    }
    EXPECT_TRUE(foundNonEmpty);
}

TEST(EnginePublicApi, CreateEntityFindAndSceneReloadInvalidatesOldHandles) {
    bgl::EngineConfig cfg{};
    cfg.width = 320;
    cfg.height = 240;
    cfg.title = "bgl_api_test";
    cfg.headless = true;
    auto engineRes{bgl::Engine::Create(cfg)};
    if (!engineRes) {
        GTEST_SKIP() << "Skipping live GPU Engine test: " << engineRes.error();
    }

    auto& engine{**engineRes};
    EXPECT_TRUE(engine.IsRunning());
    EXPECT_EQ(engine.Width(), 320u);
    EXPECT_EQ(engine.Height(), 240u);

    bgl::Entity parent = engine.CreateEntity("TestParent");
    bgl::Entity child = engine.CreateEntity("TestChild");
    ASSERT_TRUE(parent.IsValid());
    ASSERT_TRUE(child.IsValid());
    EXPECT_EQ(parent.Name(), "TestParent");

    parent.SetPosition({1.0f, 2.0f, 3.0f});
    EXPECT_FLOAT_EQ(parent.Position().x, 1.0f);
    EXPECT_FLOAT_EQ(parent.Position().y, 2.0f);
    EXPECT_FLOAT_EQ(parent.Position().z, 3.0f);

    // Zero-length quaternion must safely fall back to finite identity rotation
    parent.SetRotation(glm::quat{0.0f, 0.0f, 0.0f, 0.0f});
    const glm::quat safeRot{parent.Rotation()};
    EXPECT_TRUE(std::isfinite(safeRot.w) && std::isfinite(safeRot.x) && std::isfinite(safeRot.y) &&
                std::isfinite(safeRot.z));
    EXPECT_FLOAT_EQ(safeRot.w, 1.0f);

    child.SetParent(parent);
    child.AddLight({.type = bgl::LightType::Point, .color = {1.0f, 0.5f, 0.25f}, .intensity = 3.0f});
    child.AddLight({.type = bgl::LightType::Point, .color = {0.2f, 0.9f, 0.4f}, .intensity = 7.0f});

    bgl::Entity found = engine.FindEntity("TestChild");
    EXPECT_TRUE(found.IsValid());
    EXPECT_TRUE(static_cast<bool>(found));
    EXPECT_EQ(found, child);
    EXPECT_NE(found, parent);
    EXPECT_EQ(found.Name(), "TestChild");
    EXPECT_FALSE(engine.FindEntity("DoesNotExist").IsValid());

    engine.Settings().exposure = 1.5f;
    const bgl::Engine& constEngine = engine;
    EXPECT_FLOAT_EQ(constEngine.Settings().exposure, 1.5f);
    EXPECT_EQ(constEngine.GetCamera().GetMode(), bgl::CameraMode::Orbit);

    EXPECT_TRUE(bgl::gui::SetDefaultFont("embedded", 24.0f));
    EXPECT_TRUE(bgl::gui::LoadFont("mono_file", "assets/fonts/LiberationMono-Regular.ttf", 20.0f));
    bgl::gui::SetHoverEffects(true);
    EXPECT_TRUE(bgl::gui::AreHoverEffectsEnabled());
    bgl::gui::SetAccentColor({0.24f, 0.62f, 0.96f});
    bgl::gui::ShowMessage("EngineNotice", "Public modal queued", bgl::gui::MessageType::Info);
    bgl::gui::CloseMessageBox("EngineNotice");

    bool toggleVal{true};
    size_t optionIdx{0};
    auto win = bgl::gui::CreateWindow("Test");
    ASSERT_TRUE(win.IsValid());
    auto panel = win.AddPanel({.title = "PanelCard", .collapsible = true, .open = true});
    auto row = panel.AddContainer({.horizontal = true, .columns = 2, .spacing = 6.0f});
    row.AddButton("A");
    row.AddButton("B");
    auto grp = panel.AddGroup("Display", true);
    grp.AddToggle("EnableFX", toggleVal, "Public toggle switch");
    auto lockedBtn = grp.AddButton({.label = "LockedAction", .enabled = false});
    EXPECT_FALSE(lockedBtn.IsEnabled());
    grp.AddOptionGroup(
        {.label = "NavMode", .options = {"Orbit", "Fly"}, .selectedIndex = optionIdx, .horizontal = true});
    auto sec = win.AddSection("Controls", true);
    sec.AddLabel("OK");
    auto prog = sec.AddProgress({.fraction = 0.75f, .statusText = "Ready"});
    prog.SetFont("mono_file");
    prog.SetTooltip("Public tooltip");
    auto badge = bgl::gui::CreateBadge({.x = 20.0f, .y = 20.0f, .text = "Active"});
    EXPECT_TRUE(badge.IsValid());

    engine.Update(0.016f);
    engine.Render();

    // Post-Update camera/settings mutation must sync cleanly on Render() in the same frame
    engine.GetCamera().Orbit(0.25f, 0.1f);
    engine.Settings().exposure = 1.85f;
    engine.Render();

    bgl::gui::Clear();
    EXPECT_FALSE(win.IsValid());
    EXPECT_FALSE(badge.IsValid());

    // Empty and corrupt buffer loads return an explicit Result error without replacing the live scene
    const std::array<uint8_t, 0> emptyBytes{};
    EXPECT_FALSE(engine.LoadModel(emptyBytes, "empty.glb").has_value());
    EXPECT_TRUE(parent.IsValid());

    const std::array<uint8_t, 12> corruptGlb{'g', 'l', 'T', 'F', 2, 0, 0, 0, 255, 255, 255, 127};
    EXPECT_FALSE(engine.LoadModel(corruptGlb, "corrupt.glb").has_value());
    EXPECT_TRUE(parent.IsValid());
    EXPECT_TRUE(child.IsValid());

    // Loading a new model from memory replaces the scene and invalidates handles from the previous scene
    std::ifstream file("assets/ToyCar.glb", std::ios::binary | std::ios::ate);
    ASSERT_TRUE(file.is_open());
    const auto fileSize{static_cast<size_t>(file.tellg())};
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> glbBytes(fileSize);
    ASSERT_TRUE(file.read(reinterpret_cast<char*>(glbBytes.data()), static_cast<std::streamsize>(fileSize)));

    ASSERT_TRUE(engine.LoadModel(glbBytes, "ToyCar.glb").has_value());
    EXPECT_FALSE(parent.IsValid());
    EXPECT_FALSE(child.IsValid());
    EXPECT_EQ(parent, bgl::Entity{});

    // Cross-scene / expired parent handle must be safely ignored instead of unparenting a new-scene entity
    bgl::Entity newParent = engine.CreateEntity("NewSceneParent");
    bgl::Entity newChild = engine.CreateEntity("NewSceneChild");
    newParent.SetPosition({5.0f, 0.0f, 0.0f});
    newChild.SetParent(newParent);
    newChild.SetParent(parent); // `parent` belongs to expired prior scene

    engine.Quit();
    EXPECT_FALSE(engine.IsRunning());
}

TEST(EnginePublicApi, GuiWantsMouseStartsFalseOnEngineUpdate) {
    bgl::EngineConfig cfg{};
    cfg.width = 320;
    cfg.height = 240;
    cfg.title = "bgl_wants_mouse_test";
    cfg.headless = true;
    auto engineRes{bgl::Engine::Create(cfg)};
    if (!engineRes) {
        GTEST_SKIP() << "Skipping live GPU Engine test: " << engineRes.error();
    }

    auto& engine{**engineRes};
    engine.Update(0.016f);
    EXPECT_FALSE(bgl::gui::WantsMouse());
    engine.Quit();
}
