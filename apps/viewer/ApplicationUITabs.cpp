/**
 * @file ApplicationUITabs.cpp
 * @brief Studio panel tab builders (Camera, Ray Tracing, Post-FX, Atmosphere, Theme).
 */
#include "viewer/Application.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace bgl::app {

void Application::BuildCameraSceneTab() {
    auto sec = studioTabs_.AddTab("Camera");
    shadingDropdown_ = sec.AddDropdown(ui::DropdownDesc{
        .label = "Shading View",
        .options = {"Lit PBR", "LOD Heatmap", "Normals", "Metal/Rough/AO", "UV Checker", "Clay + Wireframe",
                    "Toon / Cel"},
        .selectedIndex = static_cast<size_t>(std::to_underlying(pipelineManager_.GetDebugViewMode())),
        .onChange = [this](size_t idx) { pipelineManager_.SetDebugViewMode(static_cast<gpu::DebugViewMode>(idx)); },
    });

    auto quickRow =
        sec.AddContainer(ui::ContainerDesc{.horizontal = true, .columns = 2, .spacing = 6.0f, .padding = 0.0f});
    quickRow.AddButton(ui::ButtonDesc{
        .label = "Frame All [F]",
        .onClick = [this] { FrameAll(); },
        .tooltip = "Reset camera to fit the entire scene",
    });
    syncedTurntableActive_ = turntableActive_;
    turntableBtn_ = quickRow.AddButton(ui::ButtonDesc{
        .label = turntableActive_ ? "Stop Orbit [T]" : "Turntable [T]",
        .onClick = [this] { turntableActive_ = !turntableActive_; },
        .tooltip = "Toggle automatic orbital turntable camera",
    });

    wireframeToggle_ = sec.AddToggle("Wireframe Overlay [F1]", wireframeMode_);
    bboxCheck_ = sec.AddCheckbox("Bounding Boxes [B]", showBoundingBoxes_);
    anchorsCheck_ = sec.AddCheckbox("3D Selection Badge", showSelectionAnchors_);

    sceneNodesLabel_ = sec.AddLabel(ui::LabelDesc{
        .text = "Scene Nodes (Scroll):",
        .color = settingsUi_.Style().textMuted,
        .visible = false,
    });
    sceneSearchBox_ = sec.AddSearchBox("Filter scene nodes...", sceneSearchQuery_,
                                       [this](std::string_view) { RebuildSceneHierarchyUI(); });
    sceneNodesScroll_ = sec.AddScrollArea(ui::ScrollAreaDesc{.maxHeight = 104.0f, .visible = false});
}

