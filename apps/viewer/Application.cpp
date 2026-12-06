/**
 * @file Application.cpp
 * @brief Core application loop, SDL2 window management, RHI pipeline and scene orchestration.
 */
#include "viewer/Application.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "core/NetworkFetcher.hpp"
#include "core/Version.hpp"
#include "engine/InputBackend.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <ranges>

#if defined(BGL_PLATFORM_NATIVE)
#include <SDL2/SDL.h>
#endif

namespace bgl::app {

core::Result<void> Application::Initialize(uint32_t width, uint32_t height) {
    ApplicationConfig config{};
    config.width = width;
    config.height = height;
    return Initialize(config);
}

core::Result<void> Application::Initialize(const ApplicationConfig& config) {
    engine::EngineCoreConfig coreConfig{};
    coreConfig.width = config.width;
    coreConfig.height = config.height;
    coreConfig.backend = config.backend;
    coreConfig.headless = config.headless;
    coreConfig.enableValidation = config.enableValidation;
    if (auto res = EngineCore::Initialize(coreConfig); !res) {
        return res;
    }

    showBoundingBoxes_ = config.enableBoundingBoxes;
    showQuadtreeBounds_ = config.enableQuadtreeBounds;

    pipelineManager_.SetBumpMappingEnabled(config.enableBumpMapping);
    pipelineManager_.SetMipmappingEnabled(config.enableMipmapping);
    pipelineManager_.SetShadowsEnabled(config.enableShadows);
    pipelineManager_.SetReflectionsEnabled(config.enableReflections);
    pipelineManager_.SetAmbientOcclusionEnabled(config.enableAmbientOcclusion);
    pipelineManager_.SetOcclusionCullingEnabled(config.enableOcclusionCulling);
    pipelineManager_.SetLodEnabled(config.enableLod);
    pipelineManager_.SetAutoLodEnabled(config.enableAutoLod);
    pipelineManager_.SetLodBias(config.lodBias);
    pipelineManager_.SetDebugViewMode(static_cast<gpu::DebugViewMode>(config.debugViewMode));
    pipelineManager_.SetWeatherMode(static_cast<gpu::WeatherMode>(config.weatherMode));
    pipelineManager_.SetWeatherIntensity(config.weatherIntensity);
    pipelineManager_.SetWindStrength(config.windStrength);
    dayNightCycleActive_ = config.enableDayNightCycle;
    SetDayNightSpeed(config.dayNightSpeed);
    SetTimeOfDay(config.timeOfDay);

    skybox_.SetEnabled(config.enableSkybox);

    showHudOverlay_ = config.enableDebugOverlay;

    if (auto res = settingsUi_.Initialize(gpuContext_.GetDevicePtr(), gpuContext_.GetPreferredFormat(), 1); !res) {
        BGL_LOG_WARN("Could not initialize UiContext: {}", res.error());
    }
#if defined(BGL_PLATFORM_NATIVE)
    settingsUi_.SetClipboardCallbacks(
        []() -> std::string {
            std::string out{};
            if (char* clip{SDL_GetClipboardText()}) {
                out = clip;
                SDL_free(clip);
            }
            return out;
        },
        [](std::string_view text) {
            const std::string copy{text};
            SDL_SetClipboardText(copy.c_str());
        });
#endif
    switch (scene::TextureDecoder::GetDefaultKtxTarget()) {
    case scene::KtxTranscodeTarget::Bc7:
        selectedKtxOption_ = 1;
        break;
    case scene::KtxTranscodeTarget::Astc4x4:
        selectedKtxOption_ = 2;
        break;
    case scene::KtxTranscodeTarget::Etc2Rgba:
        selectedKtxOption_ = 3;
        break;
    case scene::KtxTranscodeTarget::Rgba32:
    default:
        selectedKtxOption_ = 4;
        break;
    }
    BuildSettingsUI();

    // Resolve model asset path from config or auto-detect Sponza.glb (primary) / ToyCar.glb (fallback)
    std::string assetPathToLoad{config.assetPath};
    if (assetPathToLoad.empty()) {
        static constexpr std::array<std::string_view, 4> kSearchPaths{"assets/Sponza.glb", "../assets/Sponza.glb",
                                                                      "assets/ToyCar.glb", "../assets/ToyCar.glb"};
        const auto it = std::ranges::find_if(kSearchPaths, [](std::string_view path) {
            std::error_code ec{};
            return std::filesystem::exists(path, ec);
        });
        if (it != kSearchPaths.end()) {
            assetPathToLoad = std::string{*it};
        }
    }

    if (!assetPathToLoad.empty()) {
        if (auto loadRes = LoadSceneFromUri(assetPathToLoad); !loadRes) {
            BGL_LOG_WARN("Could not load '{}': {}", assetPathToLoad, loadRes.error());
            NotifyError("Asset Load Failed", std::format("Could not load '{}'", assetPathToLoad), loadRes.error());
        }
    }

    return {};
}

void Application::Update(float deltaTime) {
    if (!running_) {
        return;
    }

    const float safeDt{(std::isfinite(deltaTime) && deltaTime > 0.0f) ? deltaTime : 0.016f};
    const float clampedDelta{std::clamp(safeDt, 0.0005f, 0.25f)};
    SampleFpsHistory(safeDt, clampedDelta);

    uiInput_.BeginFrame();
    const FrameInputActions actions{PumpNativeEvents(clampedDelta)};
    if (actions.quitRequested || !running_) {
        return;
    }

    ApplyGamepadInput(clampedDelta);

    if (turntableActive_) {
        camera_.Orbit(turntableSpeed_ * clampedDelta, 0.0f);
    }

    PollAsyncSceneLoad(clampedDelta);
    UpdateSimulation(clampedDelta);
    CollectHudTelemetry(safeDt);

    // Retained Settings UI & Mouse/Wheel Event Consumption (blocks 3D camera/picking when interacting with UI)
    SyncSettingsUI();
    SyncNativeCursorAndTextInput();

    if (!settingsUi_.WantsMouse()) {
        if (actions.pendingPick) {
            PickNodeAt(actions.pickX, actions.pickY, static_cast<float>(gpuContext_.GetWidth()),
                       static_cast<float>(gpuContext_.GetHeight()));
        }
        if (actions.orbitDx != 0.0f || actions.orbitDy != 0.0f) {
            camera_.Orbit(actions.orbitDx * 0.005f, -actions.orbitDy * 0.005f);
        }
        if (actions.panDx != 0.0f || actions.panDy != 0.0f) {
            camera_.Pan(-actions.panDx * 0.0005f * camera_.GetDistance(),
                        actions.panDy * 0.0005f * camera_.GetDistance());
        }
        if (actions.wheelDelta != 0.0f) {
            camera_.Zoom(actions.wheelDelta * camera_.GetDistance() * 0.12f);
        }
    }
}

void Application::SampleFpsHistory(float safeDt, float clampedDelta) {
    fpsSampleTimer_ += clampedDelta;
    if (fpsSampleTimer_ < 0.06f) {
        return;
    }
    fpsSampleTimer_ = 0.0f;
    const float instFps{std::clamp(1.0f / std::max(safeDt, 1e-4f), 1.0f, 360.0f)};
    if (fpsHistoryCount_ < fpsHistory_.size()) {
        fpsHistory_[fpsHistoryCount_++] = instFps;
    } else {
        std::copy(fpsHistory_.begin() + 1, fpsHistory_.end(), fpsHistory_.begin());
        fpsHistory_.back() = instFps;
    }
}

Application::FrameInputActions Application::PumpNativeEvents(float clampedDelta) {
    FrameInputActions actions{};
#if defined(BGL_PLATFORM_NATIVE)
    if (nativeWindow_) {
        std::string pendingDropUri{};
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            engine::FeedUiSdlEvent(event, uiInput_);
            if (event.type == SDL_QUIT) {
                running_ = false;
                actions.quitRequested = true;
                return actions;
            }
            if (event.type == SDL_WINDOWEVENT) {
                if (event.window.event == SDL_WINDOWEVENT_RESIZED && event.window.data1 > 0 && event.window.data2 > 0) {
                    gpuContext_.Resize(static_cast<uint32_t>(event.window.data1),
                                       static_cast<uint32_t>(event.window.data2));
                    pipelineManager_.GetPostProcessPass().InvalidateBindGroup();
                }
            } else if (event.type == SDL_KEYDOWN) {
                if (!settingsUi_.WantsKeyboard()) {
                    HandleKeyDown(event.key.keysym.sym, event.key.keysym.mod);
                    if (!running_) {
                        actions.quitRequested = true;
                        return actions;
                    }
                }
            } else if (event.type == SDL_MOUSEBUTTONDOWN) {
                if (event.button.button == SDL_BUTTON_MIDDLE ||
                    (event.button.button == SDL_BUTTON_LEFT && event.button.clicks == 2)) {
                    actions.pendingPick = true;
                    actions.pickX = static_cast<float>(event.button.x);
                    actions.pickY = static_cast<float>(event.button.y);
                }
            } else if (event.type == SDL_MOUSEMOTION) {
                if (event.motion.state & SDL_BUTTON_LMASK) {
                    actions.orbitDx += static_cast<float>(event.motion.xrel);
                    actions.orbitDy += static_cast<float>(event.motion.yrel);
                } else if (event.motion.state & SDL_BUTTON_RMASK) {
                    actions.panDx += static_cast<float>(event.motion.xrel);
                    actions.panDy += static_cast<float>(event.motion.yrel);
                }
            } else if (event.type == SDL_MOUSEWHEEL) {
                const float sign = (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) ? -1.0f : 1.0f;
                actions.wheelDelta += static_cast<float>(event.wheel.y) * sign;
            } else if (event.type == SDL_DROPFILE || event.type == SDL_DROPTEXT) {
                if (char* droppedStr{event.drop.file}) {
                    const std::string sanitized{core::NetworkFetcher::SanitizeUri(droppedStr)};
                    if (!sanitized.empty()) {
                        BGL_LOG_INFO("Asset/URL dropped via OS ({}): '{}'",
                                     event.type == SDL_DROPTEXT ? "SDL_DROPTEXT" : "SDL_DROPFILE",
                                     core::SanitizeForLog(sanitized));
                        pendingDropUri = sanitized;
                    }
                    SDL_free(droppedStr);
                }
            }
        }
        if (!pendingDropUri.empty()) {
            LoadSceneFromUriAsync(pendingDropUri);
        }
    }

