/**
 * @file ApplicationUI.cpp
 * @brief Retained-mode studio overlay panels, telemetry sparklines, model selector, and loading progress UI.
 */
#include "viewer/Application.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

#if defined(BGL_PLATFORM_NATIVE)
#include <SDL2/SDL.h>
#endif

namespace bgl::app {

namespace {

[[nodiscard]] std::vector<std::string> BuildModelPresetLabels(std::span<const ModelPresetEntry> presets,
                                                              std::string_view customLabel) {
    std::vector<std::string> labels;
    labels.reserve(presets.size() + (customLabel.empty() ? 0u : 1u));
    for (const auto& preset : presets) {
        labels.emplace_back(preset.label ? preset.label : "");
    }
    if (!customLabel.empty()) {
        labels.emplace_back(customLabel);
    }
    return labels;
}

} // namespace

void Application::BuildSettingsUI() {
    settingsUi_.Clear();
    sceneNodeButtons_.clear();
    syncedSelectedNodeIndex_ = -1;

    loadingBanner_ = settingsUi_.CreateLoadingBanner({.visible = false});
    selectionBadge_ = settingsUi_.CreateBadge({.accentColor = glm::vec4{1.0f, 0.72f, 0.12f, 0.95f}, .visible = false});

    hudPanel_ = settingsUi_.CreatePanel(ui::PanelDesc{
        .title = "Telemetry HUD [F3]",
        .x = 14.0f,
        .y = 14.0f,
        .width = 275.0f,
        .anchor = ui::Anchor::TopLeft,
        .accentBar = true,
        .visible = showHudOverlay_,
    });
    const ui::TextStyle hudOutlineStyle{
        .outlineColor = glm::vec4{0.0f, 0.0f, 0.0f, 0.88f},
        .outlineWidth = 1.5f,
    };
    hudFpsLabel_ = hudPanel_.AddLabel(ui::LabelDesc{
        .text = "FPS: 0.0 (0.00 ms)",
        .color = glm::vec4{0.46f, 0.96f, 0.72f, 1.0f},
        .style = hudOutlineStyle,
    });
    hudSceneLabel_ = hudPanel_.AddLabel(ui::LabelDesc{
        .text = "Scene: None",
        .color = glm::vec4{0.94f, 0.96f, 1.0f, 1.0f},
        .style = hudOutlineStyle,
    });
    hudGpuLabel_ = hudPanel_.AddLabel(ui::LabelDesc{
        .text = "RAM: 0 MB | VRAM: 0 MB",
        .color = glm::vec4{0.76f, 0.88f, 1.0f, 1.0f},
        .style = hudOutlineStyle,
    });

    studioWindow_ = settingsUi_.CreateWindow(ui::WindowDesc{
        .title = "bgl Engine Studio",
        .x = -1.0f,
        .y = 14.0f,
        .width = 340.0f,
        .anchor = ui::Anchor::TopRight,
        .visible = showSettingsUi_,
    });

    // Telemetry Group
    auto telemetryGroup = studioWindow_.AddGroup("Telemetry", true);
    telemetryRhiLabel_ =
        telemetryGroup.AddLabel(std::format("RHI: {} ({})", core::GetBackendTypeName(gpuContext_.GetBackendType()),
                                            gpuContext_.GetAdapterName()),
                                glm::vec4{0.58f, 0.92f, 0.84f, 1.0f});
    telemetryVramLabel_ = telemetryGroup.AddLabel("VRAM: 0.0 MB (Tex: 0.0 MB)", glm::vec4{0.72f, 0.86f, 0.98f, 1.0f});
    fpsSparkline_ = telemetryGroup.AddSparkline(ui::SparklineDesc{
        .label = "Frame Rate (FPS)",
        .height = 34.0f,
        .lineColor = glm::vec4{uiAccentColor_, 1.0f},
        .visible = false,
    });

    // Model Selector & Progress
    const auto presets{GetBuiltinModelPresets()};
    syncedCustomModelLabel_ = customModelLabel_;
    modelDropdown_ = studioWindow_.AddDropdown(ui::DropdownDesc{
        .label = "glTF Model",
        .options = BuildModelPresetLabels(presets, customModelLabel_),
        .selectedIndex = selectedModelOption_,
        .bind = &selectedModelOption_,
        .onChange =
            [this](size_t idx) {
                const auto allPresets{GetBuiltinModelPresets()};
                if (idx < allPresets.size()) {
                    const auto& preset{allPresets[idx]};
                    const std::string uri{ResolveModelPresetUri(preset)};
                    if (!uri.empty()) {
                        LoadSceneFromUriAsync(uri, preset.label ? std::string_view{preset.label} : std::string_view{});
                    }
                }
            },
    });
    loadingProgress_ = studioWindow_.AddProgress(ui::ProgressDesc{.height = 18.0f, .visible = false});
    {
        auto modelActions = studioWindow_.AddContainer(
            ui::ContainerDesc{.horizontal = true, .columns = 2, .spacing = 6.0f, .padding = 0.0f});
        modelActions.AddButton(ui::ButtonDesc{
            .label = "Open URL...",
            .onClick =
                [this] {
                    settingsUi_.ShowPrompt("Open glTF / GLB URI",
                                           "Enter a local file path or HTTPS URL:", "https://.../model.glb", "",
                                           [this](std::string_view uri) {
                                               if (!uri.empty()) {
                                                   LoadSceneFromUriAsync(uri);
                                               }
                                           });
                },
            .tooltip = "Load a glTF/GLB model from a local path or URL",
        });
        modelActions.AddButton(ui::ButtonDesc{
            .label = "Reset Settings",
            .onClick =
                [this] {
                    settingsUi_.ShowMessageBox(ui::MessageBoxDesc{
                        .title = "Reset Studio Settings",
                        .message = "Reset exposure, weather, turntable, and accent color to defaults?",
                        .type = ui::MessageBoxType::Warning,
                        .buttons = {"Reset", "Cancel"},
                        .defaultButtonIndex = 0,
                        .cancelButtonIndex = 1,
                        .onResult =
                            [this](int btn) {
                                if (btn == 0) {
                                    pipelineManager_.GetPostProcessPass().SetExposure(1.0f);
                                    pipelineManager_.SetWeatherMode(gpu::WeatherMode::None);
                                    SetTimeOfDay(12.0f);
                                    turntableActive_ = false;
                                    uiAccentColor_ = {0.24f, 0.62f, 0.96f};
                                    settingsUi_.SetAccentColor(uiAccentColor_);
                                    settingsUi_.ShowToast("Studio settings reset", ui::MessageBoxType::Info, 2.0f);
                                }
                            },
                    });
                },
            .tooltip = "Reset rendering and UI settings to defaults",
        });
    }
    studioWindow_.AddSeparator();

    // Scrollable Tabbed Studio Sections
    sectionsScroll_ = studioWindow_.AddScrollArea(480.0f);
    studioTabs_ = sectionsScroll_.AddTabs(ui::TabsDesc{
        .activeTab = activeStudioTab_,
        .bind = &activeStudioTab_,
    });

    // 1. Camera & Scene
    {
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

    // 2. Desktop Ray Tracing
    {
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

    // 3. Post-Processing & Lens
    {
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
                    pipelineManager_.GetPostProcessPass().SetColorGradingPreset(
                        static_cast<gpu::ColorGradingPreset>(idx));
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

    // 4. Atmosphere & Weather
    {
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
                        pipelineManager_.SetEnvironmentPreset(static_cast<gpu::EnvironmentPreset>(idx),
                                                              activeScene_.get());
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

    // 5. Engine & UI Theme
    {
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
                            ok = settingsUi_.LoadFontFamily("default", discoveredFontFamilies_[famIdx], 24.0f)
                                     .has_value();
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
                                                       settingsUi_.SetHoverEffects(
                                                           !settingsUi_.AreHoverEffectsEnabled());
                                                   }
                                               });
                },
            .tooltip = "Open a sample frosted-glass modal dialog",
        });
    }

    RebuildSceneHierarchyUI();
}