void Application::BuildRayTracingTab() {
    auto sec = studioTabs_.AddTab("RT");
    const bool rtSupported{pipelineManager_.IsDesktopRayTracingSupported()};
    rtUnavailableLabel_ = sec.AddLabel(ui::LabelDesc{
        .text = "Unavailable on this GPU adapter",
        .color = settingsUi_.Style().textMuted,
        .visible = !rtSupported,
    });

    rtStatsLabel_ = sec.AddLabel(ui::LabelDesc{
        .text = "BVH: 0 tris, 0 BLAS, 0.00 ms",
        .color = glm::vec4{0.42f, 0.88f, 0.98f, 1.0f},
        .visible = rtSupported,
    });
    rtEnableCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Enable Hybrid Ray Tracing [Ctrl+R]",
        .value = pipelineManager_.IsRayTracingEnabled(),
        .onChange = [this](bool v) { pipelineManager_.SetRayTracingEnabled(v); },
        .visible = rtSupported,
    });
    rtPathCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Path Tracer GI Mode [Ctrl+P]",
        .value = pipelineManager_.IsRtPathTracingEnabled(),
        .onChange = [this](bool v) { pipelineManager_.SetRtPathTracingEnabled(v); },
        .tooltip = "Progressive multi-bounce compute path tracer (accumulates when camera is still)",
        .visible = false,
    });

    rtPathGroup_ = sec.AddContainer(ui::ContainerDesc{.padding = 0.0f, .visible = false});
    rtPathSamplesLabel_ = rtPathGroup_.AddLabel("Path Samples: 0 spp", glm::vec4{0.35f, 0.92f, 0.72f, 1.0f});
    rtBouncesSlider_ = rtPathGroup_.AddSlider(ui::SliderDesc{
        .label = "Max Bounces",
        .min = 1.0f,
        .max = 6.0f,
        .step = 1.0f,
        .value = static_cast<float>(pipelineManager_.GetRtPathBounces()),
        .format = "{:.0f}",
        .onChange = [this](float v) { pipelineManager_.SetRtPathBounces(static_cast<uint32_t>(std::lround(v))); },
    });
    rtPathGroup_.AddButton("Reset Path Accumulation", [this] { pipelineManager_.ResetRtPathAccumulation(); });

    rtHybridGroup_ = sec.AddContainer(ui::ContainerDesc{.padding = 0.0f, .visible = false});
    rtHalfResCheck_ = rtHybridGroup_.AddCheckbox(ui::CheckboxDesc{
        .label = "Half-Res Trace + Bilateral Denoise",
        .value = pipelineManager_.IsRtHalfResEnabled(),
        .onChange = [this](bool v) { pipelineManager_.SetRtHalfResEnabled(v); },
    });
    rtShadowsCheck_ = rtHybridGroup_.AddCheckbox(ui::CheckboxDesc{
        .label = "Ray-Traced Soft Shadows",
        .value = pipelineManager_.IsRtShadowsEnabled(),
        .onChange = [this](bool v) { pipelineManager_.SetRtShadowsEnabled(v); },
    });
    rtSoftnessSlider_ = rtHybridGroup_.AddSlider(ui::SliderDesc{
        .label = "Sun Penumbra Softness",
        .min = 0.0f,
        .max = 0.12f,
        .value = pipelineManager_.GetRtShadowSoftness(),
        .format = "{:.3f}",
        .onChange = [this](float v) { pipelineManager_.SetRtShadowSoftness(v); },
    });
    rtAoCheck_ = rtHybridGroup_.AddCheckbox(ui::CheckboxDesc{
        .label = "Ray-Traced Ambient Occlusion",
        .value = pipelineManager_.IsRtAoEnabled(),
        .onChange = [this](bool v) { pipelineManager_.SetRtAoEnabled(v); },
    });
    rtAoRadiusSlider_ = rtHybridGroup_.AddSlider(ui::SliderDesc{
        .label = "RTAO World Radius",
        .min = 0.1f,
        .max = 3.0f,
        .value = pipelineManager_.GetRtAoRadius(),
        .format = "{:.2f}m",
        .onChange = [this](float v) { pipelineManager_.SetRtAoRadius(v); },
    });
    rtReflCheck_ = rtHybridGroup_.AddCheckbox(ui::CheckboxDesc{
        .label = "Ray-Traced GGX Reflections",
        .value = pipelineManager_.IsRtReflectionsEnabled(),
        .onChange = [this](bool v) { pipelineManager_.SetRtReflectionsEnabled(v); },
    });
    rtReflIntSlider_ = rtHybridGroup_.AddSlider(ui::SliderDesc{
        .label = "RT Reflection Intensity",
        .min = 0.0f,
        .max = 2.0f,
        .value = pipelineManager_.GetRtReflectionIntensity(),
        .onChange = [this](float v) { pipelineManager_.SetRtReflectionIntensity(v); },
    });
}

