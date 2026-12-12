/**
 * @file GuiWidgets.cpp
 * @brief Public bgl::gui::Widget handle property and child-builder methods.
 */
#include "bgl/Gui.hpp"
#include "engine/GuiAccess.hpp"
#include <array>
#include <utility>

namespace bgl::gui {

using namespace conv_detail;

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
    detail::GuiAccess::WithWidget(*this, [](auto& w) { w.ClearChildren(); });
}

void Widget::SetVisible(bool visible) {
    detail::GuiAccess::WithWidget(*this, [visible](auto& w) { w.SetVisible(visible); });
}

bool Widget::IsVisible() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.IsVisible(); });
}

void Widget::SetEnabled(bool enabled) {
    detail::GuiAccess::WithWidget(*this, [enabled](auto& w) { w.SetEnabled(enabled); });
}

bool Widget::IsEnabled() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.IsEnabled(); });
}

void Widget::SetText(std::string_view text) {
    detail::GuiAccess::WithWidget(*this, [text](auto& w) { w.SetText(text); });
}

void Widget::SetDescription(std::string_view description) {
    detail::GuiAccess::WithWidget(*this, [description](auto& w) { w.SetDescription(description); });
}

void Widget::SetColor(const glm::vec4& color) {
    detail::GuiAccess::WithWidget(*this, [&color](auto& w) { w.SetColor(color); });
}

void Widget::SetPosition(float x, float y) {
    detail::GuiAccess::WithWidget(*this, [x, y](auto& w) { w.SetPosition(x, y); });
}

void Widget::SetSize(float width, float height) {
    detail::GuiAccess::WithWidget(*this, [width, height](auto& w) { w.SetSize(width, height); });
}

void Widget::SetTooltip(std::string_view text) {
    detail::GuiAccess::WithWidget(*this, [text](auto& w) { w.SetTooltip(text); });
}

void Widget::SetFont(std::string_view slotName) {
    detail::GuiAccess::WithWidget(*this, [slotName](auto& w) { w.SetFont(slotName); });
}

void Widget::SetHoverEnabled(bool enabled) {
    detail::GuiAccess::WithWidget(*this, [enabled](auto& w) { w.SetHoverEnabled(enabled); });
}

bool Widget::IsHovered() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.IsHovered(); });
}

void Widget::SetStyle(const WidgetStyle& patch) {
    detail::GuiAccess::WithWidget(*this, [&patch](auto& w) { w.SetStyle(ToInternalWidgetStyle(patch)); });
}

void Widget::ResetStyle() {
    detail::GuiAccess::WithWidget(*this, [](auto& w) { w.ResetStyle(); });
}

void Widget::SetRange(float min, float max, float step) {
    detail::GuiAccess::WithWidget(*this, [min, max, step](auto& w) { w.SetRange(min, max, step); });
}

void Widget::SetFormat(std::string_view format) {
    detail::GuiAccess::WithWidget(*this, [format](auto& w) { w.SetFormat(format); });
}

void Widget::SetOnClick(std::function<void()> onClick) {
    detail::GuiAccess::WithWidget(*this, [&onClick](auto& w) { w.SetOnClick(std::move(onClick)); });
}

void Widget::SetScrollRatio(float ratio) {
    detail::GuiAccess::WithWidget(*this, [ratio](auto& w) { w.SetScrollRatio(ratio); });
}

void Widget::ScrollToTop() {
    detail::GuiAccess::WithWidget(*this, [](auto& w) { w.ScrollToTop(); });
}

void Widget::ScrollToBottom() {
    detail::GuiAccess::WithWidget(*this, [](auto& w) { w.ScrollToBottom(); });
}

void Widget::SetColumns(uint32_t columns) {
    detail::GuiAccess::WithWidget(*this, [columns](auto& w) { w.SetColumns(columns); });
}

void Widget::SetSpacing(float spacing) {
    detail::GuiAccess::WithWidget(*this, [spacing](auto& w) { w.SetSpacing(spacing); });
}

