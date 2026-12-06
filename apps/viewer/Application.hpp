/**
 * @file Application.hpp
 * @brief Application lifecycle, event loop, UI-Bridge, and drag-and-drop file ingestion.
 */
#ifndef BGL_VIEWER_APPLICATION_HPP
#define BGL_VIEWER_APPLICATION_HPP

#include "core/MemoryTracker.hpp"
#include "engine/EngineCore.hpp"
#include "ui/UiContext.hpp"
#include "viewer/ApplicationConfig.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct SDL_Cursor;

namespace bgl::app {

/**
 * @struct ModelPresetEntry
 * @brief Descriptor for a built-in local or remote glTF/GLB sample model in the viewer dropdown.
 */
struct ModelPresetEntry {
    const char* label{nullptr};
    const char* localRelPath{nullptr};
    const char* remoteUrl{nullptr};
};

/**
 * @class Application
 * @brief Main engine application runtime coordinating rendering, physics, audio, and inputs.
 */
class Application : public engine::EngineCore {
public:
    Application();
    ~Application() override;

    /**
     * @brief Initializes all engine subsystems (RHI context, audio, pipelines, default scene).
     * @param config Application startup parameters, window geometry, and initial feature states.
     * @return Result indicating success or an error description string.
     */
    core::Result<void> Initialize(const ApplicationConfig& config = {});

    /**
     * @brief Convenience overload initializing the application with given dimensions.
     * @param width Initial viewport width in pixels.
     * @param height Initial viewport height in pixels.
     * @return Result indicating success or an error description string.
     */
    core::Result<void> Initialize(uint32_t width, uint32_t height);

    /**
     * @brief Performs per-frame physics, camera movement, gamepad polling, and HUD updates.
     * @param deltaTime Elapsed wall-clock time since previous frame in seconds.
     */
    void Update(float deltaTime);

    /**
     * @brief Gracefully releases RHI device resources, pipelines, and native window handles.
     */
    void Shutdown() override;

    /** @brief Toggles procedural atmospheric skybox rendering. */
    void ToggleSkybox() noexcept { skybox_.Toggle(); }

    /** @brief Toggles visibility of the in-engine telemetry HUD overlay. */
    void ToggleDebugOverlay() noexcept {
        showHudOverlay_ = !showHudOverlay_;
        hudPanel_.SetVisible(showHudOverlay_);
    }

    /** @brief Toggles tangent-space normal and bump mapping. */
    void ToggleBumpMapping() noexcept { pipelineManager_.ToggleBumpMapping(); }

    /** @brief Toggles 16x anisotropic mipmapping vs base level 0. */
    void ToggleMipmapping() { pipelineManager_.ToggleMipmapping(activeScene_.get()); }

    /** @brief Toggles 2048x2048 PCF directional shadow mapping. */
    void ToggleShadows() noexcept { pipelineManager_.ToggleShadows(); }

    /** @brief Toggles specular cubemap IBL environment reflections. */
    void ToggleReflections() noexcept { pipelineManager_.ToggleReflections(); }

    /** @brief Toggles glTF ambient occlusion map evaluation. */
    void ToggleAmbientOcclusion() noexcept { pipelineManager_.ToggleAmbientOcclusion(); }

    /** @brief Toggles immersive Parallax Occlusion Mapping (POM) with self-shadowing. */
    void ToggleParallaxOcclusion() noexcept { pipelineManager_.ToggleParallaxOcclusion(); }

    /** @brief Toggles directional sun lens flare post-processing effect. */
    void ToggleLensFlare() noexcept { pipelineManager_.ToggleLensFlare(); }

    /** @brief Toggles screen-space ambient occlusion (SSAO/GTAO) post-pass. */
    void ToggleSSAO() noexcept { pipelineManager_.ToggleSSAO(); }

    /** @brief Toggles emissive HDR bloom post-processing. */
    void ToggleBloom() noexcept { pipelineManager_.ToggleBloom(); }

    /** @brief Sets ambient occlusion intensity multiplier. */
    void SetAoIntensity(float val) noexcept { pipelineManager_.SetAoIntensity(val); }

    /** @brief Sets SSAO intensity multiplier. */
    void SetSsaoIntensity(float val) noexcept { pipelineManager_.SetSsaoIntensity(val); }

    /** @brief Sets HDR Bloom intensity multiplier. */
    void SetBloomIntensity(float val) noexcept { pipelineManager_.SetBloomIntensity(val); }

