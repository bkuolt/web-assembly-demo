/**
 * @file Gui.cpp
 * @brief Implementation of the public retained-mode `bgl::gui` facade backed by `bgl::ui::UiContext` and `FontLibrary`.
 */
#include "bgl/Gui.hpp"
#include "engine/GuiInternal.hpp"
#include "text/FontLibrary.hpp"
#include "ui/UiContext.hpp"
#include <array>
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
};

} // namespace detail

namespace {

[[nodiscard]] ui::MessageBoxType ToInternalType(MessageType type) noexcept {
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

[[nodiscard]] ui::Anchor ToInternalAnchor(Anchor anchor) noexcept {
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

[[nodiscard]] ui::PanelDesc ToInternalPanel(const PanelDesc& d) {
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
        .visible = d.visible,
    };
}

} // namespace

// --- Widget Handle ---

bool Widget::IsValid() const noexcept {
    return detail::GuiAccess::Resolve(*this).IsValid();
}

bool Widget::operator==(const Widget& other) const noexcept {
    return detail::GuiAccess::Equal(*this, other);
}

void Widget::Remove() {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.Remove();
    }
    anchor_.reset();
    id_ = 0;
}

void Widget::ClearChildren() {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.ClearChildren();
    }
}

void Widget::SetVisible(bool visible) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetVisible(visible);
    }
}

bool Widget::IsVisible() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.IsVisible() : false;
}

void Widget::SetEnabled(bool enabled) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetEnabled(enabled);
    }
}

bool Widget::IsEnabled() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.IsEnabled() : false;
}

void Widget::SetText(std::string_view text) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetText(text);
    }
}

void Widget::SetDescription(std::string_view description) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetDescription(description);
    }
}

void Widget::SetColor(const glm::vec4& color) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetColor(color);
    }
}

void Widget::SetPosition(float x, float y) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetPosition(x, y);
    }
}

void Widget::SetSize(float width, float height) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetSize(width, height);
    }
}

void Widget::SetTooltip(std::string_view text) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetTooltip(text);
    }
}

void Widget::SetFont(std::string_view slotName) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetFont(slotName);
    }
}

void Widget::SetHoverEnabled(bool enabled) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetHoverEnabled(enabled);
    }
}

bool Widget::IsHovered() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.IsHovered() : false;
}

void Widget::SetBool(bool value) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetBool(value);
    }
}

bool Widget::GetBool() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.GetBool() : false;
}

void Widget::SetFloat(float value) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetFloat(value);
    }
}

float Widget::GetFloat() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.GetFloat() : 0.0f;
}

void Widget::SetSelectedIndex(size_t index) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetSelectedIndex(index);
    }
}

size_t Widget::GetSelectedIndex() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.GetSelectedIndex() : 0u;
}

void Widget::SetColor3(const glm::vec3& rgb) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetColor3(rgb);
    }
}

glm::vec3 Widget::GetColor3() const noexcept {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? w.GetColor3() : glm::vec3{0.0f};
}

void Widget::SetOptions(std::span<const std::string_view> options) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetOptions(options);
    }
}

void Widget::SetOptions(std::span<const char* const> options) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetOptions(options);
    }
}

void Widget::SetValues(std::span<const float> values) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetValues(values);
    }
}

void Widget::SetProgress(float fraction, std::string_view statusText) {
    if (auto w{detail::GuiAccess::Resolve(*this)}) {
        w.SetProgress(fraction, statusText);
    }
}

// --- Child Builders ---

Widget Widget::AddPanel(const PanelDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddPanel(ToInternalPanel(desc))) : Widget{};
}

Widget Widget::AddSection(std::string_view label, bool defaultOpen) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddSection(label, defaultOpen)) : Widget{};
}

Widget Widget::AddContainer(const ContainerDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddContainer(ui::ContainerDesc{
                                                        .horizontal = desc.horizontal,
                                                        .columns = desc.columns,
                                                        .spacing = desc.spacing,
                                                        .padding = desc.padding,
                                                        .itemWidth = desc.itemWidth,
                                                        .showBackground = desc.showBackground,
                                                        .showBorder = desc.showBorder,
                                                        .hoverable = desc.hoverable,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddGroup(std::string_view label, bool border) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddGroup(label, border)) : Widget{};
}

Widget Widget::AddScrollArea(float maxHeight) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddScrollArea(maxHeight)) : Widget{};
}

