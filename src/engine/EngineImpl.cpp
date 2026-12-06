/**
 * @file EngineImpl.cpp
 * @brief Implementation of bgl::Engine::Impl: settings diffing, SDL event pumping, camera controls, and GUI bracket.
 */
#include "engine/EngineImpl.hpp"
#include "core/Log.hpp"
#include "core/NetworkFetcher.hpp"
#include "engine/GuiInternal.hpp"
#include "engine/InputBackend.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <type_traits>

#if defined(BGL_PLATFORM_NATIVE)
#include <SDL2/SDL.h>
#endif

namespace bgl {

void Engine::Impl::ApplySettings() {
    const bool force{!settingsApplied_};
    auto changed = [&](const auto& a, const auto& b) {
        if constexpr (std::is_floating_point_v<std::decay_t<decltype(a)>>) {
            if (!std::isfinite(a)) {
                return false;
            }
        }
        return force || a != b;
    };
    const RenderSettings& n = settings_;
    const RenderSettings& p = applied_;

    if (changed(n.shadows, p.shadows))
        pipelineManager_.SetShadowsEnabled(n.shadows);
    if (changed(n.reflections, p.reflections))
        pipelineManager_.SetReflectionsEnabled(n.reflections);
    if (changed(n.bumpMapping, p.bumpMapping))
        pipelineManager_.SetBumpMappingEnabled(n.bumpMapping);
    if (changed(n.parallaxOcclusion, p.parallaxOcclusion))
        pipelineManager_.SetParallaxEnabled(n.parallaxOcclusion);
    if (changed(n.parallaxScale, p.parallaxScale))
        pipelineManager_.SetParallaxScale(n.parallaxScale);
    if (changed(n.mipmaps, p.mipmaps))
        pipelineManager_.SetMipmappingEnabled(n.mipmaps, activeScene_.get());
    if (changed(n.materialAmbientOcclusion, p.materialAmbientOcclusion))
        pipelineManager_.SetAmbientOcclusionEnabled(n.materialAmbientOcclusion);
    if (changed(n.materialAoIntensity, p.materialAoIntensity))
        pipelineManager_.SetAoIntensity(n.materialAoIntensity);
    if (changed(n.environment, p.environment)) {
        pipelineManager_.SetEnvironmentPreset(static_cast<gpu::EnvironmentPreset>(n.environment), activeScene_.get());
        skybox_.SetEnvironmentCubemap(pipelineManager_.GetEnvironmentCubemapView(),
                                      pipelineManager_.GetDefaultSampler());
    }
    if (changed(n.environmentRotationRad, p.environmentRotationRad)) {
        pipelineManager_.SetEnvironmentRotation(n.environmentRotationRad);
        skybox_.SetRotation(n.environmentRotationRad);
    }
    if (changed(n.timeOfDayHours, p.timeOfDayHours))
        SetTimeOfDay(n.timeOfDayHours);
    if (changed(n.skybox, p.skybox))
        skybox_.SetEnabled(n.skybox);
    if (changed(n.skyboxStyle, p.skyboxStyle))
        skybox_.SetMode(static_cast<gpu::SkyboxMode>(n.skyboxStyle));
    if (changed(n.toneMap, p.toneMap))
        pipelineManager_.SetToneMapOperator(static_cast<gpu::ToneMapOperator>(n.toneMap));
    if (changed(n.exposure, p.exposure))
        pipelineManager_.SetExposure(n.exposure);
    if (changed(n.bloom, p.bloom))
        pipelineManager_.SetBloomEnabled(n.bloom);
    if (changed(n.bloomIntensity, p.bloomIntensity))
        pipelineManager_.SetBloomIntensity(n.bloomIntensity);
    if (changed(n.bloomThreshold, p.bloomThreshold))
        pipelineManager_.SetBloomThreshold(n.bloomThreshold);
    if (changed(n.ssao, p.ssao))
        pipelineManager_.SetSsaoEnabled(n.ssao);
    if (changed(n.ssaoIntensity, p.ssaoIntensity))
        pipelineManager_.SetSsaoIntensity(n.ssaoIntensity);
    if (changed(n.ssaoRadius, p.ssaoRadius))
        pipelineManager_.SetSsaoRadius(n.ssaoRadius);
    if (changed(n.lensFlare, p.lensFlare))
        pipelineManager_.SetLensFlareEnabled(n.lensFlare);
    if (changed(n.lensFlareIntensity, p.lensFlareIntensity))
        pipelineManager_.SetLensFlareIntensity(n.lensFlareIntensity);
    if (changed(n.occlusionCulling, p.occlusionCulling))
        pipelineManager_.SetOcclusionCullingEnabled(n.occlusionCulling);
    if (changed(n.lod, p.lod))
        pipelineManager_.SetLodEnabled(n.lod);
    if (changed(n.autoLod, p.autoLod))
        pipelineManager_.SetAutoLodEnabled(n.autoLod);
    if (changed(n.lodBias, p.lodBias))
        pipelineManager_.SetLodBias(n.lodBias);
    if (changed(n.weather, p.weather))
        pipelineManager_.SetWeatherMode(static_cast<gpu::WeatherMode>(n.weather));
    if (changed(n.weatherIntensity, p.weatherIntensity))
        pipelineManager_.SetWeatherIntensity(n.weatherIntensity);
    if (changed(n.windStrength, p.windStrength))
        pipelineManager_.SetWindStrength(n.windStrength);
    if (changed(n.debugView, p.debugView))
        pipelineManager_.SetDebugViewMode(static_cast<gpu::DebugViewMode>(n.debugView));
    if (changed(n.rayTracing, p.rayTracing))
        pipelineManager_.SetRayTracingEnabled(n.rayTracing);
    if (changed(n.rtShadows, p.rtShadows))
        pipelineManager_.SetRtShadowsEnabled(n.rtShadows);
    if (changed(n.rtAmbientOcclusion, p.rtAmbientOcclusion))
        pipelineManager_.SetRtAoEnabled(n.rtAmbientOcclusion);
    if (changed(n.rtReflections, p.rtReflections))
        pipelineManager_.SetRtReflectionsEnabled(n.rtReflections);
    if (changed(n.rtPathTracing, p.rtPathTracing))
        pipelineManager_.SetRtPathTracingEnabled(n.rtPathTracing);
    if (changed(n.rtHalfRes, p.rtHalfRes))
        pipelineManager_.SetRtHalfResEnabled(n.rtHalfRes);
    if (changed(n.rtAoRadius, p.rtAoRadius))
        pipelineManager_.SetRtAoRadius(n.rtAoRadius);
    if (changed(n.rtShadowSoftness, p.rtShadowSoftness))
        pipelineManager_.SetRtShadowSoftness(n.rtShadowSoftness);
    if (changed(n.rtReflectionIntensity, p.rtReflectionIntensity))
        pipelineManager_.SetRtReflectionIntensity(n.rtReflectionIntensity);
    if (changed(n.rtPathBounces, p.rtPathBounces))
        pipelineManager_.SetRtPathBounces(n.rtPathBounces);

    applied_ = settings_;
    settingsApplied_ = true;
}

bool Engine::Impl::PollEvents() {
    if (!IsRunning()) {
        return false;
    }

#if defined(BGL_PLATFORM_NATIVE)
    engine::BeginInputFrame();
    guiInput_.BeginFrame();

    std::string pendingDropUri{};

    if (nativeWindow_) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            engine::FeedSdlEvent(event);
            engine::FeedUiSdlEvent(event, guiInput_);

            if (event.type == SDL_QUIT) {
                RequestClose();
                return false;
            } else if (event.type == SDL_WINDOWEVENT) {
                if (event.window.event == SDL_WINDOWEVENT_RESIZED) {
                    const auto w{static_cast<uint32_t>(std::max(1, static_cast<int>(event.window.data1)))};
                    const auto h{static_cast<uint32_t>(std::max(1, static_cast<int>(event.window.data2)))};
                    gpuContext_.Resize(w, h);
                    pipelineManager_.GetPostProcessPass().InvalidateBindGroup();
                    if (resizeCb_) {
                        resizeCb_(w, h);
                    }
                }
            } else if (event.type == SDL_DROPFILE || event.type == SDL_DROPTEXT) {
                char* droppedStr{event.drop.file};
                if (droppedStr) {
                    const std::string sanitized{core::NetworkFetcher::SanitizeUri(droppedStr)};
                    if (!sanitized.empty()) {
                        pendingDropUri = sanitized;
                    }
                    SDL_free(droppedStr);
                }
            }
        }
        if (!pendingDropUri.empty()) {
            if (dropCb_) {
                dropCb_(pendingDropUri);
            }
            if (config_.loadDroppedFiles) {
                if (auto loadRes{LoadSceneFromUri(pendingDropUri)}; !loadRes) {
                    BGL_LOG_ERROR("Failed to load dropped asset/URL '{}': {}", core::SanitizeForLog(pendingDropUri),
                                  core::SanitizeForLog(loadRes.error()));
                    gui_.ShowMessageBox(ui::MessageBoxDesc{
                        .title = "Drop Load Failed",
                        .message = std::format("Failed to load '{}'",
                                               core::NetworkFetcher::ExtractDisplayName(pendingDropUri)),
                        .details = loadRes.error(),
                        .type = ui::MessageBoxType::Error,
                        .buttons = {"OK"},
                    });
                }
            }
        }
    }

    engine::SyncKeyboardState();