    /** @brief Sets Parallax Occlusion Mapping displacement height scale. */
    void SetParallaxScale(float val) noexcept { pipelineManager_.SetParallaxScale(val); }

    /** @brief Sets directional sun lens flare intensity multiplier. */
    void SetLensFlareIntensity(float val) noexcept { pipelineManager_.SetLensFlareIntensity(val); }

    /** @brief Sets atmospheric weather mode (None / Rain / Snow). */
    void SetWeatherMode(gpu::WeatherMode mode) noexcept { pipelineManager_.SetWeatherMode(mode); }

    /** @brief Cycles atmospheric weather mode (None -> Rain -> Snow -> None). */
    void CycleWeatherMode() noexcept { pipelineManager_.CycleWeatherMode(); }

    /** @brief Toggles rain storm simulation on/off. */
    void ToggleRain() noexcept { pipelineManager_.ToggleRain(); }

    /** @brief Toggles snowfall simulation on/off. */
    void ToggleSnow() noexcept { pipelineManager_.ToggleSnow(); }

    /** @brief Toggles volumetric height/distance fog simulation on/off. */
    void ToggleFog() noexcept { pipelineManager_.ToggleFog(); }

    /** @brief Toggles volumetric rising smoke plumes simulation on/off. */
    void ToggleSmoke() noexcept { pipelineManager_.ToggleSmoke(); }

    /** @brief Queries current atmospheric weather mode. */
    [[nodiscard]] gpu::WeatherMode GetWeatherMode() const noexcept { return pipelineManager_.GetWeatherMode(); }

    /** @brief Sets weather precipitation, wetness glaze, and snow depth intensity. */
    void SetWeatherIntensity(float val) noexcept { pipelineManager_.SetWeatherIntensity(val); }

    /** @brief Sets lateral wind direction and strength for precipitation. */
    void SetWindStrength(float val) noexcept { pipelineManager_.SetWindStrength(val); }

    /** @brief Toggles spatial Quadtree hierarchical occlusion culling. */
    void ToggleOcclusionCulling() noexcept { pipelineManager_.ToggleOcclusionCulling(); }

    /** @brief Multi-level Mesh & Shader LOD and Diagnostic Debug View controls. */
    void ToggleLod() noexcept { pipelineManager_.ToggleLod(); }
    void SetLodEnabled(bool enabled) noexcept { pipelineManager_.SetLodEnabled(enabled); }
    [[nodiscard]] bool IsLodEnabled() const noexcept { return pipelineManager_.IsLodEnabled(); }

    void ToggleAutoLod() noexcept { pipelineManager_.ToggleAutoLod(); }
    void SetAutoLodEnabled(bool enabled) noexcept { pipelineManager_.SetAutoLodEnabled(enabled); }
    [[nodiscard]] bool IsAutoLodEnabled() const noexcept { return pipelineManager_.IsAutoLodEnabled(); }

    void SetLodBias(float bias) noexcept { pipelineManager_.SetLodBias(bias); }
    [[nodiscard]] float GetLodBias() const noexcept { return pipelineManager_.GetLodBias(); }

    void SetDebugViewMode(gpu::DebugViewMode mode) noexcept { pipelineManager_.SetDebugViewMode(mode); }
    void CycleDebugViewMode() noexcept { pipelineManager_.CycleDebugViewMode(); }
    void ToggleLodHeatmap() noexcept { pipelineManager_.ToggleLodHeatmap(); }
    [[nodiscard]] gpu::DebugViewMode GetDebugViewMode() const noexcept { return pipelineManager_.GetDebugViewMode(); }

    /** @brief Cycles HDR tonemapping operator (Khronos PBR Neutral -> AgX -> ACES). */
    void CycleTonemapper() noexcept { pipelineManager_.CycleToneMapOperator(); }

    /** @brief Cycles built-in HDR environment presets (Courtyard, Sunset, Atelier, Night, Custom). */
    void CycleEnvironmentPreset() noexcept {
        pipelineManager_.CycleEnvironmentPreset(activeScene_.get());
        skybox_.SetEnvironmentCubemap(pipelineManager_.GetEnvironmentCubemapView(),
                                      pipelineManager_.GetDefaultSampler());
    }

    /** @brief Cycles skybox display mode (Sharp -> Blurred -> Hidden). */
    void CycleSkyboxMode() noexcept { skybox_.CycleMode(); }

    /** @brief Adjusts the current HDR exposure level by a given delta value. */
    void AdjustExposure(float delta) noexcept { pipelineManager_.SetExposure(pipelineManager_.GetExposure() + delta); }

