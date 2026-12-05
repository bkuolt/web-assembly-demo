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
    for (auto& slot : nodes_) {
        if (!slot.alive || !slot.node.visible) {
            continue;
        }
        UiNode& node{slot.node};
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
        activeButtonId_ = {};
        activeSliderId_ = {};
        activeScrollbarId_ = {};
        activeDropdownScrollId_ = {};
        activeColorSvId_ = {};
        activeColorHueId_ = {};
        activeModalPressedBtn_ = -1;
    }

    if (hoveredId_.IsValid()) {
        ClearHoverRecursive(hoveredId_);
        hoveredId_ = {};
    }

    if (HasOpenModal()) {
        wantsMouse_ = true;
        ProcessModalInput(input);
        return;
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
        if (UiNode* winNode{GetNode(activeDragWindowId_)}; winNode && winNode->kind == UiNodeKind::Window) {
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

    if (activeSliderId_.IsValid()) {
        if (UiNode* slNode{GetNode(activeSliderId_)}; slNode && slNode->kind == UiNodeKind::Slider) {
            auto& sl{std::get<SliderData>(slNode->payload)};
            if (input.mouseDown || input.mouseReleased) {
                constexpr float kPadX{5.0f};
                const float span{std::max(1.0f, sl.trackRect.w - 2.0f * kPadX)};
                const float t{std::clamp((input.mouseX - (sl.trackRect.x + kPadX)) / span, 0.0f, 1.0f)};
                float nextVal{sl.minVal + t * (sl.maxVal - sl.minVal)};
                if (sl.step > 0.0f) {
                    nextVal = std::clamp(sl.minVal + std::round((nextVal - sl.minVal) / sl.step) * sl.step, sl.minVal,
                                         sl.maxVal);
                }
                if (std::abs(nextVal - sl.value) > 1e-6f) {
                    sl.value = nextVal;
                    if (sl.bind) {
                        *sl.bind = nextVal;
                    }
                    sl.valueCache.Invalidate();
                    MarkDirty(activeSliderId_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
                    if (sl.onChange) {
                        sl.onChange(nextVal);
                    }
                }
            }
            if (!input.mouseDown || input.mouseReleased) {
                activeSliderId_ = {};
            }
            wantsMouse_ = true;
            return;
        }
        activeSliderId_ = {};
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

    // Normal reverse-Z tree hit test
    const UiRect fullVp{0.0f, 0.0f, static_cast<float>(viewportWidth_), static_cast<float>(viewportHeight_)};
    UiId hitRoot{};
    UiId hitNode{};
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

    wantsMouse_ = hitRoot.IsValid() && GetNode(hitRoot) && GetNode(hitRoot)->kind != UiNodeKind::LoadingBanner;

    if (input.mousePressed && hitRoot.IsValid()) {
        if (const UiNode* r{GetNode(hitRoot)}; r && (r->kind == UiNodeKind::Window || r->kind == UiNodeKind::Panel)) {
            BringToFront(hitRoot);
        }
    }

    if (hitNode.IsValid()) {
        HandleNodePointer(hitNode, input);
    }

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

    int clicked{-1};
    if (input.mouseReleased && modal.hoveredButton >= 0) {
        clicked = modal.hoveredButton;
    } else if (input.escapePressed && btnCount == 1u) {
        clicked = 0;
    }

    if (clicked >= 0) {
        auto cb{std::move(modal.callback)};
        modalQueue_.erase(modalQueue_.begin());
        activeModalPressedBtn_ = -1;
        geometryDirty_ = true;
        if (cb) {
            cb(clicked);
        }
    }
    return true;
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
    case UiNodeKind::Panel: {
        auto& p{std::get<PanelData>(node->payload)};
        if (p.collapsible && p.headerRect.Contains(input.mouseX, input.mouseY) && input.mouseReleased) {
            p.open = !p.open;
            MarkDirty(id, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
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
        if (input.mousePressed) {
            activeButtonId_ = id;
            geometryDirty_ = true;
        }
        if (input.mouseReleased) {
            activeButtonId_ = {};
            geometryDirty_ = true;
            if (b.onClick) {
                b.onClick();
            }
        }
        break;
    }
    case UiNodeKind::Checkbox: {
        auto& cb{std::get<CheckboxData>(node->payload)};
        if (input.mouseReleased) {
            cb.value = !cb.value;
            if (cb.bind) {
                *cb.bind = cb.value;
            }
            geometryDirty_ = true;
            if (cb.onChange) {
                cb.onChange(cb.value);
            }
        }
        break;
    }
    case UiNodeKind::Toggle: {
        auto& tg{std::get<ToggleData>(node->payload)};
        if (input.mouseReleased) {
            tg.value = !tg.value;
            if (tg.bind) {
                *tg.bind = tg.value;
            }
            geometryDirty_ = true;
            if (tg.onChange) {
                tg.onChange(tg.value);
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
                o.onSelect();
            }
        }
        break;
    }
    case UiNodeKind::OptionGroup: {
        auto& og{std::get<OptionGroupData>(node->payload)};
        og.hoveredOption = -1;
        for (size_t i{0}; i < og.itemRects.size(); ++i) {
            if (og.itemRects[i].Contains(input.mouseX, input.mouseY)) {
                og.hoveredOption = static_cast<int>(i);
                if (input.mouseReleased && og.selectedIndex != i) {
                    og.selectedIndex = i;
                    if (og.bind) {
                        *og.bind = i;
                    }
                    geometryDirty_ = true;
                    if (og.onChange) {
                        og.onChange(i);
                    }
                }
                break;
            }
        }
        break;
    }
    case UiNodeKind::Slider: {
        auto& sl{std::get<SliderData>(node->payload)};
        if (input.mousePressed && sl.trackRect.Contains(input.mouseX, input.mouseY)) {
            activeSliderId_ = id;
            constexpr float kPadX{5.0f};
            const float span{std::max(1.0f, sl.trackRect.w - 2.0f * kPadX)};
            const float t{std::clamp((input.mouseX - (sl.trackRect.x + kPadX)) / span, 0.0f, 1.0f)};
            float nextVal{sl.minVal + t * (sl.maxVal - sl.minVal)};
            if (sl.step > 0.0f) {
                nextVal =
                    std::clamp(sl.minVal + std::round((nextVal - sl.minVal) / sl.step) * sl.step, sl.minVal, sl.maxVal);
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
    default:
        break;
    }
}

void UiContext::TickAnimations(float deltaTime) {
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
            }
        } else if (auto* lb = std::get_if<LoadingBannerData>(&node.payload)) {
            if (lb->fraction < 0.0f && lb->alpha > 0.01f) {
                geometryDirty_ = true;
            }
        }
    }

    if (loadingState_.active && loadingState_.fraction < 0.0f) {
        geometryDirty_ = true;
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

} // namespace bgl::ui