void Widget::SetOpen(bool open) {
    detail::GuiAccess::WithWidget(*this, [open](auto& w) { w.SetOpen(open); });
}

void Widget::SetCollapsible(bool collapsible) {
    detail::GuiAccess::WithWidget(*this, [collapsible](auto& w) { w.SetCollapsible(collapsible); });
}

void Widget::SetTag(std::string_view tag) {
    detail::GuiAccess::WithWidget(*this, [tag](auto& w) { w.SetTag(tag); });
}

Widget Widget::FindByTag(std::string_view tag) const {
    const auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.FindByTag(tag)) : Widget{};
}

void Widget::Focus() {
    detail::GuiAccess::WithWidget(*this, [](auto& w) { w.Focus(); });
}

bool Widget::IsFocused() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.IsFocused(); });
}

void Widget::SetSyncCallback(std::function<void()> callback) {
    detail::GuiAccess::WithWidget(*this, [&callback](auto& w) { w.SetSyncCallback(std::move(callback)); });
}

void Widget::SetVec3(const glm::vec3& value) {
    detail::GuiAccess::WithWidget(*this, [&value](auto& w) { w.SetVec3(value); });
}

glm::vec3 Widget::GetVec3() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, glm::vec3{0.0f}, [](const auto& w) { return w.GetVec3(); });
}

void Widget::SetSelected(bool selected) {
    detail::GuiAccess::WithWidget(*this, [selected](auto& w) { w.SetSelected(selected); });
}

bool Widget::IsSelected() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.IsSelected(); });
}

void Widget::SetExpanded(bool expanded) {
    detail::GuiAccess::WithWidget(*this, [expanded](auto& w) { w.SetExpanded(expanded); });
}

bool Widget::IsExpanded() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.IsExpanded(); });
}

void Widget::SetBool(bool value) {
    detail::GuiAccess::WithWidget(*this, [value](auto& w) { w.SetBool(value); });
}

bool Widget::GetBool() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, false, [](const auto& w) { return w.GetBool(); });
}

void Widget::SetFloat(float value) {
    detail::GuiAccess::WithWidget(*this, [value](auto& w) { w.SetFloat(value); });
}

float Widget::GetFloat() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, 0.0f, [](const auto& w) { return w.GetFloat(); });
}

void Widget::SetSelectedIndex(size_t index) {
    detail::GuiAccess::WithWidget(*this, [index](auto& w) { w.SetSelectedIndex(index); });
}

size_t Widget::GetSelectedIndex() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, size_t{0}, [](const auto& w) { return w.GetSelectedIndex(); });
}

void Widget::SetColor3(const glm::vec3& rgb) {
    detail::GuiAccess::WithWidget(*this, [&rgb](auto& w) { w.SetColor3(rgb); });
}

glm::vec3 Widget::GetColor3() const noexcept {
    return detail::GuiAccess::QueryWidget(*this, glm::vec3{0.0f}, [](const auto& w) { return w.GetColor3(); });
}

void Widget::SetOptions(std::span<const std::string_view> options) {
    detail::GuiAccess::WithWidget(*this, [options](auto& w) { w.SetOptions(options); });
}

void Widget::SetOptions(std::span<const char* const> options) {
    detail::GuiAccess::WithWidget(*this, [options](auto& w) { w.SetOptions(options); });
}

void Widget::SetValues(std::span<const float> values) {
    detail::GuiAccess::WithWidget(*this, [values](auto& w) { w.SetValues(values); });
}

void Widget::SetProgress(float fraction, std::string_view statusText) {
    detail::GuiAccess::WithWidget(*this, [fraction, statusText](auto& w) { w.SetProgress(fraction, statusText); });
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
                                                        .align = ToInternalCrossAlign(desc.align),
                                                        .wrap = desc.wrap,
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

Widget Widget::AddGroup(const GroupDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddGroup(ui::GroupDesc{
                                                            .label = desc.label,
                                                            .border = desc.border,
                                                            .collapsible = desc.collapsible,
                                                            .open = desc.open,
                                                            .visible = desc.visible,
                                                        }))
             : Widget{};
}

