/**
 * @file DebugOverlay.hpp
 * @brief In-engine 2D Debug Overlay displaying real-time FPS, camera, scene, and spatial metrics.
 */
#ifndef BGL_UI_DEBUGOVERLAY_HPP
#define BGL_UI_DEBUGOVERLAY_HPP

#include "core/Types.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Types.hpp"
#include "text/FontAtlas.hpp"
#include "text/TextRenderer.hpp"
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <string_view>

namespace bgl::ui {

/**
 * @struct OverlayStats
 * @brief Snapshot of engine runtime metrics passed to the debug overlay each frame.
 */
struct OverlayStats {
    float deltaTime{0.016f};
    glm::vec3 cameraPos{0.0f};
    glm::vec3 cameraTarget{0.0f};
    float cameraDistance{0.0f};

    std::string backendName{"WebGPU"};
    std::string sceneName{"None"};
    size_t primitiveCount{0};
    size_t vertexCount{0};
    size_t indexCount{0};

    size_t quadtreeNodes{0};
    size_t visiblePrimitives{0};
    size_t occludedPrimitives{0};

    bool boundingBoxesEnabled{true};
    bool quadtreeBoundsEnabled{false};
    bool skyboxEnabled{true};
    bool bumpMappingEnabled{true};
    bool mipmappingEnabled{true};
    bool shadowsEnabled{true};
    bool reflectionsEnabled{true};
    bool ambientOcclusionEnabled{true};
    bool occlusionCullingEnabled{true};
    bool lodEnabled{true};
    bool autoLodEnabled{false};
    float lodBias{1.0f};
    size_t renderedTriangles{0};
    size_t totalVisibleTriangles{0};
    std::string debugViewName{"Lit PBR"};
    std::string weatherModeName{"Clear"};
    float timeOfDay{14.0f};
    bool dayNightCycleEnabled{false};

    // System Memory & Hardware Telemetry
    uint32_t sampleCount{4};
    size_t residentRamBytes{0};
    size_t vramBytes{0};
    bool gamepadConnected{false};
    bool isDualSense{false};
    std::string gamepadName{"None"};

    // Desktop Ray Tracing Telemetry
    bool rtSupported{false};
    bool rtActive{false};
    bool rtShadowsActive{false};
    bool rtAoActive{false};
    bool rtReflectionsActive{false};
    bool rtPathTracingActive{false};
    bool rtBindlessActive{false};
    uint32_t rtPathSamples{0};
    uint32_t rtTriangles{0};
    uint32_t rtBlasNodes{0};
    float rtGpuMs{0.0f};
};

/**
 * @enum OverlayMode
 * @brief Presentation mode for the in-engine debug HUD.
 */
enum class OverlayMode : uint8_t {
    Full = 0,    ///< Comprehensive multi-section telemetry & controls card
    Minimal = 1, ///< Single-line compact floating status pill
    Hidden = 2   ///< Fully hidden HUD
};

/**
 * @class DebugOverlay
 * @brief Renders an interactive, glassmorphism HUD panel over the 3D scene.
 */
class DebugOverlay {
public:
    DebugOverlay();
    ~DebugOverlay();

    /**
     * @brief Initializes font atlas (system LiberationMono or embedded fallback) and TextRenderer.
     */
    core::Result<void> Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount);

    /** @brief Releases RHI text renderer and font atlas resources cleanly prior to device teardown. */
    void Shutdown() noexcept;

    /**
     * @brief Ingests current engine telemetry metrics and updates exponential moving averages for FPS.
     */
    void Update(float deltaTime, const OverlayStats& stats);

    /**
     * @brief Renders the glassmorphism telemetry panel and shaped text over the presentation pass.
     */
    void Render(rhi::RenderPassEncoder& pass, uint32_t viewportWidth, uint32_t viewportHeight);

    /**
     * @brief Cycles overlay mode: Full -> Minimal -> Hidden -> Full.
     */
    void Toggle() noexcept;

    void SetMode(OverlayMode mode) noexcept { mode_ = mode; }
    [[nodiscard]] OverlayMode GetMode() const noexcept { return mode_; }

    void SetVisible(bool visible) noexcept { mode_ = visible ? OverlayMode::Full : OverlayMode::Hidden; }
    [[nodiscard]] bool IsVisible() const noexcept { return mode_ != OverlayMode::Hidden; }

private:
    OverlayMode mode_{OverlayMode::Full};
    text::FontAtlas fontAtlas_{};
    text::TextRenderer textRenderer_{};

    // Smoothed metrics
    float smoothedFps_{60.0f};
    float smoothedFrameTimeMs_{16.6f};
    OverlayStats currentStats_{};
};

} // namespace bgl::ui

#endif // BGL_UI_DEBUGOVERLAY_HPP