    const Uint8* keyState = SDL_GetKeyboardState(nullptr);
    if (keyState && !settingsUi_.WantsKeyboard()) {
        const float moveSpeed{std::max(camera_.GetDistance() * 1.5f, 1.0f) * clampedDelta};
        if (keyState[SDL_SCANCODE_W] || keyState[SDL_SCANCODE_UP]) {
            camera_.MoveForward(moveSpeed);
        }
        if (keyState[SDL_SCANCODE_S] || keyState[SDL_SCANCODE_DOWN]) {
            camera_.MoveForward(-moveSpeed);
        }
        if (keyState[SDL_SCANCODE_A] || keyState[SDL_SCANCODE_LEFT]) {
            camera_.MoveRight(-moveSpeed);
        }
        if (keyState[SDL_SCANCODE_D] || keyState[SDL_SCANCODE_RIGHT]) {
            camera_.MoveRight(moveSpeed);
        }
    }
#else
    (void)clampedDelta;
#endif
    return actions;
}

void Application::ApplyGamepadInput(float clampedDelta) {
    gamepad_.Update(clampedDelta);
    const auto& gp{gamepad_.GetState()};
    if (!gp.connected) {
        prevGamepadY_ = false;
        prevGamepadX_ = false;
        return;
    }

    if (camera_.GetMode() == core::CameraMode::Fly) {
        camera_.MoveForward(-gp.smoothedMove.y * clampedDelta * 6.0f);
        camera_.MoveRight(gp.smoothedMove.x * clampedDelta * 6.0f);
    } else {
        camera_.Pan(gp.smoothedMove.x * clampedDelta * camera_.GetDistance(),
                    gp.smoothedMove.y * clampedDelta * camera_.GetDistance());
    }
    // PS5 smooth exponential response curve and stabilized pitch
    camera_.Orbit(gp.smoothedLook.x * clampedDelta * 2.8f, gp.smoothedLook.y * clampedDelta * 2.8f);
    camera_.Zoom((gp.rightTrigger - gp.leftTrigger) * clampedDelta * camera_.GetDistance() * 1.5f);
    if (gp.buttonY && !prevGamepadY_) {
        ToggleBoundingBoxes();
    }
    if (gp.buttonX && !prevGamepadX_) {
        FocusSelection();
    }
    prevGamepadY_ = gp.buttonY;
    prevGamepadX_ = gp.buttonX;
}