#endif

    return IsRunning();
}

void Engine::Impl::Update(float deltaTime) {
    if (!IsRunning()) {
        return;
    }

    ApplySettings();

    const float safeDt{std::isfinite(deltaTime) ? std::clamp(deltaTime, 0.0f, 0.25f) : 0.0f};
    lastDeltaTime_ = safeDt;

    const uint32_t vpW{std::max<uint32_t>(1u, gpuContext_.GetWidth())};
    const uint32_t vpH{std::max<uint32_t>(1u, gpuContext_.GetHeight())};
    gui_.Update(safeDt, vpW, vpH, guiInput_);
    guiWantsMouse_ = gui_.WantsMouse();
#if defined(BGL_PLATFORM_NATIVE)
    if (!clipboardWired_) {
        clipboardWired_ = true;
        gui_.SetClipboardCallbacks(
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
    }
    const bool wantTextInput{gui_.HasFocusedTextInput()};
    if (wantTextInput != SDL_IsTextInputActive()) {
        if (wantTextInput) {
            SDL_StartTextInput();
        } else {
            SDL_StopTextInput();
        }
    }
    const ui::UiCursor desired{gui_.DesiredCursor()};
    if (desired != lastCursor_) {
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
    }
#endif
    guiInput_.BeginFrame();

    if (config_.defaultCameraControls) {
        const float dist{camera_.GetDistance()};
        if (!guiWantsMouse_) {
            const glm::vec2 delta{Input::MouseDelta()};
            if (Input::IsMouseDown(MouseButton::Left) && (delta.x != 0.0f || delta.y != 0.0f)) {
                camera_.Orbit(delta.x * 0.005f, -delta.y * 0.005f);
            } else if (Input::IsMouseDown(MouseButton::Right) && (delta.x != 0.0f || delta.y != 0.0f)) {
                camera_.Pan(-delta.x * 0.0005f * dist, delta.y * 0.0005f * dist);
            }
            if (const float wheel{Input::MouseWheel()}; wheel != 0.0f) {
                camera_.Zoom(wheel * dist * 0.12f);
            }
        }

        if (!gui_.WantsKeyboard()) {
            const float moveSpeed{std::max(dist * 1.5f, 1.0f) * safeDt};
            if (Input::IsKeyDown(Key::W) || Input::IsKeyDown(Key::Up)) {
                camera_.MoveForward(moveSpeed);
            }
            if (Input::IsKeyDown(Key::S) || Input::IsKeyDown(Key::Down)) {
                camera_.MoveForward(-moveSpeed);
            }
            if (Input::IsKeyDown(Key::A) || Input::IsKeyDown(Key::Left)) {
                camera_.MoveRight(-moveSpeed);
            }
            if (Input::IsKeyDown(Key::D) || Input::IsKeyDown(Key::Right)) {
                camera_.MoveRight(moveSpeed);
            }
        }
    }

    UpdateSimulation(safeDt);
}

void Engine::Impl::OnPrepareOverlay() {
    gui_.SetBackdropTextureView(pipelineManager_.GetUiBackdropView());
}

void Engine::Impl::OnRenderOverlay(rhi::RenderPassEncoder& swapchainPass) {
    gui_.Render(swapchainPass, gpuContext_.GetWidth(), gpuContext_.GetHeight());
}

void Engine::Impl::RenderFrame() {
    ApplySettings();
    EngineCore::Render();
}

void Engine::Impl::Shutdown() {
#if defined(BGL_PLATFORM_NATIVE)
    for (SDL_Cursor*& c : systemCursors_) {
        if (c) {
            SDL_FreeCursor(c);
            c = nullptr;
        }
    }
    clipboardWired_ = false;
    lastCursor_ = ui::UiCursor::Arrow;
#endif
    if (guiAnchor_) {
        guiAnchor_->ui = nullptr;
        if (engine::g_registeredGuiAnchor == guiAnchor_) {
            engine::g_registeredGuiAnchor.reset();
        }
        guiAnchor_.reset();
    }
    gui_.Shutdown();
    EngineCore::Shutdown();
}

} // namespace bgl