void Application::BuildPostProcessTab() {
    auto sec = studioTabs_.AddTab("Post");
    auto& pp{pipelineManager_.GetPostProcessPass()};

    toneMapperOpts_ = sec.AddOptionGroup(ui::OptionGroupDesc{
        .label = "Tone Mapper",
        .options = {"Neutral", "AgX", "ACES"},
        .selectedIndex = static_cast<size_t>(std::to_underlying(pp.GetToneMapOperator())),
        .horizontal = true,
        .onChange =
            [this](size_t idx) {
                pipelineManager_.GetPostProcessPass().SetToneMapOperator(static_cast<gpu::ToneMapOperator>(idx));
            },
    });
    gradingDropdown_ = sec.AddDropdown(ui::DropdownDesc{
        .label = "Color Grading",
        .options = {"Neutral", "Warm Cinema", "Cool Sci-Fi", "Bleach Bypass", "Noir"},
        .selectedIndex = static_cast<size_t>(std::to_underlying(pp.GetColorGradingPreset())),
        .onChange =
            [this](size_t idx) {
                pipelineManager_.GetPostProcessPass().SetColorGradingPreset(static_cast<gpu::ColorGradingPreset>(idx));
            },
    });
    exposureSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "Exposure (EV)",
        .min = 0.2f,
        .max = 4.0f,
        .value = pp.GetExposure(),
        .defaultValue = 1.0f,
        .onChange = [this](float v) { pipelineManager_.GetPostProcessPass().SetExposure(v); },
    });
    autoExpToggle_ = sec.AddToggle(ui::ToggleDesc{
        .label = "GPU Auto-Exposure",
        .description = "Histogram luminance adaptation",
        .value = pp.IsAutoExposureEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetAutoExposureEnabled(v); },
    });
    fxaaToggle_ = sec.AddToggle(ui::ToggleDesc{
        .label = "FXAA Edge AA",
        .value = pp.IsFxaaEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetFxaaEnabled(v); },
    });
    bloomToggle_ = sec.AddToggle(ui::ToggleDesc{
        .label = "5-Mip HDR Bloom [Z]",
        .value = pp.IsBloomEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetBloomEnabled(v); },
    });
    bloomIntSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "Bloom Intensity",
        .min = 0.0f,
        .max = 2.5f,
        .value = pp.GetBloomIntensity(),
        .onChange = [this](float v) { pipelineManager_.GetPostProcessPass().SetBloomIntensity(v); },
        .visible = pp.IsBloomEnabled(),
    });
    gtaoCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Depth GTAO Occlusion [G]",
        .value = pp.IsSsaoEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetSsaoEnabled(v); },
    });
    gtaoIntSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "GTAO Strength",
        .min = 0.0f,
        .max = 1.5f,
        .value = pp.GetSsaoIntensity(),
        .onChange = [this](float v) { pipelineManager_.GetPostProcessPass().SetSsaoIntensity(v); },
        .visible = pp.IsSsaoEnabled(),
    });
    ssrCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Screen-Space Reflections",
        .value = pp.IsSsrEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetSsrEnabled(v); },
    });
    godRaysCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Volumetric Sun God Rays",
        .value = pp.IsGodRaysEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetGodRaysEnabled(v); },
    });
    dofCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Bokeh Depth of Field",
        .value = pp.IsDoFEnabled(),
        .onChange = [this](bool v) { pipelineManager_.GetPostProcessPass().SetDoFEnabled(v); },
    });
    dofFocusDistSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "DoF Focus Dist",
        .min = 0.5f,
        .max = 40.0f,
        .value = pp.GetDoFFocusDistance(),
        .format = "{:.1f}m",
        .onChange = [this](float v) { pipelineManager_.GetPostProcessPass().SetDoFFocusDistance(v); },
        .visible = pp.IsDoFEnabled(),
    });
    dofFocusRangeSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "DoF Range",
        .min = 1.0f,
        .max = 20.0f,
        .value = pp.GetDoFFocusRange(),
        .format = "{:.1f}m",
        .onChange = [this](float v) { pipelineManager_.GetPostProcessPass().SetDoFFocusRange(v); },
        .visible = pp.IsDoFEnabled(),
    });
    vignetteSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "Vignette",
        .min = 0.0f,
        .max = 1.0f,
        .value = pp.GetVignetteIntensity(),
        .onChange = [this](float v) { pipelineManager_.GetPostProcessPass().SetVignetteIntensity(v); },
    });
}

