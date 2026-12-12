/**
 * @file UiInputPointer.cpp
 * @brief Modal, context-menu, dropdown/color popup, and per-node pointer hit/drag interaction handlers.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace bgl::ui {

bool UiContext::ProcessModalInput(const UiInputState& input) {
    if (modalQueue_.empty()) {
        return true;
    }
    QueuedMessageBox& modal{modalQueue_.front()};
    const ModalLayout layout{ComputeModalLayout(modal)};
    const size_t btnCount{layout.buttonRects.size()};
    if (modal.buttonHoverMix.size() != btnCount) {
        modal.buttonHoverMix.assign(btnCount, 0.0f);
    }

    modal.hoveredButton = -1;
    for (size_t i{0}; i < btnCount; ++i) {
        if (layout.buttonRects[i].Contains(input.mouseX, input.mouseY)) {
            modal.hoveredButton = static_cast<int>(i);
            break;
        }
    }

    if (input.mousePressed && modal.hoveredButton >= 0) {
        activeModalPressedBtn_ = modal.hoveredButton;
        geometryDirty_ = true;
    }

    if (input.mouseReleased && !modal.details.empty() &&
        layout.detailsToggleRect.Contains(input.mouseX, input.mouseY)) {
        modal.detailsOpen = !modal.detailsOpen;
        geometryDirty_ = true;
        return true;
    }
    if (modal.detailsOpen && !layout.detailsLines.empty() &&
        layout.detailsBoxRect.Contains(input.mouseX, input.mouseY) && std::abs(input.wheelDelta) > 1e-4f) {
        const float maxOff{static_cast<float>(layout.detailsLines.size() > 4u ? layout.detailsLines.size() - 4u : 0u)};
        modal.detailsScrollOffset = std::clamp(modal.detailsScrollOffset - input.wheelDelta, 0.0f, maxOff);
        geometryDirty_ = true;
        return true;
    }
    if (input.mouseReleased && !modal.dontAskAgainLabel.empty() &&
        layout.dontAskRect.Contains(input.mouseX, input.mouseY)) {
        modal.dontAskAgainChecked = !modal.dontAskAgainChecked;
        if (modal.dontAskAgainBind) {
            *modal.dontAskAgainBind = modal.dontAskAgainChecked;
        }
        geometryDirty_ = true;
        return true;
    }

    int clicked{-1};
    bool dismissedNoCallback{false};
    if (input.mouseReleased && modal.hoveredButton >= 0) {
        clicked = modal.hoveredButton;
    } else if (input.enterPressed && btnCount > 0u) {
        clicked = std::clamp(modal.defaultButtonIndex, 0, static_cast<int>(btnCount) - 1);
    } else if (input.escapePressed) {
        if (modal.cancelButtonIndex >= 0 && modal.cancelButtonIndex < static_cast<int>(btnCount)) {
            clicked = modal.cancelButtonIndex;
        } else if (btnCount == 1u) {
            clicked = 0;
        } else {
            dismissedNoCallback = true;
        }
    }

    if (clicked >= 0 || dismissedNoCallback) {
        auto cb{std::move(modal.callback)};
        modalQueue_.erase(modalQueue_.begin());
        activeModalPressedBtn_ = -1;
        geometryDirty_ = true;
        if (clicked >= 0 && cb) {
            cb(clicked);
        }
    }
    return true;
}

bool UiContext::ProcessContextMenuInput(const UiInputState& input) {
    if (!contextMenu_.open) {
        return false;
    }
    constexpr float kMenuW{196.0f};
    constexpr float kPad{4.0f};
    constexpr float kSepH{9.0f};
    const float itemH{std::max(22.0f, style_.rowHeight)};
    float totalH{kPad * 2.0f};
    for (const auto& item : contextMenu_.items) {
        totalH += item.separator ? kSepH : itemH;
    }
    const float vpW{static_cast<float>(viewportWidth_)};
    const float vpH{static_cast<float>(viewportHeight_)};
    const float px{std::clamp(contextMenu_.x, 4.0f, std::max(4.0f, vpW - kMenuW - 4.0f))};
    const float py{std::clamp(contextMenu_.y, 4.0f, std::max(4.0f, vpH - totalH - 4.0f))};
    contextMenu_.popupRect = UiRect{px, py, kMenuW, totalH};
    contextMenu_.itemRects.resize(contextMenu_.items.size());
    float curY{py + kPad};
    int nextHovered{-1};
    for (size_t i{0}; i < contextMenu_.items.size(); ++i) {
        const float h{contextMenu_.items[i].separator ? kSepH : itemH};
        const UiRect r{px + kPad, curY, kMenuW - kPad * 2.0f, h};
        contextMenu_.itemRects[i] = r;
        if (!contextMenu_.items[i].separator && contextMenu_.items[i].enabled &&
            r.Contains(input.mouseX, input.mouseY)) {
            nextHovered = static_cast<int>(i);
        }
        curY += h;
    }
    if (nextHovered != contextMenu_.hoveredIndex) {
        contextMenu_.hoveredIndex = nextHovered;
        geometryDirty_ = true;
    }
    if (nextHovered >= 0) {
        desiredCursor_ = UiCursor::Hand;
    }
    if (input.escapePressed) {
        CloseContextMenu();
        return true;
    }
    const bool inside{contextMenu_.popupRect.Contains(input.mouseX, input.mouseY)};
    if (input.mousePressed || input.rightMousePressed) {
        if (!inside) {
            CloseContextMenu();
            return false;
        }
        if (input.mousePressed && nextHovered >= 0) {
            auto cb{contextMenu_.items[static_cast<size_t>(nextHovered)].onClick};
            CloseContextMenu();
            if (cb) {
                cb();
            }
        }
        return true;
    }
    return inside;
}

bool UiContext::ProcessDropdownPopupInput(const UiInputState& input) {
    UiNode* ddNode{GetNode(openDropdownId_)};
    if (!ddNode || ddNode->kind != UiNodeKind::Dropdown || !ddNode->visible || !ddNode->effectiveEnabled) {
        openDropdownId_ = {};
        activeDropdownScrollId_ = {};
        geometryDirty_ = true;
        return false;
    }

    auto& dd{std::get<DropdownData>(ddNode->payload)};
    if (input.escapePressed) {
        openDropdownId_ = {};
        activeDropdownScrollId_ = {};
        geometryDirty_ = true;
        return true;
    }

    const UiRect popupRect{ComputeDropdownPopupRect(*ddNode, dd)};
    const float itemH{std::max(16.0f, style_.rowHeight)};
    const float rawPopupH{itemH * static_cast<float>(dd.options.size())};
    const float maxScroll{std::max(0.0f, rawPopupH - popupRect.h)};
    const bool scrollable{rawPopupH > popupRect.h + 0.5f};

    if (scrollable && popupRect.Contains(input.mouseX, input.mouseY) && std::abs(input.wheelDelta) > 1e-4f) {
        dd.scrollOffset = std::clamp(dd.scrollOffset - input.wheelDelta * (itemH * 2.2f), 0.0f, maxScroll);
        geometryDirty_ = true;
    }

    const UiRect scrollTrackRect{popupRect.x + popupRect.w - 10.0f, popupRect.y + 3.0f, 8.0f,
                                 std::max(12.0f, popupRect.h - 6.0f)};
    if (scrollable && input.mousePressed && scrollTrackRect.Contains(input.mouseX, input.mouseY)) {
        activeDropdownScrollId_ = openDropdownId_;
    }

    bool interactedScrollbar{false};
    if (activeDropdownScrollId_ == openDropdownId_) {
        interactedScrollbar = true;
        if (input.mouseDown || input.mouseReleased) {
            const float frac{std::clamp((input.mouseY - scrollTrackRect.y) / scrollTrackRect.h, 0.0f, 1.0f)};
            dd.scrollOffset = std::clamp(frac * maxScroll, 0.0f, maxScroll);
            geometryDirty_ = true;
        }
        if (!input.mouseDown || input.mouseReleased) {
            activeDropdownScrollId_ = {};
        }
    }

    if (input.mouseReleased && !interactedScrollbar) {
        const UiRect itemsHit{popupRect.x, popupRect.y, scrollable ? (popupRect.w - 10.0f) : popupRect.w, popupRect.h};
        if (itemsHit.Contains(input.mouseX, input.mouseY)) {
            const int idx{static_cast<int>((input.mouseY - popupRect.y + dd.scrollOffset) / itemH)};
            if (idx >= 0 && static_cast<size_t>(idx) < dd.options.size()) {
                if (dd.selectedIndex != static_cast<size_t>(idx)) {
                    dd.selectedIndex = static_cast<size_t>(idx);
                    if (dd.bind) {
                        *dd.bind = dd.selectedIndex;
                    }
                    dd.currentCache.Invalidate();
                    MarkDirty(openDropdownId_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                    if (dd.onChange) {
                        dd.onChange(dd.selectedIndex);
                    }
                }
            }
            openDropdownId_ = {};
            geometryDirty_ = true;
            return true;
        }
        if (dd.anchorRect.Contains(input.mouseX, input.mouseY)) {
            openDropdownId_ = {};
            geometryDirty_ = true;
            return true;
        }
        openDropdownId_ = {};
        geometryDirty_ = true;
        return true;
    }

    // Hover inside popup updates geometry when moving across items
    if (popupRect.Contains(input.mouseX, input.mouseY)) {
        geometryDirty_ = true;
        return true;
    }
    return false;
}

bool UiContext::ProcessColorPopupInput(const UiInputState& input) {
    UiNode* cpNode{GetNode(openColorId_)};
    if (!cpNode || cpNode->kind != UiNodeKind::ColorPicker || !cpNode->visible || !cpNode->effectiveEnabled) {
        openColorId_ = {};
        activeColorSvId_ = {};
        activeColorHueId_ = {};
        geometryDirty_ = true;
        return false;
    }

    auto& cp{std::get<ColorPickerData>(cpNode->payload)};
    if (input.escapePressed) {
        openColorId_ = {};
        activeColorSvId_ = {};
        activeColorHueId_ = {};
        geometryDirty_ = true;
        return true;
    }

    const UiRect popupRect{ComputeColorPopupRect(cp)};
    constexpr float kPad{8.0f};
    constexpr float kSvSize{132.0f};
    constexpr float kHueW{18.0f};
    const UiRect svRect{popupRect.x + kPad, popupRect.y + kPad, kSvSize, kSvSize};
    const UiRect hueRect{popupRect.x + kPad * 2.0f + kSvSize, popupRect.y + kPad, kHueW, kSvSize};

    if (input.mousePressed) {
        if (svRect.Contains(input.mouseX, input.mouseY)) {
            activeColorSvId_ = openColorId_;
        } else if (hueRect.Contains(input.mouseX, input.mouseY)) {
            activeColorHueId_ = openColorId_;
        } else if (!popupRect.Contains(input.mouseX, input.mouseY) &&
                   !cp.swatchRect.Contains(input.mouseX, input.mouseY)) {
            openColorId_ = {};
            geometryDirty_ = true;
            return true;
        }
    }

    if (activeColorSvId_ == openColorId_ && (input.mouseDown || input.mouseReleased)) {
        cp.hsv.y = std::clamp((input.mouseX - svRect.x) / svRect.w, 0.0f, 1.0f);
        cp.hsv.z = 1.0f - std::clamp((input.mouseY - svRect.y) / svRect.h, 0.0f, 1.0f);
        const glm::vec3 nextRgb{HsvToRgb(cp.hsv)};
        if (glm::length(nextRgb - cp.color) > 1e-4f) {
            cp.color = nextRgb;
            if (cp.bind) {
                *cp.bind = nextRgb;
            }
            geometryDirty_ = true;
            if (cp.onChange) {
                cp.onChange(cp.color);
            }
        }
        if (!input.mouseDown || input.mouseReleased) {
            activeColorSvId_ = {};
        }
        return true;
    }

    if (activeColorHueId_ == openColorId_ && (input.mouseDown || input.mouseReleased)) {
        cp.hsv.x = std::clamp((input.mouseY - hueRect.y) / hueRect.h, 0.0f, 0.9999f);
        const glm::vec3 nextRgb{HsvToRgb(cp.hsv)};
        if (glm::length(nextRgb - cp.color) > 1e-4f) {
            cp.color = nextRgb;
            if (cp.bind) {
                *cp.bind = nextRgb;
            }
            geometryDirty_ = true;
            if (cp.onChange) {
                cp.onChange(cp.color);
            }
        }
        if (!input.mouseDown || input.mouseReleased) {
            activeColorHueId_ = {};
        }
        return true;
    }

    if (input.mouseReleased && !popupRect.Contains(input.mouseX, input.mouseY)) {
        openColorId_ = {};
        geometryDirty_ = true;
        return !cp.swatchRect.Contains(input.mouseX, input.mouseY);
    }

    return popupRect.Contains(input.mouseX, input.mouseY);
}

UiId UiContext::HitTestNode(UiId id, float mx, float my, const UiRect& clipRect, bool hasClip) {
    UiNode* node{GetNode(id)};
    if (!node || !node->visible) {
        return {};
    }

    const UiRect effectiveBox{hasClip ? UiRect::Intersect(node->rect, clipRect) : node->rect};
    if (!effectiveBox.Contains(mx, my)) {
        return {};
    }

    // Skip children if collapsed or outside ScrollArea clip
    bool visitChildren{true};
    UiRect childClip{clipRect};
    bool childHasClip{hasClip};

    if (node->kind == UiNodeKind::Panel) {
        visitChildren = std::get<PanelData>(node->payload).open;
    } else if (node->kind == UiNodeKind::Section) {
        visitChildren = std::get<SectionData>(node->payload).open;
    } else if (node->kind == UiNodeKind::Group) {
        visitChildren = std::get<GroupData>(node->payload).open;
    } else if (node->kind == UiNodeKind::TreeNode) {
        visitChildren = std::get<TreeNodeData>(node->payload).expanded;
    } else if (node->kind == UiNodeKind::TabBar) {
        const auto& tb{std::get<TabBarData>(node->payload)};
        size_t pageIdx{0};
        UiId ch{node->firstChild};
        while (ch.IsValid()) {
            const UiNode* c{GetNode(ch)};
            if (c && c->kind == UiNodeKind::TabPage && c->visible) {
                if (pageIdx == tb.activeTab) {
                    if (const UiId hit{HitTestNode(ch, mx, my, childClip, childHasClip)}; hit.IsValid()) {
                        return hit;
                    }
                    break;
                }
                ++pageIdx;
            }
            ch = c ? c->nextSibling : UiId{};
        }
        return id;
    } else if (node->kind == UiNodeKind::ScrollArea) {
        const auto& sc{std::get<ScrollData>(node->payload)};
        if (sc.thumbRect.w > 0.0f && sc.thumbRect.Contains(mx, my)) {
            return id;
        }
        childClip = hasClip ? UiRect::Intersect(clipRect, sc.effectiveClip) : sc.effectiveClip;
        childHasClip = true;
        if (!childClip.Contains(mx, my)) {
            return id;
        }
    }

    if (visitChildren) {
        UiId ch{node->lastChild};
        while (ch.IsValid()) {
            const UiId prev{GetNode(ch) ? GetNode(ch)->prevSibling : UiId{}};
            const UiId childHit{HitTestNode(ch, mx, my, childClip, childHasClip)};
            if (childHit.IsValid()) {
                return childHit;
            }
            ch = prev;
        }
    }

    return id;
}

void UiContext::HandleNodePointer(UiId id, const UiInputState& input) {
    UiNode* node{GetNode(id)};
    if (!node) {
        return;
    }

    if (!node->effectiveEnabled) {
        return;
    }

    hoveredId_ = id;
    if (!node->hovered) {
        node->hovered = true;
        geometryDirty_ = true;
    }

    switch (node->kind) {
    case UiNodeKind::Window: {
        auto& w{std::get<WindowData>(node->payload)};
        if (w.draggable && w.headerRect.Contains(input.mouseX, input.mouseY) && input.mousePressed) {
            activeDragWindowId_ = id;
            dragStartMouse_ = {input.mouseX, input.mouseY};
            dragStartOffset_ = w.dragOffset;
            geometryDirty_ = true;
        }
        break;
    }
    case UiNodeKind::Dialog: {
        auto& d{std::get<DialogData>(node->payload)};
        d.closeBtnHovered = d.closeable && d.closeBtnRect.Contains(input.mouseX, input.mouseY);
        if (d.closeBtnHovered) {
            desiredCursor_ = UiCursor::Hand;
            if (input.mouseReleased) {
                UiWidget w{Wrap(id)};
                CloseDialog(w);
                break;
            }
        } else if (d.draggable && d.headerRect.Contains(input.mouseX, input.mouseY) && input.mousePressed) {
            activeDragWindowId_ = id;
            dragStartMouse_ = {input.mouseX, input.mouseY};
            dragStartOffset_ = d.dragOffset;
            geometryDirty_ = true;
        }
        break;
    }
    case UiNodeKind::Panel: {
        auto& p{std::get<PanelData>(node->payload)};
        if (p.resizable && p.open && p.resizeHandleRect.Contains(input.mouseX, input.mouseY)) {
            desiredCursor_ = UiCursor::ResizeNWSE;
            if (input.mousePressed) {
                activeResizePanelId_ = id;
                dragStartMouse_ = {input.mouseX, input.mouseY};
                resizeStartSize_ = {node->rect.w, node->rect.h};
                geometryDirty_ = true;
            }
        } else if (p.collapsible && p.headerRect.Contains(input.mouseX, input.mouseY)) {
            desiredCursor_ = UiCursor::Hand;
            if (input.mouseReleased) {
                p.open = !p.open;
                MarkDirty(id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
            }
        }
        break;
    }
    case UiNodeKind::Group: {
        auto& g{std::get<GroupData>(node->payload)};
        if (g.collapsible && g.headerRect.Contains(input.mouseX, input.mouseY)) {
            desiredCursor_ = UiCursor::Hand;
            if (input.mouseReleased) {
                g.open = !g.open;
                MarkDirty(id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
            }
        }
        break;
    }
    case UiNodeKind::Section: {
        auto& s{std::get<SectionData>(node->payload)};
        if (s.headerRect.Contains(input.mouseX, input.mouseY) && input.mouseReleased) {
            s.open = !s.open;
            MarkDirty(id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
        break;
    }
    case UiNodeKind::ScrollArea: {
        auto& sc{std::get<ScrollData>(node->payload)};
        const float maxScroll{std::max(0.0f, sc.contentHeight - node->rect.h)};
        if (maxScroll > 1.0f && sc.trackRect.Contains(input.mouseX, input.mouseY)) {
            if (sc.thumbRect.Contains(input.mouseX, input.mouseY)) {
                sc.thumbHovered = true;
                geometryDirty_ = true;
            }
            if (input.mousePressed) {
                activeScrollbarId_ = id;
                const float frac{
                    std::clamp((input.mouseY - sc.trackRect.y) / std::max(1.0f, sc.trackRect.h), 0.0f, 1.0f)};
                sc.scrollOffset = frac * maxScroll;
                MarkDirty(id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
            }
        }
        break;
    }
    case UiNodeKind::Button: {
        auto& b{std::get<ButtonData>(node->payload)};
        desiredCursor_ = UiCursor::Hand;
        if (input.mousePressed) {
            activeButtonId_ = id;
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            geometryDirty_ = true;
        }
        if (input.mouseReleased) {
            activeButtonId_ = {};
            geometryDirty_ = true;
            if (b.onClick) {
                auto cb{b.onClick};
                cb();
            }
        }
        break;
    }
    case UiNodeKind::Checkbox: {
        auto& cb{std::get<CheckboxData>(node->payload)};
        desiredCursor_ = UiCursor::Hand;
        if (input.mouseReleased) {
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            cb.value = !cb.value;
            if (cb.bind) {
                *cb.bind = cb.value;
            }
            geometryDirty_ = true;
            if (cb.onChange) {
                auto onChange{cb.onChange};
                const bool val{cb.value};
                onChange(val);
            }
        }
        break;
    }
    case UiNodeKind::Toggle: {
        auto& tg{std::get<ToggleData>(node->payload)};
        desiredCursor_ = UiCursor::Hand;
        if (input.mouseReleased) {
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            tg.value = !tg.value;
            if (tg.bind) {
                *tg.bind = tg.value;
            }
            geometryDirty_ = true;
            if (tg.onChange) {
                auto onChange{tg.onChange};
                const bool val{tg.value};
                onChange(val);
            }
        }
        break;
    }
    case UiNodeKind::Option: {
        auto& o{std::get<OptionData>(node->payload)};
        if (input.mouseReleased) {
            if (!o.selected) {
                o.selected = true;
                geometryDirty_ = true;
            }
            if (o.onSelect) {
                auto onSelect{o.onSelect};
                onSelect();
            }
        }
        break;
    }
    case UiNodeKind::OptionGroup: {
        auto& og{std::get<OptionGroupData>(node->payload)};
        og.hoveredOption = -1;
        desiredCursor_ = UiCursor::Hand;
        for (size_t i{0}; i < og.itemRects.size(); ++i) {
            if (og.itemRects[i].Contains(input.mouseX, input.mouseY)) {
                og.hoveredOption = static_cast<int>(i);
                if (input.mouseReleased) {
                    focusedWidgetId_ = id;
                    focusRingVisible_ = false;
                    if (og.multiSelect) {
                        if (og.multiSelected.size() != og.options.size()) {
                            og.multiSelected.assign(og.options.size(), false);
                        }
                        og.multiSelected[i] = !og.multiSelected[i];
                        og.selectedIndex = i;
                        if (og.bind) {
                            *og.bind = i;
                        }
                        geometryDirty_ = true;
                        if (og.onChange) {
                            auto onChange{og.onChange};
                            const size_t sel{og.selectedIndex};
                            onChange(sel);
                        }
                    } else if (og.allowDeselect && og.selectedIndex == i) {
                        og.selectedIndex = std::string::npos;
                        if (og.bind) {
                            *og.bind = og.selectedIndex;
                        }
                        geometryDirty_ = true;
                        if (og.onChange) {
                            auto onChange{og.onChange};
                            const size_t sel{og.selectedIndex};
                            onChange(sel);
                        }
                    } else if (og.selectedIndex != i) {
                        og.selectedIndex = i;
                        if (og.bind) {
                            *og.bind = i;
                        }
                        geometryDirty_ = true;
                        if (og.onChange) {
                            auto onChange{og.onChange};
                            const size_t sel{og.selectedIndex};
                            onChange(sel);
                        }
                    }
                }
                break;
            }
        }
        break;
    }
    case UiNodeKind::Slider: {
        auto& sl{std::get<SliderData>(node->payload)};
        desiredCursor_ = UiCursor::Hand;
        if (input.leftDoubleClick && sl.defaultValue.has_value() && sl.trackRect.Contains(input.mouseX, input.mouseY)) {
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            ApplySliderValue(id, sl, *sl.defaultValue);
            activeSliderId_ = {};
        } else if (input.mousePressed && sl.trackRect.Contains(input.mouseX, input.mouseY)) {
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            activeSliderId_ = id;
            constexpr float kPadX{5.0f};
            const float span{std::max(1.0f, sl.trackRect.w - 2.0f * kPadX)};
            const float t{std::clamp((input.mouseX - (sl.trackRect.x + kPadX)) / span, 0.0f, 1.0f)};
            ApplySliderValue(id, sl, sl.minVal + t * (sl.maxVal - sl.minVal));
        }
        break;
    }
    case UiNodeKind::Dropdown: {
        auto& dd{std::get<DropdownData>(node->payload)};
        if (input.mouseReleased && dd.anchorRect.Contains(input.mouseX, input.mouseY) && !dd.options.empty()) {
            const bool wasOpen{(openDropdownId_ == id)};
            openColorId_ = {};
            openDropdownId_ = wasOpen ? UiId{} : id;
            if (!wasOpen) {
                const UiRect popRect{ComputeDropdownPopupRect(*node, dd)};
                const float itemH{std::max(16.0f, style_.rowHeight)};
                const float rawH{itemH * static_cast<float>(dd.options.size())};
                const float maxScroll{std::max(0.0f, rawH - popRect.h)};
                dd.scrollOffset = std::clamp((static_cast<float>(dd.selectedIndex) + 0.5f) * itemH - popRect.h * 0.5f,
                                             0.0f, maxScroll);
            }
            geometryDirty_ = true;
        }
        break;
    }
    case UiNodeKind::ColorPicker: {
        auto& cp{std::get<ColorPickerData>(node->payload)};
        if (cp.swatchRect.Contains(input.mouseX, input.mouseY)) {
            cp.swatchHovered = true;
            if (input.mouseReleased) {
                openDropdownId_ = {};
                openColorId_ = (openColorId_ == id) ? UiId{} : id;
                geometryDirty_ = true;
            }
        }
        break;
    }
    case UiNodeKind::Sparkline: {
        geometryDirty_ = true;
        break;
    }
    case UiNodeKind::TabBar: {
        auto& tb{std::get<TabBarData>(node->payload)};
        tb.hoveredTab = -1;
        desiredCursor_ = UiCursor::Hand;
        for (size_t i{0}; i < tb.tabRects.size(); ++i) {
            if (tb.tabRects[i].Contains(input.mouseX, input.mouseY)) {
                tb.hoveredTab = static_cast<int>(i);
                if (input.mouseReleased && tb.activeTab != i) {
                    tb.activeTab = i;
                    focusedWidgetId_ = id;
                    focusRingVisible_ = false;
                    if (tb.bind) {
                        *tb.bind = i;
                    }
                    MarkDirty(id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                    if (tb.onChange) {
                        auto onChange{tb.onChange};
                        onChange(i);
                    }
                }
                break;
            }
        }
        break;
    }
    case UiNodeKind::TextInput: {
        auto& ti{std::get<TextInputData>(node->payload)};
        ti.clearHovered = ti.clearRect.w > 0.0f && ti.clearRect.Contains(input.mouseX, input.mouseY);
        desiredCursor_ = ti.clearHovered ? UiCursor::Hand : UiCursor::IBeam;
        if (input.mouseReleased && ti.clearHovered) {
            if (!ti.text.empty()) {
                ti.text.clear();
                ti.cursorPos = 0;
                ti.selectAll = false;
                if (ti.bind) {
                    *ti.bind = ti.text;
                }
                ti.textCache.Invalidate();
                MarkDirty(id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                if (ti.onChange) {
                    auto onChange{ti.onChange};
                    const std::string txt{ti.text};
                    onChange(txt);
                }
            }
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            caretVisible_ = true;
            caretBlinkTimer_ = 0.0f;
        } else if (input.mousePressed && ti.inputRect.Contains(input.mouseX, input.mouseY)) {
            focusedWidgetId_ = id;
            focusRingVisible_ = false;
            caretVisible_ = true;
            caretBlinkTimer_ = 0.0f;
            ti.cursorPos = ti.text.size();
            ti.selectAll = false;
            geometryDirty_ = true;
        }
        break;
    }
    case UiNodeKind::Vec3Edit: {
        auto& v3{std::get<Vec3EditData>(node->payload)};
        int nextAxis{-1};
        for (int i{0}; i < 3; ++i) {
            if (v3.axisRects[static_cast<size_t>(i)].Contains(input.mouseX, input.mouseY)) {
                nextAxis = i;
                break;
            }
        }
        if (nextAxis != v3.hoveredAxis) {
            v3.hoveredAxis = nextAxis;
            geometryDirty_ = true;
        }
        if (nextAxis >= 0) {
            desiredCursor_ = UiCursor::Hand;
            if (input.leftDoubleClick) {
                if (v3.value[nextAxis] != 0.0f) {
                    v3.value[nextAxis] = 0.0f;
                    if (v3.bind) {
                        *v3.bind = v3.value;
                    }
                    v3.axisCaches[static_cast<size_t>(nextAxis)].Invalidate();
                    MarkDirty(id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                    if (v3.onChange) {
                        auto onChange{v3.onChange};
                        const glm::vec3 val{v3.value};
                        onChange(val);
                    }
                }
            } else if (input.mousePressed) {
                activeVec3Id_ = id;
                activeVec3Axis_ = nextAxis;
                dragStartMouse_.x = input.mouseX;
                dragStartOffset_.x = v3.value[nextAxis];
            }
        }
        break;
    }
    case UiNodeKind::TreeNode: {
        auto& tn{std::get<TreeNodeData>(node->payload)};
        if (tn.headerRect.Contains(input.mouseX, input.mouseY)) {
            desiredCursor_ = UiCursor::Hand;
            if (input.mousePressed) {
                if (tn.chevronRect.Contains(input.mouseX, input.mouseY)) {
                    tn.expanded = !tn.expanded;
                    MarkDirty(id, UiDirtyFlags::All);
                    if (tn.onToggle) {
                        auto onToggle{tn.onToggle};
                        const bool exp{tn.expanded};
                        onToggle(exp);
                    }
                } else {
                    if (!tn.selected) {
                        tn.selected = true;
                        MarkDirty(id, UiDirtyFlags::Geometry);
                    }
                    if (tn.onSelect) {
                        auto onSelect{tn.onSelect};
                        onSelect();
                    }
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

} // namespace bgl::ui