void Application::SyncNativeCursorAndTextInput() {
#if defined(BGL_PLATFORM_NATIVE)
    const bool wantTextInput{settingsUi_.HasFocusedTextInput()};
    if (wantTextInput != SDL_IsTextInputActive()) {
        if (wantTextInput) {
            SDL_StartTextInput();
        } else {
            SDL_StopTextInput();
        }
    }
    const ui::UiCursor desired{settingsUi_.DesiredCursor()};
    if (desired == lastCursor_) {
        return;
    }
    lastCursor_ = desired;
    const size_t idx{static_cast<size_t>(desired)};
    if (idx < systemCursors_.size()) {
        if (!systemCursors_[idx]) {
            SDL_SystemCursor sys{SDL_SYSTEM_CURSOR_ARROW};
            switch (desired) {
            case ui::UiCursor::Hand:
                sys = SDL_SYSTEM_CURSOR_HAND;
                break;
            case ui::UiCursor::IBeam:
                sys = SDL_SYSTEM_CURSOR_IBEAM;
                break;
            case ui::UiCursor::ResizeNWSE:
                sys = SDL_SYSTEM_CURSOR_SIZENWSE;
                break;
            case ui::UiCursor::Arrow:
            default:
                sys = SDL_SYSTEM_CURSOR_ARROW;
                break;
            }
            systemCursors_[idx] = SDL_CreateSystemCursor(sys);
        }
        if (systemCursors_[idx]) {
            SDL_SetCursor(systemCursors_[idx]);
        }
    }
#endif
}

