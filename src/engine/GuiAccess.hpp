/**
 * @file GuiAccess.hpp
 * @brief Internal bridge and enum/descriptor conversion helpers for bgl::gui.
 */
#ifndef BGL_ENGINE_GUI_ACCESS_HPP
#define BGL_ENGINE_GUI_ACCESS_HPP

#include "bgl/Gui.hpp"
#include "engine/GuiInternal.hpp"
#include "ui/UiContext.hpp"
#include <memory>
#include <utility>

namespace bgl::gui {

namespace detail {

struct GuiAccess {
    static Widget Make(const std::shared_ptr<GuiAnchor>& anchor, const ui::UiWidget& w) noexcept {
        if (!anchor || !w.IsValid()) {
            return {};
        }
        return Widget{anchor, w.Id().Pack()};
    }

    static ui::UiWidget Resolve(const Widget& w) noexcept {
        if (auto locked{w.anchor_.lock()}; locked && locked->ui) {
            return locked->ui->GetWidget(ui::UiId::Unpack(w.id_));
        }
        return {};
    }

    static Widget MakeFromParent(const Widget& parent, const ui::UiWidget& child) noexcept {
        return Make(parent.anchor_.lock(), child);
    }

    static bool Equal(const Widget& a, const Widget& b) noexcept {
        return a.id_ == b.id_ && !a.anchor_.owner_before(b.anchor_) && !b.anchor_.owner_before(a.anchor_);
    }

    template <typename Fn>
    static void WithWidget(const Widget& self, Fn&& fn) {
        if (auto w{Resolve(self)}) {
            fn(w);
        }
    }

    template <typename T, typename Fn>
    static T QueryWidget(const Widget& self, T fallback, Fn&& fn) noexcept {
        if (const auto w{Resolve(self)}) {
            return fn(w);
        }
        return fallback;
    }
};

} // namespace detail

namespace conv_detail {

[[nodiscard]] inline ui::MessageBoxType ToInternalType(MessageType type) noexcept {
    switch (type) {
    case MessageType::Info:
        return ui::MessageBoxType::Info;
    case MessageType::Warning:
        return ui::MessageBoxType::Warning;
    case MessageType::Error:
        return ui::MessageBoxType::Error;
    case MessageType::Confirm:
        return ui::MessageBoxType::Confirm;
    }
    return ui::MessageBoxType::Info;
}

[[nodiscard]] inline ui::Anchor ToInternalAnchor(Anchor anchor) noexcept {
    switch (anchor) {
    case Anchor::Custom:
        return ui::Anchor::Custom;
    case Anchor::TopLeft:
        return ui::Anchor::TopLeft;
    case Anchor::TopRight:
        return ui::Anchor::TopRight;
    case Anchor::BottomLeft:
        return ui::Anchor::BottomLeft;
    case Anchor::BottomRight:
        return ui::Anchor::BottomRight;
    case Anchor::Center:
        return ui::Anchor::Center;
    }
    return ui::Anchor::Custom;
}

[[nodiscard]] inline ui::PanelDesc ToInternalPanel(const PanelDesc& d) {
    return ui::PanelDesc{
        .title = d.title,
        .x = d.x,
        .y = d.y,
        .width = d.width,
        .height = d.height,
        .anchor = ToInternalAnchor(d.anchor),
        .collapsible = d.collapsible,
        .open = d.open,
        .frosted = d.frosted,
        .showShadow = d.showShadow,
        .hoverable = d.hoverable,
        .resizable = d.resizable,
        .accentBar = d.accentBar,
        .visible = d.visible,
    };
}

[[nodiscard]] inline ui::TextAlign ToInternalAlign(TextAlign align) noexcept {
    switch (align) {
    case TextAlign::Left:
        return ui::TextAlign::Left;
    case TextAlign::Center:
        return ui::TextAlign::Center;
    case TextAlign::Right:
        return ui::TextAlign::Right;
    }
    return ui::TextAlign::Left;
}

[[nodiscard]] inline ui::Align ToInternalCrossAlign(Align align) noexcept {
    switch (align) {
    case Align::Start:
        return ui::Align::Start;
    case Align::Center:
        return ui::Align::Center;
    case Align::End:
        return ui::Align::End;
    case Align::Stretch:
        return ui::Align::Stretch;
    }
    return ui::Align::Start;
}

[[nodiscard]] inline ui::ToggleStyle ToInternalToggleStyle(ToggleStyle s) noexcept {
    switch (s) {
    case ToggleStyle::PillSwitch:
        return ui::ToggleStyle::PillSwitch;
    case ToggleStyle::CheckBox:
        return ui::ToggleStyle::CheckBox;
    case ToggleStyle::CardToggle:
        return ui::ToggleStyle::CardToggle;
    case ToggleStyle::ButtonToggle:
        return ui::ToggleStyle::ButtonToggle;
    }
    return ui::ToggleStyle::PillSwitch;
}

[[nodiscard]] inline ui::UiIcon ToInternalIcon(Icon icon) noexcept {
    switch (icon) {
    case Icon::None:
        return ui::UiIcon::None;
    case Icon::Check:
        return ui::UiIcon::Check;
    case Icon::ChevronRight:
        return ui::UiIcon::ChevronRight;
    case Icon::ChevronDown:
        return ui::UiIcon::ChevronDown;
    case Icon::Info:
        return ui::UiIcon::Info;
    case Icon::Warning:
        return ui::UiIcon::Warning;
    case Icon::Error:
        return ui::UiIcon::Error;
    case Icon::Confirm:
        return ui::UiIcon::Confirm;
    case Icon::Search:
        return ui::UiIcon::Search;
    case Icon::Close:
        return ui::UiIcon::Close;
    case Icon::Folder:
        return ui::UiIcon::Folder;
    case Icon::Cube:
        return ui::UiIcon::Cube;
    }
    return ui::UiIcon::None;
}

[[nodiscard]] inline ui::WidgetStyle ToInternalWidgetStyle(const WidgetStyle& s) noexcept {
    ui::WidgetStyle out{};
    out.backgroundColor = s.backgroundColor;
    out.hoverColor = s.hoverColor;
    out.activeColor = s.activeColor;
    out.borderColor = s.borderColor;
    out.textColor = s.textColor;
    out.accentColor = s.accentColor;
    out.borderWidth = s.borderWidth;
    out.cornerRadius = s.cornerRadius;
    out.padding = s.padding;
    out.fontSizeScale = s.fontSizeScale;
    out.opacity = s.opacity;
    if (s.textAlign.has_value()) {
        out.textAlign = ToInternalAlign(*s.textAlign);
    }
    out.frosted = s.frosted;
    out.hoverEffects = s.hoverEffects;
    out.minWidth = s.minWidth;
    out.minHeight = s.minHeight;
    return out;
}

} // namespace conv_detail

} // namespace bgl::gui

#endif // BGL_ENGINE_GUI_ACCESS_HPP