void Application::BuildAtmosphereTab() {
    auto sec = studioTabs_.AddTab("Atmos");
    const bool hasCustom{pipelineManager_.GetEnvironmentPreset() == gpu::EnvironmentPreset::CustomHdr};
    syncedEnvHadCustom_ = hasCustom;
    std::vector<std::string> envOpts{"Mediterranean Courtyard", "Sunset Studio", "Overcast Atelier", "Night Neon"};
    if (hasCustom) {
        envOpts.emplace_back("Custom HDR");
    }
    envPresetDropdown_ = sec.AddDropdown(ui::DropdownDesc{
        .label = "Environment Preset",
        .options = std::move(envOpts),
        .selectedIndex =
            std::min(static_cast<size_t>(std::to_underlying(pipelineManager_.GetEnvironmentPreset())), size_t{4}),
        .onChange =
            [this](size_t idx) {
                if (idx < 4u) {
                    pipelineManager_.SetEnvironmentPreset(static_cast<gpu::EnvironmentPreset>(idx), activeScene_.get());
                    skybox_.SetEnvironmentCubemap(pipelineManager_.GetEnvironmentCubemapView(),
                                                  pipelineManager_.GetDefaultSampler());
                }
            },
    });
    timeOfDaySlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "Time of Day",
        .min = 0.0f,
        .max = 24.0f,
        .value = timeOfDay_,
        .defaultValue = 12.0f,
        .format = "{:.1f}h",
        .onChange = [this](float v) { SetTimeOfDay(v); },
    });
    dayNightCheck_ = sec.AddCheckbox("Animate Sun Cycle", dayNightCycleActive_);
    weatherDropdown_ = sec.AddDropdown(ui::DropdownDesc{
        .label = "Weather Mode",
        .options = {"Clear Sky", "Rain + Puddles", "Snowfall", "Dense Fog", "Volumetric Smoke"},
        .selectedIndex = static_cast<size_t>(std::to_underlying(pipelineManager_.GetWeatherMode())),
        .onChange = [this](size_t idx) { pipelineManager_.SetWeatherMode(static_cast<gpu::WeatherMode>(idx)); },
    });
    weatherIntSlider_ = sec.AddSlider(ui::SliderDesc{
        .label = "Weather Intensity",
        .min = 0.0f,
        .max = 1.5f,
        .value = pipelineManager_.GetWeatherIntensity(),
        .onChange = [this](float v) { pipelineManager_.SetWeatherIntensity(v); },
    });
}