    /** @brief Rotates the active IBL environment and skybox by radians. */
    void RotateEnvironment(float deltaRad) noexcept {
        const float newRot{pipelineManager_.GetEnvironmentRotation() + deltaRad};
        pipelineManager_.SetEnvironmentRotation(newRot);
        skybox_.SetRotation(newRot);
    }

    /** @brief Toggles turntable autorotation around active camera target. */
    void ToggleTurntable() noexcept { turntableActive_ = !turntableActive_; }
    void SetTurntable(bool active) noexcept { turntableActive_ = active; }
    [[nodiscard]] bool IsTurntableActive() const noexcept { return turntableActive_; }
    void SetTurntableSpeed(float speed) noexcept { turntableSpeed_ = speed; }
    [[nodiscard]] float GetTurntableSpeed() const noexcept { return turntableSpeed_; }

    /** @brief Toggles between Orbit and First-Person Fly camera modes. */
    void ToggleCameraMode() noexcept { camera_.ToggleMode(); }

    [[nodiscard]] bool IsSkyboxEnabled() const noexcept { return skybox_.IsEnabled(); }
    [[nodiscard]] bool IsDebugOverlayEnabled() const noexcept { return showHudOverlay_; }
    [[nodiscard]] bool IsBumpMappingEnabled() const noexcept { return pipelineManager_.IsBumpMappingEnabled(); }
    [[nodiscard]] bool IsMipmappingEnabled() const noexcept { return pipelineManager_.IsMipmappingEnabled(); }
    [[nodiscard]] bool IsShadowsEnabled() const noexcept { return pipelineManager_.IsShadowsEnabled(); }
    [[nodiscard]] bool IsReflectionsEnabled() const noexcept { return pipelineManager_.IsReflectionsEnabled(); }
    [[nodiscard]] bool IsAmbientOcclusionEnabled() const noexcept {
        return pipelineManager_.IsAmbientOcclusionEnabled();
    }
    [[nodiscard]] bool IsOcclusionCullingEnabled() const noexcept {
        return pipelineManager_.IsOcclusionCullingEnabled();
    }

    /**
     * @brief Ingests raw file bytes dropped directly onto the viewer window.
     * @param filename Target file name or path.
     * @param data Byte span containing file contents.
     */
    void OnFileDrop(std::string_view filename, std::span<const uint8_t> data) override;

    /**
     * @brief Asynchronously fetches, parses, and prepares a glTF/GLB model while reporting live progress.
     * @param uri Local path or remote URL to the glTF/GLB model.
     * @param displayLabel Optional user-facing label shown in the progress banner.
     */
    void LoadSceneFromUriAsync(std::string_view uri, std::string_view displayLabel = {});

    /**
     * @brief Returns the built-in native model dropdown catalog (local assets + Khronos glTF Sample Assets).
     */
    [[nodiscard]] static std::span<const ModelPresetEntry> GetBuiltinModelPresets() noexcept;

    /**
     * @brief Resolves the preferred local path (`assets/` or `web/assets/`) or remote HTTPS URL for a preset.
     */
    [[nodiscard]] static std::string ResolveModelPresetUri(const ModelPresetEntry& preset);

    [[nodiscard]] bool IsLoadingScene() const noexcept;
    [[nodiscard]] float GetLoadingProgress() const noexcept;
    [[nodiscard]] const std::string& GetLoadingStatus() const noexcept;

    [[nodiscard]] ui::UiContext& GetUiContext() noexcept { return settingsUi_; }

    void ToggleSettingsUI() noexcept { showSettingsUi_ = !showSettingsUi_; }
    [[nodiscard]] bool IsSettingsUIVisible() const noexcept { return showSettingsUi_; }

protected:
    void OnSceneActivated(std::string_view sourceUri) override;
    void OnPrepareOverlay() override;
    void OnRenderOverlay(rhi::RenderPassEncoder& swapchainPass) override;

private:
    struct AsyncLoadTask;