Widget Widget::AddScrollArea(float maxHeight) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddScrollArea(maxHeight)) : Widget{};
}

Widget Widget::AddLabel(std::string_view text, const glm::vec4& color) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddLabel(text, color)) : Widget{};
}

Widget Widget::AddLabel(const LabelDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    ui::TextStyle style{};
    switch (desc.style.align) {
    case TextAlign::Left:
        style.align = ui::TextAlign::Left;
        break;
    case TextAlign::Center:
        style.align = ui::TextAlign::Center;
        break;
    case TextAlign::Right:
        style.align = ui::TextAlign::Right;
        break;
    }
    style.wordWrap = desc.style.wordWrap;
    style.maxLines = desc.style.maxLines;
    style.lineHeightScale = desc.style.lineHeightScale;
    style.letterSpacing = desc.style.letterSpacing;
    style.richText = desc.style.richText;
    style.outlineColor = desc.style.outlineColor;
    style.outlineWidth = desc.style.outlineWidth;
    return detail::GuiAccess::MakeFromParent(
        *this,
        w.AddLabel(ui::LabelDesc{.text = desc.text, .color = desc.color, .style = style, .visible = desc.visible}));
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
                                                        .style = ToInternalToggleStyle(desc.style),
                                                        .icon = ToInternalIcon(desc.icon),
                                                        .onColor = desc.onColor,
                                                        .offColor = desc.offColor,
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
                                                        .allowDeselect = desc.allowDeselect,
                                                        .multiSelect = desc.multiSelect,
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
                                                        .defaultValue = desc.defaultValue,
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
                                                        .label = desc.label,
                                                        .textMode = static_cast<ui::ProgressTextMode>(desc.textMode),
                                                        .height = desc.height,
                                                        .showStripes = desc.showStripes,
                                                        .smoothAnimation = desc.smoothAnimation,
                                                        .fillColor = desc.fillColor,
                                                        .style = ToInternalWidgetStyle(desc.style),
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

Widget Widget::AddTabs(const TabsDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddTabs(ui::TabsDesc{
                                                        .activeTab = desc.activeTab,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddTab(std::string_view label) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddTab(label)) : Widget{};
}

Widget Widget::AddTextInput(const TextInputDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddTextInput(ui::TextInputDesc{
                                                        .label = desc.label,
                                                        .placeholder = desc.placeholder,
                                                        .value = desc.value,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .onSubmit = desc.onSubmit,
                                                        .searchBox = desc.searchBox,
                                                        .maxLength = desc.maxLength,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddSearchBox(std::string_view placeholder, std::string& bind,
                            std::function<void(std::string_view)> onChange) {
    auto w{detail::GuiAccess::Resolve(*this)};
    return w ? detail::GuiAccess::MakeFromParent(*this, w.AddSearchBox(placeholder, bind, std::move(onChange)))
             : Widget{};
}

Widget Widget::AddVec3Edit(const Vec3EditDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddVec3Edit(ui::Vec3EditDesc{
                                                        .label = desc.label,
                                                        .value = desc.value,
                                                        .step = desc.step,
                                                        .bind = desc.bind,
                                                        .onChange = desc.onChange,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

Widget Widget::AddTreeNode(const TreeNodeDesc& desc) {
    auto w{detail::GuiAccess::Resolve(*this)};
    if (!w) {
        return {};
    }
    return detail::GuiAccess::MakeFromParent(*this, w.AddTreeNode(ui::TreeNodeDesc{
                                                        .label = desc.label,
                                                        .expanded = desc.expanded,
                                                        .selected = desc.selected,
                                                        .onToggle = desc.onToggle,
                                                        .onSelect = desc.onSelect,
                                                        .tooltip = desc.tooltip,
                                                        .enabled = desc.enabled,
                                                        .visible = desc.visible,
                                                    }));
}

} // namespace bgl::gui
