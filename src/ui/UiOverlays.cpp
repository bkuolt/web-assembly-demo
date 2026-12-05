/**
 * @file UiOverlays.cpp
 * @brief Retained UI overlays: dropdown popups, HSV color picker popup, queued modals, loading screens, and tooltips.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace bgl::ui {

glm::vec4 UiContext::GetMessageAccentColor(MessageBoxType type) const noexcept {
    switch (type) {
    case MessageBoxType::Warning:
        return glm::vec4{0.98f, 0.72f, 0.16f, 1.0f};
    case MessageBoxType::Error:
        return glm::vec4{0.92f, 0.28f, 0.34f, 1.0f};
    case MessageBoxType::Confirm:
        return glm::vec4{0.22f, 0.80f, 0.62f, 1.0f};
    case MessageBoxType::Info:
    default:
        return style_.accent;
    }
}

void UiContext::EmitDropdownPopup() {
    UiNode* ddNode{GetNode(openDropdownId_)};
    if (!ddNode || ddNode->kind != UiNodeKind::Dropdown || !ddNode->visible || !ddNode->effectiveEnabled) {
        return;
    }

    auto& dd{std::get<DropdownData>(ddNode->payload)};
    if (dd.options.empty()) {
        return;
    }

    SetActiveBatchFont(ddNode->effectiveFontSlot, false, UiRect{});

    const UiRect popupRect{ComputeDropdownPopupRect(*ddNode, dd)};
    const float itemH{std::max(16.0f, style_.rowHeight)};
    const float rawPopupH{itemH * static_cast<float>(dd.options.size())};
    const bool scrollable{rawPopupH > popupRect.h + 0.5f};

    EmitPanelCard(vertices_, indices_, popupRect, style_.widgetRadius, style_.popupBg, style_.accent, false, 1.0f);
    if (scrollable) {
        FlushDrawCommand(false, UiRect{});
    }

    const float itemRightPad{scrollable ? 12.0f : 4.0f};
    const float textMaxW{std::max(24.0f, popupRect.w - itemRightPad - 12.0f)};
    dd.optionCaches.resize(dd.options.size());

    for (size_t i{0}; i < dd.options.size(); ++i) {
        const float itemY{popupRect.y + static_cast<float>(i) * itemH - dd.scrollOffset + 1.0f};
        if (scrollable && (itemY + itemH < popupRect.y || itemY > popupRect.y + popupRect.h)) {
            continue;
        }
        const UiRect itemRect{popupRect.x + 2.0f, itemY, popupRect.w - itemRightPad, std::max(4.0f, itemH - 2.0f)};
        const bool hovered{(!scrollable || popupRect.Contains(input_.mouseX, input_.mouseY)) &&
                           itemRect.Contains(input_.mouseX, input_.mouseY)};
        const bool isSelected{i == dd.selectedIndex};

        if (hovered || isSelected) {
            const float hoverMix{hovered && style_.enableHoverEffects ? 1.0f : 0.0f};
            const glm::vec4 itemColor{isSelected ? glm::mix(style_.widgetActive, style_.widgetHover, hoverMix * 0.5f)
                                                 : WithAlpha(style_.widgetHover, style_.widgetHover.a * hoverMix)};
            EmitRoundedBox(vertices_, indices_, itemRect.x, itemRect.y, itemRect.w, itemRect.h, 3.0f, itemColor,
                           hoverMix > 0.25f ? WithAlpha(style_.accent, 0.5f * hoverMix) : glm::vec4{0.0f},
                           hoverMix > 0.25f ? 1.0f : 0.0f, false);
        }

        EnsureShapedText(dd.optionCaches[i], dd.options[i], ddNode->effectiveFontSlot, textMaxW, style_.textScale);
        EmitCachedText(vertices_, indices_, dd.optionCaches[i], itemRect.x + 6.0f, itemRect.y + 3.0f,
                       style_.textPrimary);
    }

    if (scrollable) {
        const UiRect clipRect{popupRect.x + 1.0f, popupRect.y + 1.0f, std::max(1.0f, popupRect.w - 2.0f),
                              std::max(1.0f, popupRect.h - 2.0f)};
        FlushDrawCommand(true, clipRect);

        const float trackX{popupRect.x + popupRect.w - 8.0f};
        const float trackY{popupRect.y + 4.0f};
        const float trackH{std::max(12.0f, popupRect.h - 8.0f)};
        EmitRoundedBox(vertices_, indices_, trackX, trackY, 4.0f, trackH, 2.0f, style_.sliderTrack, glm::vec4{0.0f},
                       0.0f, false);
        const float maxScroll{std::max(1.0f, rawPopupH - popupRect.h)};
        const float visibleRatio{std::clamp(popupRect.h / std::max(popupRect.h, rawPopupH), 0.14f, 1.0f)};
        const float thumbH{std::max(16.0f, trackH * visibleRatio)};
        const float frac{std::clamp(dd.scrollOffset / maxScroll, 0.0f, 1.0f)};
        const float thumbY{trackY + frac * std::max(0.0f, trackH - thumbH)};
        const bool thumbActive{activeDropdownScrollId_ == openDropdownId_};
        EmitRoundedBox(vertices_, indices_, trackX, thumbY, 4.0f, thumbH, 2.0f,
                       thumbActive ? style_.accent : style_.windowBorder, glm::vec4{0.0f}, 0.0f, false);
    }
}

void UiContext::EmitColorPickerPopup() {
    UiNode* cpNode{GetNode(openColorId_)};
    if (!cpNode || cpNode->kind != UiNodeKind::ColorPicker || !cpNode->visible || !cpNode->effectiveEnabled) {
        return;
    }

    const auto& cp{std::get<ColorPickerData>(cpNode->payload)};
    SetActiveBatchFont(cpNode->effectiveFontSlot, false, UiRect{});

    const UiRect popupRect{ComputeColorPopupRect(cp)};
    constexpr float kPad{8.0f};
    constexpr float kSvSize{132.0f};
    constexpr float kHueW{18.0f};
    const UiRect svRect{popupRect.x + kPad, popupRect.y + kPad, kSvSize, kSvSize};
    const UiRect hueRect{popupRect.x + kPad * 2.0f + kSvSize, popupRect.y + kPad, kHueW, kSvSize};

    EmitPanelCard(vertices_, indices_, popupRect, style_.cornerRadius, style_.popupBg, style_.accent, false, 1.0f);

    EmitQuad(vertices_, indices_, svRect.x, svRect.y, svRect.w, svRect.h, {0.0f, 0.0f}, {1.0f, 1.0f}, glm::vec4{1.0f},
             5.0f, glm::vec4{cp.hsv.x, 0.0f, 0.0f, 0.0f});
    const float cx{svRect.x + cp.hsv.y * svRect.w};
    const float cy{svRect.y + (1.0f - cp.hsv.z) * svRect.h};
    EmitRoundedBox(vertices_, indices_, cx - 4.0f, cy - 4.0f, 8.0f, 8.0f, 4.0f, glm::vec4{cp.color, 1.0f},
                   glm::vec4{1.0f}, 1.5f, false);

    EmitQuad(vertices_, indices_, hueRect.x, hueRect.y, hueRect.w, hueRect.h, {0.0f, 0.0f}, {1.0f, 1.0f},
             glm::vec4{1.0f}, 5.0f, glm::vec4{cp.hsv.x, 1.0f, 0.0f, 0.0f});
    const float hy{hueRect.y + cp.hsv.x * hueRect.h};
    EmitRect(vertices_, indices_, hueRect.x - 1.0f, hy - 1.5f, hueRect.w + 2.0f, 3.0f, glm::vec4{1.0f});

    char rgbBuf[40]{};
    std::snprintf(rgbBuf, sizeof(rgbBuf), "R %.2f  G %.2f  B %.2f", static_cast<double>(cp.color.r),
                  static_cast<double>(cp.color.g), static_cast<double>(cp.color.b));
    EmitTextImmediate(vertices_, indices_, rgbBuf, svRect.x, svRect.y + svRect.h + 5.0f, style_.textPrimary,
                      style_.textScale * 0.85f);
}

void UiContext::EmitLoadingBannerNode(const UiNode& node) {
    const auto& lb{std::get<LoadingBannerData>(node.payload)};
    const float alpha{std::clamp(lb.alpha, 0.0f, 1.0f)};
    if (alpha <= 0.01f) {
        return;
    }

    const UiRect& cardRect{node.rect};
    const float clamped{(lb.fraction < 0.0f) ? -1.0f : std::clamp(lb.fraction, 0.0f, 1.0f)};
    glm::vec4 barAccent{style_.accent};
    if (lb.isError) {
        barAccent = glm::vec4{0.92f, 0.28f, 0.34f, 1.0f};
    } else if (clamped >= 0.999f) {
        barAccent = glm::vec4{0.22f, 0.82f, 0.52f, 1.0f};
    }
    barAccent.a *= alpha;

    const glm::vec4 bg{WithAlpha(style_.popupBg, style_.popupBg.a * alpha)};
    const glm::vec4 primaryText{WithAlpha(style_.textPrimary, style_.textPrimary.a * alpha)};
    const glm::vec4 mutedText{WithAlpha(style_.textMuted, style_.textMuted.a * alpha)};

    EmitPanelCard(overlayVertices_, overlayIndices_, cardRect, style_.cornerRadius, bg, barAccent, true,
                  1.15f + 0.35f * node.hoverMix);
    EmitCachedText(overlayVertices_, overlayIndices_, lb.titleCache, cardRect.x + 14.0f, cardRect.y + 9.0f,
                   primaryText);

    char rightBuf[24]{};
    if (lb.isError) {
        std::snprintf(rightBuf, sizeof(rightBuf), "Error");
    } else if (clamped < 0.0f) {
        std::snprintf(rightBuf, sizeof(rightBuf), "...");
    } else {
        std::snprintf(rightBuf, sizeof(rightBuf), "%d%%", static_cast<int>(std::lround(clamped * 100.0f)));
    }
    const float rightScale{style_.textScale * 0.92f};
    const float rightW{MeasureTextWidth(rightBuf, 0u, rightScale)};
    EmitTextImmediate(overlayVertices_, overlayIndices_, rightBuf, cardRect.x + cardRect.w - 14.0f - rightW,
                      cardRect.y + 9.0f, barAccent, rightScale);

    const UiRect trackRect{cardRect.x + 14.0f, cardRect.y + 31.0f, cardRect.w - 28.0f, 10.0f};
    EmitProgressTrack(overlayVertices_, overlayIndices_, trackRect, clamped, barAccent, alpha, node.hoverMix);

    if (!lb.detailText.empty()) {
        EmitCachedText(overlayVertices_, overlayIndices_, lb.detailCache, trackRect.x, cardRect.y + 46.0f, mutedText);
    }
}

void UiContext::EmitLoadingScreenOverlay() {
    const float vpW{static_cast<float>(viewportWidth_)};
    const float vpH{static_cast<float>(viewportHeight_)};
    EmitRect(overlayVertices_, overlayIndices_, 0.0f, 0.0f, vpW, vpH, style_.modalBackdrop);

    const float cardW{std::clamp(vpW - 48.0f, 300.0f, 480.0f)};
    constexpr float kPad{20.0f};
    const float innerW{cardW - 2.0f * kPad};
    const float statusScale{style_.textScale * 0.90f};

    std::vector<std::string> wrappedLines{};
    if (!loadingState_.status.empty()) {
        auto& slot{FontSlotAt(0u)};
        if (slot.ready && slot.atlas) {
            wrappedLines = text::TextShaper::WrapText(*slot.atlas, loadingState_.status, innerW,
                                                      EffectiveTextScale(0u, statusScale));
        } else {
            wrappedLines.emplace_back(loadingState_.status);
        }
        if (wrappedLines.size() > 3u) {
            wrappedLines.resize(3u);
            wrappedLines.back() = EllipsizeText(wrappedLines.back(), innerW, 0u, statusScale);
        }
    }

    constexpr float kLineStep{18.0f};
    const float statusH{wrappedLines.empty() ? 0.0f : (static_cast<float>(wrappedLines.size()) * kLineStep + 6.0f)};
    const float cardH{82.0f + statusH};
    const float cardX{(vpW - cardW) * 0.5f};
    const float cardY{(vpH - cardH) * 0.5f};
    const UiRect cardRect{cardX, cardY, cardW, cardH};

    const float clamped{(loadingState_.fraction < 0.0f) ? -1.0f : std::clamp(loadingState_.fraction, 0.0f, 1.0f)};
    glm::vec4 accentCol{style_.accent};
    if (loadingState_.isError) {
        accentCol = glm::vec4{0.92f, 0.28f, 0.34f, 1.0f};
    } else if (clamped >= 0.999f) {
        accentCol = glm::vec4{0.22f, 0.82f, 0.52f, 1.0f};
    }

    EmitPanelCard(overlayVertices_, overlayIndices_, cardRect, style_.cornerRadius, style_.windowBg, accentCol, true,
                  1.25f);
    EmitRoundedBox(overlayVertices_, overlayIndices_, cardX + 2.0f, cardY + 2.0f, cardW - 4.0f, 3.0f, 1.5f, accentCol,
                   glm::vec4{0.0f}, 0.0f, false);

    const float titleScale{style_.textScale * 1.08f};
    const std::string titleClipped{EllipsizeText(loadingState_.title.empty() ? "Loading..." : loadingState_.title,
                                                 innerW - 72.0f, 0u, titleScale)};
    EmitTextImmediate(overlayVertices_, overlayIndices_, titleClipped, cardX + kPad, cardY + 14.0f, style_.textPrimary,
                      titleScale);

    char rightBuf[24]{};
    if (loadingState_.isError) {
        std::snprintf(rightBuf, sizeof(rightBuf), "Error");
    } else if (clamped < 0.0f) {
        std::snprintf(rightBuf, sizeof(rightBuf), "Working");
    } else {
        std::snprintf(rightBuf, sizeof(rightBuf), "%d%%", static_cast<int>(std::lround(clamped * 100.0f)));
    }
    const float rightScale{style_.textScale * 0.92f};
    const float rightW{MeasureTextWidth(rightBuf, 0u, rightScale)};
    EmitTextImmediate(overlayVertices_, overlayIndices_, rightBuf, cardX + cardW - kPad - rightW, cardY + 15.0f,
                      accentCol, rightScale);

    const UiRect trackRect{cardX + kPad, cardY + 46.0f, innerW, 14.0f};
    EmitProgressTrack(overlayVertices_, overlayIndices_, trackRect, clamped, accentCol, 1.0f, 0.0f);

    float curY{trackRect.y + trackRect.h + 12.0f};
    for (const auto& line : wrappedLines) {
        EmitTextImmediate(overlayVertices_, overlayIndices_, line, cardX + kPad, curY, style_.textMuted, statusScale);
        curY += kLineStep;
    }
}

UiContext::ModalLayout UiContext::ComputeModalLayout(const QueuedMessageBox& modal) {
    ModalLayout layout{};
    const float vpW{static_cast<float>(viewportWidth_)};
    const float vpH{static_cast<float>(viewportHeight_)};

    static constexpr std::array<std::string_view, 1> kDefaultOk{"OK"};
    static constexpr std::array<std::string_view, 2> kDefaultConfirm{"Cancel", "OK"};
    if (modal.buttons.empty()) {
        const auto fallback{(modal.type == MessageBoxType::Confirm) ? std::span<const std::string_view>{kDefaultConfirm}
                                                                    : std::span<const std::string_view>{kDefaultOk}};
        layout.resolvedButtons.assign(fallback.begin(), fallback.end());
    } else {
        for (const auto& b : modal.buttons) {
            layout.resolvedButtons.push_back(b);
        }
    }

    const float cardW{std::clamp(vpW - 48.0f, 300.0f, 460.0f)};
    constexpr float kPad{18.0f};
    const float innerW{cardW - 2.0f * kPad};

    if (!modal.message.empty()) {
        auto& slot{FontSlotAt(0u)};
        if (slot.ready && slot.atlas) {
            layout.bodyLines = text::TextShaper::WrapText(*slot.atlas, modal.message, innerW,
                                                          EffectiveTextScale(0u, style_.textScale));
        } else {
            layout.bodyLines.emplace_back(modal.message);
        }
        if (layout.bodyLines.size() > 10u) {
            layout.bodyLines.resize(10u);
            layout.bodyLines.back() = EllipsizeText(layout.bodyLines.back(), innerW, 0u, style_.textScale);
        }
    }

    constexpr float kLineStep{20.0f};
    const float bodyH{std::max(24.0f, static_cast<float>(layout.bodyLines.size()) * kLineStep)};
    const float btnH{style_.rowHeight + 2.0f};
    const float cardH{style_.headerHeight + kPad * 2.0f + bodyH + 14.0f + btnH};
    const float cardX{(vpW - cardW) * 0.5f};
    const float cardY{(vpH - cardH) * 0.5f};
    layout.cardRect = UiRect{cardX, cardY, cardW, cardH};

    constexpr float kBtnGap{8.0f};
    const size_t btnCount{layout.resolvedButtons.size()};
    const float maxBtnW{std::clamp(
        (innerW - kBtnGap * static_cast<float>(btnCount - 1u)) / static_cast<float>(btnCount), 36.0f, 128.0f)};
    const float totalBtnsW{maxBtnW * static_cast<float>(btnCount) + kBtnGap * static_cast<float>(btnCount - 1u)};
    float bx{cardX + cardW - kPad - totalBtnsW};
    const float by{cardY + cardH - kPad - btnH + 2.0f};

    layout.buttonRects.reserve(btnCount);
    for (size_t i{0}; i < btnCount; ++i) {
        layout.buttonRects.push_back(UiRect{bx, by, maxBtnW, btnH});
        bx += maxBtnW + kBtnGap;
    }
    return layout;
}

void UiContext::EmitModalOverlay() {
    if (modalQueue_.empty()) {
        return;
    }
    const QueuedMessageBox& modal{modalQueue_.front()};
    const float vpW{static_cast<float>(viewportWidth_)};
    const float vpH{static_cast<float>(viewportHeight_)};

    if (modal.dimBackground) {
        EmitRect(overlayVertices_, overlayIndices_, 0.0f, 0.0f, vpW, vpH, style_.modalBackdrop);
    }

    const ModalLayout layout{ComputeModalLayout(modal)};
    const UiRect& cardRect{layout.cardRect};
    const float cardX{cardRect.x};
    const float cardY{cardRect.y};
    const float cardW{cardRect.w};
    const float cardH{cardRect.h};
    constexpr float kPad{18.0f};
    const float innerW{cardW - 2.0f * kPad};
    constexpr float kLineStep{20.0f};
    const float btnH{style_.rowHeight + 2.0f};

    const glm::vec4 accent{GetMessageAccentColor(modal.type)};
    EmitPanelCard(overlayVertices_, overlayIndices_, cardRect, style_.cornerRadius, style_.popupBg,
                  WithAlpha(accent, 0.85f), true, 1.25f);
    EmitRoundedBox(overlayVertices_, overlayIndices_, cardX + 1.0f, cardY + 1.0f, cardW - 2.0f,
                   style_.headerHeight - 1.0f, std::max(1.0f, style_.cornerRadius - 1.0f), style_.headerBg,
                   glm::vec4{0.0f}, 0.0f, false);
    EmitRoundedBox(overlayVertices_, overlayIndices_, cardX + 6.0f, cardY + 7.0f, 3.0f, style_.headerHeight - 14.0f,
                   1.5f, accent, glm::vec4{0.0f}, 0.0f, false);

    const std::string titleClipped{
        EllipsizeText(modal.title.empty() ? "Message" : modal.title, cardW - 36.0f, 0u, style_.textScale)};
    EmitTextImmediate(overlayVertices_, overlayIndices_, titleClipped, cardX + kPad, cardY + 6.0f, style_.textPrimary,
                      style_.textScale);

    float textY{cardY + style_.headerHeight + kPad - 2.0f};
    for (const auto& line : layout.bodyLines) {
        EmitTextImmediate(overlayVertices_, overlayIndices_, line, cardX + kPad, textY, style_.textPrimary,
                          style_.textScale);
        textY += kLineStep;
    }

    const float sepY{cardY + cardH - kPad - btnH - 10.0f};
    EmitRect(overlayVertices_, overlayIndices_, cardX + kPad, sepY, innerW, 1.0f,
             WithAlpha(style_.windowBorder, 0.45f));

    for (size_t i{0}; i < layout.resolvedButtons.size(); ++i) {
        const UiRect& btnRect{layout.buttonRects[i]};
        const bool isPrimary{i + 1u == layout.resolvedButtons.size()};
        const float hv{(i < modal.buttonHoverMix.size()) ? modal.buttonHoverMix[i] : 0.0f};
        const bool pressed{(activeModalPressedBtn_ == static_cast<int>(i)) &&
                           (modal.hoveredButton == static_cast<int>(i))};

        const glm::vec4 baseFill{isPrimary ? WithAlpha(accent, 0.28f) : style_.widgetBg};
        const glm::vec4 hoverFill{isPrimary ? WithAlpha(accent, 0.48f) : style_.widgetHover};
        const glm::vec4 fill{pressed ? style_.widgetActive : glm::mix(baseFill, hoverFill, hv)};
        const glm::vec4 border{glm::mix(isPrimary ? accent : style_.windowBorder, accent, hv)};
        EmitRoundedBox(overlayVertices_, overlayIndices_, btnRect.x, btnRect.y, btnRect.w, btnRect.h,
                       style_.widgetRadius, fill, border, 1.0f + 0.35f * hv, false);

        const std::string lbl{EllipsizeText(layout.resolvedButtons[i], btnRect.w - 10.0f, 0u, style_.textScale)};
        const float lblW{MeasureTextWidth(lbl, 0u, style_.textScale)};
        EmitTextImmediate(overlayVertices_, overlayIndices_, lbl, btnRect.x + (btnRect.w - lblW) * 0.5f,
                          btnRect.y + 5.0f, style_.textPrimary, style_.textScale);
    }
}

void UiContext::EmitTooltipOverlay() {
    if (!hoveredId_.IsValid() || HasOpenModal() || openDropdownId_.IsValid() || openColorId_.IsValid()) {
        return;
    }
    const UiNode* hoveredNode{GetNode(hoveredId_)};
    if (!hoveredNode || !hoveredNode->visible || !hoveredNode->effectiveEnabled || hoveredNode->tooltip.empty()) {
        return;
    }

    const float scale{style_.textScale * 0.88f};
    constexpr float kPadX{10.0f};
    constexpr float kPadY{6.0f};
    const float textW{std::max(24.0f, MeasureTextWidth(hoveredNode->tooltip, 0u, scale))};
    const float tipW{std::min(textW + 2.0f * kPadX, std::max(120.0f, static_cast<float>(viewportWidth_) - 16.0f))};
    constexpr float kTipH{26.0f};

    float tx{input_.mouseX + 14.0f};
    float ty{input_.mouseY + 16.0f};
    if (tx + tipW + 6.0f > static_cast<float>(viewportWidth_)) {
        tx = std::max(6.0f, input_.mouseX - tipW - 10.0f);
    }
    if (ty + kTipH + 6.0f > static_cast<float>(viewportHeight_)) {
        ty = std::max(6.0f, input_.mouseY - kTipH - 10.0f);
    }

    EmitPanelCard(overlayVertices_, overlayIndices_, UiRect{tx, ty, tipW, kTipH}, style_.widgetRadius, style_.popupBg,
                  WithAlpha(style_.accent, 0.78f), true, 1.0f);
    const std::string clipped{EllipsizeText(hoveredNode->tooltip, tipW - 2.0f * kPadX, 0u, scale)};
    EmitTextImmediate(overlayVertices_, overlayIndices_, clipped, tx + kPadX, ty + kPadY, style_.textPrimary, scale);
}

void UiContext::ShowMessageBox(std::string_view id, std::string_view title, std::string_view message,
                               MessageBoxType type, std::span<const std::string_view> buttons,
                               std::function<void(int)> onResult, bool dimBackground) {
    const std::string resolvedKey{id.empty() ? std::string{title} : std::string{id}};
    for (const auto& existing : modalQueue_) {
        if (existing.idKey == resolvedKey) {
            return;
        }
    }

    QueuedMessageBox entry{};
    entry.idKey = resolvedKey;
    entry.title = std::string{title};
    entry.message = std::string{message};
    entry.type = type;
    entry.callback = std::move(onResult);
    entry.dimBackground = dimBackground;
    for (const std::string_view b : buttons) {
        entry.buttons.emplace_back(b);
    }
    modalQueue_.push_back(std::move(entry));
    geometryDirty_ = true;
}

void UiContext::CloseMessageBox(std::string_view id) {
    if (modalQueue_.empty()) {
        return;
    }
    if (id.empty()) {
        modalQueue_.erase(modalQueue_.begin());
    } else {
        std::erase_if(modalQueue_, [id](const QueuedMessageBox& m) { return m.idKey == id; });
    }
    activeModalPressedBtn_ = -1;
    geometryDirty_ = true;
}

bool UiContext::HasOpenModal() const noexcept {
    return !modalQueue_.empty() || loadingState_.active;
}

void UiContext::ShowLoadingScreen(std::string_view title, float fraction, std::string_view statusText, bool isError) {
    loadingState_.active = true;
    loadingState_.title = std::string{title};
    loadingState_.fraction = fraction;
    loadingState_.status = std::string{statusText};
    loadingState_.isError = isError;
    geometryDirty_ = true;
}

void UiContext::HideLoadingScreen() noexcept {
    if (loadingState_.active) {
        loadingState_.active = false;
        geometryDirty_ = true;
    }
}

} // namespace bgl::ui