void Application::RebuildSceneHierarchyUI() {
    sceneNodesScroll_.ClearChildren();
    sceneNodeButtons_.clear();
    syncedSelectedNodeIndex_ = selectedNodeIndex_;

    if (!activeScene_ || activeScene_->allNodes.empty()) {
        sceneNodesLabel_.SetVisible(false);
        sceneSearchBox_.SetVisible(false);
        sceneNodesScroll_.SetVisible(false);
        return;
    }

    auto toLowerAscii = [](std::string_view sv) {
        std::string out{sv};
        for (char& ch : out) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        return out;
    };
    const std::string lowerQuery{toLowerAscii(sceneSearchQuery_)};

    size_t shownCount{0};
    for (size_t ni{0}; ni < activeScene_->allNodes.size() && shownCount < 48u; ++ni) {
        const auto& node{activeScene_->allNodes[ni]};
        if (!node || node->GetPrimitives().empty()) {
            continue;
        }
        std::string baseName{node->name.empty() ? "MeshNode" : node->name};
        if (!lowerQuery.empty() && toLowerAscii(baseName).find(lowerQuery) == std::string::npos) {
            continue;
        }
        ++shownCount;
        const bool isSel{selectedNodeIndex_ == static_cast<int>(ni)};
        const std::string nodeLabel{std::format("{} [{}]", baseName, ni)};
        auto tn{sceneNodesScroll_.AddTreeNode(ui::TreeNodeDesc{
            .label = nodeLabel,
            .expanded = false,
            .selected = isSel,
            .onSelect = [this, idx = static_cast<int>(ni)] { SelectNodeByIndex(idx); },
        })};
        tn.AddLabel(std::format("{} prim(s)", node->GetPrimitives().size()), settingsUi_.Style().textMuted);
        sceneNodeButtons_.push_back(
            SceneNodeButtonEntry{.nodeIndex = ni, .baseName = std::move(baseName), .button = tn});
    }

    const bool anyNodes{!sceneNodeButtons_.empty()};
    sceneNodesLabel_.SetVisible(true);
    sceneSearchBox_.SetVisible(true);
    sceneNodesScroll_.SetVisible(anyNodes);
}