    void BuildSettingsUI();
    void BuildHudAndTelemetrySection();
    void BuildModelSelectorSection();
    void BuildCameraSceneTab();
    void BuildRayTracingTab();
    void BuildPostProcessTab();
    void BuildAtmosphereTab();
    void BuildThemeTab();
    void SyncSettingsUI();
    void RebuildSceneHierarchyUI();
    void UpdateSelectionFloatingBadge(uint32_t vpW, uint32_t vpH);
    void PollAsyncSceneLoad(float deltaTime);
    void RetireActiveLoadAsync() noexcept;
    void CancelPendingSceneLoads() noexcept;
    void ShutdownImpl();
    void SyncModelSelectionFromUri(std::string_view sourceUri);
    void SetLoadingSucceededState();
    void SetLoadingFailedState(std::string_view titleName, std::string_view errorMsg, bool revertSelection);
    void NotifyError(std::string_view title, std::string_view message, std::string_view details = {},
                     std::function<void()> retryFn = {});
#if defined(BGL_PLATFORM_NATIVE)
    void HandleKeyDown(int32_t keySym, uint16_t keyMod);
#endif

    struct FrameInputActions {
        bool quitRequested{false};
        bool pendingPick{false};
        float pickX{0.0f};
        float pickY{0.0f};
        float orbitDx{0.0f};
        float orbitDy{0.0f};
        float panDx{0.0f};
        float panDy{0.0f};
        float wheelDelta{0.0f};
    };

    void SampleFpsHistory(float safeDt, float clampedDelta);
    [[nodiscard]] FrameInputActions PumpNativeEvents(float clampedDelta);
    void ApplyGamepadInput(float clampedDelta);
    void SyncNativeCursorAndTextInput();
    void CollectHudTelemetry(float safeDt);

#if defined(BGL_PLATFORM_NATIVE)
    ui::UiCursor lastCursor_{ui::UiCursor::Arrow};
    std::array<SDL_Cursor*, 4> systemCursors_{};
#endif

    ui::UiContext settingsUi_{};
    ui::UiInputState uiInput_{};

    // Retained UI widget handles
    ui::UiWidget hudPanel_{};
    ui::UiWidget hudFpsLabel_{};
    ui::UiWidget hudSceneLabel_{};
    ui::UiWidget hudGpuLabel_{};
    ui::UiWidget studioWindow_{};
    ui::UiWidget loadingBanner_{};
    ui::UiWidget selectionBadge_{};
    ui::UiWidget telemetryRhiLabel_{};
    ui::UiWidget telemetryVramLabel_{};
    ui::UiWidget fpsSparkline_{};
    ui::UiWidget modelDropdown_{};
    ui::UiWidget loadingProgress_{};
    ui::UiWidget sectionsScroll_{};
    ui::UiWidget studioTabs_{};
    ui::UiWidget sceneSearchBox_{};
    ui::UiWidget shadingDropdown_{};
    ui::UiWidget turntableBtn_{};
    ui::UiWidget wireframeToggle_{};
    ui::UiWidget bboxCheck_{};
    ui::UiWidget anchorsCheck_{};
    ui::UiWidget sceneNodesLabel_{};
    ui::UiWidget sceneNodesScroll_{};
    ui::UiWidget rtUnavailableLabel_{};
    ui::UiWidget rtStatsLabel_{};
    ui::UiWidget rtEnableCheck_{};
    ui::UiWidget rtPathCheck_{};
    ui::UiWidget rtPathGroup_{};
    ui::UiWidget rtPathSamplesLabel_{};
    ui::UiWidget rtBouncesSlider_{};
    ui::UiWidget rtHybridGroup_{};
    ui::UiWidget rtHalfResCheck_{};
    ui::UiWidget rtShadowsCheck_{};
    ui::UiWidget rtSoftnessSlider_{};
    ui::UiWidget rtAoCheck_{};
    ui::UiWidget rtAoRadiusSlider_{};
    ui::UiWidget rtReflCheck_{};
    ui::UiWidget rtReflIntSlider_{};
    ui::UiWidget toneMapperOpts_{};
    ui::UiWidget gradingDropdown_{};
    ui::UiWidget exposureSlider_{};
    ui::UiWidget autoExpToggle_{};
    ui::UiWidget fxaaToggle_{};
    ui::UiWidget bloomToggle_{};
    ui::UiWidget bloomIntSlider_{};
    ui::UiWidget gtaoCheck_{};
    ui::UiWidget gtaoIntSlider_{};
    ui::UiWidget ssrCheck_{};
    ui::UiWidget godRaysCheck_{};
    ui::UiWidget dofCheck_{};
    ui::UiWidget dofFocusDistSlider_{};
    ui::UiWidget dofFocusRangeSlider_{};
    ui::UiWidget vignetteSlider_{};
    ui::UiWidget envPresetDropdown_{};
    ui::UiWidget timeOfDaySlider_{};
    ui::UiWidget dayNightCheck_{};
    ui::UiWidget weatherDropdown_{};
    ui::UiWidget weatherIntSlider_{};
    ui::UiWidget ktxDropdown_{};
    ui::UiWidget mipmapsCheck_{};
    ui::UiWidget shadowsCheck_{};
    ui::UiWidget hoverEffectsToggle_{};
    ui::UiWidget uiFontDropdown_{};
    ui::UiWidget accentColorPicker_{};
    std::string syncedCustomModelLabel_{};
    bool syncedEnvHadCustom_{false};
    int syncedSelectedNodeIndex_{-1};
    bool syncedTurntableActive_{false};
    struct SceneNodeButtonEntry {
        size_t nodeIndex{0};
        std::string baseName{};
        ui::UiWidget button{};
    };
    std::vector<SceneNodeButtonEntry> sceneNodeButtons_{};
    bool prevGamepadY_{false};
    bool prevGamepadX_{false};
    bool showHudOverlay_{true};
    bool showSettingsUi_{true};
    size_t selectedKtxOption_{0};
    size_t lastVramBytes_{0};
    size_t lastTextureVramBytes_{0};

