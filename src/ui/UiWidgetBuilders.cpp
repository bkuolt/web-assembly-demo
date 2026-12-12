/**
 * @file UiWidgetBuilders.cpp
 * @brief UiWidget fluent child-widget construction methods (AddPanel, AddSlider, AddToggle, etc.).
 */
#include "ui/UiContext.hpp"
#include "ui/UiTreeHelpers.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace bgl::ui {

using tree_detail::CopyOptionsToStorage;
using tree_detail::Overloaded;

// --- Child Builders ---

UiWidget UiWidget::AddPanel(const PanelDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    PanelData data{};
    data.title = desc.title;
    data.width = desc.width;
    data.height = std::max(0.0f, desc.height);
    data.collapsible = desc.collapsible;
    data.open = desc.open;
    data.frosted = desc.frosted;
    data.showShadow = desc.showShadow;
    data.hoverable = desc.hoverable;
    data.resizable = desc.resizable;
    data.accentBar = desc.accentBar;
    data.standalone = false;
    data.padding = desc.padding;
    data.cornerRadius = desc.cornerRadius;
    data.backgroundColor = desc.backgroundColor;
    data.borderColor = desc.borderColor;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Panel, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddSection(std::string_view label, bool defaultOpen) {
    return AddSection(SectionDesc{.label = std::string{label}, .open = defaultOpen});
}

UiWidget UiWidget::AddSection(const SectionDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    SectionData data{};
    data.label = desc.label;
    data.open = desc.open;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Section, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddContainer(const ContainerDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    ContainerData data{};
    data.horizontal = desc.horizontal;
    data.columns = desc.columns;
    data.spacing = desc.spacing;
    data.padding = desc.padding;
    data.width = desc.width;
    data.height = desc.height;
    data.itemWidth = desc.itemWidth;
    data.align = desc.align;
    data.wrap = desc.wrap;
    data.showBackground = desc.showBackground;
    data.showBorder = desc.showBorder;
    data.hoverable = desc.hoverable;
    data.backgroundColor = desc.backgroundColor;
    data.borderColor = desc.borderColor;
    data.cornerRadius = desc.cornerRadius;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Container, data, id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddGroup(std::string_view label, bool border) {
    return AddGroup(GroupDesc{.label = std::string{label}, .border = border});
}

UiWidget UiWidget::AddGroup(const GroupDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    GroupData data{};
    data.label = desc.label;
    data.border = desc.border;
    data.collapsible = desc.collapsible;
    data.open = desc.open;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Group, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddScrollArea(float maxHeight) {
    return AddScrollArea(ScrollAreaDesc{.maxHeight = maxHeight});
}

UiWidget UiWidget::AddScrollArea(const ScrollAreaDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    ScrollData data{};
    data.maxHeight = std::max(40.0f, desc.maxHeight);
    const UiId child{ctx_->AllocateNode(UiNodeKind::ScrollArea, data, id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddLabel(std::string_view text, const glm::vec4& color) {
    return AddLabel(LabelDesc{.text = std::string{text}, .color = color});
}

UiWidget UiWidget::AddLabel(const LabelDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    LabelData data{};
    data.text = desc.text;
    data.color = desc.color;
    data.style = desc.style;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Label, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddSeparator() {
    if (!IsValid()) {
        return {};
    }
    const UiId child{ctx_->AllocateNode(UiNodeKind::Separator, SeparatorData{}, id_)};
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddButton(const ButtonDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    ButtonData data{};
    data.label = desc.label;
    data.onClick = desc.onClick;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Button, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddButton(std::string_view label, std::function<void()> onClick) {
    return AddButton(ButtonDesc{.label = std::string{label}, .onClick = std::move(onClick)});
}

UiWidget UiWidget::AddCheckbox(const CheckboxDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    CheckboxData data{};
    data.label = desc.label;
    data.bind = desc.bind;
    data.value = desc.bind ? *desc.bind : desc.value;
    data.onChange = desc.onChange;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Checkbox, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddCheckbox(std::string_view label, bool& bind) {
    return AddCheckbox(CheckboxDesc{.label = std::string{label}, .value = bind, .bind = &bind});
}

UiWidget UiWidget::AddToggle(const ToggleDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    ToggleData data{};
    data.label = desc.label;
    data.description = desc.description;
    data.bind = desc.bind;
    data.value = desc.bind ? *desc.bind : desc.value;
    data.anim = data.value ? 1.0f : 0.0f;
    data.onChange = desc.onChange;
    data.style = desc.style;
    data.icon = desc.icon;
    data.onColor = desc.onColor;
    data.offColor = desc.offColor;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Toggle, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddToggle(std::string_view label, bool& bind, std::string_view description) {
    return AddToggle(
        ToggleDesc{.label = std::string{label}, .description = std::string{description}, .value = bind, .bind = &bind});
}

UiWidget UiWidget::AddOption(const OptionDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    OptionData data{};
    data.label = desc.label;
    data.selected = desc.selected;
    data.onSelect = desc.onSelect;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Option, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddOptionGroup(const OptionGroupDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    OptionGroupData data{};
    data.label = desc.label;
    data.options = desc.options;
    data.optionCaches.resize(data.options.size());
    data.bind = desc.bind;
    data.selectedIndex = desc.bind ? *desc.bind : desc.selectedIndex;
    if (!data.options.empty() && data.selectedIndex >= data.options.size()) {
        data.selectedIndex = 0u;
    }
    data.horizontal = desc.horizontal;
    data.allowDeselect = desc.allowDeselect;
    data.multiSelect = desc.multiSelect;
    data.onChange = desc.onChange;
    data.itemRects.resize(data.options.size());
    data.itemHoverMix.assign(data.options.size(), 0.0f);
    if (data.multiSelect) {
        data.multiSelected.assign(data.options.size(), false);
        if (data.selectedIndex < data.multiSelected.size()) {
            data.multiSelected[data.selectedIndex] = true;
        }
    }
    const UiId child{ctx_->AllocateNode(UiNodeKind::OptionGroup, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddSlider(const SliderDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    SliderData data{};
    data.label = desc.label;
    data.minVal = desc.min;
    data.maxVal = (desc.max > desc.min) ? desc.max : (desc.min + 1e-4f);
    data.step = std::max(0.0f, desc.step);
    data.bind = desc.bind;
    float initial{desc.bind ? *desc.bind : desc.value};
    if (!std::isfinite(initial)) {
        initial = data.minVal;
    }
    initial = std::clamp(initial, data.minVal, data.maxVal);
    if (data.step > 0.0f) {
        initial = std::clamp(data.minVal + std::round((initial - data.minVal) / data.step) * data.step, data.minVal,
                             data.maxVal);
    }
    data.value = initial;
    data.defaultValue = desc.defaultValue;
    data.format = desc.format.empty() ? std::string{"{:.2f}"} : desc.format;
    data.onChange = desc.onChange;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Slider, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddDropdown(const DropdownDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    DropdownData data{};
    data.label = desc.label;
    data.options = desc.options;
    data.optionCaches.resize(data.options.size());
    data.bind = desc.bind;
    data.selectedIndex = desc.bind ? *desc.bind : desc.selectedIndex;
    if (!data.options.empty() && data.selectedIndex >= data.options.size()) {
        data.selectedIndex = 0u;
    }
    data.onChange = desc.onChange;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Dropdown, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddColorPicker(const ColorPickerDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    ColorPickerData data{};
    data.label = desc.label;
    data.bind = desc.bind;
    glm::vec3 initial{desc.bind ? *desc.bind : desc.color};
    initial.r = std::isfinite(initial.r) ? std::clamp(initial.r, 0.0f, 1.0f) : 0.0f;
    initial.g = std::isfinite(initial.g) ? std::clamp(initial.g, 0.0f, 1.0f) : 0.0f;
    initial.b = std::isfinite(initial.b) ? std::clamp(initial.b, 0.0f, 1.0f) : 0.0f;
    data.color = initial;
    data.hsv = UiContext::RgbToHsv(initial);
    data.onChange = desc.onChange;
    const UiId child{ctx_->AllocateNode(UiNodeKind::ColorPicker, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddProgress(const ProgressDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    ProgressData data{};
    data.label = desc.label;
    data.fraction = desc.fraction;
    data.visualFraction = (desc.fraction >= 0.0f) ? std::clamp(desc.fraction, 0.0f, 1.0f) : 0.0f;
    data.statusText = desc.statusText;
    data.textMode = desc.textMode;
    data.height = std::max(14.0f, desc.height);
    data.showStripes = desc.showStripes;
    data.smoothAnimation = desc.smoothAnimation;
    data.fillColor = desc.fillColor;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Progress, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
        if (MergeWidgetStyle(n->styleOverride, desc.style)) {
            n->hasStyleOverride = true;
        }
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddSparkline(const SparklineDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    SparklineData data{};
    data.label = desc.label;
    data.values = desc.values;
    data.minVal = desc.minValue;
    data.maxVal = desc.maxValue;
    data.height = std::max(24.0f, desc.height);
    data.lineColor = desc.lineColor;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Sparkline, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddTabs(const TabsDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    TabBarData data{};
    data.activeTab = desc.bind ? *desc.bind : desc.activeTab;
    data.bind = desc.bind;
    data.onChange = desc.onChange;
    const UiId child{ctx_->AllocateNode(UiNodeKind::TabBar, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddTab(std::string_view label) {
    if (!IsValid()) {
        return {};
    }
    TabPageData data{};
    data.label = std::string{label};
    const UiId child{ctx_->AllocateNode(UiNodeKind::TabPage, std::move(data), id_)};
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddTextInput(const TextInputDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    TextInputData data{};
    data.label = desc.label;
    data.placeholder = desc.placeholder;
    data.bind = desc.bind;
    data.maxLength = std::max<size_t>(1u, desc.maxLength);
    data.text = (desc.bind ? *desc.bind : desc.value).substr(0, data.maxLength);
    data.cursorPos = data.text.size();
    data.onChange = desc.onChange;
    data.onSubmit = desc.onSubmit;
    data.searchBox = desc.searchBox;
    const UiId child{ctx_->AllocateNode(UiNodeKind::TextInput, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddSearchBox(std::string_view placeholder, std::string& bind,
                                std::function<void(std::string_view)> onChange) {
    return AddTextInput(TextInputDesc{
        .placeholder = std::string{placeholder},
        .value = bind,
        .bind = &bind,
        .onChange = std::move(onChange),
        .searchBox = true,
    });
}

UiWidget UiWidget::AddVec3Edit(const Vec3EditDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    Vec3EditData d{};
    d.label = desc.label;
    d.value = desc.bind ? *desc.bind : desc.value;
    d.step = std::max(0.0001f, desc.step);
    d.bind = desc.bind;
    d.onChange = desc.onChange;

    const UiId child{ctx_->AllocateNode(UiNodeKind::Vec3Edit, std::move(d), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

UiWidget UiWidget::AddTreeNode(const TreeNodeDesc& desc) {
    if (!IsValid()) {
        return {};
    }
    TreeNodeData d{};
    d.label = desc.label;
    d.expanded = desc.expanded;
    d.selected = desc.selected;
    d.onToggle = desc.onToggle;
    d.onSelect = desc.onSelect;

    const UiId child{ctx_->AllocateNode(UiNodeKind::TreeNode, std::move(d), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->tooltip = desc.tooltip;
        n->enabled = desc.enabled;
        n->visible = desc.visible;
    }
    return ctx_->Wrap(child);
}

void UiContext::ShowContextMenu(float x, float y, std::span<const MenuItemDesc> items) {
    if (items.empty()) {
        CloseContextMenu();
        return;
    }
    contextMenu_.open = true;
    contextMenu_.x = x;
    contextMenu_.y = y;
    contextMenu_.items.assign(items.begin(), items.end());
    contextMenu_.itemCaches.resize(items.size());
    for (auto& c : contextMenu_.itemCaches) {
        c.Invalidate();
    }
    contextMenu_.itemRects.assign(items.size(), UiRect{});
    contextMenu_.hoveredIndex = -1;
    openDropdownId_ = {};
    openColorId_ = {};
    geometryDirty_ = true;
}

void UiContext::CloseContextMenu() noexcept {
    if (contextMenu_.open) {
        contextMenu_.open = false;
        contextMenu_.items.clear();
        contextMenu_.itemCaches.clear();
        contextMenu_.itemRects.clear();
        contextMenu_.hoveredIndex = -1;
        geometryDirty_ = true;
    }
}

void UiContext::SetClipboardCallbacks(std::function<std::string()> getClipboard,
                                      std::function<void(std::string_view)> setClipboard) {
    getClipboard_ = std::move(getClipboard);
    setClipboard_ = std::move(setClipboard);
}

size_t UiContext::PrevUtf8Offset(std::string_view text, size_t pos) noexcept {
    if (pos == 0 || text.empty()) {
        return 0;
    }
    size_t cur{std::min(pos, text.size())};
    --cur;
    while (cur > 0 && (static_cast<unsigned char>(text[cur]) & 0xC0u) == 0x80u) {
        --cur;
    }
    return cur;
}

size_t UiContext::NextUtf8Offset(std::string_view text, size_t pos) noexcept {
    if (pos >= text.size()) {
        return text.size();
    }
    size_t cur{pos + 1};
    while (cur < text.size() && (static_cast<unsigned char>(text[cur]) & 0xC0u) == 0x80u) {
        ++cur;
    }
    return cur;
}

void UiContext::ShowPrompt(std::string_view title, std::string_view message, std::string_view placeholder,
                           std::string_view initialText, std::function<void(std::string_view)> onSubmit) {
    auto dlg{CreateDialog(DialogDesc{
        .title = std::string{title},
        .modal = true,
        .closeable = true,
        .draggable = true,
        .width = 400.0f,
    })};
    if (!message.empty()) {
        dlg.AddLabel(message);
    }
    auto valuePtr{std::make_shared<std::string>(initialText)};
    auto dlgHolder{std::make_shared<UiWidget>(dlg)};
    auto submitFn = [this, valuePtr, dlgHolder, cb = std::move(onSubmit)](std::string_view) mutable {
        auto cbCopy{std::move(cb)};
        std::string valCopy{std::move(*valuePtr)};
        CloseDialog(*dlgHolder);
        if (cbCopy) {
            cbCopy(valCopy);
        }
    };
    auto input{dlg.AddTextInput(TextInputDesc{
        .placeholder = std::string{placeholder},
        .value = *valuePtr,
        .bind = nullptr,
        .onChange = [valuePtr](std::string_view s) { *valuePtr = std::string{s}; },
        .onSubmit = submitFn,
    })};
    auto row{dlg.AddContainer({.horizontal = true, .columns = 2, .spacing = 8.0f})};
    row.AddButton("Cancel", [this, dlgHolder]() mutable { CloseDialog(*dlgHolder); });
    row.AddButton("OK", [submitFn, valuePtr]() mutable { submitFn(*valuePtr); });
    input.Focus();
}

} // namespace bgl::ui
