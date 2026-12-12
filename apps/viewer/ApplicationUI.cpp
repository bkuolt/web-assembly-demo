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

    BuildHudAndTelemetrySection();
    BuildModelSelectorSection();
    studioWindow_.AddSeparator();

    // Scrollable Tabbed Studio Sections
    sectionsScroll_ = studioWindow_.AddScrollArea(480.0f);
    studioTabs_ = sectionsScroll_.AddTabs(ui::TabsDesc{
        .activeTab = activeStudioTab_,
        .bind = &activeStudioTab_,
    });

    BuildCameraSceneTab();
    BuildRayTracingTab();
    BuildPostProcessTab();
    BuildAtmosphereTab();
    BuildThemeTab();

    RebuildSceneHierarchyUI();
}

void Application::BuildHudAndTelemetrySection() {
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
}

void Application::BuildModelSelectorSection() {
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