void Application::CollectHudTelemetry(float safeDt) {
    HudTelemetryStats& stats{cachedOverlayStats_};
    stats.deltaTime = safeDt;
    stats.cameraPos = camera_.GetPosition();
    stats.cameraTarget = camera_.GetTarget();
    stats.cameraDistance = camera_.GetDistance();
    stats.sceneName = currentModelName_;
    stats.primitiveCount = totalPrimitives_;
    stats.vertexCount = totalVertices_;
    stats.indexCount = totalIndices_;
    stats.boundingBoxesEnabled = showBoundingBoxes_;
    stats.quadtreeBoundsEnabled = showQuadtreeBounds_;
    stats.skyboxEnabled = skybox_.IsEnabled();
    stats.bumpMappingEnabled = pipelineManager_.IsBumpMappingEnabled();
    stats.mipmappingEnabled = pipelineManager_.IsMipmappingEnabled();
    stats.shadowsEnabled = pipelineManager_.IsShadowsEnabled();
    stats.reflectionsEnabled = pipelineManager_.IsReflectionsEnabled();
    stats.ambientOcclusionEnabled = pipelineManager_.IsAmbientOcclusionEnabled();
    stats.occlusionCullingEnabled = pipelineManager_.IsOcclusionCullingEnabled();
    stats.lodEnabled = pipelineManager_.IsLodEnabled();
    stats.autoLodEnabled = pipelineManager_.IsAutoLodEnabled();
    stats.lodBias = pipelineManager_.GetLodBias();
    stats.renderedTriangles = pipelineManager_.GetRenderedTriangleCount();
    stats.totalVisibleTriangles = pipelineManager_.GetTotalVisibleTriangleCount();
    stats.debugViewName.assign(pipelineManager_.GetDebugViewModeName(pipelineManager_.GetDebugViewMode()));
    stats.weatherModeName.assign(pipelineManager_.GetWeatherModeName(pipelineManager_.GetWeatherMode()));
    stats.timeOfDay = timeOfDay_;
    stats.dayNightCycleEnabled = dayNightCycleActive_;

    memTelemetryTimer_ += safeDt;
    if (memTelemetryTimer_ >= 0.25f) {
        memTelemetryTimer_ = 0.0f;
        cachedMemTelemetry_ = core::MemoryTracker::Instance().Query();
    }
    const auto& memTelemetry{cachedMemTelemetry_};
    stats.backendName.assign(core::GetBackendTypeName(gpuContext_.GetBackendType()));
    stats.sampleCount = gpuContext_.GetSampleCount();
    stats.residentRamBytes = memTelemetry.residentRamBytes;
    size_t vramBytes{memTelemetry.TotalGpuBytes()};
    size_t textureVramBytes{0};
    if (activeScene_) {
        for (const auto& tex : activeScene_->gpuTextures) {
            const size_t texBytes = (tex.vramBytes > 0)
                                        ? tex.vramBytes
                                        : static_cast<size_t>(static_cast<double>(tex.width) *
                                                              static_cast<double>(tex.height) * 4.0 * 1.33);
            textureVramBytes += texBytes;
        }
        vramBytes += textureVramBytes;
    }
    // Offscreen HDR + Depth render targets allocated in gpu::Context are not registered via MemoryTracker;
    // ShadowPass depth, geometry/skin/morph/ring/instance/UI buffers are already counted in TotalGpuBytes().
    const size_t pxCount{static_cast<size_t>(gpuContext_.GetWidth()) * static_cast<size_t>(gpuContext_.GetHeight())};
    const size_t msaaSamples{static_cast<size_t>(std::max<uint32_t>(1u, gpuContext_.GetSampleCount()))};
    vramBytes += pxCount * 8u; // HDR single-sampled resolve target (RGBA16Float)
    if (msaaSamples > 1u) {
        vramBytes += pxCount * 8u * msaaSamples; // HDR MSAA color target
    }
    vramBytes += pxCount * 4u * msaaSamples; // Depth24Plus target
    stats.vramBytes = vramBytes;
    lastVramBytes_ = vramBytes;
    lastTextureVramBytes_ = textureVramBytes;

    const auto& gp{gamepad_.GetState()};
    stats.gamepadConnected = gp.connected;
    stats.isDualSense = gp.isDualSense;
    stats.gamepadName.assign(gp.deviceName);

    const auto rtStats{pipelineManager_.GetRtPassStats()};
    stats.rtSupported = pipelineManager_.IsDesktopRayTracingSupported();
    stats.rtActive = rtStats.active;
    stats.rtShadowsActive = pipelineManager_.IsRtShadowsActive();
    stats.rtAoActive = pipelineManager_.IsRtAoActive();
    stats.rtReflectionsActive = pipelineManager_.IsRtReflectionsActive();
    stats.rtPathTracingActive = rtStats.pathTracingActive;
    stats.rtBindlessActive = rtStats.bindlessActive;
    stats.rtPathSamples = rtStats.pathSamples;
    stats.rtTriangles = rtStats.sceneStats.triangleCount;
    stats.rtBlasNodes = rtStats.sceneStats.blasNodeCount;
    stats.rtGpuMs = rtStats.lastGpuMs;

    if (quadtree_) {
        stats.quadtreeNodes = cachedQuadtreeNodeCount_;
        stats.visiblePrimitives = pipelineManager_.GetVisiblePrimitiveCount();
        stats.occludedPrimitives = pipelineManager_.GetOccludedPrimitiveCount();
    } else {
        stats.quadtreeNodes = 0;
        stats.visiblePrimitives = totalPrimitives_;
        stats.occludedPrimitives = 0;
    }
}

void Application::OnSceneActivated(std::string_view sourceUri) {
    SyncModelSelectionFromUri(sourceUri);
    RebuildSceneHierarchyUI();
}

void Application::OnPrepareOverlay() {
    settingsUi_.SetBackdropTextureView(pipelineManager_.GetUiBackdropView());
}

void Application::OnRenderOverlay(rhi::RenderPassEncoder& swapchainPass) {
    settingsUi_.Render(swapchainPass, gpuContext_.GetWidth(), gpuContext_.GetHeight());
}

void Application::Shutdown() {
    ShutdownImpl();
}

void Application::ShutdownImpl() {
    CancelPendingSceneLoads();
#if defined(BGL_PLATFORM_NATIVE)
    for (SDL_Cursor*& cursor : systemCursors_) {
        if (cursor) {
            SDL_FreeCursor(cursor);
            cursor = nullptr;
        }
    }
    lastCursor_ = ui::UiCursor::Arrow;
#endif
    settingsUi_.Shutdown();
    EngineCore::Shutdown();
}

} // namespace bgl::app
