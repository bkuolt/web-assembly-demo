/**
 * @file UiBuilder.cpp
 * @brief Retained-mode geometry batch builder and SDF primitive emitters.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bgl::ui {

namespace {

struct ResolvedBoxStyle {
    float radius{6.0f};
    glm::vec4 bg{0.0f};
    glm::vec4 border{0.0f};
    float borderWidth{1.0f};
    bool frosted{false};
};

[[nodiscard]] ResolvedBoxStyle ResolveBoxStyle(const UiStyle& style, const UiNode& node, const glm::vec4& defaultBg,
                                               const glm::vec4& defaultBorder, float defaultRadius,
                                               float defaultBorderW, bool defaultFrosted) noexcept {
    const WidgetStyle* ov{node.hasStyleOverride ? &node.styleOverride : nullptr};
    return ResolvedBoxStyle{
        .radius = (ov && ov->cornerRadius) ? *ov->cornerRadius : defaultRadius,
        .bg = (ov && ov->backgroundColor) ? *ov->backgroundColor : defaultBg,
        .border = (ov && ov->borderColor) ? *ov->borderColor : defaultBorder,
        .borderWidth = (ov && ov->borderWidth) ? *ov->borderWidth : defaultBorderW,
        .frosted = (ov && ov->frosted) ? *ov->frosted : defaultFrosted,
    };
}

} // namespace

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

    if (node->kind == UiNodeKind::Panel && !std::get<PanelData>(node->payload).open) {
        return;
    }
    if (node->kind == UiNodeKind::Section && !std::get<SectionData>(node->payload).open) {
        return;
    }
    if (node->kind == UiNodeKind::Group && !std::get<GroupData>(node->payload).open) {
        return;
    }
    if (node->kind == UiNodeKind::TreeNode && !std::get<TreeNodeData>(node->payload).expanded) {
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
    const float hoverMix{node.hoverMix};
    const float glow{std::clamp(hoverMix * style_.hoverGlowStrength, 0.0f, 1.0f)};
    const bool dimmed{!node.effectiveEnabled};
    const UiRect& r{node.rect};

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
    case UiNodeKind::Section: {
        const auto& s{std::get<SectionData>(node.payload)};
        const UiRect& hr{s.headerRect};
        const glm::vec4 idleFill{0.13f, 0.155f, 0.21f, 0.92f};
        const glm::vec4 fill{glm::mix(idleFill, style_.widgetHover, hoverMix)};
        const glm::vec4 border{glm::mix(WithAlpha(style_.windowBorder, 0.55f), style_.accent, hoverMix)};
        EmitRoundedBox(vertices_, indices_, hr.x, hr.y, hr.w, hr.h, style_.widgetRadius, fill, border, 1.0f, false);

        if (s.open || hoverMix > 0.05f) {
            const glm::vec4 barCol{s.open ? style_.accent : WithAlpha(style_.accent, 0.45f * hoverMix)};
            EmitRoundedBox(vertices_, indices_, hr.x + 2.0f, hr.y + 4.0f, 3.0f, hr.h - 8.0f, 1.5f, barCol,
                           glm::vec4{0.0f}, 0.0f, false);
        }
        const glm::vec4 chevronCol{s.open ? style_.accent : glm::mix(style_.textMuted, style_.accent, hoverMix * 0.8f)};
        EmitTextImmediate(vertices_, indices_, s.open ? "v" : ">", hr.x + 9.0f, hr.y + 4.0f, chevronCol,
                          style_.textScale * 0.9f);
        EmitCachedText(vertices_, indices_, s.labelCache, hr.x + 22.0f, hr.y + 4.0f, style_.textPrimary, dimmed);
        break;
    }
    case UiNodeKind::Container: {
        const auto& c{std::get<ContainerData>(node.payload)};
        if (c.showBackground || c.showBorder || c.hoverable) {
            const float radius{(c.cornerRadius >= 0.0f) ? c.cornerRadius : style_.widgetRadius};
            const glm::vec4 baseBg{(c.backgroundColor.a > 0.001f)
                                       ? c.backgroundColor
                                       : (c.showBackground ? style_.groupBg : glm::vec4{0.0f})};
            const glm::vec4 baseBorder{
                (c.borderColor.a > 0.001f) ? c.borderColor : (c.showBorder ? style_.windowBorder : glm::vec4{0.0f})};
            const glm::vec4 fill{(glow > 0.01f && c.showBackground) ? glm::mix(baseBg, style_.widgetBg, glow * 0.45f)
                                                                    : baseBg};
            const glm::vec4 border{(glow > 0.01f) ? glm::mix(baseBorder, style_.hoverBorder, glow) : baseBorder};
            const float borderW{(c.showBorder || glow > 0.01f) ? (1.0f + 0.35f * glow) : 0.0f};
            EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, radius, fill, border, borderW, false);
        }
        break;
    }
    case UiNodeKind::Group: {
        const auto& g{std::get<GroupData>(node.payload)};
        const glm::vec4 baseBorder{g.border ? style_.windowBorder : glm::vec4{0.0f}};
        const glm::vec4 border{(glow > 0.01f) ? glm::mix(baseBorder, style_.hoverBorder, glow) : baseBorder};
        const float borderW{(g.border || glow > 0.01f) ? (1.0f + 0.30f * glow) : 0.0f};
        EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, style_.widgetRadius, style_.groupBg, border, borderW,
                       false);
        if (g.collapsible) {
            EmitIcon(vertices_, indices_, g.open ? font::UiIcon::ChevronDown : font::UiIcon::ChevronRight, r.x + 6.0f,
                     r.y + 5.0f, 12.0f, style_.accent, node.effectiveFontSlot);
        }
        if (!g.label.empty()) {
            const float lblX{r.x + (g.collapsible ? 22.0f : 8.0f)};
            EmitCachedText(vertices_, indices_, g.labelCache, lblX, r.y + 5.0f, style_.accent, dimmed);
        }
        break;
    }
    case UiNodeKind::ScrollArea: {
        const glm::vec4 boxBorder{glm::mix(WithAlpha(style_.windowBorder, 0.55f), style_.accent, hoverMix * 0.7f)};
        EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, style_.widgetRadius,
                       glm::vec4{0.055f, 0.065f, 0.088f, 0.85f}, boxBorder, 1.0f, false);
        break;
    }
    case UiNodeKind::Label: {
        const auto& l{std::get<LabelData>(node.payload)};
        if (hoverMix > 0.01f) {
            EmitHoverHighlight(vertices_, indices_, UiRect{r.x - 3.0f, r.y, r.w + 6.0f, r.h}, hoverMix * 0.85f,
                               style_.widgetRadius);
        }
        const glm::vec4 effCol{(hoverMix > 0.01f) ? glm::mix(l.color,
                                                             glm::vec4{style_.textPrimary.r, style_.textPrimary.g,
                                                                       style_.textPrimary.b, l.color.a},
                                                             hoverMix * 0.35f)
                                                  : l.color};
        EmitCachedText(vertices_, indices_, l.textCache, r.x, r.y + 2.0f, effCol, dimmed, l.style.outlineColor,
                       l.style.outlineWidth);
        break;
    }
    case UiNodeKind::Separator: {
        const glm::vec4 baseLine{style_.windowBorder.r, style_.windowBorder.g, style_.windowBorder.b, 0.45f};
        const glm::vec4 lineCol{(hoverMix > 0.01f) ? glm::mix(baseLine, WithAlpha(style_.accent, 0.85f), hoverMix)
                                                   : baseLine};
        EmitRect(vertices_, indices_, r.x, r.y + 3.0f, r.w, (hoverMix > 0.25f) ? 1.5f : 1.0f, lineCol);
        break;
    }
    case UiNodeKind::Button: {
        const auto& b{std::get<ButtonData>(node.payload)};
        const WidgetStyle* ov{node.hasStyleOverride ? &node.styleOverride : nullptr};
        const bool pressed{(activeButtonId_ == node.id) && input_.mouseDown && node.hovered};
        const glm::vec4 idleBg{(ov && ov->backgroundColor) ? *ov->backgroundColor : style_.widgetBg};
        const glm::vec4 hoverBg{(ov && ov->hoverColor) ? *ov->hoverColor : style_.widgetHover};
        const glm::vec4 activeBg{(ov && ov->activeColor) ? *ov->activeColor : style_.widgetActive};
        const glm::vec4 fill{pressed ? activeBg : glm::mix(idleBg, hoverBg, hoverMix)};
        const glm::vec4 baseBorder{(ov && ov->borderColor) ? *ov->borderColor : style_.windowBorder};
        const glm::vec4 accentCol{(ov && ov->accentColor) ? *ov->accentColor : style_.accent};
        const glm::vec4 border{glm::mix(baseBorder, accentCol, pressed ? 1.0f : hoverMix)};
        const float radius{(ov && ov->cornerRadius) ? *ov->cornerRadius : style_.widgetRadius};
        const float borderW{(ov && ov->borderWidth) ? *ov->borderWidth : ((hoverMix > 0.2f || pressed) ? 1.25f : 1.0f)};
        const glm::vec4 textCol{(ov && ov->textColor) ? *ov->textColor : style_.textPrimary};
        EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, radius, fill, border, borderW, false);
        if (hoverMix > 0.05f && !pressed) {
            EmitRect(vertices_, indices_, r.x + 3.0f, r.y + 1.5f, std::max(0.0f, r.w - 6.0f), 1.0f,
                     glm::vec4{1.0f, 1.0f, 1.0f, 0.14f * hoverMix});
        }
        EmitCachedText(vertices_, indices_, b.labelCache, r.x + 8.0f, r.y + 4.0f, textCol, dimmed);
        break;
    }
    case UiNodeKind::Checkbox: {
        const auto& cb{std::get<CheckboxData>(node.payload)};
        if (hoverMix > 0.01f) {
            EmitHoverHighlight(vertices_, indices_, UiRect{r.x - 3.0f, r.y, r.w + 6.0f, r.h}, hoverMix,
                               style_.widgetRadius);
        }
        constexpr float kBoxSize{14.0f};
        const float boxY{r.y + (r.h - kBoxSize) * 0.5f};
        const glm::vec4 boxFill{cb.value ? style_.accent : glm::mix(style_.widgetBg, style_.widgetHover, hoverMix)};
        const glm::vec4 boxBorder{glm::mix(style_.windowBorder, style_.accent, cb.value ? 1.0f : hoverMix)};
        EmitRoundedBox(vertices_, indices_, r.x, boxY, kBoxSize, kBoxSize, 3.5f, boxFill, boxBorder,
                       hoverMix > 0.25f ? 1.25f : 1.0f, false);
        if (cb.value) {
            EmitRoundedBox(vertices_, indices_, r.x + 3.5f, boxY + 3.5f, kBoxSize - 7.0f, kBoxSize - 7.0f, 2.0f,
                           style_.textPrimary, glm::vec4{0.0f}, 0.0f, false);
        }
        EmitCachedText(vertices_, indices_, cb.labelCache, r.x + kBoxSize + 8.0f, r.y + 4.0f, style_.textPrimary,
                       dimmed);
        break;
    }
    case UiNodeKind::Toggle:
        EmitToggleNode(node, glow, dimmed);
        break;
    case UiNodeKind::Option: {
        const auto& o{std::get<OptionData>(node.payload)};
        if (o.selected || hoverMix > 0.01f) {
            const glm::vec4 fill{o.selected ? glm::mix(WithAlpha(style_.accent, 0.16f), style_.widgetHover, glow * 0.5f)
                                            : WithAlpha(style_.hoverHighlight, style_.hoverHighlight.a * glow)};
            const glm::vec4 rim{o.selected ? WithAlpha(style_.accent, 0.55f + 0.35f * glow)
                                           : WithAlpha(style_.hoverBorder, 0.55f * glow)};
            EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, style_.widgetRadius, fill, rim, 1.0f, false);
        }
        constexpr float kRingSize{14.0f};
        const float rx{r.x + 8.0f};
        const float ry{r.y + (r.h - kRingSize) * 0.5f};
        const glm::vec4 ringBorder{o.selected ? style_.accent : glm::mix(style_.windowBorder, style_.accent, hoverMix)};
        EmitRoundedBox(vertices_, indices_, rx, ry, kRingSize, kRingSize, kRingSize * 0.5f, style_.sliderTrack,
                       ringBorder, 1.25f, false);
        if (o.selected) {
            constexpr float kDot{6.0f};
            EmitRoundedBox(vertices_, indices_, rx + (kRingSize - kDot) * 0.5f, ry + (kRingSize - kDot) * 0.5f, kDot,
                           kDot, kDot * 0.5f, style_.accent, glm::vec4{0.0f}, 0.0f, false);
        }
        EmitCachedText(vertices_, indices_, o.labelCache, rx + kRingSize + 8.0f, r.y + 4.0f, style_.textPrimary,
                       dimmed);
        break;
    }
    case UiNodeKind::OptionGroup:
        EmitOptionGroupNode(node, dimmed);
        break;
    case UiNodeKind::Slider: {
        const auto& sl{std::get<SliderData>(node.payload)};
        EmitCachedText(vertices_, indices_, sl.labelCache, r.x, r.y, style_.textMuted, dimmed);
        EmitCachedText(vertices_, indices_, sl.valueCache, r.x + std::max(0.0f, r.w - sl.valueCache.measuredSize.x),
                       r.y, style_.textPrimary, dimmed);

        const float t{std::clamp((sl.value - sl.minVal) / std::max(1e-4f, sl.maxVal - sl.minVal), 0.0f, 1.0f)};
        const float effectMix{(activeSliderId_ == node.id) ? 1.0f : hoverMix};
        const float barY{sl.trackRect.y + 5.0f};
        constexpr float kBarH{6.0f};
        EmitRoundedBox(vertices_, indices_, sl.trackRect.x, barY, sl.trackRect.w, kBarH, 3.0f, style_.sliderTrack,
                       glm::mix(style_.windowBorder, style_.accent, effectMix), 1.0f, false);
        const float fillW{std::max(4.0f, t * sl.trackRect.w)};
        EmitRoundedBox(vertices_, indices_, sl.trackRect.x, barY, fillW, kBarH, 3.0f,
                       glm::mix(style_.widgetActive, style_.accent, effectMix), glm::vec4{0.0f}, 0.0f, false);

        const float thumbSize{11.0f + 2.5f * effectMix};
        const float thumbX{std::clamp(sl.trackRect.x + t * (sl.trackRect.w - thumbSize), sl.trackRect.x,
                                      sl.trackRect.x + sl.trackRect.w - thumbSize)};
        const float thumbY{sl.trackRect.y + (sl.trackRect.h - thumbSize) * 0.5f};
        EmitRoundedBox(vertices_, indices_, thumbX, thumbY, thumbSize, thumbSize, thumbSize * 0.5f, style_.textPrimary,
                       style_.accent, 1.0f + 0.75f * effectMix, false);
        break;
    }
    case UiNodeKind::Dropdown: {
        const auto& dd{std::get<DropdownData>(node.payload)};
        EmitCachedText(vertices_, indices_, dd.labelCache, r.x, r.y, style_.textMuted, dimmed);
        const bool nowOpen{(openDropdownId_ == node.id)};
        const glm::vec4 fill{glm::mix(style_.widgetBg, style_.widgetHover, nowOpen ? 1.0f : hoverMix)};
        const glm::vec4 border{glm::mix(style_.windowBorder, style_.accent, nowOpen ? 1.0f : hoverMix)};
        EmitRoundedBox(vertices_, indices_, dd.anchorRect.x, dd.anchorRect.y, dd.anchorRect.w, dd.anchorRect.h,
                       style_.widgetRadius, fill, border, 1.0f + 0.25f * (nowOpen ? 1.0f : hoverMix), false);
        EmitCachedText(vertices_, indices_, dd.currentCache, dd.anchorRect.x + 8.0f, dd.anchorRect.y + 4.0f,
                       style_.textPrimary, dimmed);
        EmitTextImmediate(vertices_, indices_, nowOpen ? "^" : "v", dd.anchorRect.x + dd.anchorRect.w - 18.0f,
                          dd.anchorRect.y + 4.0f, glm::mix(style_.textMuted, style_.accent, nowOpen ? 1.0f : hoverMix),
                          style_.textScale * 0.85f);
        break;
    }
    case UiNodeKind::ColorPicker: {
        const auto& cp{std::get<ColorPickerData>(node.payload)};
        const bool nowOpen{(openColorId_ == node.id)};
        if (hoverMix > 0.01f) {
            EmitHoverHighlight(vertices_, indices_, UiRect{r.x - 3.0f, r.y, r.w + 6.0f, r.h}, hoverMix * 0.8f,
                               style_.widgetRadius);
        }
        EmitCachedText(vertices_, indices_, cp.labelCache, r.x, r.y + 4.0f, style_.textPrimary, dimmed);
        const float swMix{nowOpen ? 1.0f : cp.swatchHoverMix};
        const glm::vec4 swatchBorder{glm::mix(style_.windowBorder, style_.accent, swMix)};
        EmitRoundedBox(vertices_, indices_, cp.swatchRect.x, cp.swatchRect.y, cp.swatchRect.w, cp.swatchRect.h, 4.0f,
                       glm::vec4{cp.color, 1.0f}, swatchBorder, 1.25f + 0.5f * swMix, false);
        break;
    }
    case UiNodeKind::Progress:
        EmitProgressNode(node, dimmed);
        break;
    case UiNodeKind::Sparkline:
        EmitSparklineNode(node, dimmed);
        break;
    case UiNodeKind::TabBar:
        EmitTabBarNode(node, dimmed);
        break;
    case UiNodeKind::TabPage:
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

void UiContext::EmitWindowNode(const UiNode& node, bool dimmed) {
    const auto& w{std::get<WindowData>(node.payload)};
    const UiRect& r{node.rect};
    EmitShadowBox(vertices_, indices_, r.x, r.y + 3.0f, r.w, r.h, style_.cornerRadius, style_.shadowBlur,
                  style_.shadowColor);
    EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, style_.cornerRadius, style_.windowBg, style_.windowBorder,
                   1.0f, true);

    const float hdrMix{(activeDragWindowId_ == node.id) ? 1.0f : node.hoverMix};
    const glm::vec4 hdrFill{glm::mix(style_.headerBg, style_.widgetHover, hdrMix * 0.45f)};
    EmitRoundedBox(vertices_, indices_, r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, style_.headerHeight - 1.0f,
                   std::max(1.0f, style_.cornerRadius - 1.0f), hdrFill,
                   hdrMix > 0.01f ? WithAlpha(style_.accent, 0.45f * hdrMix) : glm::vec4{0.0f},
                   hdrMix > 0.01f ? 1.0f : 0.0f, false);
    EmitRoundedBox(vertices_, indices_, r.x + 6.0f, r.y + 7.0f, 3.0f, style_.headerHeight - 14.0f, 1.5f, style_.accent,
                   glm::vec4{0.0f}, 0.0f, false);
    EmitCachedText(vertices_, indices_, w.titleCache, r.x + style_.padding + 4.0f, r.y + 6.0f, style_.textPrimary,
                   dimmed);
}

void UiContext::EmitDialogNode(const UiNode& node, bool dimmed) {
    const auto& d{std::get<DialogData>(node.payload)};
    const UiRect& r{node.rect};
    const ResolvedBoxStyle box{
        ResolveBoxStyle(style_, node, style_.windowBg, style_.accent, style_.cornerRadius, 1.25f, true)};
    EmitPanelCard(vertices_, indices_, r, box.radius, box.bg, box.border, true, 1.25f);
    EmitRoundedBox(vertices_, indices_, d.headerRect.x + 1.0f, d.headerRect.y + 1.0f,
                   std::max(2.0f, d.headerRect.w - 2.0f), d.headerRect.h - 1.0f, std::max(1.0f, box.radius - 1.0f),
                   style_.headerBg, glm::vec4{0.0f}, 0.0f, false);
    EmitRoundedBox(vertices_, indices_, r.x + 6.0f, r.y + 7.0f, 3.0f, style_.headerHeight - 14.0f, 1.5f, style_.accent,
                   glm::vec4{0.0f}, 0.0f, false);
    EmitCachedText(vertices_, indices_, d.titleCache, r.x + style_.padding + 4.0f, r.y + 6.0f, style_.textPrimary,
                   dimmed);
    if (d.closeable && d.closeBtnRect.w > 0.0f) {
        const glm::vec4 cBg{glm::mix(style_.widgetBg, glm::vec4{0.82f, 0.25f, 0.30f, 1.0f}, d.closeBtnHoverMix)};
        EmitRoundedBox(vertices_, indices_, d.closeBtnRect.x, d.closeBtnRect.y, d.closeBtnRect.w, d.closeBtnRect.h,
                       3.0f, cBg, glm::vec4{0.0f}, 0.0f, false);
        EmitIcon(vertices_, indices_, UiIcon::Close, d.closeBtnRect.x + 4.0f, d.closeBtnRect.y + 4.0f, 12.0f,
                 style_.textPrimary, node.effectiveFontSlot);
    }
}

void UiContext::EmitPanelNode(const UiNode& node, float glow, bool dimmed) {
    const auto& p{std::get<PanelData>(node.payload)};
    const UiRect& r{node.rect};
    const ResolvedBoxStyle baseBox{ResolveBoxStyle(
        style_, node, (p.backgroundColor.a > 0.001f) ? p.backgroundColor : style_.panelBg,
        (p.borderColor.a > 0.001f) ? p.borderColor : style_.windowBorder,
        (p.cornerRadius >= 0.0f) ? p.cornerRadius : style_.cornerRadius, 1.0f + 0.35f * glow, p.frosted)};
    const glm::vec4 border{(glow > 0.01f) ? glm::mix(baseBox.border, style_.hoverBorder, glow) : baseBox.border};

    if (p.showShadow) {
        EmitShadowBox(vertices_, indices_, r.x, r.y + 3.0f, r.w, r.h, baseBox.radius, style_.shadowBlur,
                      style_.shadowColor);
    }
    EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, baseBox.radius, baseBox.bg, border, baseBox.borderWidth,
                   baseBox.frosted);

    if (p.accentBar) {
        const WidgetStyle* ov{node.hasStyleOverride ? &node.styleOverride : nullptr};
        const glm::vec4 accentCol{(ov && ov->accentColor) ? *ov->accentColor : style_.accent};
        EmitRoundedBox(vertices_, indices_, r.x + 2.0f, r.y + 2.0f, std::max(4.0f, r.w - 4.0f), 3.0f, 1.5f, accentCol,
                       glm::vec4{0.0f}, 0.0f, false);
    }

    if (!p.title.empty()) {
        const glm::vec4 hdrFill{p.collapsible ? glm::mix(style_.headerBg, style_.widgetHover, node.hoverMix * 0.65f)
                                              : style_.headerBg};
        EmitRoundedBox(vertices_, indices_, p.headerRect.x, p.headerRect.y, p.headerRect.w, p.headerRect.h,
                       std::max(1.0f, baseBox.radius - 1.0f), hdrFill, glm::vec4{0.0f}, 0.0f, false);
        EmitRoundedBox(vertices_, indices_, r.x + 6.0f, r.y + 7.0f, 3.0f, style_.headerHeight - 14.0f, 1.5f,
                       style_.accent, glm::vec4{0.0f}, 0.0f, false);
        if (p.collapsible) {
            EmitTextImmediate(vertices_, indices_, p.open ? "v" : ">", r.x + 14.0f, r.y + 6.0f,
                              glm::mix(style_.textMuted, style_.accent, node.hoverMix), style_.textScale * 0.9f);
        }
        const float titleX{r.x + (p.collapsible ? 28.0f : 15.0f)};
        EmitCachedText(vertices_, indices_, p.titleCache, titleX, r.y + 6.0f, style_.textPrimary, dimmed);
    }
    if (p.resizable && p.open && p.resizeHandleRect.w > 0.0f) {
        const UiRect& hr{p.resizeHandleRect};
        const glm::vec4 gripCol{WithAlpha(style_.textMuted, 0.55f + 0.35f * node.hoverMix)};
        EmitLineSegment(vertices_, indices_, {hr.x + 4.0f, hr.y + hr.h - 2.0f}, {hr.x + hr.w - 2.0f, hr.y + 4.0f},
                        1.25f, gripCol);
        EmitLineSegment(vertices_, indices_, {hr.x + 9.0f, hr.y + hr.h - 2.0f}, {hr.x + hr.w - 2.0f, hr.y + 9.0f},
                        1.25f, gripCol);
    }
}

void UiContext::EmitToggleNode(const UiNode& node, float glow, bool dimmed) {
    const auto& tg{std::get<ToggleData>(node.payload)};
    const UiRect& r{node.rect};
    const bool hasDesc{!tg.description.empty()};
    const glm::vec4 onCol{(tg.onColor.a > 0.001f) ? tg.onColor : style_.accent};
    const glm::vec4 offCol{(tg.offColor.a > 0.001f) ? tg.offColor : style_.sliderTrack};
    const glm::vec4 cardFill{(tg.style == ToggleStyle::ButtonToggle && tg.value)
                                 ? glm::mix(style_.widgetActive, onCol, 0.35f)
                                 : glm::mix(style_.widgetBg, style_.widgetHover, node.hoverMix * 0.85f)};
    const glm::vec4 baseBorder{tg.value ? WithAlpha(onCol, 0.72f) : style_.windowBorder};
    const glm::vec4 cardBorder{glm::mix(baseBorder, style_.hoverBorder, glow)};
    EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, style_.widgetRadius, cardFill, cardBorder,
                   1.0f + 0.35f * glow, false);

    float textX{r.x + 10.0f};
    if (tg.icon != UiIcon::None) {
        EmitIcon(vertices_, indices_, tg.icon, r.x + 8.0f, r.y + (hasDesc ? 6.0f : (r.h - 14.0f) * 0.5f), 14.0f,
                 tg.value ? onCol : style_.textMuted, node.effectiveFontSlot);
        textX += 18.0f;
    }

    if (tg.style == ToggleStyle::CheckBox) {
        constexpr float kBox{14.0f};
        const float bx{r.x + r.w - kBox - 10.0f};
        const float by{r.y + (r.h - kBox) * 0.5f};
        EmitRoundedBox(vertices_, indices_, bx, by, kBox, kBox, 3.5f, tg.value ? onCol : offCol,
                       tg.value ? onCol : style_.windowBorder, 1.0f, false);
        if (tg.value) {
            EmitIcon(vertices_, indices_, UiIcon::Check, bx + 2.0f, by + 2.0f, kBox - 4.0f, style_.textPrimary,
                     node.effectiveFontSlot);
        }
    } else if (tg.style != ToggleStyle::ButtonToggle) {
        constexpr float kPillW{38.0f};
        constexpr float kPillH{18.0f};
        constexpr float kKnobSize{14.0f};
        const float pillX{r.x + r.w - kPillW - 8.0f};
        const float pillY{r.y + (hasDesc ? 8.0f : (r.h - kPillH) * 0.5f)};
        const glm::vec4 trackFill{glm::mix(offCol, onCol, tg.anim)};
        const glm::vec4 trackBorder{glm::mix(style_.windowBorder, onCol, std::max(tg.anim, glow))};
        EmitRoundedBox(vertices_, indices_, pillX, pillY, kPillW, kPillH, kPillH * 0.5f, trackFill, trackBorder, 1.0f,
                       false);

        const float knobX{pillX + 2.0f + tg.anim * (kPillW - kKnobSize - 4.0f)};
        const float knobY{pillY + (kPillH - kKnobSize) * 0.5f};
        EmitRoundedBox(vertices_, indices_, knobX, knobY, kKnobSize, kKnobSize, kKnobSize * 0.5f, style_.textPrimary,
                       glm::vec4{0.0f}, 0.0f, false);
    }

    EmitCachedText(vertices_, indices_, tg.labelCache, textX, r.y + (hasDesc ? 6.0f : 8.0f), style_.textPrimary,
                   dimmed);
    if (hasDesc) {
        EmitCachedText(vertices_, indices_, tg.descCache, textX, r.y + 26.0f, style_.textMuted, dimmed);
    }
}

void UiContext::EmitOptionGroupNode(const UiNode& node, bool dimmed) {
    const auto& og{std::get<OptionGroupData>(node.payload)};
    const UiRect& r{node.rect};
    if (og.options.empty()) {
        EmitCachedText(vertices_, indices_, og.labelCache, r.x, r.y + 2.0f, style_.textMuted, dimmed);
        return;
    }
    if (!og.label.empty()) {
        EmitCachedText(vertices_, indices_, og.labelCache, r.x, r.y, style_.textMuted, dimmed);
    }
    for (size_t i{0}; i < og.itemRects.size(); ++i) {
        const UiRect& ir{og.itemRects[i]};
        const float ihv{(i < og.itemHoverMix.size()) ? og.itemHoverMix[i] : 0.0f};
        const float iglow{std::clamp(ihv * style_.hoverGlowStrength, 0.0f, 1.0f)};
        const bool isSel{og.multiSelect ? (i < og.multiSelected.size() && og.multiSelected[i])
                                        : (i == og.selectedIndex)};
        if (og.horizontal) {
            const glm::vec4 fill{isSel ? glm::mix(style_.widgetActive, style_.widgetHover, iglow * 0.35f)
                                       : glm::mix(style_.widgetBg, style_.widgetHover, ihv)};
            const glm::vec4 border{isSel ? style_.accent : glm::mix(style_.windowBorder, style_.hoverBorder, iglow)};
            EmitRoundedBox(vertices_, indices_, ir.x, ir.y, ir.w, ir.h, style_.widgetRadius, fill, border,
                           1.0f + 0.3f * iglow, false);
            const float lblW{og.optionCaches[i].measuredSize.x};
            EmitCachedText(vertices_, indices_, og.optionCaches[i], ir.x + (ir.w - lblW) * 0.5f, ir.y + 4.0f,
                           style_.textPrimary, dimmed);
        } else {
            if (isSel || ihv > 0.01f) {
                const glm::vec4 fill{isSel ? glm::mix(WithAlpha(style_.accent, 0.16f), style_.widgetHover, iglow * 0.5f)
                                           : WithAlpha(style_.hoverHighlight, style_.hoverHighlight.a * iglow)};
                const glm::vec4 rim{isSel ? WithAlpha(style_.accent, 0.55f + 0.35f * iglow)
                                          : WithAlpha(style_.hoverBorder, 0.55f * iglow)};
                EmitRoundedBox(vertices_, indices_, ir.x, ir.y, ir.w, ir.h, style_.widgetRadius, fill, rim, 1.0f,
                               false);
            }
            constexpr float kRingSize{14.0f};
            const float rx{ir.x + 8.0f};
            const float ry{ir.y + (ir.h - kRingSize) * 0.5f};
            const glm::vec4 ringBorder{isSel ? style_.accent : glm::mix(style_.windowBorder, style_.accent, ihv)};
            EmitRoundedBox(vertices_, indices_, rx, ry, kRingSize, kRingSize, kRingSize * 0.5f, style_.sliderTrack,
                           ringBorder, 1.25f, false);
            if (isSel) {
                constexpr float kDot{6.0f};
                EmitRoundedBox(vertices_, indices_, rx + (kRingSize - kDot) * 0.5f, ry + (kRingSize - kDot) * 0.5f,
                               kDot, kDot, kDot * 0.5f, style_.accent, glm::vec4{0.0f}, 0.0f, false);
            }
            EmitCachedText(vertices_, indices_, og.optionCaches[i], rx + kRingSize + 8.0f, ir.y + 4.0f,
                           style_.textPrimary, dimmed);
        }
    }
}

void UiContext::EmitProgressNode(const UiNode& node, bool dimmed) {
    const auto& pr{std::get<ProgressData>(node.payload)};
    const UiRect& r{node.rect};
    float textY{r.y};
    if (!pr.label.empty()) {
        EmitCachedText(vertices_, indices_, pr.labelCache, r.x, textY, style_.textPrimary, dimmed);
        textY += 16.0f;
    }
    if (!pr.statusText.empty() && pr.textMode != ProgressTextMode::Custom) {
        EmitCachedText(vertices_, indices_, pr.statusCache, r.x, textY, style_.textMuted, dimmed);
    }
    const glm::vec4 barColor{(pr.fillColor.a > 0.001f) ? pr.fillColor : style_.accent};
    const float dispFrac{(pr.fraction < 0.0f) ? pr.fraction : (pr.smoothAnimation ? pr.visualFraction : pr.fraction)};
    EmitProgressTrack(vertices_, indices_, pr.trackRect, dispFrac, barColor, 1.0f, node.hoverMix);
    if (pr.showStripes && dispFrac > 0.02f) {
        const float fillW{std::clamp(dispFrac, 0.0f, 1.0f) * (pr.trackRect.w - 2.0f)};
        const float phase{std::fmod(timeSec_ * 24.0f, 14.0f)};
        const int stripeCount{static_cast<int>(std::max(0.0f, fillW - 4.0f - phase) / 14.0f) + 1};
        for (int i{0}; i < stripeCount; ++i) {
            const float sx{phase + static_cast<float>(i) * 14.0f};
            if (sx >= fillW - 4.0f) {
                break;
            }
            EmitRect(vertices_, indices_, pr.trackRect.x + 1.0f + sx, pr.trackRect.y + 2.0f, 3.0f,
                     std::max(2.0f, pr.trackRect.h - 4.0f), glm::vec4{1.0f, 1.0f, 1.0f, 0.14f});
        }
    }
    if (pr.textMode != ProgressTextMode::None &&
        (pr.textMode == ProgressTextMode::Custom || (std::isfinite(pr.fraction) && pr.fraction >= 0.0f))) {
        const float pctW{pr.pctCache.measuredSize.x};
        EmitCachedText(vertices_, indices_, pr.pctCache, pr.trackRect.x + (pr.trackRect.w - pctW) * 0.5f,
                       pr.trackRect.y + (pr.trackRect.h - 14.0f) * 0.5f, style_.textPrimary, dimmed);
    }
}

void UiContext::EmitSparklineNode(const UiNode& node, bool dimmed) {
    const auto& sp{std::get<SparklineData>(node.payload)};
    const UiRect& r{node.rect};
    const float hoverMix{node.hoverMix};
    float curVal{0.0f};
    float lo{std::isfinite(sp.minVal) ? sp.minVal : 0.0f};
    float hi{std::isfinite(sp.maxVal) ? sp.maxVal : 0.0f};
    auto safeVal = [lo](float v) noexcept { return std::isfinite(v) ? v : lo; };
    if (!sp.values.empty()) {
        curVal = std::isfinite(sp.values.back()) ? sp.values.back() : 0.0f;
        if (hi <= lo) {
            bool found{false};
            for (const float v : sp.values) {
                if (!std::isfinite(v)) {
                    continue;
                }
                lo = found ? std::min(lo, v) : v;
                hi = found ? std::max(hi, v) : v;
                found = true;
            }
            if (!found) {
                lo = 0.0f;
                hi = 1.0f;
            }
            const float padSpan{std::max(1.0f, (hi - lo) * 0.15f)};
            lo = std::max(0.0f, lo - padSpan * 0.25f);
            hi += padSpan * 0.25f;
        }
    } else {
        hi = 1.0f;
    }
    const float span{std::max(1e-4f, hi - lo)};
    const UiRect& box{sp.boxRect};
    const glm::vec4 boxBorder{glm::mix(style_.windowBorder, style_.accent, hoverMix)};
    EmitRoundedBox(vertices_, indices_, box.x, box.y, box.w, box.h, style_.widgetRadius,
                   glm::vec4{0.06f, 0.07f, 0.095f, 0.95f}, boxBorder, 1.0f + 0.3f * hoverMix, false);
    EmitRect(vertices_, indices_, box.x + 4.0f, box.y + box.h * 0.5f, std::max(0.0f, box.w - 8.0f), 1.0f,
             WithAlpha(style_.windowBorder, 0.25f));

    float displayVal{curVal};
    if (sp.values.size() >= 2u) {
        const float plotX{box.x + 4.0f};
        const float plotY{box.y + 4.0f};
        const float plotW{std::max(4.0f, box.w - 8.0f)};
        const float plotH{std::max(4.0f, box.h - 8.0f)};
        const float bottomY{plotY + plotH};
        const glm::vec4 topFill{WithAlpha(sp.lineColor, 0.26f + 0.12f * hoverMix)};
        const glm::vec4 botFill{WithAlpha(sp.lineColor, 0.02f)};

        for (size_t i{0}; i + 1u < sp.values.size(); ++i) {
            const float t0{static_cast<float>(i) / static_cast<float>(sp.values.size() - 1u)};
            const float t1{static_cast<float>(i + 1u) / static_cast<float>(sp.values.size() - 1u)};
            const float n0{std::clamp((safeVal(sp.values[i]) - lo) / span, 0.0f, 1.0f)};
            const float n1{std::clamp((safeVal(sp.values[i + 1u]) - lo) / span, 0.0f, 1.0f)};
            const glm::vec2 p0{plotX + t0 * plotW, bottomY - n0 * plotH};
            const glm::vec2 p1{plotX + t1 * plotW, bottomY - n1 * plotH};

            const uint32_t base{static_cast<uint32_t>(vertices_.size())};
            vertices_.push_back(UiVertex{p0, {0.0f, 0.0f}, topFill, glm::vec4{0.0f}, botFill, 0.0f});
            vertices_.push_back(UiVertex{p1, {1.0f, 0.0f}, topFill, glm::vec4{0.0f}, botFill, 0.0f});
            vertices_.push_back(UiVertex{{p1.x, bottomY}, {1.0f, 1.0f}, topFill, glm::vec4{0.0f}, botFill, 0.0f});
            vertices_.push_back(UiVertex{{p0.x, bottomY}, {0.0f, 1.0f}, topFill, glm::vec4{0.0f}, botFill, 0.0f});
            indices_.push_back(base + 0u);
            indices_.push_back(base + 1u);
            indices_.push_back(base + 2u);
            indices_.push_back(base + 0u);
            indices_.push_back(base + 2u);
            indices_.push_back(base + 3u);

            EmitLineSegment(vertices_, indices_, p0, p1, 1.75f + 0.35f * hoverMix, sp.lineColor);
        }

        if (node.hovered && style_.enableHoverEffects && node.hoverEffects && !dimmed) {
            const float relX{std::clamp((input_.mouseX - plotX) / plotW, 0.0f, 1.0f)};
            const size_t nearestIdx{
                std::min(sp.values.size() - 1u,
                         static_cast<size_t>(std::lround(relX * static_cast<float>(sp.values.size() - 1u))))};
            displayVal = safeVal(sp.values[nearestIdx]);
            const float normV{std::clamp((displayVal - lo) / span, 0.0f, 1.0f)};
            const float snapX{plotX +
                              (static_cast<float>(nearestIdx) / static_cast<float>(sp.values.size() - 1u)) * plotW};
            const float snapY{bottomY - normV * plotH};
            EmitRect(vertices_, indices_, snapX - 0.5f, plotY, 1.0f, plotH, WithAlpha(style_.accent, 0.65f));
            EmitRoundedBox(vertices_, indices_, snapX - 3.5f, snapY - 3.5f, 7.0f, 7.0f, 3.5f, style_.textPrimary,
                           sp.lineColor, 1.5f, false);
        }
    }

    char valBuf[32]{};
    std::snprintf(valBuf, sizeof(valBuf), "%.1f", static_cast<double>(displayVal));
    const float valW{MeasureTextWidth(valBuf, node.effectiveFontSlot, style_.textScale * 0.9f)};
    EmitCachedText(vertices_, indices_, sp.labelCache, r.x, r.y, style_.textMuted, dimmed);
    EmitTextImmediate(vertices_, indices_, valBuf, r.x + std::max(0.0f, r.w - valW), r.y, sp.lineColor,
                      style_.textScale * 0.9f);
}

void UiContext::EmitTabBarNode(const UiNode& node, bool dimmed) {
    const auto& tb{std::get<TabBarData>(node.payload)};
    size_t pageIdx{0};
    UiId ch{node.firstChild};
    while (ch.IsValid() && pageIdx < tb.tabRects.size()) {
        const UiNode* pNode{GetNode(ch)};
        if (pNode && pNode->kind == UiNodeKind::TabPage && pNode->visible) {
            const UiRect& tr{tb.tabRects[pageIdx]};
            const bool isActive{pageIdx == tb.activeTab};
            const float hv{(pageIdx < tb.tabHoverMix.size()) ? tb.tabHoverMix[pageIdx] : 0.0f};
            const glm::vec4 fill{isActive ? glm::mix(style_.widgetActive, style_.widgetHover, hv * 0.25f)
                                          : glm::mix(style_.widgetBg, style_.widgetHover, hv)};
            const glm::vec4 border{isActive ? style_.accent : glm::mix(style_.windowBorder, style_.accent, hv)};
            EmitRoundedBox(vertices_, indices_, tr.x, tr.y, tr.w, tr.h, style_.widgetRadius, fill, border, 1.0f, false);
            if (isActive) {
                EmitRoundedBox(vertices_, indices_, tr.x + 3.0f, tr.y + tr.h - 2.5f, std::max(4.0f, tr.w - 6.0f), 2.0f,
                               1.0f, style_.accent, glm::vec4{0.0f}, 0.0f, false);
            }
            const auto& tp{std::get<TabPageData>(pNode->payload)};
            const float lblW{tp.labelCache.measuredSize.x};
            EmitCachedText(vertices_, indices_, tp.labelCache, tr.x + (tr.w - lblW) * 0.5f, tr.y + 5.0f,
                           isActive ? style_.textPrimary : style_.textMuted, dimmed);
            ++pageIdx;
        }
        ch = pNode ? pNode->nextSibling : UiId{};
    }
}

void UiContext::EmitTextInputNode(const UiNode& node, float glow, bool dimmed) {
    const auto& ti{std::get<TextInputData>(node.payload)};
    const UiRect& r{node.rect};
    if (!ti.label.empty()) {
        EmitCachedText(vertices_, indices_, ti.labelCache, r.x, r.y, style_.textMuted, dimmed);
    }
    const bool isFocused{focusedWidgetId_ == node.id};
    const glm::vec4 boxFill{glm::mix(style_.sliderTrack, style_.widgetBg, isFocused ? 0.65f : node.hoverMix * 0.4f)};
    const glm::vec4 boxBorder{isFocused ? style_.accent : glm::mix(style_.windowBorder, style_.hoverBorder, glow)};
    EmitRoundedBox(vertices_, indices_, ti.inputRect.x, ti.inputRect.y, ti.inputRect.w, ti.inputRect.h,
                   style_.widgetRadius, boxFill, boxBorder, isFocused ? 1.5f : 1.0f, false);

    float textX{ti.inputRect.x + 8.0f};
    if (ti.searchBox) {
        EmitIcon(vertices_, indices_, UiIcon::Search, ti.inputRect.x + 6.0f, ti.inputRect.y + 5.0f, 14.0f,
                 style_.textMuted, node.effectiveFontSlot);
        textX += 16.0f;
    }
    if (ti.selectAll && !ti.text.empty()) {
        const float selW{std::min(ti.textCache.measuredSize.x + 2.0f, std::max(4.0f, ti.inputRect.w - 28.0f))};
        EmitRect(vertices_, indices_, textX, ti.inputRect.y + 4.0f, selW, ti.inputRect.h - 8.0f,
                 WithAlpha(style_.accent, 0.35f));
    }
    if (ti.text.empty() && !ti.placeholder.empty()) {
        EmitCachedText(vertices_, indices_, ti.placeholderCache, textX, ti.inputRect.y + 4.0f, style_.textMuted,
                       dimmed);
    } else {
        EmitCachedText(vertices_, indices_, ti.textCache, textX, ti.inputRect.y + 4.0f, style_.textPrimary, dimmed);
    }
    if (isFocused && caretVisible_) {
        const float prefixW{ti.text.empty() ? 0.0f
                                            : MeasureTextWidth(std::string_view{ti.text}.substr(
                                                                   0, std::min(ti.cursorPos, ti.text.size())),
                                                               node.effectiveFontSlot, style_.textScale)};
        const float caretX{std::min(textX + prefixW, ti.inputRect.x + ti.inputRect.w - 10.0f)};
        EmitRect(vertices_, indices_, caretX, ti.inputRect.y + 4.0f, 1.5f, ti.inputRect.h - 8.0f, style_.accent);
    }
    if (ti.clearRect.w > 0.0f) {
        EmitIcon(vertices_, indices_, UiIcon::Close, ti.clearRect.x + 3.0f, ti.clearRect.y + 3.0f, 12.0f,
                 ti.clearHovered ? style_.textPrimary : style_.textMuted, node.effectiveFontSlot);
    }
}

void UiContext::EmitVec3EditNode(const UiNode& node, bool dimmed) {
    const auto& v3{std::get<Vec3EditData>(node.payload)};
    if (!v3.label.empty()) {
        EmitCachedText(vertices_, indices_, v3.labelCache, node.rect.x, node.rect.y, style_.textMuted, dimmed);
    }
    static constexpr std::array<glm::vec4, 3> kAxisColors{{
        {0.88f, 0.28f, 0.30f, 1.0f},
        {0.28f, 0.80f, 0.42f, 1.0f},
        {0.28f, 0.56f, 0.94f, 1.0f},
    }};
    for (int i{0}; i < 3; ++i) {
        const UiRect& r{v3.axisRects[static_cast<size_t>(i)]};
        const bool hov{!dimmed && v3.hoveredAxis == i};
        const bool active{!dimmed && activeVec3Id_ == node.id && activeVec3Axis_ == i};
        const glm::vec4 border{active ? kAxisColors[static_cast<size_t>(i)]
                                      : (hov ? style_.accent : style_.windowBorder)};
        EmitRoundedBox(vertices_, indices_, r.x, r.y, r.w, r.h, style_.widgetRadius, style_.widgetBg, border, 1.0f);
        EmitRect(vertices_, indices_, r.x + 1.0f, r.y + 3.0f, 3.0f, std::max(2.0f, r.h - 6.0f),
                 kAxisColors[static_cast<size_t>(i)]);
        EmitCachedText(vertices_, indices_, v3.axisCaches[static_cast<size_t>(i)], r.x + 7.0f,
                       r.y + (r.h - v3.axisCaches[static_cast<size_t>(i)].measuredSize.y) * 0.5f, style_.textPrimary,
                       dimmed);
    }
}

void UiContext::EmitTreeNode(const UiNode& node, bool dimmed) {
    const auto& tn{std::get<TreeNodeData>(node.payload)};
    const UiRect& hr{tn.headerRect};
    if (tn.selected) {
        EmitRoundedBox(vertices_, indices_, hr.x, hr.y, hr.w, hr.h, style_.widgetRadius,
                       glm::vec4{style_.accent.r, style_.accent.g, style_.accent.b, 0.28f}, style_.accent, 1.0f);
    } else if (!dimmed && node.hoverMix > 0.01f) {
        EmitHoverHighlight(vertices_, indices_, hr, node.hoverMix, style_.widgetRadius);
    }
    const UiIcon chev{tn.expanded ? UiIcon::ChevronDown : UiIcon::ChevronRight};
    EmitIcon(vertices_, indices_, chev, tn.chevronRect.x + 2.0f, tn.chevronRect.y + 2.0f, 12.0f,
             tn.selected ? style_.textPrimary : style_.textMuted, node.effectiveFontSlot);
    EmitCachedText(vertices_, indices_, tn.labelCache, hr.x + 22.0f,
                   hr.y + (hr.h - tn.labelCache.measuredSize.y) * 0.5f,
                   tn.selected ? style_.textPrimary : style_.textMuted, dimmed);
}

void UiContext::EmitQuad(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                         const glm::vec2& uvMin, const glm::vec2& uvMax, const glm::vec4& color, float isSdf,
                         const glm::vec4& sdfRect, const glm::vec4& auxColor) const {
    const uint32_t base{static_cast<uint32_t>(verts.size())};
    verts.push_back(UiVertex{{x, y}, {uvMin.x, uvMin.y}, color, sdfRect, auxColor, isSdf});
    verts.push_back(UiVertex{{x + w, y}, {uvMax.x, uvMin.y}, color, sdfRect, auxColor, isSdf});
    verts.push_back(UiVertex{{x + w, y + h}, {uvMax.x, uvMax.y}, color, sdfRect, auxColor, isSdf});
    verts.push_back(UiVertex{{x, y + h}, {uvMin.x, uvMax.y}, color, sdfRect, auxColor, isSdf});

    idxs.push_back(base + 0u);
    idxs.push_back(base + 1u);
    idxs.push_back(base + 2u);
    idxs.push_back(base + 0u);
    idxs.push_back(base + 2u);
    idxs.push_back(base + 3u);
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
    idxs.push_back(base + 0u);
    idxs.push_back(base + 1u);
    idxs.push_back(base + 2u);
    idxs.push_back(base + 0u);
    idxs.push_back(base + 2u);
    idxs.push_back(base + 3u);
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
