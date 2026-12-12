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

} // namespace bgl::ui
