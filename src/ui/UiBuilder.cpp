/**
 * @file UiBuilder.cpp
 * @brief Retained-mode geometry batch builder and SDF primitive emitters.
 */
#include "ui/UiContext.hpp"
#include "ui/UiTreeHelpers.hpp"
#include <algorithm>
#include <cmath>

namespace bgl::ui {

void UiContext::FlushDrawCommand(bool hasScissor, const UiRect& scissorRect) {
    const uint32_t currentIdxCount{static_cast<uint32_t>(indices_.size())};
    if (currentIdxCount <= batchStartIndex_) {
        return;
    }
    drawCmds_.push_back(DrawCommand{.firstIndex = batchStartIndex_,
                                    .indexCount = currentIdxCount - batchStartIndex_,
                                    .fontSlot = batchFontSlot_,
                                    .hasScissor = hasScissor,
                                    .scissorRect = scissorRect});
    batchStartIndex_ = currentIdxCount;
}

void UiContext::SetActiveBatchFont(uint32_t fontSlot, bool hasScissor, const UiRect& scissorRect) {
    const uint32_t resolved{(fontSlot < fontSlots_.size() && fontSlots_[fontSlot].ready) ? fontSlot : 0u};
    if (resolved != batchFontSlot_) {
        FlushDrawCommand(hasScissor, scissorRect);
        batchFontSlot_ = resolved;
    }
}

void UiContext::RebuildGeometry() {
    vertices_.clear();
    indices_.clear();
    overlayVertices_.clear();
    overlayIndices_.clear();
    drawCmds_.clear();
    batchStartIndex_ = 0u;
    batchFontSlot_ = 0u;

    const UiRect fullVp{0.0f, 0.0f, static_cast<float>(viewportWidth_), static_cast<float>(viewportHeight_)};

    UiId topModalDialogId{};
    for (const UiId rootId : topLevelRoots_) {
        const UiNode* root{GetNode(rootId)};
        if (!root || !root->visible) {
            continue;
        }
        if (root->kind == UiNodeKind::Dialog && std::get<DialogData>(root->payload).modal) {
            topModalDialogId = rootId;
            continue;
        }
        if (root->kind == UiNodeKind::LoadingBanner) {
            EmitLoadingBannerNode(*root);
            continue;
        }
        if (root->kind == UiNodeKind::Badge) {
            // Badges render in overlay pass above windows
            const auto& b{std::get<BadgeData>(root->payload)};
            const float hoverMix{root->hoverMix};
            const glm::vec4 bg{glm::mix(style_.popupBg, style_.widgetHover, hoverMix * 0.45f)};
            EmitPanelCard(overlayVertices_, overlayIndices_, root->rect, 5.0f, bg, b.accentColor, false,
                          1.25f + 0.35f * hoverMix);
            EmitRoundedBox(overlayVertices_, overlayIndices_, root->rect.x + 5.0f, root->rect.y + 6.0f, 6.0f, 8.0f,
                           3.0f, b.accentColor, glm::vec4{0.0f}, 0.0f, false);
            EmitCachedText(overlayVertices_, overlayIndices_, b.textCache, root->rect.x + 14.0f, root->rect.y + 3.0f,
                           style_.textPrimary);
            continue;
        }
        EmitNodeTree(rootId, false, fullVp);
    }

    if (topModalDialogId.IsValid()) {
        SetActiveBatchFont(0u, false, fullVp);
        EmitRect(vertices_, indices_, 0.0f, 0.0f, fullVp.w, fullVp.h, style_.modalBackdrop);
        EmitNodeTree(topModalDialogId, false, fullVp);
    }

    EmitToastOverlays();

    // Popups above windows/dialogs/toasts
    if (modalQueue_.empty() && (!loadingState_.active || loadingState_.mode != LoadingMode::FullscreenModal)) {
        EmitColorPickerPopup();
        EmitDropdownPopup();
        EmitContextMenu();
    }

    EmitFocusRing();

    if (!modalQueue_.empty()) {
        EmitModalOverlay();
    }
    if (loadingState_.active) {
        EmitLoadingScreenOverlay();
    }

    EmitTooltipOverlay();

    FlushOverlayBatch();
    FlushDrawCommand(false, UiRect{});

    geometryDirty_ = false;
    gpuDirty_ = true;
    ++rebuildCount_;
}

void UiContext::FlushOverlayBatch() {
    if (overlayVertices_.empty() || overlayIndices_.empty()) {
        return;
    }
    SetActiveBatchFont(0u, false, UiRect{});
    const uint32_t baseVertex{static_cast<uint32_t>(vertices_.size())};
    vertices_.insert(vertices_.end(), overlayVertices_.begin(), overlayVertices_.end());
    for (const uint32_t idx : overlayIndices_) {
        indices_.push_back(baseVertex + idx);
    }
    overlayVertices_.clear();
    overlayIndices_.clear();
}

void UiContext::EmitNodeTree(UiId id, bool hasClip, const UiRect& clipRect) {
    UiNode* node{GetNode(id)};
    if (!node || !node->visible) {
        return;
    }

    EnsureNodeTextCaches(*node, node->rect.w);
    SetActiveBatchFont(node->effectiveFontSlot, hasClip, clipRect);
    EmitNodeSelf(*node);

    if ((node->kind == UiNodeKind::Panel && !std::get<PanelData>(node->payload).open) ||
        (node->kind == UiNodeKind::Section && !std::get<SectionData>(node->payload).open) ||
        (node->kind == UiNodeKind::Group && !std::get<GroupData>(node->payload).open) ||
        (node->kind == UiNodeKind::TreeNode && !std::get<TreeNodeData>(node->payload).expanded)) {
        return;
    }

    if (node->kind == UiNodeKind::ScrollArea) {
        const auto& sc{std::get<ScrollData>(node->payload)};
        FlushDrawCommand(hasClip, clipRect);
        const UiRect nextClip{hasClip ? UiRect::Intersect(clipRect, sc.effectiveClip) : sc.effectiveClip};

        UiId ch{node->firstChild};
        while (ch.IsValid()) {
            const UiId nx{GetNode(ch) ? GetNode(ch)->nextSibling : UiId{}};
            EmitNodeTree(ch, true, nextClip);
            ch = nx;
        }
        FlushDrawCommand(true, nextClip);

        // Emit scrollbar track & thumb unclipped by inner scroll area
        SetActiveBatchFont(node->effectiveFontSlot, hasClip, clipRect);
        const float maxScroll{std::max(0.0f, sc.contentHeight - node->rect.h)};
        if (maxScroll > 1.0f) {
            const float trackX{node->rect.x + node->rect.w - 7.0f};
            const float trackY{node->rect.y + 4.0f};
            const float trackH{std::max(12.0f, node->rect.h - 8.0f)};
            EmitRoundedBox(vertices_, indices_, trackX, trackY, 4.0f, trackH, 2.0f, style_.sliderTrack, glm::vec4{0.0f},
                           0.0f, false);
            const float thumbMix{(activeScrollbarId_ == id) ? 1.0f : sc.thumbHoverMix};
            EmitRoundedBox(vertices_, indices_, trackX, sc.thumbRect.y, 4.0f, sc.thumbRect.h, 2.0f,
                           glm::mix(style_.windowBorder, style_.accent, thumbMix), glm::vec4{0.0f}, 0.0f, false);
        }
        return;
    }

    if (node->kind == UiNodeKind::TabBar) {
        const auto& tb{std::get<TabBarData>(node->payload)};
        size_t pageIdx{0};
        UiId ch{node->firstChild};
        while (ch.IsValid()) {
            const UiNode* c{GetNode(ch)};
            if (c && c->kind == UiNodeKind::TabPage && c->visible) {
                if (pageIdx == tb.activeTab) {
                    EmitNodeTree(ch, hasClip, clipRect);
                    break;
                }
                ++pageIdx;
            }
            ch = c ? c->nextSibling : UiId{};
        }
        return;
    }

    UiId ch{node->firstChild};
    while (ch.IsValid()) {
        const UiId nx{GetNode(ch) ? GetNode(ch)->nextSibling : UiId{}};
        EmitNodeTree(ch, hasClip, clipRect);
        ch = nx;
    }
}

void UiContext::EmitNodeSelf(const UiNode& node) {
    const float glow{std::clamp(node.hoverMix * style_.hoverGlowStrength, 0.0f, 1.0f)};
    const bool dimmed{!node.effectiveEnabled};

    switch (node.kind) {
    case UiNodeKind::Window:
        EmitWindowNode(node, dimmed);
        break;
    case UiNodeKind::Dialog:
        EmitDialogNode(node, dimmed);
        break;
    case UiNodeKind::Panel:
        EmitPanelNode(node, glow, dimmed);
        break;
    case UiNodeKind::Section:
        EmitSectionNode(node);
        break;
    case UiNodeKind::Container:
        EmitContainerNode(node, glow);
        break;
    case UiNodeKind::Group:
        EmitGroupNode(node, glow, dimmed);
        break;
    case UiNodeKind::ScrollArea:
        EmitScrollAreaNode(node);
        break;
    case UiNodeKind::Label:
        EmitLabelNode(node, dimmed);
        break;
    case UiNodeKind::Separator:
        EmitSeparatorNode(node);
        break;
    case UiNodeKind::Button:
        EmitButtonNode(node, dimmed);
        break;
    case UiNodeKind::Checkbox:
        EmitCheckboxNode(node, dimmed);
        break;
    case UiNodeKind::Toggle:
        EmitToggleNode(node, glow, dimmed);
        break;
    case UiNodeKind::Option:
        EmitOptionNode(node, glow, dimmed);
        break;
    case UiNodeKind::OptionGroup:
        EmitOptionGroupNode(node, dimmed);
        break;
    case UiNodeKind::Slider:
        EmitSliderNode(node, dimmed);
        break;
    case UiNodeKind::Dropdown:
        EmitDropdownNode(node, dimmed);
        break;
    case UiNodeKind::ColorPicker:
        EmitColorPickerNode(node, dimmed);
        break;
    case UiNodeKind::Progress:
        EmitProgressNode(node, dimmed);
        break;
    case UiNodeKind::Sparkline:
        EmitSparklineNode(node, dimmed);
        break;
    case UiNodeKind::TabBar:
        EmitTabBarNode(node, dimmed);
        break;
    case UiNodeKind::TextInput:
        EmitTextInputNode(node, glow, dimmed);
        break;
    case UiNodeKind::Vec3Edit:
        EmitVec3EditNode(node, dimmed);
        break;
    case UiNodeKind::TreeNode:
        EmitTreeNode(node, dimmed);
        break;
    default:
        break;
    }
}

void UiContext::EmitQuad(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                         const glm::vec2& uvMin, const glm::vec2& uvMax, const glm::vec4& color, float isSdf,
                         const glm::vec4& sdfRect, const glm::vec4& auxColor) const {
    const uint32_t base{static_cast<uint32_t>(verts.size())};
    verts.push_back(UiVertex{{x, y}, {uvMin.x, uvMin.y}, color, sdfRect, auxColor, isSdf});
    verts.push_back(UiVertex{{x + w, y}, {uvMax.x, uvMin.y}, color, sdfRect, auxColor, isSdf});
    verts.push_back(UiVertex{{x + w, y + h}, {uvMax.x, uvMax.y}, color, sdfRect, auxColor, isSdf});
    verts.push_back(UiVertex{{x, y + h}, {uvMin.x, uvMax.y}, color, sdfRect, auxColor, isSdf});
    tree_detail::AppendQuadIndices(idxs, base);
}

void UiContext::EmitRect(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                         const glm::vec4& color) const {
    const auto& slot{FontSlotAt(batchFontSlot_)};
    const glm::vec2 whiteUV{(slot.ready && slot.atlas) ? slot.atlas->GetWhitePixelUV() : glm::vec2{0.0f, 0.0f}};
    EmitQuad(verts, idxs, x, y, w, h, whiteUV, whiteUV, color, 0.0f);
}

void UiContext::EmitRoundedBox(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w,
                               float h, float radius, const glm::vec4& fill, const glm::vec4& border, float borderWidth,
                               bool frostedGlass) const {
    const float hw{std::max(0.5f, w * 0.5f)};
    const float hh{std::max(0.5f, h * 0.5f)};
    constexpr float kPad{1.5f};
    const glm::vec4 sdfRect{hw, hh, radius, borderWidth};
    EmitQuad(verts, idxs, x - kPad, y - kPad, w + 2.0f * kPad, h + 2.0f * kPad, {-hw - kPad, -hh - kPad},
             {hw + kPad, hh + kPad}, fill, frostedGlass ? 4.0f : 2.0f, sdfRect, border);
}

void UiContext::EmitShadowBox(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w,
                              float h, float radius, float blurRadius, const glm::vec4& shadowColor) const {
    const float hw{std::max(0.5f, w * 0.5f)};
    const float hh{std::max(0.5f, h * 0.5f)};
    const float pad{std::max(2.0f, blurRadius)};
    const glm::vec4 sdfRect{hw, hh, radius, pad};
    EmitQuad(verts, idxs, x - pad, y - pad, w + 2.0f * pad, h + 2.0f * pad, {-hw - pad, -hh - pad},
             {hw + pad, hh + pad}, shadowColor, 3.0f, sdfRect, glm::vec4{0.0f});
}

void UiContext::EmitPanelCard(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const UiRect& rect,
                              float radius, const glm::vec4& bg, const glm::vec4& border, bool frosted,
                              float borderWidth) const {
    EmitShadowBox(verts, idxs, rect.x, rect.y + 3.0f, rect.w, rect.h, radius, style_.shadowBlur,
                  WithAlpha(style_.shadowColor, style_.shadowColor.a * (bg.a > 0.0f ? bg.a : 1.0f)));
    EmitRoundedBox(verts, idxs, rect.x, rect.y, rect.w, rect.h, radius, bg, border, borderWidth, frosted);
}

void UiContext::EmitHoverHighlight(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const UiRect& rect,
                                   float hoverMix, float radius) const {
    if (hoverMix <= 0.01f || style_.hoverGlowStrength <= 0.001f) {
        return;
    }
    const float glow{std::clamp(hoverMix * style_.hoverGlowStrength, 0.0f, 1.5f)};
    const glm::vec4 tint{WithAlpha(style_.hoverHighlight, style_.hoverHighlight.a * glow)};
    const glm::vec4 rim{WithAlpha(style_.hoverBorder, style_.hoverBorder.a * 0.60f * glow)};
    EmitRoundedBox(verts, idxs, rect.x, rect.y, rect.w, rect.h, radius, tint, rim, 1.0f, false);
}

void UiContext::EmitProgressTrack(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const UiRect& trackRect,
                                  float fraction, const glm::vec4& accentColor, float alpha, float hoverMix) const {
    const float radius{std::min(style_.widgetRadius, trackRect.h * 0.5f)};
    const glm::vec4 trackFill{WithAlpha(style_.sliderTrack, style_.sliderTrack.a * alpha)};
    const glm::vec4 trackBorder{
        WithAlpha(glm::mix(style_.windowBorder, style_.accent, hoverMix), (0.68f + 0.25f * hoverMix) * alpha)};
    EmitRoundedBox(verts, idxs, trackRect.x, trackRect.y, trackRect.w, trackRect.h, radius, trackFill, trackBorder,
                   1.0f + 0.35f * hoverMix, false);

    if (fraction < 0.0f) {
        const float cycle{std::fmod(timeSec_ * 0.85f, 1.0f)};
        const float travel{0.5f - 0.5f * std::cos(cycle * 6.2831853f)};
        const float segW{std::max(trackRect.h * 1.4f, trackRect.w * 0.28f)};
        const float segX{trackRect.x + travel * std::max(0.0f, trackRect.w - segW)};
        EmitRoundedBox(verts, idxs, segX, trackRect.y, segW, trackRect.h, radius, accentColor, glm::vec4{0.0f}, 0.0f,
                       false);
        return;
    }

    const float clamped{std::clamp(fraction, 0.0f, 1.0f)};
    if (clamped > 0.002f) {
        const float fillW{std::max(std::min(trackRect.w, trackRect.h * 0.7f), trackRect.w * clamped)};
        EmitRoundedBox(verts, idxs, trackRect.x, trackRect.y, fillW, trackRect.h, radius, accentColor, glm::vec4{0.0f},
                       0.0f, false);
        if (fillW > 10.0f && trackRect.h >= 10.0f) {
            EmitRoundedBox(verts, idxs, trackRect.x + 2.0f, trackRect.y + 1.5f, fillW - 4.0f, 3.0f, 1.5f,
                           glm::vec4{1.0f, 1.0f, 1.0f, (0.22f + 0.14f * hoverMix) * alpha}, glm::vec4{0.0f}, 0.0f,
                           false);
        }
    }
}

void UiContext::EmitLineSegment(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const glm::vec2& a,
                                const glm::vec2& b, float thickness, const glm::vec4& color) const {
    const glm::vec2 delta{b - a};
    const float len{glm::length(delta)};
    if (len < 1e-4f) {
        return;
    }
    const glm::vec2 dir{delta / len};
    const glm::vec2 perp{-dir.y, dir.x};
    const glm::vec2 offset{perp * (thickness * 0.5f)};

    const uint32_t base{static_cast<uint32_t>(verts.size())};
    verts.push_back(UiVertex{a - offset, {0.0f, 0.0f}, color, glm::vec4{0.0f}, glm::vec4{0.0f}, 0.0f});
    verts.push_back(UiVertex{b - offset, {1.0f, 0.0f}, color, glm::vec4{0.0f}, glm::vec4{0.0f}, 0.0f});
    verts.push_back(UiVertex{b + offset, {1.0f, 1.0f}, color, glm::vec4{0.0f}, glm::vec4{0.0f}, 0.0f});
    verts.push_back(UiVertex{a + offset, {0.0f, 1.0f}, color, glm::vec4{0.0f}, glm::vec4{0.0f}, 0.0f});
    tree_detail::AppendQuadIndices(idxs, base);
}

void UiContext::EmitCachedText(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const CachedText& cache,
                               float x, float y, const glm::vec4& color, bool dimmed, const glm::vec4& outlineColor,
                               float outlineWidth) {
    if (cache.quads.empty()) {
        return;
    }
    const glm::vec4 effCol{dimmed ? WithAlpha(color, color.a * 0.45f) : color};
    const bool hasOutline{outlineWidth > 0.001f && outlineColor.a > 0.001f};
    const glm::vec4 sdfRect{hasOutline ? glm::vec4{outlineWidth, 1.0f, 0.0f, 0.0f} : glm::vec4{0.0f}};
    const glm::vec4 auxCol{hasOutline ? (dimmed ? WithAlpha(outlineColor, outlineColor.a * 0.45f) : outlineColor)
                                      : glm::vec4{0.0f}};
    for (const auto& q : cache.quads) {
        const glm::vec4 qCol{(cache.richText && q.color != glm::vec4{1.0f})
                                 ? (dimmed ? WithAlpha(q.color, q.color.a * 0.45f) : q.color)
                                 : effCol};
        EmitQuad(verts, idxs, x + q.posMin.x, y + q.posMin.y, q.posMax.x - q.posMin.x, q.posMax.y - q.posMin.y, q.uvMin,
                 q.uvMax, qCol, 1.0f, sdfRect, auxCol);
    }
}

void UiContext::EmitIcon(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, font::UiIcon icon, float x, float y,
                         float size, const glm::vec4& color, uint32_t fontSlot) const {
    if (icon == font::UiIcon::None || size <= 0.0f) {
        return;
    }
    const auto& slot{FontSlotAt(fontSlot)};
    if (!slot.ready || !slot.atlas) {
        return;
    }
    const font::IconUvRect uv{slot.atlas->GetIconUV(icon)};
    EmitQuad(verts, idxs, x, y, size, size, uv.uvMin, uv.uvMax, color, 1.0f);
}

void UiContext::EmitTextImmediate(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, std::string_view text,
                                  float x, float y, const glm::vec4& color, float scale) {
    auto& slot{FontSlotAt(batchFontSlot_)};
    if (!slot.ready || !slot.atlas || text.empty()) {
        return;
    }
    const font::TextLayout layout{
        font::TextShaper::Shape(*slot.atlas, text, x, y, color, EffectiveTextScale(batchFontSlot_, scale))};
    for (const auto& q : layout.quads) {
        EmitQuad(verts, idxs, q.posMin.x, q.posMin.y, q.posMax.x - q.posMin.x, q.posMax.y - q.posMin.y, q.uvMin,
                 q.uvMax, q.color, 1.0f);
    }
}

void UiContext::EmitFocusRing() {
    if (!focusRingVisible_ || !focusedWidgetId_.IsValid() || HasOpenModal()) {
        return;
    }
    const UiNode* focused{GetNode(focusedWidgetId_)};
    if (!focused || !focused->visible || !focused->effectiveEnabled || focused->rect.w <= 0.0f ||
        focused->rect.h <= 0.0f) {
        return;
    }
    const UiRect r{focused->rect};
    EmitRoundedBox(overlayVertices_, overlayIndices_, r.x - 2.0f, r.y - 2.0f, r.w + 4.0f, r.h + 4.0f,
                   style_.widgetRadius + 2.0f, glm::vec4{0.0f}, WithAlpha(style_.accent, 0.92f), 2.0f, false);
}

} // namespace bgl::ui
