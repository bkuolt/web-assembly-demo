/**
 * @file EngineImpl.hpp
 * @brief Internal Pimpl implementation of bgl::Engine backed by engine::EngineCore.
 */
#ifndef BGL_ENGINE_ENGINEIMPL_HPP
#define BGL_ENGINE_ENGINEIMPL_HPP

#include "bgl/Engine.hpp"
#include "engine/EngineCore.hpp"
#include "engine/GuiInternal.hpp"
#include "ui/UiContext.hpp"
#include <array>
#include <functional>
#include <memory>

struct SDL_Cursor;

namespace bgl {

struct Engine::Impl final : engine::EngineCore {
    friend class Engine;
    EngineConfig config_{};
    RenderSettings settings_{};
    RenderSettings applied_{};
    bool settingsApplied_{false};
    ui::UiContext gui_{};
    std::shared_ptr<gui::detail::GuiAnchor> guiAnchor_{};
    ui::UiInputState guiInput_{};
    std::function<void(uint32_t, uint32_t)> resizeCb_{};
    std::function<void(std::string_view)> dropCb_{};
    bool guiWantsMouse_{false};
    bool clipboardWired_{false};
    ui::UiCursor lastCursor_{ui::UiCursor::Arrow};
    std::array<SDL_Cursor*, 4> systemCursors_{};

    void ApplySettings();
    bool PollEvents();
    void Update(float deltaTime);
    void RenderFrame();
    void Shutdown() override;

protected:
    void OnPrepareOverlay() override;
    void OnRenderOverlay(rhi::RenderPassEncoder& swapchainPass) override;
};

} // namespace bgl

#endif // BGL_ENGINE_ENGINEIMPL_HPP