void Application::UpdateSelectionFloatingBadge(uint32_t vpW, uint32_t vpH) {
    if (!showSettingsUi_ || !showSelectionAnchors_ || !selectedNode_ ||
        selectedNode_->worldAABB.minBound.x > selectedNode_->worldAABB.maxBound.x) {
        selectionBadge_.SetVisible(false);
        return;
    }
    const glm::vec3 center{selectedNode_->worldAABB.Center()};
    const glm::vec4 clip{camera_.GetViewProjectionMatrix() * glm::vec4{center, 1.0f}};
    if (clip.w <= 0.001f) {
        selectionBadge_.SetVisible(false);
        return;
    }
    const glm::vec3 ndc{glm::vec3{clip} / clip.w};
    if (ndc.z < 0.0f || ndc.z > 1.0f || std::abs(ndc.x) > 0.95f || std::abs(ndc.y) > 0.95f) {
        selectionBadge_.SetVisible(false);
        return;
    }
    const float sx{(ndc.x * 0.5f + 0.5f) * static_cast<float>(vpW)};
    const float sy{(0.5f - ndc.y * 0.5f) * static_cast<float>(vpH)};
    const float dist{glm::length(camera_.GetPosition() - center)};
    const std::string nodeTitle{selectedNode_->name.empty() ? "Selected" : selectedNode_->name};

    selectionBadge_.SetPosition(sx + 8.0f, sy - 24.0f);
    selectionBadge_.SetText(std::format("{} ({:.1f}m)", nodeTitle, dist));
    selectionBadge_.SetVisible(true);
}

