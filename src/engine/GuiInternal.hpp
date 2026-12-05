/**
 * @file GuiInternal.hpp
 * @brief Internal thread-local active retained UI anchor for `bgl::gui`.
 */
#ifndef BGL_ENGINE_GUIINTERNAL_HPP
#define BGL_ENGINE_GUIINTERNAL_HPP

#include <memory>

namespace bgl::ui {
class UiContext;
} // namespace bgl::ui

namespace bgl::gui::detail {
struct GuiAnchor {
    ui::UiContext* ui{nullptr};
};
} // namespace bgl::gui::detail

namespace bgl::engine {

inline thread_local std::shared_ptr<gui::detail::GuiAnchor> g_registeredGuiAnchor{};

[[nodiscard]] inline ui::UiContext* ActiveUiContext() noexcept {
    return g_registeredGuiAnchor ? g_registeredGuiAnchor->ui : nullptr;
}

} // namespace bgl::engine

#endif // BGL_ENGINE_GUIINTERNAL_HPP
