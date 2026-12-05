/**
 * @file InputBackendSdl.cpp
 * @brief Native SDL2 backend translating window/keyboard/mouse events into engine::InputState.
 */
#include "engine/InputBackend.hpp"

#if defined(BGL_PLATFORM_NATIVE)
#include "engine/InputState.hpp"
#include "ui/UiTypes.hpp"
#include <SDL2/SDL.h>

namespace bgl::engine {

namespace {

[[nodiscard]] SDL_Scancode ToScancode(Key key) noexcept {
    const auto code = static_cast<uint16_t>(key);
    if (key >= Key::A && key <= Key::Z) {
        return static_cast<SDL_Scancode>(SDL_SCANCODE_A + (code - static_cast<uint16_t>(Key::A)));
    }
    if (key >= Key::F1 && key <= Key::F12) {
        return static_cast<SDL_Scancode>(SDL_SCANCODE_F1 + (code - static_cast<uint16_t>(Key::F1)));
    }
    if (key >= Key::Num1 && key <= Key::Num9) {
        return static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (code - static_cast<uint16_t>(Key::Num1)));
    }
    switch (key) {
    case Key::Num0:
        return SDL_SCANCODE_0;
    case Key::Space:
        return SDL_SCANCODE_SPACE;
    case Key::Enter:
        return SDL_SCANCODE_RETURN;
    case Key::Escape:
        return SDL_SCANCODE_ESCAPE;
    case Key::Tab:
        return SDL_SCANCODE_TAB;
    case Key::Backspace:
        return SDL_SCANCODE_BACKSPACE;
    case Key::LeftShift:
        return SDL_SCANCODE_LSHIFT;
    case Key::LeftCtrl:
        return SDL_SCANCODE_LCTRL;
    case Key::LeftAlt:
        return SDL_SCANCODE_LALT;
    case Key::Up:
        return SDL_SCANCODE_UP;
    case Key::Down:
        return SDL_SCANCODE_DOWN;
    case Key::Left:
        return SDL_SCANCODE_LEFT;
    case Key::Right:
        return SDL_SCANCODE_RIGHT;
    default:
        return SDL_SCANCODE_UNKNOWN;
    }
}

[[nodiscard]] MouseButton ToMouseButton(Uint8 sdlButton) noexcept {
    switch (sdlButton) {
    case SDL_BUTTON_LEFT:
        return MouseButton::Left;
    case SDL_BUTTON_MIDDLE:
        return MouseButton::Middle;
    case SDL_BUTTON_RIGHT:
        return MouseButton::Right;
    default:
        return MouseButton::Count;
    }
}

} // namespace

void BeginInputFrame() noexcept {
    GetInputState().BeginFrame();
}

void FeedSdlEvent(const SDL_Event& event) noexcept {
    auto& state = GetInputState();
    if (event.type == SDL_MOUSEMOTION) {
        state.AddMouseMotion({static_cast<float>(event.motion.x), static_cast<float>(event.motion.y)},
                             {static_cast<float>(event.motion.xrel), static_cast<float>(event.motion.yrel)});
    } else if (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) {
        state.SetMousePosition({static_cast<float>(event.button.x), static_cast<float>(event.button.y)});
        const MouseButton btn = ToMouseButton(event.button.button);
        if (btn != MouseButton::Count) {
            state.SetMouseButton(btn, event.type == SDL_MOUSEBUTTONDOWN);
        }
    } else if (event.type == SDL_MOUSEWHEEL) {
        const float sign = (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) ? -1.0f : 1.0f;
        state.AddWheel(static_cast<float>(event.wheel.y) * sign);
    } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        state.ClearButtons();
    }
}