void Application::SyncSettingsUI() {
    int winW{1280};
    int winH{720};
#if defined(BGL_PLATFORM_NATIVE)
    if (nativeWindow_) {
        SDL_GetWindowSize(nativeWindow_, &winW, &winH);
    }
#endif
    const uint32_t vpW{static_cast<uint32_t>(std::max(1, winW))};
    const uint32_t vpH{static_cast<uint32_t>(std::max(1, winH))};

    const bool showLoadingUi{IsLoadingScene() || (loadingBannerTimer_ > 0.0f)};
    if (showLoadingUi) {
        const float fadeAlpha{(!IsLoadingScene() && loadingBannerTimer_ < 0.45f)
                                  ? std::clamp(loadingBannerTimer_ / 0.45f, 0.0f, 1.0f)
                                  : 1.0f};
        loadingBanner_.SetText(loadingTitle_);
        loadingBanner_.SetLoadingBanner(loadingVisualProgress_, loadingStatus_, loadingHasError_, fadeAlpha);
        loadingBanner_.SetVisible(fadeAlpha > 0.01f);
    } else {
        loadingBanner_.SetVisible(false);
    }

    telemetryUiTimer_ += lastDeltaTime_;
    const bool updateTelemetryLabels{telemetryUiTimer_ >= 0.12f};
    if (updateTelemetryLabels) {
        telemetryUiTimer_ = 0.0f;
    }

    hudPanel_.SetVisible(showHudOverlay_);
    if (showHudOverlay_ && updateTelemetryLabels) {
        const float safeDt{std::max(cachedOverlayStats_.deltaTime, 1e-4f)};
        const float fps{1.0f / safeDt};
        const float ms{safeDt * 1000.0f};
        hudFpsLabel_.SetText(std::format("FPS: {:.1f} ({:.2f} ms) | {}", fps, ms, cachedOverlayStats_.backendName));
        hudSceneLabel_.SetText(
            std::format("{} | {} tris", cachedOverlayStats_.sceneName.empty() ? "None" : cachedOverlayStats_.sceneName,
                        cachedOverlayStats_.renderedTriangles));
        const double ramMb{static_cast<double>(cachedOverlayStats_.residentRamBytes) / (1024.0 * 1024.0)};
        const double vramMb{static_cast<double>(cachedOverlayStats_.vramBytes) / (1024.0 * 1024.0)};
        hudGpuLabel_.SetText(std::format("RAM: {:.1f} MB | VRAM: {:.1f} MB", ramMb, vramMb));
    }

    studioWindow_.SetVisible(showSettingsUi_);
    UpdateSelectionFloatingBadge(vpW, vpH);

    if (showSettingsUi_) {
        settingsUi_.SetAccentColor(uiAccentColor_);

        // Telemetry
        if (updateTelemetryLabels) {
            const double totalMb{static_cast<double>(lastVramBytes_) / (1024.0 * 1024.0)};
            const double texMb{static_cast<double>(lastTextureVramBytes_) / (1024.0 * 1024.0)};
            telemetryVramLabel_.SetText(std::format("VRAM: {:.1f} MB (Tex: {:.1f} MB)", totalMb, texMb));
        }
        if (fpsHistoryCount_ >= 2u) {
            fpsSparkline_.SetColor(glm::vec4{uiAccentColor_, 1.0f});
            fpsSparkline_.SetValues(std::span<const float>{fpsHistory_.data(), fpsHistoryCount_});
            fpsSparkline_.SetVisible(true);
        } else {
            fpsSparkline_.SetVisible(false);
        }

        // Model selector & progress
        if (syncedCustomModelLabel_ != customModelLabel_) {
            syncedCustomModelLabel_ = customModelLabel_;
            modelDropdown_.SetOptions(BuildModelPresetLabels(GetBuiltinModelPresets(), customModelLabel_));
        }
        if (showLoadingUi) {
            const glm::vec4 progressColor{
                loadingHasError_
                    ? glm::vec4{0.92f, 0.28f, 0.34f, 1.0f}
                    : ((loadingVisualProgress_ >= 0.999f) ? glm::vec4{0.22f, 0.82f, 0.52f, 1.0f} : glm::vec4{0.0f})};
            loadingProgress_.SetColor(progressColor);
            loadingProgress_.SetProgress(loadingVisualProgress_, loadingStatus_);
            loadingProgress_.SetVisible(true);
        } else {
            loadingProgress_.SetVisible(false);
        }

        sectionsScroll_.SetSize(0.0f, std::max(240.0f, static_cast<float>(vpH) - 240.0f));

        // Camera & Scene
        shadingDropdown_.SetSelectedIndex(static_cast<size_t>(std::to_underlying(pipelineManager_.GetDebugViewMode())));
        if (syncedTurntableActive_ != turntableActive_) {
            syncedTurntableActive_ = turntableActive_;
            turntableBtn_.SetText(turntableActive_ ? "Stop Orbit [T]" : "Turntable [T]");
        }
        if (syncedSelectedNodeIndex_ != selectedNodeIndex_) {
            for (auto& entry : sceneNodeButtons_) {
                if (static_cast<int>(entry.nodeIndex) == syncedSelectedNodeIndex_ ||
                    static_cast<int>(entry.nodeIndex) == selectedNodeIndex_) {
                    const bool isSel{static_cast<int>(entry.nodeIndex) == selectedNodeIndex_};
                    entry.button.SetSelected(isSel);
                }
            }
            syncedSelectedNodeIndex_ = selectedNodeIndex_;
        }

        // Ray Tracing
        if (pipelineManager_.IsDesktopRayTracingSupported()) {
            const auto rtStats{pipelineManager_.GetRtPassStats()};
            rtStatsLabel_.SetText(std::format("BVH: {} tris, {} BLAS, {:.2f} ms", rtStats.sceneStats.triangleCount,
                                              rtStats.sceneStats.blasCount, rtStats.lastGpuMs));
            const bool rtOn{pipelineManager_.IsRayTracingEnabled()};
            const bool ptOn{pipelineManager_.IsRtPathTracingEnabled()};
            rtEnableCheck_.SetBool(rtOn);
            rtPathCheck_.SetVisible(rtOn);
            rtPathCheck_.SetBool(ptOn);
            rtPathGroup_.SetVisible(rtOn && ptOn);
            rtHybridGroup_.SetVisible(rtOn && !ptOn);

            if (rtOn && ptOn) {
                rtPathSamplesLabel_.SetText(std::format("Path Samples: {} spp ({})", rtStats.pathSamples,
                                                        rtStats.bindlessActive ? "Bindless Tex" : "Material Factors"));
                rtBouncesSlider_.SetFloat(static_cast<float>(pipelineManager_.GetRtPathBounces()));
            } else if (rtOn) {
                rtHalfResCheck_.SetBool(pipelineManager_.IsRtHalfResEnabled());
                const bool rtShd{pipelineManager_.IsRtShadowsEnabled()};
                rtShadowsCheck_.SetBool(rtShd);
                rtSoftnessSlider_.SetVisible(rtShd);
                rtSoftnessSlider_.SetFloat(pipelineManager_.GetRtShadowSoftness());
                const bool rtAo{pipelineManager_.IsRtAoEnabled()};
                rtAoCheck_.SetBool(rtAo);
                rtAoRadiusSlider_.SetVisible(rtAo);
                rtAoRadiusSlider_.SetFloat(pipelineManager_.GetRtAoRadius());
                const bool rtRefl{pipelineManager_.IsRtReflectionsEnabled()};
                rtReflCheck_.SetBool(rtRefl);
                rtReflIntSlider_.SetVisible(rtRefl);
                rtReflIntSlider_.SetFloat(pipelineManager_.GetRtReflectionIntensity());
            }
        }

        // Post-Processing
        {
            const auto& pp{pipelineManager_.GetPostProcessPass()};
            toneMapperOpts_.SetSelectedIndex(static_cast<size_t>(std::to_underlying(pp.GetToneMapOperator())));
            gradingDropdown_.SetSelectedIndex(static_cast<size_t>(std::to_underlying(pp.GetColorGradingPreset())));
            exposureSlider_.SetFloat(pp.GetExposure());
            autoExpToggle_.SetBool(pp.IsAutoExposureEnabled());
            fxaaToggle_.SetBool(pp.IsFxaaEnabled());
            const bool bloom{pp.IsBloomEnabled()};
            bloomToggle_.SetBool(bloom);
            bloomIntSlider_.SetVisible(bloom);
            bloomIntSlider_.SetFloat(pp.GetBloomIntensity());
            const bool gtao{pp.IsSsaoEnabled()};
            gtaoCheck_.SetBool(gtao);
            gtaoIntSlider_.SetVisible(gtao);
            gtaoIntSlider_.SetFloat(pp.GetSsaoIntensity());
            ssrCheck_.SetBool(pp.IsSsrEnabled());
            godRaysCheck_.SetBool(pp.IsGodRaysEnabled());
            const bool dof{pp.IsDoFEnabled()};
            dofCheck_.SetBool(dof);
            dofFocusDistSlider_.SetVisible(dof);
            dofFocusDistSlider_.SetFloat(pp.GetDoFFocusDistance());
            dofFocusRangeSlider_.SetVisible(dof);
            dofFocusRangeSlider_.SetFloat(pp.GetDoFFocusRange());
            vignetteSlider_.SetFloat(pp.GetVignetteIntensity());
        }

        // Atmosphere & Weather
        {
            const gpu::EnvironmentPreset activePreset{pipelineManager_.GetEnvironmentPreset()};
            const bool hasCustom{activePreset == gpu::EnvironmentPreset::CustomHdr};
            if (syncedEnvHadCustom_ != hasCustom) {
                syncedEnvHadCustom_ = hasCustom;
                std::vector<std::string> envOpts{"Mediterranean Courtyard", "Sunset Studio", "Overcast Atelier",
                                                 "Night Neon"};
                if (hasCustom) {
                    envOpts.emplace_back("Custom HDR");
                }
                envPresetDropdown_.SetOptions(std::span<const std::string>{envOpts});
            }
            envPresetDropdown_.SetSelectedIndex(
                hasCustom ? 4u : std::min(static_cast<size_t>(std::to_underlying(activePreset)), size_t{3}));
            timeOfDaySlider_.SetFloat(timeOfDay_);
            weatherDropdown_.SetSelectedIndex(
                static_cast<size_t>(std::to_underlying(pipelineManager_.GetWeatherMode())));
            weatherIntSlider_.SetFloat(pipelineManager_.GetWeatherIntensity());
        }

        // Engine & UI Theme
        mipmapsCheck_.SetBool(pipelineManager_.IsMipmappingEnabled());
        shadowsCheck_.SetBool(pipelineManager_.IsShadowsEnabled());
        hoverEffectsToggle_.SetBool(settingsUi_.AreHoverEffectsEnabled());
    }

    settingsUi_.Update(lastDeltaTime_, vpW, vpH, uiInput_);
}

} // namespace bgl::app
