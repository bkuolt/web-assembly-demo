/**
 * @file Gui.cpp
 * @brief Public bgl::gui top-level factories, modal/toast/loading dispatch, and font slots.
 */
#include "bgl/Gui.hpp"
#include "engine/GuiAccess.hpp"
#include <array>
#include <utility>

namespace bgl::gui {

using namespace conv_detail;

// --- Top-Level Factories & Globals ---

Widget CreateWindow(const WindowDesc& desc) {
    auto* ui{engine::ActiveUiContext()};
    if (!ui) {
        return {};
    }
    return detail::GuiAccess::Make(engine::g_registeredGuiAnchor, ui->CreateWindow(ui::WindowDesc{
                                                                      .title = desc.title,
                                                                      .x = desc.x,
                                                                      .y = desc.y,
                                                                      .width = desc.width,
                                                                      .anchor = ToInternalAnchor(desc.anchor),
                                                                      .draggable = desc.draggable,
                                                                      .visible = desc.visible,
                                                                  }));
}

Widget CreateWindow(std::string_view title, float x, float y, float width) {
    return CreateWindow(WindowDesc{.title = std::string{title}, .x = x, .y = y, .width = width});
}

Widget CreatePanel(const PanelDesc& desc) {
    auto* ui{engine::ActiveUiContext()};
    return ui ? detail::GuiAccess::Make(engine::g_registeredGuiAnchor, ui->CreatePanel(ToInternalPanel(desc)))
              : Widget{};
}

Widget CreateBadge(const BadgeDesc& desc) {
    auto* ui{engine::ActiveUiContext()};
    if (!ui) {
        return {};
    }
    return detail::GuiAccess::Make(engine::g_registeredGuiAnchor, ui->CreateBadge(ui::BadgeDesc{
                                                                      .x = desc.x,
                                                                      .y = desc.y,
                                                                      .text = desc.text,
                                                                      .accentColor = desc.accentColor,
                                                                      .visible = desc.visible,
                                                                  }));
}

Widget CreateLoadingBanner(const LoadingBannerDesc& desc) {
    auto* ui{engine::ActiveUiContext()};
    if (!ui) {
        return {};
    }
    return detail::GuiAccess::Make(engine::g_registeredGuiAnchor, ui->CreateLoadingBanner(ui::LoadingBannerDesc{
                                                                      .title = desc.title,
                                                                      .fraction = desc.fraction,
                                                                      .detailText = desc.detailText,
                                                                      .isError = desc.isError,
                                                                      .alpha = desc.alpha,
                                                                      .visible = desc.visible,
                                                                  }));
}

void Clear() {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->Clear();
    }
}

void SetHoverEffects(bool enabled) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->SetHoverEffects(enabled);
    }
}

bool AreHoverEffectsEnabled() {
    const auto* ui{engine::ActiveUiContext()};
    return ui ? ui->AreHoverEffectsEnabled() : true;
}

bool WantsMouse() {
    const auto* ui{engine::ActiveUiContext()};
    return ui ? ui->WantsMouse() : false;
}

bool WantsKeyboard() {
    const auto* ui{engine::ActiveUiContext()};
    return ui ? ui->WantsKeyboard() : false;
}

void SetAccentColor(const glm::vec3& rgb) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->SetAccentColor(rgb);
    }
}

void ShowMessage(std::string_view title, std::string_view message, MessageType type) {
    auto* ui{engine::ActiveUiContext()};
    if (!ui) {
        return;
    }
    constexpr std::array<std::string_view, 1> kOkButton{"OK"};
    ui->ShowMessageBox(title, title, message, ToInternalType(type), kOkButton);
}

void ShowConfirm(std::string_view title, std::string_view message, std::function<void(bool)> onConfirm) {
    auto* ui{engine::ActiveUiContext()};
    if (!ui) {
        return;
    }
    constexpr std::array<std::string_view, 2> kConfirmButtons{"Cancel", "OK"};
    ui->ShowMessageBox(title, title, message, ui::MessageBoxType::Confirm, kConfirmButtons,
                       [cb = std::move(onConfirm)](int buttonIdx) {
                           if (cb) {
                               cb(buttonIdx == 1);
                           }
                       });
}

void ShowMessageBox(const MessageBoxDesc& desc) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowMessageBox(ui::MessageBoxDesc{
            .id = desc.id,
            .title = desc.title,
            .message = desc.message,
            .details = desc.details,
            .type = ToInternalType(desc.type),
            .buttons = desc.buttons,
            .defaultButtonIndex = desc.defaultButtonIndex,
            .cancelButtonIndex = desc.cancelButtonIndex,
            .dontAskAgainLabel = desc.dontAskAgainLabel,
            .dontAskAgainBind = desc.dontAskAgainBind,
            .onResult = desc.onResult,
            .dimBackground = desc.dimBackground,
            .maxWidth = desc.maxWidth,
        });
    }
}