void Application::BuildThemeTab() {
    auto sec = studioTabs_.AddTab("Theme");
    ktxDropdown_ = sec.AddDropdown(ui::DropdownDesc{
        .label = "KTX2 Compression",
        .options = {"Auto (Hardware)", "BC7 (Desktop)", "ASTC 4x4 (Mobile)", "ETC2 RGBA", "RGBA32 (Uncompressed)"},
        .selectedIndex = selectedKtxOption_,
        .bind = &selectedKtxOption_,
        .onChange =
            [this](size_t idx) {
                scene::KtxTranscodeTarget target{scene::KtxTranscodeTarget::Rgba32};
                if (idx == 0u) {
                    if (gpuContext_.SupportsBC()) {
                        target = scene::KtxTranscodeTarget::Bc7;
                    } else if (gpuContext_.SupportsASTC()) {
                        target = scene::KtxTranscodeTarget::Astc4x4;
                    } else if (gpuContext_.SupportsETC2()) {
                        target = scene::KtxTranscodeTarget::Etc2Rgba;
                    }
                } else {
                    static constexpr std::array<scene::KtxTranscodeTarget, 4> kExplicitTargets{
                        scene::KtxTranscodeTarget::Bc7, scene::KtxTranscodeTarget::Astc4x4,
                        scene::KtxTranscodeTarget::Etc2Rgba, scene::KtxTranscodeTarget::Rgba32};
                    if (idx - 1u < kExplicitTargets.size()) {
                        target = kExplicitTargets[idx - 1u];
                    }
                }
                SetKtxCompressionTarget(target);
            },
    });
    mipmapsCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Anisotropic Mipmapping",
        .value = pipelineManager_.IsMipmappingEnabled(),
        .onChange = [this](bool) { ToggleMipmapping(); },
        .tooltip = "Filter distant textures with trilinear + anisotropic mipmaps",
    });
    shadowsCheck_ = sec.AddCheckbox(ui::CheckboxDesc{
        .label = "Soft Poisson Shadows",
        .value = pipelineManager_.IsShadowsEnabled(),
        .onChange = [this](bool) { ToggleShadows(); },
        .tooltip = "Directional 2048x2048 shadow map with 12-tap rotated Poisson PCF",
    });
    hoverEffectsToggle_ = sec.AddToggle(ui::ToggleDesc{
        .label = "UI Hover Effects",
        .description = "Smooth hover highlights across widgets",
        .value = settingsUi_.Style().enableHoverEffects,
        .onChange = [this](bool v) { settingsUi_.SetHoverEffects(v); },
        .tooltip = "Toggle animated hover highlights across all UI widgets",
    });
    std::vector<std::string> fontOptions{"Embedded (Mono)", "System Sans", "System Mono", "System Serif"};
    discoveredFontFamilies_.clear();
    for (const auto& desc : ui::UiContext::DiscoverFonts()) {
        if (!desc.family.empty() &&
            std::ranges::find(discoveredFontFamilies_, desc.family) == discoveredFontFamilies_.end()) {
            discoveredFontFamilies_.push_back(desc.family);
            fontOptions.push_back(desc.family);
            if (discoveredFontFamilies_.size() >= 12u) {
                break;
            }
        }
    }
    uiFontDropdown_ = sec.AddDropdown(ui::DropdownDesc{
        .label = "UI Font",
        .options = std::move(fontOptions),
        .selectedIndex = selectedUiFontIdx_,
        .onChange =
            [this](size_t candidateIdx) {
                static constexpr std::array<const char*, 4> kFontQueries{"embedded", "sans", "mono", "serif"};
                bool ok{false};
                if (candidateIdx < kFontQueries.size()) {
                    ok = settingsUi_.SetDefaultFont(kFontQueries[candidateIdx], 24.0f);
                } else {
                    const size_t famIdx{candidateIdx - kFontQueries.size()};
                    if (famIdx < discoveredFontFamilies_.size()) {
                        ok = settingsUi_.LoadFontFamily("default", discoveredFontFamilies_[famIdx], 24.0f).has_value();
                    }
                }
                if (ok) {
                    selectedUiFontIdx_ = candidateIdx;
                } else {
                    uiFontDropdown_.SetSelectedIndex(selectedUiFontIdx_);
                }
            },
        .tooltip = "Discover and apply installed OS fonts via FontLibrary/libfontconfig",
    });
    accentColorPicker_ = sec.AddColorPicker(ui::ColorPickerDesc{
        .label = "UI Accent Color",
        .color = uiAccentColor_,
        .bind = &uiAccentColor_,
        .onChange = [this](const glm::vec3& rgb) { settingsUi_.SetAccentColor(rgb); },
    });
    sec.AddButton(ui::ButtonDesc{
        .label = "UI Modal Demo",
        .onClick =
            [this] {
                constexpr std::array<std::string_view, 2> kModalButtons{"Close", "Toggle Hover"};
                settingsUi_.ShowMessageBox("viewer_ui_info", "Frosted-Glass Modal",
                                           "Retained UI supports animated hover highlights, cross-platform font "
                                           "discovery, and frosted-glass modals.",
                                           ui::MessageBoxType::Info, kModalButtons, [this](int btn) {
                                               if (btn == 1) {
                                                   settingsUi_.SetHoverEffects(!settingsUi_.AreHoverEffectsEnabled());
                                               }
                                           });
            },
        .tooltip = "Open a sample frosted-glass modal dialog",
    });
}

} // namespace bgl::app