void FeedUiSdlEvent(const SDL_Event& event, ui::UiInputState& uiInput) noexcept {
    if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        uiInput.mouseDown = false;
        uiInput.shiftHeld = false;
    } else if (event.type == SDL_MOUSEBUTTONDOWN) {
        uiInput.mouseX = static_cast<float>(event.button.x);
        uiInput.mouseY = static_cast<float>(event.button.y);
        if (event.button.button == SDL_BUTTON_LEFT) {
            uiInput.mouseDown = true;
            uiInput.mousePressed = true;
            if (event.button.clicks >= 2) {
                uiInput.leftDoubleClick = true;
            }
        } else if (event.button.button == SDL_BUTTON_RIGHT) {
            uiInput.rightMousePressed = true;
        }
    } else if (event.type == SDL_MOUSEBUTTONUP) {
        uiInput.mouseX = static_cast<float>(event.button.x);
        uiInput.mouseY = static_cast<float>(event.button.y);
        if (event.button.button == SDL_BUTTON_LEFT) {
            uiInput.mouseDown = false;
            uiInput.mouseReleased = true;
        } else if (event.button.button == SDL_BUTTON_RIGHT) {
            uiInput.rightMouseReleased = true;
        }
    } else if (event.type == SDL_MOUSEMOTION) {
        uiInput.mouseX = static_cast<float>(event.motion.x);
        uiInput.mouseY = static_cast<float>(event.motion.y);
    } else if (event.type == SDL_MOUSEWHEEL) {
        const float sign{(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) ? -1.0f : 1.0f};
        uiInput.wheelDelta += static_cast<float>(event.wheel.y) * sign;
    } else if (event.type == SDL_TEXTINPUT) {
        uiInput.textInputUtf8 += event.text.text;
    } else if (event.type == SDL_KEYDOWN) {
        uiInput.shiftHeld = (event.key.keysym.mod & KMOD_SHIFT) != 0;
        const bool ctrlHeld{(event.key.keysym.mod & KMOD_CTRL) != 0};
        switch (event.key.keysym.sym) {
        case SDLK_ESCAPE:
            uiInput.escapePressed = true;
            break;
        case SDLK_TAB:
            uiInput.tabPressed = true;
            break;
        case SDLK_SPACE:
            uiInput.spacePressed = true;
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            uiInput.enterPressed = true;
            break;
        case SDLK_BACKSPACE:
            uiInput.backspacePressed = true;
            break;
        case SDLK_DELETE:
            uiInput.deletePressed = true;
            break;
        case SDLK_LEFT:
            uiInput.leftPressed = true;
            break;
        case SDLK_RIGHT:
            uiInput.rightPressed = true;
            break;
        case SDLK_HOME:
            uiInput.homePressed = true;
            break;
        case SDLK_END:
            uiInput.endPressed = true;
            break;
        case SDLK_c:
            if (ctrlHeld) {
                uiInput.copyPressed = true;
            }
            break;
        case SDLK_x:
            if (ctrlHeld) {
                uiInput.cutPressed = true;
            }
            break;
        case SDLK_a:
            if (ctrlHeld) {
                uiInput.selectAllPressed = true;
            }
            break;
        case SDLK_v:
            if (ctrlHeld) {
                if (char* clip{SDL_GetClipboardText()}) {
                    uiInput.pasteTextUtf8 = clip;
                    SDL_free(clip);
                }
            }
            break;
        default:
            break;
        }
    } else if (event.type == SDL_KEYUP) {
        uiInput.shiftHeld = (event.key.keysym.mod & KMOD_SHIFT) != 0;
    }
}

void SyncKeyboardState() noexcept {
    int numKeys{0};
    const Uint8* sdlKeys = SDL_GetKeyboardState(&numKeys);
    if (!sdlKeys) {
        return;
    }
    auto& state = GetInputState();
    for (uint16_t i = 1; i < static_cast<uint16_t>(Key::Count); ++i) {
        const Key key = static_cast<Key>(i);
        const SDL_Scancode sc = ToScancode(key);
        if (sc != SDL_SCANCODE_UNKNOWN && static_cast<int>(sc) < numKeys) {
            state.SetKey(key, sdlKeys[sc] != 0);
        }
    }
}

} // namespace bgl::engine
#endif