void ShowMessageBox(std::string_view id, std::string_view title, std::string_view message, MessageType type,
                    std::span<const std::string_view> buttons, std::function<void(int)> onResult, bool dimBackground) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowMessageBox(id, title, message, ToInternalType(type), buttons, std::move(onResult), dimBackground);
    }
}

void CloseMessageBox(std::string_view id) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->CloseMessageBox(id);
    }
}

Widget CreateDialog(const DialogDesc& desc) {
    auto* ui{engine::ActiveUiContext()};
    if (!ui) {
        return {};
    }
    return detail::GuiAccess::Make(engine::g_registeredGuiAnchor, ui->CreateDialog(ui::DialogDesc{
                                                                      .title = desc.title,
                                                                      .modal = desc.modal,
                                                                      .closeable = desc.closeable,
                                                                      .draggable = desc.draggable,
                                                                      .width = desc.width,
                                                                      .maxHeight = desc.maxHeight,
                                                                      .onClose = desc.onClose,
                                                                      .style = ToInternalWidgetStyle(desc.style),
                                                                  }));
}

void CloseDialog(Widget& dialog) {
    if (auto* ui{engine::ActiveUiContext()}) {
        auto w{detail::GuiAccess::Resolve(dialog)};
        ui->CloseDialog(w);
    }
    dialog = Widget{};
}

void ShowPrompt(std::string_view title, std::string_view message, std::string_view placeholder,
                std::string_view initialText, std::function<void(std::string_view)> onSubmit) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowPrompt(title, message, placeholder, initialText, std::move(onSubmit));
    }
}

void ShowToast(const ToastDesc& desc) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowToast(ui::ToastDesc{
            .message = desc.message,
            .type = ToInternalType(desc.type),
            .durationSec = desc.durationSec,
            .dismissible = desc.dismissible,
        });
    }
}

void ShowToast(std::string_view message, MessageType type, float durationSec) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowToast(message, ToInternalType(type), durationSec);
    }
}

void ShowContextMenu(float x, float y, std::span<const MenuItemDesc> items) {
    if (auto* ui{engine::ActiveUiContext()}) {
        std::vector<ui::MenuItemDesc> internal;
        internal.reserve(items.size());
        for (const auto& it : items) {
            internal.push_back(ui::MenuItemDesc{
                .label = it.label,
                .onClick = it.onClick,
                .separator = it.separator,
                .enabled = it.enabled,
            });
        }
        ui->ShowContextMenu(x, y, internal);
    }
}

void CloseContextMenu() {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->CloseContextMenu();
    }
}

void ShowLoadingScreen(const LoadingScreenDesc& desc) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowLoadingScreen(ui::LoadingScreenDesc{
            .mode = static_cast<ui::LoadingMode>(desc.mode),
            .title = desc.title,
            .stageText = desc.stageText,
            .detailText = desc.detailText,
            .fraction = desc.fraction,
            .showEta = desc.showEta,
            .cancelable = desc.cancelable,
            .onCancel = desc.onCancel,
            .autoFadeOnComplete = desc.autoFadeOnComplete,
        });
    }
}

void ShowLoadingScreen(std::string_view title, float fraction, std::string_view statusText, bool isError) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowLoadingScreen(title, fraction, statusText, isError);
    }
}

void UpdateLoadingProgress(float fraction, std::string_view stageText, std::string_view detailText) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->UpdateLoadingProgress(fraction, stageText, detailText);
    }
}

void FailLoadingScreen(std::string_view errorTitle, std::string_view errorDetail, std::function<void()> onRetry) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->FailLoadingScreen(errorTitle, errorDetail, std::move(onRetry));
    }
}

void HideLoadingScreen(bool immediate) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->HideLoadingScreen(immediate);
    }
}

std::vector<FontInfo> DiscoverFonts() {
    const auto found{ui::UiContext::DiscoverFonts()};
    std::vector<FontInfo> result;
    result.reserve(found.size());
    for (const auto& f : found) {
        result.push_back(FontInfo{
            .family = f.family,
            .style = f.style,
            .path = f.path,
            .isMonospace = f.isMonospace,
            .isBold = f.isBold,
            .isItalic = f.isItalic,
            .isEmbedded = f.isEmbedded,
        });
    }
    return result;
}

bool LoadFont(std::string_view slotName, std::string_view nameOrPath, float pixelSize) {
    auto* ui{engine::ActiveUiContext()};
    return ui ? static_cast<bool>(ui->LoadFont(slotName, nameOrPath, pixelSize)) : false;
}

bool LoadFontFamily(std::string_view slotName, std::string_view familyOrPath, float pixelSize) {
    auto* ui{engine::ActiveUiContext()};
    return ui ? static_cast<bool>(ui->LoadFontFamily(slotName, familyOrPath, pixelSize)) : false;
}

bool SetDefaultFont(std::string_view nameOrPath, float pixelSize) {
    auto* ui{engine::ActiveUiContext()};
    return ui ? ui->SetDefaultFont(nameOrPath, pixelSize) : false;
}

} // namespace bgl::gui