Widget Widget::AddLabel(std::string_view text, const glm::vec4& color) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddLabel(text, color)) : Widget{};
}

Widget Widget::AddSeparator() {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddSeparator()) : Widget{};
}

Widget Widget::AddButton(const ButtonDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddButton(ui::ButtonDesc{
                                                        .label = desc.label,
                                                        .onClick = desc.onClick,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddButton(std::string_view label, std::function<void()> onClick) {
    return AddButton(ButtonDesc{.label = std::string{label}, .onClick = std::move(onClick)});
}

Widget Widget::AddCheckbox(const CheckboxDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddCheckbox(ui::CheckboxDesc{
                                                        .label = desc.label,
                                                        .value = desc.value,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddCheckbox(std::string_view label, bool& bind) {
    return AddCheckbox(CheckboxDesc{.label = std::string{label}, .value = bind, .bind = &bind});
}

Widget Widget::AddToggle(const ToggleDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddToggle(ui::ToggleDesc{
                                                        .label = desc.label,
                                                        .description = desc.description,
                                                        .value = desc.value,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddToggle(std::string_view label, bool& bind, std::string_view description) {
    return AddToggle(
        ToggleDesc{.label = std::string{label}, .description = std::string{description}, .value = bind, .bind = &bind});
}

Widget Widget::AddOption(const OptionDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddOption(ui::OptionDesc{
                                                        .label = desc.label,
                                                        .selected = desc.selected,
                                                        .onSelect = desc.onSelect,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddOptionGroup(const OptionGroupDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddOptionGroup(ui::OptionGroupDesc{
                                                        .label = desc.label,
                                                        .options = desc.options,
                                                        .selectedIndex = desc.selectedIndex,
                                                        .bind = desc.bind,
                                                        .horizontal = desc.horizontal,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddSlider(const SliderDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddSlider(ui::SliderDesc{
                                                        .label = desc.label,
                                                        .min = desc.min,
                                                        .max = desc.max,
                                                        .step = desc.step,
                                                        .value = desc.value,
                                                        .bind = desc.bind,
                                                        .format = desc.format,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddDropdown(const DropdownDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddDropdown(ui::DropdownDesc{
                                                        .label = desc.label,
                                                        .options = desc.options,
                                                        .selectedIndex = desc.selectedIndex,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddColorPicker(const ColorPickerDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddColorPicker(ui::ColorPickerDesc{
                                                        .label = desc.label,
                                                        .color = desc.color,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddProgress(const ProgressDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddProgress(ui::ProgressDesc{
                                                        .fraction = desc.fraction,
                                                        .statusText = desc.statusText,
                                                        .height = desc.height,
                                                        .fillColor = desc.fillColor,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddSparkline(const SparklineDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddSparkline(ui::SparklineDesc{
                                                        .label = desc.label,
                                                        .values = desc.values,
                                                        .minValue = desc.minValue,
                                                        .maxValue = desc.maxValue,
                                                        .height = desc.height,
                                                        .lineColor = desc.lineColor,
                                                        .visible = desc.visible,
                                                    }));
}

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

void ShowLoadingScreen(std::string_view title, float fraction, std::string_view statusText, bool isError) {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->ShowLoadingScreen(title, fraction, statusText, isError);
    }
}

void HideLoadingScreen() {
    if (auto* ui{engine::ActiveUiContext()}) {
        ui->HideLoadingScreen();
    }
}

std::vector<FontInfo> DiscoverFonts() {
    const auto found{text::FontLibrary::Discover()};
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

bool SetDefaultFont(std::string_view nameOrPath, float pixelSize) {
    auto* ui{engine::ActiveUiContext()};
    return ui ? ui->SetDefaultFont(nameOrPath, pixelSize) : false;
}

} // namespace bgl::gui