    // Camera Navigation & Turntable
    bool turntableActive_{false};
    float turntableSpeed_{0.35f}; // rad/s

    struct HudTelemetryStats {
        float deltaTime{0.0166f};
        glm::vec3 cameraPos{0.0f};
        glm::vec3 cameraTarget{0.0f};
        float cameraDistance{5.0f};
        std::string sceneName{};
        size_t primitiveCount{0};
        size_t vertexCount{0};
        size_t indexCount{0};
        bool boundingBoxesEnabled{false};
        bool quadtreeBoundsEnabled{false};
        bool skyboxEnabled{false};
        bool bumpMappingEnabled{false};
        bool mipmappingEnabled{false};
        bool shadowsEnabled{false};
        bool reflectionsEnabled{false};
        bool ambientOcclusionEnabled{false};
        bool occlusionCullingEnabled{false};
        bool lodEnabled{false};
        bool autoLodEnabled{false};
        float lodBias{0.0f};
        size_t renderedTriangles{0};
        size_t totalVisibleTriangles{0};
        std::string debugViewName{};
        std::string weatherModeName{};
        float timeOfDay{12.0f};
        bool dayNightCycleEnabled{false};
        std::string backendName{};
        uint32_t sampleCount{1};
        size_t residentRamBytes{0};
        size_t vramBytes{0};
        bool gamepadConnected{false};
        bool isDualSense{false};
        std::string gamepadName{};
        bool rtSupported{false};
        bool rtActive{false};
        bool rtShadowsActive{false};
        bool rtAoActive{false};
        bool rtReflectionsActive{false};
        bool rtPathTracingActive{false};
        bool rtBindlessActive{false};
        uint32_t rtPathSamples{0};
        size_t rtTriangles{0};
        size_t rtBlasNodes{0};
        float rtGpuMs{0.0f};
        size_t quadtreeNodes{0};
        size_t visiblePrimitives{0};
        size_t occludedPrimitives{0};
    };

    HudTelemetryStats cachedOverlayStats_{};
    core::MemoryTelemetry cachedMemTelemetry_{};
    float memTelemetryTimer_{0.25f};
    float telemetryUiTimer_{0.15f};
    float fpsSampleTimer_{0.0f};
    std::array<float, 48> fpsHistory_{};
    size_t fpsHistoryCount_{0};
    bool showSelectionAnchors_{true};
    glm::vec3 uiAccentColor_{0.24f, 0.62f, 0.96f};
    size_t selectedUiFontIdx_{0};
    size_t activeStudioTab_{0};
    std::string sceneSearchQuery_{};
    std::vector<std::string> discoveredFontFamilies_{};

    size_t selectedModelOption_{0};
    size_t lastCommittedModelOption_{0};
    std::string customModelLabel_{};
    float loadingTargetProgress_{0.0f};
    float loadingVisualProgress_{0.0f};
    float loadingBannerTimer_{0.0f};
    bool loadingHasError_{false};
    std::string loadingTitle_{};
    std::string loadingStatus_{};
    std::unique_ptr<AsyncLoadTask> activeLoad_{};
    std::vector<std::unique_ptr<AsyncLoadTask>> cancellingLoads_{};
};

} // namespace bgl::app

#endif // BGL_VIEWER_APPLICATION_HPP
