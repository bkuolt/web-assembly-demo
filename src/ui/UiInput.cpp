/**
 * @file UiInput.cpp
 * @brief Binding synchronization, reverse-Z hit testing, pointer interactions, and animation ticking.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace bgl::ui {

namespace {

[[nodiscard]] bool AnimateScalar(float& val, float target, float speed, float dt) noexcept {
    if (std::abs(val - target) <= 1e-4f) {
        if (val != target) {
            val = target;
            return true;
        }
        return false;
    }
    const float step{(target > val) ? std::clamp(dt * speed, 0.60f, 1.0f) : std::clamp(dt * speed * 0.7f, 0.25f, 1.0f)};
    const float next{(target > val) ? std::min(target, val + step) : std::max(target, val - step)};
    const bool moved{std::abs(next - val) > 1e-5f};
    val = next;
    return moved;
}

} // namespace

void UiContext::Update(float deltaTime, uint32_t viewportWidth, uint32_t viewportHeight, const UiInputState& input) {
    const uint32_t clampedW{std::max(1u, viewportWidth)};
    const uint32_t clampedH{std::max(1u, viewportHeight)};
    if (clampedW != viewportWidth_ || clampedH != viewportHeight_) {
        viewportWidth_ = clampedW;
        viewportHeight_ = clampedH;
        layoutDirty_ = true;
        geometryDirty_ = true;
    }

    frameDeltaTime_ = std::isfinite(deltaTime) ? std::clamp(deltaTime, 0.0005f, 0.25f) : 0.016f;
    timeSec_ += frameDeltaTime_;
    input_ = input;

    SyncBindings();
    if (layoutDirty_) {
        ComputeLayout();
    }

    ProcessInput(input_);

    if (layoutDirty_) {
        ComputeLayout();
    }

    TickAnimations(frameDeltaTime_);

    if (geometryDirty_) {
        RebuildGeometry();
    }
}

void UiContext::SyncBindings() {
    std::vector<UiId> liveIds;
    liveIds.reserve(activeNodeCount_);
    for (const auto& slot : nodes_) {
        if (slot.alive && slot.node.visible) {
            liveIds.push_back(slot.node.id);
        }
    }
    for (UiId id : liveIds) {
        UiNode* n{GetNode(id)};
        if (!n || !n->visible) {
            continue;
        }
        if (n->syncCallback) {
            auto cb{n->syncCallback};
            cb();
        }
    }
    for (UiId id : liveIds) {
        UiNode* n{GetNode(id)};
        if (!n || !n->visible) {
            continue;
        }
        UiNode& node{*n};
        switch (node.kind) {
        case UiNodeKind::Checkbox: {
            auto& cb{std::get<CheckboxData>(node.payload)};
            if (cb.bind && cb.value != *cb.bind) {
                cb.value = *cb.bind;
                MarkDirty(node.id, UiDirtyFlags::Geometry);
            }
            break;
        }
        case UiNodeKind::Toggle: {
            auto& tg{std::get<ToggleData>(node.payload)};
            if (tg.bind && tg.value != *tg.bind) {
                tg.value = *tg.bind;
                MarkDirty(node.id, UiDirtyFlags::Geometry);
            }
            break;
        }
        case UiNodeKind::OptionGroup: {
            auto& og{std::get<OptionGroupData>(node.payload)};
            if (og.bind && !og.options.empty()) {
                const size_t clamped{std::min(*og.bind, og.options.size() - 1u)};
                if (og.selectedIndex != clamped) {
                    og.selectedIndex = clamped;
                    MarkDirty(node.id, UiDirtyFlags::Geometry);
                }
            }
            break;
        }
        case UiNodeKind::Slider: {
            auto& sl{std::get<SliderData>(node.payload)};
            if (sl.bind && std::isfinite(*sl.bind)) {
                const float clamped{std::clamp(*sl.bind, sl.minVal, sl.maxVal)};
                if (std::abs(sl.value - clamped) > 1e-5f) {
                    sl.value = clamped;
                    sl.valueCache.Invalidate();
                    MarkDirty(node.id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                }
            }
            break;
        }
        case UiNodeKind::Dropdown: {
            auto& dd{std::get<DropdownData>(node.payload)};
            if (dd.bind && !dd.options.empty()) {
                const size_t clamped{std::min(*dd.bind, dd.options.size() - 1u)};
                if (dd.selectedIndex != clamped) {
                    dd.selectedIndex = clamped;
                    dd.currentCache.Invalidate();
                    MarkDirty(node.id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                }
            }
            break;
        }
        case UiNodeKind::ColorPicker: {
            auto& cp{std::get<ColorPickerData>(node.payload)};
            if (cp.bind && openColorId_ != node.id) {
                const glm::vec3 ext{std::clamp(cp.bind->r, 0.0f, 1.0f), std::clamp(cp.bind->g, 0.0f, 1.0f),
                                    std::clamp(cp.bind->b, 0.0f, 1.0f)};
                if (glm::length(cp.color - ext) > 1e-4f) {
                    cp.color = ext;
                    const glm::vec3 extHsv{RgbToHsv(ext)};
                    if (extHsv.y > 0.01f) {
                        cp.hsv.x = extHsv.x;
                    }
                    if (extHsv.z > 0.01f) {
                        cp.hsv.y = extHsv.y;
                    }
                    cp.hsv.z = extHsv.z;
                    MarkDirty(node.id, UiDirtyFlags::Geometry);
                }
            }
            break;
        }
        case UiNodeKind::TabBar: {
            auto& tb{std::get<TabBarData>(node.payload)};
            if (tb.bind && *tb.bind != tb.activeTab) {
                tb.activeTab = *tb.bind;
                MarkDirty(node.id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
            }
            break;
        }
        case UiNodeKind::TextInput: {
            auto& ti{std::get<TextInputData>(node.payload)};
            if (ti.bind && *ti.bind != ti.text) {
                ti.text = ti.bind->substr(0, ti.maxLength);
                ti.cursorPos = std::min(ti.cursorPos, ti.text.size());
                ti.textCache.Invalidate();
                MarkDirty(node.id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
            }
            break;
        }
        case UiNodeKind::Vec3Edit: {
            auto& v3{std::get<Vec3EditData>(node.payload)};
            if (v3.bind && *v3.bind != v3.value) {
                v3.value = *v3.bind;
                for (auto& c : v3.axisCaches) {
                    c.Invalidate();
                }
                MarkDirty(node.id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
            }
            break;
        }
        default:
            break;
        }
    }
}

UiRect UiContext::ComputeDropdownPopupRect(const UiNode& node, const DropdownData& dd) const noexcept {
    (void)node;
    const float itemH{std::max(16.0f, style_.rowHeight)};
    const float rawPopupH{itemH * static_cast<float>(dd.options.size())};
    const float maxPopupH{std::max(itemH * 3.0f, std::min(264.0f, static_cast<float>(viewportHeight_) - 24.0f))};
    const float popupH{std::min(rawPopupH, maxPopupH)};
    const float belowY{dd.anchorRect.y + dd.anchorRect.h + 2.0f};
    const float spaceBelow{static_cast<float>(viewportHeight_) - belowY - 6.0f};
    const float spaceAbove{dd.anchorRect.y - 8.0f};
    float popupY{belowY};
    if (popupH > spaceBelow) {
        if (spaceAbove > spaceBelow) {
            popupY = std::max(6.0f, dd.anchorRect.y - 2.0f - popupH);
        } else {
            popupY = std::max(6.0f, static_cast<float>(viewportHeight_) - popupH - 6.0f);
        }
    }
    return UiRect{dd.anchorRect.x, popupY, dd.anchorRect.w, popupH};
}

UiRect UiContext::ComputeColorPopupRect(const ColorPickerData& cp) const noexcept {
    constexpr float kSvSize{132.0f};
    constexpr float kHueW{18.0f};
    constexpr float kPad{8.0f};
    constexpr float kPopW{kPad * 3.0f + kSvSize + kHueW};
    constexpr float kPopH{kPad * 2.0f + kSvSize + 22.0f};
    const float popX{std::clamp(cp.swatchRect.x + cp.swatchRect.w - kPopW, 4.0f,
                                std::max(4.0f, static_cast<float>(viewportWidth_) - kPopW - 4.0f))};
    const float popY{(cp.swatchRect.y + cp.swatchRect.h + 4.0f + kPopH <= static_cast<float>(viewportHeight_))
                         ? (cp.swatchRect.y + cp.swatchRect.h + 4.0f)
                         : std::max(4.0f, cp.swatchRect.y - kPopH - 4.0f)};
    return UiRect{popX, popY, kPopW, kPopH};
}

void UiContext::ClearHoverRecursive(UiId id) noexcept {
    UiNode* node{GetNode(id)};
    if (!node) {
        return;
    }
    if (node->hovered) {
        node->hovered = false;
        geometryDirty_ = true;
    }
    if (auto* sc = std::get_if<ScrollData>(&node->payload)) {
        sc->thumbHovered = false;
    } else if (auto* og = std::get_if<OptionGroupData>(&node->payload)) {
        og->hoveredOption = -1;
    } else if (auto* cp = std::get_if<ColorPickerData>(&node->payload)) {
        cp->swatchHovered = false;
    }
    UiId ch{node->firstChild};
    while (ch.IsValid()) {
        const UiId nx{GetNode(ch) ? GetNode(ch)->nextSibling : UiId{}};
        ClearHoverRecursive(ch);
        ch = nx;
    }
}

void UiContext::ProcessInput(const UiInputState& input) {
    if (!input.mouseDown && !input.mouseReleased) {
        activeDragWindowId_ = {};
        activeResizePanelId_ = {};
        activeButtonId_ = {};
        activeSliderId_ = {};
        activeScrollbarId_ = {};
        activeDropdownScrollId_ = {};
        activeColorSvId_ = {};
        activeColorHueId_ = {};
        activeModalPressedBtn_ = -1;
    }
    desiredCursor_ = UiCursor::Arrow;

    if (hoveredId_.IsValid()) {
        ClearHoverRecursive(hoveredId_);
        hoveredId_ = {};
    }

    if (loadingState_.active && loadingState_.mode == LoadingMode::FullscreenModal) {
        wantsMouse_ = true;
        ProcessLoadingScreenInput(input);
        return;
    }

    if (!modalQueue_.empty()) {
        wantsMouse_ = true;
        ProcessModalInput(input);
        return;
    }

    if (loadingState_.active && loadingState_.mode == LoadingMode::FloatingBanner) {
        if (ProcessLoadingScreenInput(input)) {
            wantsMouse_ = true;
            return;
        }
    }

    if (contextMenu_.open) {
        if (ProcessContextMenuInput(input)) {
            wantsMouse_ = true;
            return;
        }
    }

    if (openDropdownId_.IsValid()) {
        if (ProcessDropdownPopupInput(input)) {
            wantsMouse_ = true;
            return;
        }
    }

    if (openColorId_.IsValid()) {
        if (ProcessColorPopupInput(input)) {
            wantsMouse_ = true;
            return;
        }
    }

    // Active drag continuations even if pointer moved outside widget bounds
    if (activeDragWindowId_.IsValid()) {
        if (UiNode* winNode{GetNode(activeDragWindowId_)};
            winNode && (winNode->kind == UiNodeKind::Window || winNode->kind == UiNodeKind::Dialog)) {
            if (winNode->kind == UiNodeKind::Dialog) {
                auto& d{std::get<DialogData>(winNode->payload)};
                if (input.mouseDown) {
                    const UiRect anchor{
                        ComputeAnchorRect(Anchor::Center, 0.0f, 0.0f, winNode->rect.w, winNode->rect.h)};
                    const float maxX{std::max(0.0f, static_cast<float>(viewportWidth_) - winNode->rect.w)};
                    const float maxY{std::max(0.0f, static_cast<float>(viewportHeight_) - winNode->rect.h)};
                    glm::vec2 nextOffset{dragStartOffset_ + (glm::vec2{input.mouseX, input.mouseY} - dragStartMouse_)};
                    nextOffset.x = std::clamp(anchor.x + nextOffset.x, 0.0f, maxX) - anchor.x;
                    nextOffset.y = std::clamp(anchor.y + nextOffset.y, 0.0f, maxY) - anchor.y;
                    if (glm::length(nextOffset - d.dragOffset) > 0.1f) {
                        d.dragOffset = nextOffset;
                        MarkDirty(activeDragWindowId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                    }
                } else {
                    activeDragWindowId_ = {};
                }
                wantsMouse_ = true;
                return;
            }
            auto& w{std::get<WindowData>(winNode->payload)};
            if (input.mouseDown) {
                const float baseX{(w.x < 0.0f && w.anchor == Anchor::Custom)
                                      ? std::max(16.0f, static_cast<float>(viewportWidth_) - w.width - 16.0f)
                                      : w.x};
                const UiRect anchor{ComputeAnchorRect(w.anchor, baseX, w.y, w.width, winNode->rect.h)};
                const float maxX{std::max(0.0f, static_cast<float>(viewportWidth_) - winNode->rect.w)};
                const float maxY{std::max(0.0f, static_cast<float>(viewportHeight_) - winNode->rect.h)};
                glm::vec2 nextOffset{dragStartOffset_ + (glm::vec2{input.mouseX, input.mouseY} - dragStartMouse_)};
                nextOffset.x = std::clamp(anchor.x + nextOffset.x, 0.0f, maxX) - anchor.x;
                nextOffset.y = std::clamp(anchor.y + nextOffset.y, 0.0f, maxY) - anchor.y;
                if (glm::length(nextOffset - w.dragOffset) > 0.1f) {
                    w.dragOffset = nextOffset;
                    w.manuallyMoved = true;
                    MarkDirty(activeDragWindowId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                }
            } else {
                activeDragWindowId_ = {};
            }
            wantsMouse_ = true;
            return;
        }
        activeDragWindowId_ = {};
    }

    if (activeResizePanelId_.IsValid()) {
        if (UiNode* pNode{GetNode(activeResizePanelId_)}; pNode && pNode->kind == UiNodeKind::Panel) {
            auto& p{std::get<PanelData>(pNode->payload)};
            if (input.mouseDown) {
                const float maxW{std::max(140.0f, static_cast<float>(viewportWidth_) - pNode->rect.x - 8.0f)};
                const float maxH{std::max(60.0f, static_cast<float>(viewportHeight_) - pNode->rect.y - 8.0f)};
                const glm::vec2 delta{glm::vec2{input.mouseX, input.mouseY} - dragStartMouse_};
                const float nextW{std::clamp(resizeStartSize_.x + delta.x, 140.0f, maxW)};
                const float nextH{std::clamp(resizeStartSize_.y + delta.y, 60.0f, maxH)};
                if (std::abs(nextW - p.width) > 0.5f || std::abs(nextH - p.height) > 0.5f) {
                    p.width = nextW;
                    p.height = nextH;
                    MarkDirty(activeResizePanelId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                }
            } else {
                activeResizePanelId_ = {};
            }
            desiredCursor_ = UiCursor::ResizeNWSE;
            wantsMouse_ = true;
            return;
        }
        activeResizePanelId_ = {};
    }

    if (activeSliderId_.IsValid()) {
        if (UiNode* slNode{GetNode(activeSliderId_)}; slNode && slNode->kind == UiNodeKind::Slider) {
            auto& sl{std::get<SliderData>(slNode->payload)};
            if (input.mouseDown || input.mouseReleased) {
                constexpr float kPadX{5.0f};
                const float span{std::max(1.0f, sl.trackRect.w - 2.0f * kPadX)};
                const float t{std::clamp((input.mouseX - (sl.trackRect.x + kPadX)) / span, 0.0f, 1.0f)};
                ApplySliderValue(activeSliderId_, sl, sl.minVal + t * (sl.maxVal - sl.minVal));
            }
            if (!input.mouseDown || input.mouseReleased) {
                activeSliderId_ = {};
            }
            desiredCursor_ = UiCursor::Hand;
            wantsMouse_ = true;
            return;
        }
        activeSliderId_ = {};
    }

    if (activeVec3Id_.IsValid()) {
        if (UiNode* vNode{GetNode(activeVec3Id_)};
            vNode && vNode->kind == UiNodeKind::Vec3Edit && activeVec3Axis_ >= 0 && activeVec3Axis_ < 3) {
            auto& v3{std::get<Vec3EditData>(vNode->payload)};
            if (input.mouseDown || input.mouseReleased) {
                const float dx{input.mouseX - dragStartMouse_.x};
                const float nextVal{dragStartOffset_.x + dx * v3.step};
                if (v3.value[activeVec3Axis_] != nextVal) {
                    v3.value[activeVec3Axis_] = nextVal;
                    if (v3.bind) {
                        *v3.bind = v3.value;
                    }
                    v3.axisCaches[static_cast<size_t>(activeVec3Axis_)].Invalidate();
                    MarkDirty(activeVec3Id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                    if (v3.onChange) {
                        v3.onChange(v3.value);
                    }
                }
            }
            if (!input.mouseDown || input.mouseReleased) {
                activeVec3Id_ = {};
                activeVec3Axis_ = -1;
            }
            desiredCursor_ = UiCursor::Hand;
            wantsMouse_ = true;
            return;
        }
        activeVec3Id_ = {};
        activeVec3Axis_ = -1;
    }

    if (activeScrollbarId_.IsValid()) {
        if (UiNode* scNode{GetNode(activeScrollbarId_)}; scNode && scNode->kind == UiNodeKind::ScrollArea) {
            auto& sc{std::get<ScrollData>(scNode->payload)};
            const float maxScroll{std::max(0.0f, sc.contentHeight - scNode->rect.h)};
            if ((input.mouseDown || input.mouseReleased) && maxScroll > 1.0f) {
                const float frac{
                    std::clamp((input.mouseY - sc.trackRect.y) / std::max(1.0f, sc.trackRect.h), 0.0f, 1.0f)};
                const float nextOff{frac * maxScroll};
                if (std::abs(nextOff - sc.scrollOffset) > 0.1f) {
                    sc.scrollOffset = nextOff;
                    MarkDirty(activeScrollbarId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                }
            }
            if (!input.mouseDown || input.mouseReleased) {
                activeScrollbarId_ = {};
            }
            wantsMouse_ = true;
            return;
        }
        activeScrollbarId_ = {};
    }

    if (ProcessToastInput(input)) {
        wantsMouse_ = true;
        return;
    }

    // Normal reverse-Z tree hit test
    const UiRect fullVp{0.0f, 0.0f, static_cast<float>(viewportWidth_), static_cast<float>(viewportHeight_)};
    UiId topModalDialogId{};
    for (auto it{topLevelRoots_.rbegin()}; it != topLevelRoots_.rend(); ++it) {
        const UiNode* root{GetNode(*it)};
        if (root && root->visible && root->kind == UiNodeKind::Dialog && std::get<DialogData>(root->payload).modal) {
            topModalDialogId = *it;
            break;
        }
    }

    UiId hitRoot{};
    UiId hitNode{};
    if (topModalDialogId.IsValid()) {
        if (input.escapePressed) {
            if (const UiNode* dNode{GetNode(topModalDialogId)};
                dNode && std::get<DialogData>(dNode->payload).closeable) {
                UiWidget w{Wrap(topModalDialogId)};
                CloseDialog(w);
                wantsMouse_ = true;
                return;
            }
        }
        const UiId candidate{HitTestNode(topModalDialogId, input.mouseX, input.mouseY, fullVp, false)};
        if (candidate.IsValid()) {
            hitRoot = topModalDialogId;
            hitNode = candidate;
        } else if (const UiNode* dNode{GetNode(topModalDialogId)};
                   dNode && dNode->rect.Contains(input.mouseX, input.mouseY)) {
            hitRoot = topModalDialogId;
            hitNode = topModalDialogId;
        }
        wantsMouse_ = true;
        if (hitNode.IsValid()) {
            HandleNodePointer(hitNode, input);
        }
        ProcessKeyboardNavigation(input);
        return;
    }

    for (auto it{topLevelRoots_.rbegin()}; it != topLevelRoots_.rend(); ++it) {
        const UiNode* root{GetNode(*it)};
        if (!root || !root->visible) {
            continue;
        }
        if (root->kind == UiNodeKind::LoadingBanner) {
            if (root->rect.Contains(input.mouseX, input.mouseY)) {
                hitRoot = *it;
                hitNode = *it;
                break;
            }
            continue;
        }
        const UiId candidate{HitTestNode(*it, input.mouseX, input.mouseY, fullVp, false)};
        if (candidate.IsValid()) {
            hitRoot = *it;
            hitNode = candidate;
            break;
        }
        if (root->rect.Contains(input.mouseX, input.mouseY)) {
            hitRoot = *it;
            hitNode = *it;
            break;
        }
    }

    wantsMouse_ = openDropdownId_.IsValid() || openColorId_.IsValid() ||
                  (hitRoot.IsValid() && GetNode(hitRoot) && GetNode(hitRoot)->kind != UiNodeKind::LoadingBanner);

    if (input.mousePressed && hitRoot.IsValid()) {
        if (const UiNode* r{GetNode(hitRoot)}; r && (r->kind == UiNodeKind::Window || r->kind == UiNodeKind::Panel)) {
            BringToFront(hitRoot);
        }
    }

    if (hitNode.IsValid()) {
        HandleNodePointer(hitNode, input);
    }

    ProcessKeyboardNavigation(input);

    // Wheel scrolling on deepest ScrollArea containing cursor
    if (std::abs(input.wheelDelta) > 1e-4f && hitRoot.IsValid()) {
        UiId cur{hitNode};
        while (cur.IsValid()) {
            UiNode* n{GetNode(cur)};
            if (!n) {
                break;
            }
            if (n->kind == UiNodeKind::ScrollArea) {
                auto& sc{std::get<ScrollData>(n->payload)};
                const float maxScroll{std::max(0.0f, sc.contentHeight - n->rect.h)};
                if (maxScroll > 1.0f && sc.effectiveClip.Contains(input.mouseX, input.mouseY)) {
                    const float nextOff{std::clamp(sc.scrollOffset - input.wheelDelta * 26.0f, 0.0f, maxScroll)};
                    if (std::abs(nextOff - sc.scrollOffset) > 0.1f) {
                        sc.scrollOffset = nextOff;
                        MarkDirty(cur, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                    }
                    break;
                }
            }
            cur = n->parent;
        }
    }

    if (!input.mouseDown) {
        activeButtonId_ = {};
    }
}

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

void UiContext::TickAnimations(float deltaTime) {
    if (hoveredId_ != tooltipCandidateId_) {
        tooltipCandidateId_ = hoveredId_;
        hoverDurationSec_ = 0.0f;
        geometryDirty_ = true;
    } else if (hoveredId_.IsValid()) {
        const float prevDur{hoverDurationSec_};
        hoverDurationSec_ += deltaTime;
        if (prevDur < style_.tooltipDelaySec && hoverDurationSec_ >= style_.tooltipDelaySec) {
            geometryDirty_ = true;
        }
    }

    const bool hoverAllowed{style_.enableHoverEffects};
    for (auto& slot : nodes_) {
        if (!slot.alive || !slot.node.visible) {
            continue;
        }
        UiNode& node{slot.node};
        const bool wantHover{hoverAllowed && node.hoverEffects && node.effectiveEnabled && node.hovered};
        if (AnimateScalar(node.hoverMix, wantHover ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
            geometryDirty_ = true;
        }

        if (auto* tg = std::get_if<ToggleData>(&node.payload)) {
            const float target{tg->value ? 1.0f : 0.0f};
            if (std::abs(tg->anim - target) > 1e-4f) {
                tg->anim += (target - tg->anim) * std::clamp(deltaTime * 16.0f, 0.35f, 1.0f);
                if (std::abs(tg->anim - target) <= 1e-3f) {
                    tg->anim = target;
                }
                tg->anim = std::clamp(tg->anim, 0.0f, 1.0f);
                geometryDirty_ = true;
            }
        } else if (auto* og = std::get_if<OptionGroupData>(&node.payload)) {
            for (size_t i{0}; i < og->itemHoverMix.size(); ++i) {
                const bool h{hoverAllowed && node.hoverEffects && node.effectiveEnabled && node.hovered &&
                             (og->hoveredOption == static_cast<int>(i))};
                if (AnimateScalar(og->itemHoverMix[i], h ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
                    geometryDirty_ = true;
                }
            }
        } else if (auto* cp = std::get_if<ColorPickerData>(&node.payload)) {
            const bool h{hoverAllowed && node.hoverEffects && node.effectiveEnabled && node.hovered &&
                         cp->swatchHovered};
            if (AnimateScalar(cp->swatchHoverMix, h ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
                geometryDirty_ = true;
            }
        } else if (auto* sc = std::get_if<ScrollData>(&node.payload)) {
            const bool h{hoverAllowed && node.effectiveEnabled && node.hovered && sc->thumbHovered};
            if (AnimateScalar(sc->thumbHoverMix, h ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
                geometryDirty_ = true;
            }
        } else if (auto* pr = std::get_if<ProgressData>(&node.payload)) {
            if (pr->fraction < 0.0f) {
                geometryDirty_ = true;
            } else if (pr->smoothAnimation) {
                const float target{std::clamp(pr->fraction, 0.0f, 1.0f)};
                if (std::abs(pr->visualFraction - target) > 1e-3f) {
                    const float step{std::clamp(deltaTime * 10.0f, 0.0f, 1.0f)};
                    pr->visualFraction += (target - pr->visualFraction) * step;
                    if (std::abs(pr->visualFraction - target) <= 1e-3f) {
                        pr->visualFraction = target;
                    }
                    geometryDirty_ = true;
                } else {
                    pr->visualFraction = target;
                }
            } else {
                pr->visualFraction = std::clamp(pr->fraction, 0.0f, 1.0f);
            }
        } else if (auto* lb = std::get_if<LoadingBannerData>(&node.payload)) {
            if (lb->fraction < 0.0f && lb->alpha > 0.01f) {
                geometryDirty_ = true;
            }
        } else if (auto* dlg = std::get_if<DialogData>(&node.payload)) {
            const bool h{hoverAllowed && node.hovered && dlg->closeBtnHovered};
            if (AnimateScalar(dlg->closeBtnHoverMix, h ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
                geometryDirty_ = true;
            }
        } else if (auto* tb = std::get_if<TabBarData>(&node.payload)) {
            for (size_t i{0}; i < tb->tabHoverMix.size(); ++i) {
                const bool h{hoverAllowed && node.effectiveEnabled && node.hovered &&
                             (tb->hoveredTab == static_cast<int>(i))};
                if (AnimateScalar(tb->tabHoverMix[i], h ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
                    geometryDirty_ = true;
                }
            }
        }
    }

    if (HasFocusedTextInput()) {
        caretBlinkTimer_ += deltaTime;
        if (caretBlinkTimer_ >= 0.5f) {
            caretBlinkTimer_ = std::fmod(caretBlinkTimer_, 0.5f);
            caretVisible_ = !caretVisible_;
            geometryDirty_ = true;
        }
    } else {
        caretBlinkTimer_ = 0.0f;
        caretVisible_ = true;
    }

    if (!toasts_.empty()) {
        for (auto& t : toasts_) {
            const float prevAge{t.ageSec};
            t.ageSec += deltaTime;
            const bool inFadeIn{t.ageSec < 0.22f || prevAge < 0.22f};
            const bool inFadeOut{t.ageSec >= (t.durationSec - 0.36f)};
            if (inFadeIn || inFadeOut) {
                geometryDirty_ = true;
            }
        }
        const size_t beforeCount{toasts_.size()};
        std::erase_if(toasts_, [](const QueuedToast& t) { return t.ageSec >= t.durationSec; });
        if (toasts_.size() != beforeCount) {
            geometryDirty_ = true;
        }
    }

    if (loadingState_.active) {
        if (!loadingState_.isError && !loadingState_.fadingOut) {
            loadingState_.elapsedSec += deltaTime;
        }
        if (loadingState_.fraction < 0.0f) {
            geometryDirty_ = true;
        } else {
            const float target{std::clamp(loadingState_.fraction, 0.0f, 1.0f)};
            if (std::abs(loadingState_.visualFraction - target) > 1e-3f) {
                loadingState_.visualFraction +=
                    (target - loadingState_.visualFraction) * std::clamp(deltaTime * 10.0f, 0.0f, 1.0f);
                if (std::abs(loadingState_.visualFraction - target) <= 1e-3f) {
                    loadingState_.visualFraction = target;
                }
                geometryDirty_ = true;
            }
            if (loadingState_.autoFadeOnComplete && !loadingState_.isError && target >= 0.999f &&
                loadingState_.visualFraction >= 0.999f) {
                loadingState_.fadingOut = true;
            }
        }
        if (loadingState_.fadingOut) {
            loadingState_.alpha = std::max(0.0f, loadingState_.alpha - deltaTime * 3.0f);
            geometryDirty_ = true;
            if (loadingState_.alpha <= 0.001f) {
                loadingState_.active = false;
                loadingState_.fadingOut = false;
            }
        }
        if (AnimateScalar(loadingState_.actionBtnHoverMix, loadingState_.actionBtnHovered ? 1.0f : 0.0f,
                          style_.hoverTransitionSpeed, deltaTime)) {
            geometryDirty_ = true;
        }
    }

    if (!modalQueue_.empty()) {
        auto& modal{modalQueue_.front()};
        for (size_t i{0}; i < modal.buttonHoverMix.size(); ++i) {
            const bool h{hoverAllowed && (modal.hoveredButton == static_cast<int>(i))};
            if (AnimateScalar(modal.buttonHoverMix[i], h ? 1.0f : 0.0f, style_.hoverTransitionSpeed, deltaTime)) {
                geometryDirty_ = true;
            }
        }
    }
}

bool UiContext::ProcessToastInput(const UiInputState& input) {
    if (toasts_.empty() || !input.mouseReleased) {
        return false;
    }
    for (auto it{toasts_.begin()}; it != toasts_.end(); ++it) {
        if (it->dismissible && it->cardRect.Contains(input.mouseX, input.mouseY)) {
            toasts_.erase(it);
            geometryDirty_ = true;
            return true;
        }
    }
    return false;
}

bool UiContext::ProcessLoadingScreenInput(const UiInputState& input) {
    if (!loadingState_.active) {
        return false;
    }
    const bool hasAction{loadingState_.cancelable || loadingState_.isError};
    const bool hovered{hasAction && loadingState_.actionBtnRect.w > 0.0f &&
                       loadingState_.actionBtnRect.Contains(input.mouseX, input.mouseY)};
    if (hovered != loadingState_.actionBtnHovered) {
        loadingState_.actionBtnHovered = hovered;
        geometryDirty_ = true;
    }
    if (hovered) {
        desiredCursor_ = UiCursor::Hand;
    }

    if (input.escapePressed) {
        if (loadingState_.isError) {
            HideLoadingScreen(true);
            return true;
        }
        if (loadingState_.cancelable) {
            auto cb{std::move(loadingState_.onCancel)};
            HideLoadingScreen(true);
            if (cb) {
                cb();
            }
            return true;
        }
    }

    if (input.mouseReleased && hovered) {
        if (loadingState_.isError) {
            auto cb{std::move(loadingState_.onRetry)};
            if (cb) {
                loadingState_.isError = false;
                geometryDirty_ = true;
                cb();
            } else {
                HideLoadingScreen(true);
            }
            return true;
        }
        if (loadingState_.cancelable) {
            auto cb{std::move(loadingState_.onCancel)};
            HideLoadingScreen(true);
            if (cb) {
                cb();
            }
            return true;
        }
    }

    return loadingState_.mode == LoadingMode::FullscreenModal ||
           loadingState_.cardRect.Contains(input.mouseX, input.mouseY);
}

bool UiContext::HasFocusedTextInput() const noexcept {
    if (!focusedWidgetId_.IsValid()) {
        return false;
    }
    const UiNode* n{GetNode(focusedWidgetId_)};
    return n && n->visible && n->effectiveEnabled && n->kind == UiNodeKind::TextInput;
}

bool UiContext::WantsKeyboard() const noexcept {
    return HasOpenModal() || HasFocusedTextInput();
}

void UiContext::ApplySliderValue(UiId id, SliderData& sl, float nextVal) {
    nextVal = std::clamp(nextVal, sl.minVal, sl.maxVal);
    if (sl.step > 0.0f) {
        nextVal = std::clamp(sl.minVal + std::round((nextVal - sl.minVal) / sl.step) * sl.step, sl.minVal, sl.maxVal);
    }
    if (std::abs(nextVal - sl.value) > 1e-6f) {
        sl.value = nextVal;
        if (sl.bind) {
            *sl.bind = nextVal;
        }
        sl.valueCache.Invalidate();
        MarkDirty(id, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
        if (sl.onChange) {
            sl.onChange(nextVal);
        }
    }
}

void UiContext::ProcessKeyboardNavigation(const UiInputState& input) {
    auto isFocusable = [](UiNodeKind k) noexcept {
        return k == UiNodeKind::Button || k == UiNodeKind::Checkbox || k == UiNodeKind::Toggle ||
               k == UiNodeKind::Option || k == UiNodeKind::OptionGroup || k == UiNodeKind::Slider ||
               k == UiNodeKind::Dropdown || k == UiNodeKind::ColorPicker || k == UiNodeKind::Section ||
               k == UiNodeKind::TabBar || k == UiNodeKind::TextInput;
    };

    if (input.tabPressed) {
        std::vector<UiId> focusables;
        auto collect = [&](auto& self, UiId nodeId) -> void {
            const UiNode* n{GetNode(nodeId)};
            if (!n || !n->visible || !n->effectiveEnabled) {
                return;
            }
            if (isFocusable(n->kind)) {
                focusables.push_back(nodeId);
            }
            if (const auto* s = std::get_if<SectionData>(&n->payload); s && !s->open) {
                return;
            }
            if (const auto* p = std::get_if<PanelData>(&n->payload); p && !p->open) {
                return;
            }
            if (const auto* g = std::get_if<GroupData>(&n->payload); g && !g->open) {
                return;
            }
            UiId ch{n->firstChild};
            while (ch.IsValid()) {
                self(self, ch);
                const UiNode* c{GetNode(ch)};
                ch = c ? c->nextSibling : UiId{};
            }
        };

        UiId modalDialogRoot{};
        for (auto it{topLevelRoots_.rbegin()}; it != topLevelRoots_.rend(); ++it) {
            const UiNode* r{GetNode(*it)};
            if (r && r->visible && r->kind == UiNodeKind::Dialog && std::get<DialogData>(r->payload).modal) {
                modalDialogRoot = *it;
                break;
            }
        }

        if (modalDialogRoot.IsValid()) {
            collect(collect, modalDialogRoot);
        } else {
            for (auto it{topLevelRoots_.rbegin()}; it != topLevelRoots_.rend(); ++it) {
                const UiNode* r{GetNode(*it)};
                if (r && r->visible && r->kind != UiNodeKind::Badge && r->kind != UiNodeKind::LoadingBanner) {
                    collect(collect, *it);
                    if (!focusables.empty()) {
                        break;
                    }
                }
            }
        }

        if (!focusables.empty()) {
            auto curIt{std::find(focusables.begin(), focusables.end(), focusedWidgetId_)};
            if (curIt == focusables.end()) {
                focusedWidgetId_ = input.shiftHeld ? focusables.back() : focusables.front();
            } else {
                const size_t idx{static_cast<size_t>(std::distance(focusables.begin(), curIt))};
                const size_t nextIdx{input.shiftHeld ? ((idx == 0) ? (focusables.size() - 1) : (idx - 1))
                                                     : ((idx + 1) % focusables.size())};
                focusedWidgetId_ = focusables[nextIdx];
            }
            focusRingVisible_ = true;
            geometryDirty_ = true;
        }
    }

    if (!focusedWidgetId_.IsValid()) {
        return;
    }
    UiNode* focused{GetNode(focusedWidgetId_)};
    if (!focused || !focused->visible || !focused->effectiveEnabled) {
        focusedWidgetId_ = {};
        focusRingVisible_ = false;
        return;
    }

    if (input.spacePressed || input.enterPressed) {
        if (auto* b = std::get_if<ButtonData>(&focused->payload)) {
            if (b->onClick) {
                b->onClick();
            }
        } else if (auto* cb = std::get_if<CheckboxData>(&focused->payload)) {
            cb->value = !cb->value;
            if (cb->bind) {
                *cb->bind = cb->value;
            }
            geometryDirty_ = true;
            if (cb->onChange) {
                cb->onChange(cb->value);
            }
        } else if (auto* tg = std::get_if<ToggleData>(&focused->payload)) {
            tg->value = !tg->value;
            if (tg->bind) {
                *tg->bind = tg->value;
            }
            geometryDirty_ = true;
            if (tg->onChange) {
                tg->onChange(tg->value);
            }
        } else if (auto* o = std::get_if<OptionData>(&focused->payload)) {
            o->selected = true;
            geometryDirty_ = true;
            if (o->onSelect) {
                o->onSelect();
            }
        } else if (auto* s = std::get_if<SectionData>(&focused->payload)) {
            s->open = !s->open;
            MarkDirty(focusedWidgetId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    }

    if (input.leftPressed || input.rightPressed) {
        const float dir{input.rightPressed ? 1.0f : -1.0f};
        if (auto* sl = std::get_if<SliderData>(&focused->payload)) {
            const float step{(sl->step > 0.0f) ? sl->step : (sl->maxVal - sl->minVal) * 0.05f};
            ApplySliderValue(focusedWidgetId_, *sl, sl->value + dir * step);
        } else if (auto* og = std::get_if<OptionGroupData>(&focused->payload); !og->options.empty()) {
            const size_t n{og->options.size()};
            const size_t cur{(og->selectedIndex < n) ? og->selectedIndex : 0u};
            const size_t next{input.rightPressed ? ((cur + 1) % n) : ((cur == 0) ? (n - 1) : (cur - 1))};
            og->selectedIndex = next;
            if (og->bind) {
                *og->bind = next;
            }
            geometryDirty_ = true;
            if (og->onChange) {
                og->onChange(next);
            }
        } else if (auto* tb = std::get_if<TabBarData>(&focused->payload); !tb->tabRects.empty()) {
            const size_t n{tb->tabRects.size()};
            const size_t cur{(tb->activeTab < n) ? tb->activeTab : 0u};
            const size_t next{input.rightPressed ? ((cur + 1) % n) : ((cur == 0) ? (n - 1) : (cur - 1))};
            if (tb->activeTab != next) {
                tb->activeTab = next;
                if (tb->bind) {
                    *tb->bind = next;
                }
                MarkDirty(focusedWidgetId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                if (tb->onChange) {
                    tb->onChange(next);
                }
            }
        }
    }

    if (auto* ti = std::get_if<TextInputData>(&focused->payload)) {
        bool textChanged{false};
        bool caretMoved{false};
        auto insertUtf8 = [&](std::string_view ins) {
            if (ins.empty()) {
                return;
            }
            if (ti->selectAll) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
            }
            const size_t room{(ti->maxLength > ti->text.size()) ? (ti->maxLength - ti->text.size()) : 0u};
            const std::string_view clipped{ins.substr(0, room)};
            if (!clipped.empty()) {
                ti->cursorPos = std::min(ti->cursorPos, ti->text.size());
                ti->text.insert(ti->cursorPos, clipped);
                ti->cursorPos += clipped.size();
                textChanged = true;
            }
        };

        if (!input.textInputUtf8.empty()) {
            insertUtf8(input.textInputUtf8);
        }
        std::string pasteStr{input.pasteTextUtf8};
        if (pasteStr.empty() && input.selectAllPressed) {
            ti->selectAll = true;
            caretMoved = true;
        }
        if (!pasteStr.empty()) {
            insertUtf8(pasteStr);
        }
        if (input.copyPressed && setClipboard_) {
            setClipboard_(ti->text);
        }
        if (input.cutPressed) {
            if (setClipboard_) {
                setClipboard_(ti->text);
            }
            if (!ti->text.empty()) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
                textChanged = true;
            }
        }
        if (input.backspacePressed) {
            if (ti->selectAll) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
                textChanged = true;
            } else if (ti->cursorPos > 0) {
                const size_t prev{PrevUtf8Offset(ti->text, ti->cursorPos)};
                ti->text.erase(prev, ti->cursorPos - prev);
                ti->cursorPos = prev;
                textChanged = true;
            }
        }
        if (input.deletePressed) {
            if (ti->selectAll) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
                textChanged = true;
            } else if (ti->cursorPos < ti->text.size()) {
                const size_t next{NextUtf8Offset(ti->text, ti->cursorPos)};
                ti->text.erase(ti->cursorPos, next - ti->cursorPos);
                textChanged = true;
            }
        }
        if (input.leftPressed) {
            ti->selectAll = false;
            ti->cursorPos = PrevUtf8Offset(ti->text, ti->cursorPos);
            caretMoved = true;
        }
        if (input.rightPressed) {
            ti->selectAll = false;
            ti->cursorPos = NextUtf8Offset(ti->text, ti->cursorPos);
            caretMoved = true;
        }
        if (input.homePressed) {
            ti->selectAll = false;
            ti->cursorPos = 0;
            caretMoved = true;
        }
        if (input.endPressed) {
            ti->selectAll = false;
            ti->cursorPos = ti->text.size();
            caretMoved = true;
        }
        if (textChanged) {
            if (ti->bind) {
                *ti->bind = ti->text;
            }
            ti->textCache.Invalidate();
            caretVisible_ = true;
            caretBlinkTimer_ = 0.0f;
            MarkDirty(focusedWidgetId_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
            if (ti->onChange) {
                ti->onChange(ti->text);
            }
        } else if (caretMoved) {
            caretVisible_ = true;
            caretBlinkTimer_ = 0.0f;
            geometryDirty_ = true;
        }
        if (input.enterPressed && ti->onSubmit) {
            auto submitCb{ti->onSubmit};
            const std::string textCopy{ti->text};
            submitCb(textCopy);
        }
    }
}

} // namespace bgl::ui
