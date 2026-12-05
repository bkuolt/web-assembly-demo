/**
 * @file UiLayout.cpp
 * @brief Two-pass retained UI tree layout engine, viewport anchoring, and HarfBuzz text shaping cache.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>

namespace bgl::ui {

namespace {

void FormatFloatValue(char* dst, size_t dstSize, std::string_view fmt, float value) noexcept {
    int precision{2};
    std::string_view suffix{};
    if (const size_t dotPos{fmt.find('.')}; dotPos != std::string_view::npos && dotPos + 1 < fmt.size()) {
        const char digit{fmt[dotPos + 1]};
        if (digit >= '0' && digit <= '6') {
            precision = digit - '0';
        }
        const size_t endBrace{fmt.find('}', dotPos)};
        if (endBrace != std::string_view::npos && endBrace + 1 < fmt.size()) {
            suffix = fmt.substr(endBrace + 1);
        } else if (const size_t fPos{fmt.find('f', dotPos)}; fPos != std::string_view::npos && fPos + 1 < fmt.size()) {
            suffix = fmt.substr(fPos + 1);
        }
    }
    if (suffix.empty()) {
        std::snprintf(dst, dstSize, "%.*f", precision, static_cast<double>(value));
    } else {
        std::snprintf(dst, dstSize, "%.*f%.*s", precision, static_cast<double>(value), static_cast<int>(suffix.size()),
                      suffix.data());
    }
}

void ShiftRect(UiRect& r, float dx, float dy) noexcept {
    r.x += dx;
    r.y += dy;
}

[[nodiscard]] uint64_t HashTextFnv1a(std::string_view text) noexcept {
    uint64_t h{14695981039346656037ull};
    for (unsigned char c : text) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ull;
    }
    return h;
}

[[nodiscard]] uint32_t PackStyleFlags(const TextStyle& s) noexcept {
    uint32_t flags{static_cast<uint32_t>(std::to_underlying(s.align)) & 0x3u};
    if (s.wordWrap) {
        flags |= (1u << 2u);
    }
    if (s.richText) {
        flags |= (1u << 3u);
    }
    flags ^= (s.maxLines & 0xFFu) << 4u;
    flags ^= (std::bit_cast<uint32_t>(s.letterSpacing) & 0xFFu) << 12u;
    flags ^= (std::bit_cast<uint32_t>(s.lineHeightScale) & 0xFFFu) << 20u;
    return flags;
}

} // namespace

float UiContext::MeasureTextWidth(std::string_view text, uint32_t fontSlot, float scale) {
    if (text.empty()) {
        return 0.0f;
    }
    auto& slot{FontSlotAt(fontSlot)};
    if (!slot.ready || !slot.atlas) {
        return static_cast<float>(text.size()) * 9.0f * scale;
    }
    return font::TextShaper::Measure(*slot.atlas, text, EffectiveTextScale(fontSlot, scale)).x;
}

std::string UiContext::EllipsizeText(std::string_view text, float maxWidth, uint32_t fontSlot, float scale) {
    if (text.empty() || maxWidth <= 8.0f || MeasureTextWidth(text, fontSlot, scale) <= maxWidth) {
        return std::string{text};
    }
    size_t lo{0};
    size_t hi{text.size()};
    while (lo < hi) {
        const size_t mid{lo + (hi - lo + 1) / 2};
        std::string probe{text.substr(0, mid)};
        probe.append("...");
        if (MeasureTextWidth(probe, fontSlot, scale) <= maxWidth) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    while (lo > 0 && (static_cast<unsigned char>(text[lo]) & 0xC0u) == 0x80u) {
        --lo;
    }
    if (lo == 0) {
        return "...";
    }
    std::string out{text.substr(0, lo)};
    out.append("...");
    return out;
}

void UiContext::EnsureShapedText(CachedText& cache, std::string_view text, uint32_t fontSlot, float maxWidth,
                                 float scale, const TextStyle& style) {
    auto& slot{FontSlotAt(fontSlot)};
    if (slot.ready && slot.atlas && slot.atlas->GetAtlasEpoch() != slot.knownAtlasEpoch) {
        slot.knownAtlasEpoch = slot.atlas->GetAtlasEpoch();
        ++atlasEpoch_;
        MarkAllTextDirty();
    }

    const bool sameInputs{
        cache.valid && cache.atlasEpoch == atlasEpoch_ && cache.source == text && cache.fontSlot == fontSlot &&
        std::abs(cache.maxWidth - maxWidth) < 0.1f && std::abs(cache.scale - scale) < 1e-4f &&
        cache.align == style.align && cache.wordWrap == style.wordWrap && cache.maxLines == style.maxLines &&
        std::abs(cache.lineHeightScale - style.lineHeightScale) < 1e-4f &&
        std::abs(cache.letterSpacing - style.letterSpacing) < 1e-4f && cache.richText == style.richText};
    if (sameInputs) {
        return;
    }

    cache.source.assign(text);
    cache.fontSlot = fontSlot;
    cache.maxWidth = maxWidth;
    cache.scale = scale;
    cache.align = style.align;
    cache.wordWrap = style.wordWrap;
    cache.maxLines = style.maxLines;
    cache.lineHeightScale = style.lineHeightScale;
    cache.letterSpacing = style.letterSpacing;
    cache.richText = style.richText;
    cache.atlasEpoch = atlasEpoch_;
    cache.quads.clear();

    if (text.empty()) {
        cache.ellipsized.clear();
        cache.measuredSize = {0.0f, 0.0f};
        cache.valid = true;
        return;
    }

    const ShaperCacheKey key{
        .atlasEpoch = atlasEpoch_,
        .fontSlot = fontSlot,
        .textHash = HashTextFnv1a(text),
        .maxWidthBits = std::bit_cast<uint32_t>(maxWidth),
        .scaleBits = std::bit_cast<uint32_t>(scale),
        .styleFlags = PackStyleFlags(style),
    };
    for (auto& entry : shaperCache_) {
        if (entry.key == key && entry.source == text) {
            ++shaperCacheHits_;
            entry.lastUsedTick = ++shaperUseTick_;
            cache.measuredSize = entry.layout.bounds;
            cache.quads = entry.layout.quads;
            cache.valid = true;
            return;
        }
    }

    ++shaperCacheMisses_;
    const bool useStyled{style.wordWrap || style.maxLines > 0 || style.align != TextAlign::Left ||
                         std::abs(style.lineHeightScale - 1.0f) > 1e-4f || std::abs(style.letterSpacing) > 1e-4f ||
                         style.richText};
    cache.ellipsized =
        (!style.wordWrap && maxWidth > 0.0f) ? EllipsizeText(text, maxWidth, fontSlot, scale) : std::string{text};

    font::TextLayout shapedLayout{};
    if (slot.ready && slot.atlas) {
        const float effScale{EffectiveTextScale(fontSlot, scale)};
        if (useStyled) {
            font::FontAtlas* boldAtlas{
                (slot.boldSlot > 0 && slot.boldSlot < fontSlots_.size() && fontSlots_[slot.boldSlot].ready)
                    ? fontSlots_[slot.boldSlot].atlas.get()
                    : nullptr};
            font::FontAtlas* italicAtlas{
                (slot.italicSlot > 0 && slot.italicSlot < fontSlots_.size() && fontSlots_[slot.italicSlot].ready)
                    ? fontSlots_[slot.italicSlot].atlas.get()
                    : nullptr};
            shapedLayout =
                font::TextShaper::ShapeStyled(*slot.atlas, cache.ellipsized, 0.0f, 0.0f, glm::vec4{1.0f}, effScale,
                                              font::TextShapeOptions{
                                                  .align = style.align,
                                                  .wordWrap = style.wordWrap,
                                                  .maxWidth = maxWidth,
                                                  .maxLines = style.maxLines,
                                                  .lineHeightScale = style.lineHeightScale,
                                                  .letterSpacing = style.letterSpacing,
                                                  .richText = style.richText,
                                              },
                                              boldAtlas, italicAtlas);
        } else {
            shapedLayout =
                font::TextShaper::Shape(*slot.atlas, cache.ellipsized, 0.0f, 0.0f, glm::vec4{1.0f}, effScale);
        }
        cache.measuredSize = shapedLayout.bounds;
        cache.quads = shapedLayout.quads;

        if (shaperCache_.size() >= kMaxShaperCacheEntries) {
            auto lruIt{std::ranges::min_element(shaperCache_, {}, &ShaperCacheEntry::lastUsedTick)};
            if (lruIt != shaperCache_.end()) {
                *lruIt = ShaperCacheEntry{
                    .key = key,
                    .source = std::string{text},
                    .layout = std::move(shapedLayout),
                    .lastUsedTick = ++shaperUseTick_,
                };
            }
        } else {
            shaperCache_.push_back(ShaperCacheEntry{
                .key = key,
                .source = std::string{text},
                .layout = std::move(shapedLayout),
                .lastUsedTick = ++shaperUseTick_,
            });
        }
    } else {
        cache.measuredSize = {static_cast<float>(cache.ellipsized.size()) * 9.0f * scale, 14.0f * scale};
    }
    cache.valid = true;
}

UiRect UiContext::ComputeAnchorRect(Anchor anchor, float x, float y, float w, float h) const noexcept {
    const float vpW{static_cast<float>(viewportWidth_)};
    const float vpH{static_cast<float>(viewportHeight_)};
    constexpr float kMargin{16.0f};

    float rx{x};
    float ry{y};
    switch (anchor) {
    case Anchor::TopLeft:
        rx = kMargin;
        ry = kMargin;
        break;
    case Anchor::TopRight:
        rx = std::max(kMargin, vpW - w - kMargin);
        ry = kMargin;
        break;
    case Anchor::BottomLeft:
        rx = kMargin;
        ry = std::max(kMargin, vpH - h - kMargin);
        break;
    case Anchor::BottomRight:
        rx = std::max(kMargin, vpW - w - kMargin);
        ry = std::max(kMargin, vpH - h - kMargin);
        break;
    case Anchor::Center:
        rx = std::max(0.0f, (vpW - w) * 0.5f);
        ry = std::max(0.0f, (vpH - h) * 0.5f);
        break;
    case Anchor::Custom:
    default:
        if (x < 0.0f) {
            rx = std::max(kMargin, vpW - w - kMargin);
        }
        break;
    }
    return UiRect{rx, ry, w, h};
}

void UiContext::ComputeLayout() {
    for (const UiId rootId : topLevelRoots_) {
        UiNode* root{GetNode(rootId)};
        if (!root || !root->visible) {
            continue;
        }
        LayoutTopLevel(*root);
    }
    layoutDirty_ = false;
    geometryDirty_ = true;
}

void UiContext::ShiftSubtree(UiId subId, float dx, float dy) noexcept {
    if (std::abs(dx) <= 1e-4f && std::abs(dy) <= 1e-4f) {
        return;
    }
    UiNode* n{GetNode(subId)};
    if (!n) {
        return;
    }
    ShiftRect(n->rect, dx, dy);
    if (auto* w = std::get_if<WindowData>(&n->payload)) {
        ShiftRect(w->headerRect, dx, dy);
    } else if (auto* d = std::get_if<DialogData>(&n->payload)) {
        ShiftRect(d->headerRect, dx, dy);
        ShiftRect(d->closeBtnRect, dx, dy);
    } else if (auto* p = std::get_if<PanelData>(&n->payload)) {
        ShiftRect(p->headerRect, dx, dy);
        ShiftRect(p->resizeHandleRect, dx, dy);
    } else if (auto* g = std::get_if<GroupData>(&n->payload)) {
        ShiftRect(g->headerRect, dx, dy);
    } else if (auto* s = std::get_if<SectionData>(&n->payload)) {
        ShiftRect(s->headerRect, dx, dy);
    } else if (auto* sl = std::get_if<SliderData>(&n->payload)) {
        ShiftRect(sl->trackRect, dx, dy);
    } else if (auto* dd = std::get_if<DropdownData>(&n->payload)) {
        ShiftRect(dd->anchorRect, dx, dy);
    } else if (auto* cp = std::get_if<ColorPickerData>(&n->payload)) {
        ShiftRect(cp->swatchRect, dx, dy);
    } else if (auto* pr = std::get_if<ProgressData>(&n->payload)) {
        ShiftRect(pr->trackRect, dx, dy);
    } else if (auto* sp = std::get_if<SparklineData>(&n->payload)) {
        ShiftRect(sp->boxRect, dx, dy);
    } else if (auto* og = std::get_if<OptionGroupData>(&n->payload)) {
        for (auto& ir : og->itemRects) {
            ShiftRect(ir, dx, dy);
        }
    } else if (auto* tb = std::get_if<TabBarData>(&n->payload)) {
        for (auto& tr : tb->tabRects) {
            ShiftRect(tr, dx, dy);
        }
    } else if (auto* ti = std::get_if<TextInputData>(&n->payload)) {
        ShiftRect(ti->inputRect, dx, dy);
        ShiftRect(ti->clearRect, dx, dy);
    } else if (auto* v3 = std::get_if<Vec3EditData>(&n->payload)) {
        for (auto& r : v3->axisRects) {
            ShiftRect(r, dx, dy);
        }
    } else if (auto* tn = std::get_if<TreeNodeData>(&n->payload)) {
        ShiftRect(tn->headerRect, dx, dy);
        ShiftRect(tn->chevronRect, dx, dy);
    } else if (auto* sc = std::get_if<ScrollData>(&n->payload)) {
        ShiftRect(sc->trackRect, dx, dy);
        ShiftRect(sc->thumbRect, dx, dy);
        ShiftRect(sc->effectiveClip, dx, dy);
        sc->effectiveClip = UiRect::Intersect(sc->effectiveClip, UiRect{0.0f, 0.0f, static_cast<float>(viewportWidth_),
                                                                        static_cast<float>(viewportHeight_)});
    }
    UiId ch{n->firstChild};
    while (ch.IsValid()) {
        const UiId nx{GetNode(ch) ? GetNode(ch)->nextSibling : UiId{}};
        ShiftSubtree(ch, dx, dy);
        ch = nx;
    }
}

void UiContext::UpdateSliderTextCaches(UiNode& node, SliderData& sl) {
    char valBuf[48]{};
    FormatFloatValue(valBuf, sizeof(valBuf), sl.format, sl.value);
    if (sl.formattedValue != valBuf || !sl.valueCache.valid) {
        sl.formattedValue.assign(valBuf);
        EnsureShapedText(sl.valueCache, sl.formattedValue, node.effectiveFontSlot, -1.0f, style_.textScale * 0.9f);
    }
    EnsureShapedText(sl.labelCache, SplitDisplayLabel(sl.label), node.effectiveFontSlot,
                     std::max(20.0f, node.rect.w - sl.valueCache.measuredSize.x - 8.0f), style_.textScale * 0.9f);
}

void UiContext::LayoutTopLevel(UiNode& node) {
    const uint32_t rootFont{node.hasExplicitFont ? node.fontSlot : 0u};
    node.effectiveFontSlot = rootFont;
    node.effectiveEnabled = node.enabled;

    if (node.kind == UiNodeKind::Window) {
        auto& w{std::get<WindowData>(node.payload)};
        const float baseX{(w.x < 0.0f && w.anchor == Anchor::Custom)
                              ? std::max(16.0f, static_cast<float>(viewportWidth_) - w.width - 16.0f)
                              : w.x};
        const UiRect initialAnchor{
            ComputeAnchorRect(w.anchor, baseX, w.y, w.width, style_.headerHeight + style_.padding)};
        float ax{initialAnchor.x + w.dragOffset.x};
        float ay{initialAnchor.y + w.dragOffset.y};
        const float maxX{std::max(0.0f, static_cast<float>(viewportWidth_) - 80.0f)};
        const float maxY{std::max(0.0f, static_cast<float>(viewportHeight_) - 40.0f)};
        ax = std::clamp(ax, 0.0f, maxX);
        ay = std::clamp(ay, 0.0f, maxY);

        const float innerW{std::max(40.0f, w.width - 2.0f * style_.padding)};
        EnsureShapedText(w.titleCache, SplitDisplayLabel(w.title), rootFont, std::max(24.0f, w.width - 28.0f),
                         style_.textScale);

        const float contentStartY{ay + style_.headerHeight + style_.padding};
        const float usedH{LayoutVerticalChildren(node.id, ax + style_.padding, contentStartY, innerW,
                                                 style_.itemSpacing, rootFont, node.effectiveEnabled)};
        const float netUsedH{(usedH > 0.0f) ? (usedH - style_.itemSpacing) : 0.0f};
        const float totalH{
            std::max(style_.headerHeight + style_.padding, style_.headerHeight + style_.padding * 2.0f + netUsedH)};
        node.rect = UiRect{ax, ay, w.width, totalH};
        w.headerRect = UiRect{ax, ay, w.width, style_.headerHeight};

        const UiRect finalAnchor{ComputeAnchorRect(w.anchor, baseX, w.y, w.width, totalH)};
        const float clampMaxX{std::max(0.0f, static_cast<float>(viewportWidth_) - w.width)};
        const float clampMaxY{std::max(0.0f, static_cast<float>(viewportHeight_) - totalH)};
        const float finalX{std::clamp(finalAnchor.x + w.dragOffset.x, 0.0f, clampMaxX)};
        const float finalY{std::clamp(finalAnchor.y + w.dragOffset.y, 0.0f, clampMaxY)};
        ShiftSubtree(node.id, finalX - ax, finalY - ay);
        node.dirty = UiDirtyFlags::None;
        return;
    }

    if (node.kind == UiNodeKind::Dialog) {
        auto& d{std::get<DialogData>(node.payload)};
        const float dlgW{std::min(d.width, std::max(180.0f, static_cast<float>(viewportWidth_) - 24.0f))};
        const UiRect initialAnchor{
            ComputeAnchorRect(Anchor::Center, 0.0f, 0.0f, dlgW, style_.headerHeight + style_.padding)};
        const float ax{initialAnchor.x + d.dragOffset.x};
        const float ay{initialAnchor.y + d.dragOffset.y};
        const float innerW{std::max(40.0f, dlgW - 2.0f * style_.padding)};
        EnsureShapedText(d.titleCache, SplitDisplayLabel(d.title), rootFont,
                         std::max(24.0f, dlgW - (d.closeable ? 44.0f : 28.0f)), style_.textScale);

        const float contentStartY{ay + style_.headerHeight + style_.padding};
        const float usedH{LayoutVerticalChildren(node.id, ax + style_.padding, contentStartY, innerW,
                                                 style_.itemSpacing, rootFont, node.effectiveEnabled)};
        const float netUsedH{(usedH > 0.0f) ? (usedH - style_.itemSpacing) : 0.0f};
        float totalH{
            std::max(style_.headerHeight + style_.padding, style_.headerHeight + style_.padding * 2.0f + netUsedH)};
        if (d.maxHeight > 0.0f) {
            totalH = std::min(totalH, std::max(style_.headerHeight + 24.0f, d.maxHeight));
        }
        node.rect = UiRect{ax, ay, dlgW, totalH};
        d.headerRect = UiRect{ax, ay, dlgW, style_.headerHeight};
        d.closeBtnRect = d.closeable ? UiRect{ax + dlgW - 24.0f, ay + 4.0f, 20.0f, 20.0f} : UiRect{};

        const UiRect finalAnchor{ComputeAnchorRect(Anchor::Center, 0.0f, 0.0f, dlgW, totalH)};
        const float clampMaxX{std::max(0.0f, static_cast<float>(viewportWidth_) - dlgW)};
        const float clampMaxY{std::max(0.0f, static_cast<float>(viewportHeight_) - totalH)};
        const float finalX{std::clamp(finalAnchor.x + d.dragOffset.x, 0.0f, clampMaxX)};
        const float finalY{std::clamp(finalAnchor.y + d.dragOffset.y, 0.0f, clampMaxY)};
        ShiftSubtree(node.id, finalX - ax, finalY - ay);
        node.dirty = UiDirtyFlags::None;
        return;
    }

    if (node.kind == UiNodeKind::Panel) {
        auto& p{std::get<PanelData>(node.payload)};
        const UiRect initialAnchor{
            ComputeAnchorRect(p.anchor, p.x, p.y, p.width, std::max(p.height, style_.headerHeight + p.padding))};
        const float px{initialAnchor.x};
        const float py{initialAnchor.y};

        const bool hasTitle{!p.title.empty()};
        if (hasTitle) {
            const float titleX{px + (p.collapsible ? 28.0f : 15.0f)};
            EnsureShapedText(p.titleCache, SplitDisplayLabel(p.title), rootFont,
                             std::max(24.0f, p.width - (titleX - px) - 10.0f), style_.textScale);
            p.headerRect = UiRect{px + 1.0f, py + 1.0f, std::max(2.0f, p.width - 2.0f), style_.headerHeight - 1.0f};
        } else {
            p.headerRect = UiRect{};
        }

        const float contentTop{py + (hasTitle ? (style_.headerHeight + p.padding) : p.padding)};
        const float innerW{std::max(24.0f, p.width - 2.0f * p.padding)};
        float finalH{style_.headerHeight};
        if (p.open) {
            const float usedH{LayoutVerticalChildren(node.id, px + p.padding, contentTop, innerW, style_.itemSpacing,
                                                     rootFont, node.effectiveEnabled)};
            const float endY{contentTop + usedH};
            finalH = std::max(
                {p.height, style_.headerHeight, (endY - py) + p.padding - (usedH > 0.0f ? style_.itemSpacing : 0.0f)});
        }
        node.rect = UiRect{px, py, p.width, finalH};
        p.resizeHandleRect =
            (p.resizable && p.open) ? UiRect{px + p.width - 14.0f, py + finalH - 14.0f, 14.0f, 14.0f} : UiRect{};
        if (p.anchor != Anchor::Custom) {
            const UiRect finalAnchor{ComputeAnchorRect(p.anchor, p.x, p.y, p.width, finalH)};
            ShiftSubtree(node.id, finalAnchor.x - px, finalAnchor.y - py);
        }
        node.dirty = UiDirtyFlags::None;
        return;
    }

    if (node.kind == UiNodeKind::Badge) {
        auto& b{std::get<BadgeData>(node.payload)};
        const float scale{style_.textScale * 0.85f};
        EnsureShapedText(b.textCache, b.text, rootFont, -1.0f, scale);
        const float badgeW{std::max(36.0f, b.textCache.measuredSize.x + 18.0f)};
        node.rect = UiRect{b.x, b.y, badgeW, 20.0f};
        node.dirty = UiDirtyFlags::None;
        return;
    }

    if (node.kind == UiNodeKind::LoadingBanner) {
        auto& lb{std::get<LoadingBannerData>(node.payload)};
        const float vpW{static_cast<float>(viewportWidth_)};
        const float vpH{static_cast<float>(viewportHeight_)};
        const float cardW{std::clamp(vpW - 36.0f, 240.0f, 440.0f)};
        const float cardH{68.0f};
        const float cardX{(vpW - cardW) * 0.5f};
        const float cardY{std::max(12.0f, vpH - cardH - 22.0f)};
        node.rect = UiRect{cardX, cardY, cardW, cardH};
        EnsureShapedText(lb.titleCache, lb.title, rootFont, cardW - 76.0f, style_.textScale);
        EnsureShapedText(lb.detailCache, lb.detailText, rootFont, cardW - 28.0f, style_.textScale * 0.84f);
        node.dirty = UiDirtyFlags::None;
    }
}

float UiContext::LayoutVerticalChildren(UiId parentId, float startX, float startY, float availWidth, float spacing,
                                        uint32_t parentFontSlot, bool parentEnabled) {
    const UiNode* parent{GetNode(parentId)};
    if (!parent) {
        return 0.0f;
    }

    float curY{startY};
    bool anyVisible{false};
    UiId childId{parent->firstChild};
    while (childId.IsValid()) {
        UiId nextId{};
        bool isVisible{false};
        if (const UiNode* c{GetNode(childId)}) {
            nextId = c->nextSibling;
            isVisible = c->visible;
        }
        if (isVisible) {
            const float h{MeasureAndPlaceChild(childId, startX, curY, availWidth, parentFontSlot, parentEnabled)};
            curY += h + spacing;
            anyVisible = true;
        }
        childId = nextId;
    }
    return anyVisible ? (curY - startY) : 0.0f;
}

float UiContext::LayoutContainerChildren(UiNode& container, float innerX, float innerY, float innerW) {
    const auto& c{std::get<ContainerData>(container.payload)};
    if (!c.horizontal) {
        const float used{LayoutVerticalChildren(container.id, innerX, innerY, innerW, c.spacing,
                                                container.effectiveFontSlot, container.effectiveEnabled)};
        return (used > 0.0f) ? (used - c.spacing) : 0.0f;
    }

    const uint32_t cols{(c.columns > 0u) ? c.columns : 2u};
    const float slotW{(c.itemWidth > 0.0f) ? c.itemWidth
                                           : std::max(24.0f, (innerW - static_cast<float>(cols - 1u) * c.spacing) /
                                                                 static_cast<float>(cols))};

    float curX{innerX};
    float rowY{innerY};
    float rowMaxH{0.0f};
    uint32_t colIdx{0};
    float totalMaxY{innerY};

    UiId childId{container.firstChild};
    while (childId.IsValid()) {
        UiNode* child{GetNode(childId)};
        const UiId nextId{child ? child->nextSibling : UiId{}};
        if (child && child->visible) {
            if (colIdx > 0u) {
                const bool autoWrap{(c.columns == 0u) || c.wrap};
                const bool wrapByCount{!autoWrap && (c.columns > 0u) && (colIdx % cols == 0u)};
                const bool wrapByWidth{autoWrap && (curX + slotW > innerX + innerW + 0.5f)};
                if (wrapByCount || wrapByWidth) {
                    curX = innerX;
                    rowY += rowMaxH + c.spacing;
                    rowMaxH = 0.0f;
                    colIdx = 0u;
                }
            }

            const float ch{MeasureAndPlaceChild(childId, curX, rowY, slotW, container.effectiveFontSlot,
                                                container.effectiveEnabled)};
            rowMaxH = std::max(rowMaxH, ch);
            totalMaxY = std::max(totalMaxY, rowY + rowMaxH);
            curX += slotW + c.spacing;
            ++colIdx;
        }
        childId = nextId;
    }

    return std::max(0.0f, totalMaxY - innerY);
}

float UiContext::MeasureAndPlaceChild(UiId id, float x, float y, float availWidth, uint32_t parentFontSlot,
                                      bool parentEnabled) {
    UiNode* node{GetNode(id)};
    if (!node) {
        return 0.0f;
    }

    const uint32_t effFont{node->hasExplicitFont ? node->fontSlot : parentFontSlot};
    const bool effEnabled{parentEnabled && node->enabled};
    node->effectiveFontSlot = effFont;
    node->effectiveEnabled = effEnabled;

    switch (node->kind) {
    case UiNodeKind::Panel: {
        auto& p{std::get<PanelData>(node->payload)};
        const float w{availWidth};
        const bool hasTitle{!p.title.empty()};
        if (hasTitle) {
            const float titleX{x + (p.collapsible ? 28.0f : 15.0f)};
            EnsureShapedText(p.titleCache, SplitDisplayLabel(p.title), effFont,
                             std::max(24.0f, w - (titleX - x) - 10.0f), style_.textScale);
            p.headerRect = UiRect{x + 1.0f, y + 1.0f, std::max(2.0f, w - 2.0f), style_.headerHeight - 1.0f};
        } else {
            p.headerRect = UiRect{};
        }
        const float contentTop{y + (hasTitle ? (style_.headerHeight + p.padding) : p.padding)};
        const float innerW{std::max(24.0f, w - 2.0f * p.padding)};
        float finalH{style_.headerHeight};
        if (p.open) {
            const float usedH{
                LayoutVerticalChildren(id, x + p.padding, contentTop, innerW, style_.itemSpacing, effFont, effEnabled)};
            const float endY{contentTop + usedH};
            finalH = std::max(
                {p.height, style_.headerHeight, (endY - y) + p.padding - (usedH > 0.0f ? style_.itemSpacing : 0.0f)});
        }
        node->rect = UiRect{x, y, w, finalH};
        p.resizeHandleRect =
            (p.resizable && p.open) ? UiRect{x + w - 14.0f, y + finalH - 14.0f, 14.0f, 14.0f} : UiRect{};
        node->dirty = UiDirtyFlags::None;
        return finalH;
    }
    case UiNodeKind::Section: {
        auto& s{std::get<SectionData>(node->payload)};
        s.headerRect = UiRect{x, y, availWidth, style_.rowHeight};
        EnsureShapedText(s.labelCache, SplitDisplayLabel(s.label), effFont, std::max(20.0f, availWidth - 28.0f),
                         style_.textScale);
        float totalH{style_.rowHeight};
        if (s.open) {
            const float childStartY{y + style_.rowHeight + style_.itemSpacing};
            const float usedH{
                LayoutVerticalChildren(id, x, childStartY, availWidth, style_.itemSpacing, effFont, effEnabled)};
            if (usedH > 0.0f) {
                totalH += style_.itemSpacing + usedH - style_.itemSpacing;
            }
        }
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::Container: {
        auto& c{std::get<ContainerData>(node->payload)};
        const float outerW{(c.width > 0.0f) ? c.width : availWidth};
        const float innerW{std::max(24.0f, outerW - 2.0f * c.padding)};
        const float usedH{LayoutContainerChildren(*node, x + c.padding, y + c.padding, innerW)};
        const float finalH{std::max({c.height, 2.0f * c.padding + 4.0f, usedH + 2.0f * c.padding})};
        node->rect = UiRect{x, y, outerW, finalH};
        node->dirty = UiDirtyFlags::None;
        return finalH;
    }
    case UiNodeKind::Group: {
        auto& g{std::get<GroupData>(node->payload)};
        constexpr float kPad{8.0f};
        const std::string_view displayLbl{SplitDisplayLabel(g.label)};
        const bool hasHeader{!displayLbl.empty() || g.collapsible};
        const float topPad{hasHeader ? 24.0f : kPad};
        if (hasHeader) {
            g.headerRect = UiRect{x, y, availWidth, 22.0f};
            if (!displayLbl.empty()) {
                const float lblOffset{g.collapsible ? 20.0f : 0.0f};
                EnsureShapedText(g.labelCache, displayLbl, effFont,
                                 std::max(24.0f, availWidth - 2.0f * kPad - lblOffset), style_.textScale * 0.9f);
            }
        } else {
            g.headerRect = UiRect{};
        }
        float finalH{24.0f};
        if (g.open) {
            const float innerW{std::max(24.0f, availWidth - 2.0f * kPad)};
            const float usedH{
                LayoutVerticalChildren(id, x + kPad, y + topPad, innerW, style_.itemSpacing, effFont, effEnabled)};
            const float contentH{(usedH > 0.0f) ? (usedH - style_.itemSpacing) : 0.0f};
            finalH = std::max(26.0f, topPad + contentH + kPad);
        }
        node->rect = UiRect{x, y, availWidth, finalH};
        node->dirty = UiDirtyFlags::None;
        return finalH;
    }
    case UiNodeKind::ScrollArea: {
        auto& sc{std::get<ScrollData>(node->payload)};
        const float clampedH{std::max(40.0f, sc.maxHeight)};
        const UiRect rect{x, y, availWidth, clampedH};
        sc.effectiveClip = rect;
        const float innerW{std::max(30.0f, rect.w - 18.0f)};
        const float usedH{
            LayoutVerticalChildren(id, rect.x + 6.0f, rect.y + 4.0f, innerW, style_.itemSpacing, effFont, effEnabled)};
        const float measuredContentH{std::max(0.0f, usedH + 6.0f)};
        sc.contentHeight = measuredContentH;
        const float maxScroll{std::max(0.0f, measuredContentH - clampedH)};
        sc.scrollOffset = std::clamp(sc.scrollOffset, 0.0f, maxScroll);

        if (sc.scrollOffset > 0.0f) {
            UiId ch{node->firstChild};
            while (ch.IsValid()) {
                const UiId nx{GetNode(ch) ? GetNode(ch)->nextSibling : UiId{}};
                ShiftSubtree(ch, 0.0f, -sc.scrollOffset);
                ch = nx;
            }
        }

        sc.trackRect = UiRect{rect.x + rect.w - 8.0f, rect.y + 2.0f, 6.0f, std::max(12.0f, clampedH - 4.0f)};
        if (maxScroll > 1.0f) {
            const float trackY{rect.y + 4.0f};
            const float trackH{std::max(12.0f, clampedH - 8.0f)};
            const float visibleRatio{std::clamp(clampedH / std::max(clampedH, measuredContentH), 0.12f, 1.0f)};
            const float thumbH{std::max(14.0f, trackH * visibleRatio)};
            const float scrollFrac{std::clamp(sc.scrollOffset / maxScroll, 0.0f, 1.0f)};
            const float thumbY{trackY + scrollFrac * std::max(0.0f, trackH - thumbH)};
            sc.thumbRect = UiRect{rect.x + rect.w - 9.0f, thumbY, 8.0f, thumbH};
        } else {
            sc.thumbRect = UiRect{};
        }

        node->rect = rect;
        node->dirty = UiDirtyFlags::None;
        return clampedH;
    }
    case UiNodeKind::Label: {
        auto& l{std::get<LabelData>(node->payload)};
        EnsureShapedText(l.textCache, SplitDisplayLabel(l.text), effFont, availWidth, style_.textScale, l.style);
        const float h{(l.style.wordWrap || l.text.find('\n') != std::string::npos)
                          ? std::max(18.0f, l.textCache.measuredSize.y + 4.0f)
                          : 18.0f};
        node->rect = UiRect{x, y, availWidth, h};
        node->dirty = UiDirtyFlags::None;
        return h;
    }
    case UiNodeKind::Separator: {
        const float h{7.0f};
        node->rect = UiRect{x, y, availWidth, h};
        node->dirty = UiDirtyFlags::None;
        return h;
    }
    case UiNodeKind::Button: {
        auto& b{std::get<ButtonData>(node->payload)};
        EnsureShapedText(b.labelCache, SplitDisplayLabel(b.label), effFont, std::max(20.0f, availWidth - 16.0f),
                         style_.textScale);
        node->rect = UiRect{x, y, availWidth, style_.rowHeight};
        node->dirty = UiDirtyFlags::None;
        return style_.rowHeight;
    }
    case UiNodeKind::Checkbox: {
        auto& cb{std::get<CheckboxData>(node->payload)};
        EnsureShapedText(cb.labelCache, SplitDisplayLabel(cb.label), effFont, std::max(20.0f, availWidth - 24.0f),
                         style_.textScale);
        node->rect = UiRect{x, y, availWidth, style_.rowHeight};
        node->dirty = UiDirtyFlags::None;
        return style_.rowHeight;
    }
    case UiNodeKind::Toggle: {
        auto& t{std::get<ToggleData>(node->payload)};
        const bool hasDesc{!t.description.empty()};
        const float cardH{hasDesc ? (style_.rowHeight + 22.0f) : (style_.rowHeight + 8.0f)};
        constexpr float kPillW{38.0f};
        const float textMaxW{std::max(24.0f, availWidth - kPillW - 24.0f)};
        EnsureShapedText(t.labelCache, SplitDisplayLabel(t.label), effFont, textMaxW, style_.textScale);
        if (hasDesc) {
            EnsureShapedText(t.descCache, t.description, effFont, std::max(24.0f, availWidth - 20.0f),
                             style_.textScale * 0.85f);
        }
        node->rect = UiRect{x, y, availWidth, cardH};
        node->dirty = UiDirtyFlags::None;
        return cardH;
    }
    case UiNodeKind::Option: {
        auto& o{std::get<OptionData>(node->payload)};
        EnsureShapedText(o.labelCache, SplitDisplayLabel(o.label), effFont, std::max(20.0f, availWidth - 36.0f),
                         style_.textScale);
        node->rect = UiRect{x, y, availWidth, style_.rowHeight};
        node->dirty = UiDirtyFlags::None;
        return style_.rowHeight;
    }
    case UiNodeKind::OptionGroup: {
        auto& og{std::get<OptionGroupData>(node->payload)};
        if (og.options.empty()) {
            EnsureShapedText(og.labelCache, SplitDisplayLabel(og.label), effFont, availWidth, style_.textScale);
            node->rect = UiRect{x, y, availWidth, 18.0f};
            node->dirty = UiDirtyFlags::None;
            return 18.0f;
        }
        float curY{y};
        const std::string_view displayLbl{SplitDisplayLabel(og.label)};
        if (!displayLbl.empty()) {
            EnsureShapedText(og.labelCache, displayLbl, effFont, availWidth, style_.textScale * 0.9f);
            curY += 17.0f;
        }
        og.itemRects.resize(og.options.size());
        og.optionCaches.resize(og.options.size());
        if (og.itemHoverMix.size() != og.options.size()) {
            og.itemHoverMix.assign(og.options.size(), 0.0f);
        }
        const float rowH{style_.rowHeight};
        if (og.horizontal) {
            constexpr float kGap{4.0f};
            const float segW{std::max(24.0f, (availWidth - kGap * static_cast<float>(og.options.size() - 1u)) /
                                                 static_cast<float>(og.options.size()))};
            for (size_t i{0}; i < og.options.size(); ++i) {
                og.itemRects[i] = UiRect{x + static_cast<float>(i) * (segW + kGap), curY, segW, rowH};
                EnsureShapedText(og.optionCaches[i], SplitDisplayLabel(og.options[i]), effFont,
                                 std::max(12.0f, segW - 8.0f), style_.textScale * 0.92f);
            }
            curY += rowH;
        } else {
            for (size_t i{0}; i < og.options.size(); ++i) {
                og.itemRects[i] = UiRect{x, curY, availWidth, rowH};
                EnsureShapedText(og.optionCaches[i], SplitDisplayLabel(og.options[i]), effFont,
                                 std::max(20.0f, availWidth - 36.0f), style_.textScale);
                curY += rowH + 2.0f;
            }
            curY -= 2.0f;
        }
        const float totalH{curY - y};
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::Slider: {
        auto& sl{std::get<SliderData>(node->payload)};
        constexpr float kLabelH{17.0f};
        constexpr float kTrackH{16.0f};
        sl.trackRect = UiRect{x, y + kLabelH, availWidth, kTrackH};
        node->rect = UiRect{x, y, availWidth, kLabelH + kTrackH};
        UpdateSliderTextCaches(*node, sl);
        node->dirty = UiDirtyFlags::None;
        return kLabelH + kTrackH;
    }
    case UiNodeKind::Dropdown: {
        auto& dd{std::get<DropdownData>(node->payload)};
        EnsureShapedText(dd.labelCache, SplitDisplayLabel(dd.label), effFont, availWidth, style_.textScale * 0.9f);
        constexpr float kLabelH{17.0f};
        dd.anchorRect = UiRect{x, y + kLabelH, availWidth, style_.rowHeight};
        const std::string_view curRaw{
            (dd.selectedIndex < dd.options.size()) ? std::string_view{dd.options[dd.selectedIndex]} : ""};
        EnsureShapedText(dd.currentCache, curRaw, effFont, std::max(24.0f, dd.anchorRect.w - 30.0f), style_.textScale);
        dd.optionCaches.resize(dd.options.size());
        node->rect = UiRect{x, y, availWidth, kLabelH + style_.rowHeight};
        node->dirty = UiDirtyFlags::None;
        return kLabelH + style_.rowHeight;
    }
    case UiNodeKind::ColorPicker: {
        auto& cp{std::get<ColorPickerData>(node->payload)};
        constexpr float kSwatchW{48.0f};
        constexpr float kSwatchH{18.0f};
        cp.swatchRect = UiRect{x + availWidth - kSwatchW, y + (style_.rowHeight - kSwatchH) * 0.5f, kSwatchW, kSwatchH};
        EnsureShapedText(cp.labelCache, SplitDisplayLabel(cp.label), effFont,
                         std::max(20.0f, availWidth - kSwatchW - 8.0f), style_.textScale);
        node->rect = UiRect{x, y, availWidth, style_.rowHeight};
        node->dirty = UiDirtyFlags::None;
        return style_.rowHeight;
    }
    case UiNodeKind::Progress: {
        auto& pr{std::get<ProgressData>(node->payload)};
        float curY{y};
        if (!pr.label.empty()) {
            EnsureShapedText(pr.labelCache, pr.label, effFont, availWidth, style_.textScale * 0.90f);
            curY += 16.0f;
        }
        if (!pr.statusText.empty() && pr.textMode != ProgressTextMode::Custom) {
            EnsureShapedText(pr.statusCache, pr.statusText, effFont, availWidth, style_.textScale * 0.88f);
            curY += 16.0f;
        }
        const float barH{std::max(14.0f, pr.height)};
        pr.trackRect = UiRect{x, curY, availWidth, barH};
        if (pr.textMode == ProgressTextMode::Custom && !pr.statusText.empty()) {
            pr.formattedPct = pr.statusText;
            EnsureShapedText(pr.pctCache, pr.formattedPct, effFont, availWidth - 8.0f, style_.textScale * 0.82f);
        } else if (pr.textMode != ProgressTextMode::None && std::isfinite(pr.fraction) && pr.fraction >= 0.0f) {
            char pctBuf[24]{};
            const float clamped{std::clamp(pr.fraction, 0.0f, 1.0f)};
            if (pr.textMode == ProgressTextMode::Ratio) {
                std::snprintf(pctBuf, sizeof(pctBuf), "%.2f", static_cast<double>(clamped));
            } else {
                const int pct{static_cast<int>(std::lround(clamped * 100.0f))};
                std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", pct);
            }
            pr.formattedPct.assign(pctBuf);
            EnsureShapedText(pr.pctCache, pr.formattedPct, effFont, -1.0f, style_.textScale * 0.82f);
        }
        const float totalH{(curY - y) + barH};
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::TabBar: {
        auto& tb{std::get<TabBarData>(node->payload)};
        std::vector<UiId> pages;
        UiId ch{node->firstChild};
        while (ch.IsValid()) {
            const UiNode* c{GetNode(ch)};
            if (c && c->kind == UiNodeKind::TabPage && c->visible) {
                pages.push_back(ch);
            }
            ch = c ? c->nextSibling : UiId{};
        }
        if (pages.empty()) {
            tb.tabRects.clear();
            tb.tabHoverMix.clear();
            node->rect = UiRect{x, y, availWidth, 26.0f};
            node->dirty = UiDirtyFlags::None;
            return 26.0f;
        }
        tb.activeTab = std::min(tb.activeTab, pages.size() - 1u);
        constexpr float kTabH{26.0f};
        constexpr float kGap{4.0f};
        const float tabW{std::max(32.0f, (availWidth - kGap * static_cast<float>(pages.size() - 1u)) /
                                             static_cast<float>(pages.size()))};
        tb.tabRects.resize(pages.size());
        if (tb.tabHoverMix.size() != pages.size()) {
            tb.tabHoverMix.assign(pages.size(), 0.0f);
        }
        for (size_t i{0}; i < pages.size(); ++i) {
            tb.tabRects[i] = UiRect{x + static_cast<float>(i) * (tabW + kGap), y, tabW, kTabH};
            if (UiNode * pNode{GetNode(pages[i])}) {
                auto& tp{std::get<TabPageData>(pNode->payload)};
                EnsureShapedText(tp.labelCache, SplitDisplayLabel(tp.label), effFont, std::max(12.0f, tabW - 8.0f),
                                 style_.textScale * 0.92f);
            }
        }
        const float contentY{y + kTabH + style_.itemSpacing};
        const float pageH{MeasureAndPlaceChild(pages[tb.activeTab], x, contentY, availWidth, effFont, effEnabled)};
        const float totalH{kTabH + style_.itemSpacing + pageH};
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::TabPage: {
        const float usedH{LayoutVerticalChildren(id, x, y, availWidth, style_.itemSpacing, effFont, effEnabled)};
        const float netH{(usedH > 0.0f) ? (usedH - style_.itemSpacing) : 0.0f};
        node->rect = UiRect{x, y, availWidth, netH};
        node->dirty = UiDirtyFlags::None;
        return netH;
    }
    case UiNodeKind::TextInput: {
        auto& ti{std::get<TextInputData>(node->payload)};
        float curY{y};
        if (!ti.label.empty()) {
            EnsureShapedText(ti.labelCache, SplitDisplayLabel(ti.label), effFont, availWidth, style_.textScale * 0.90f);
            curY += 16.0f;
        }
        ti.inputRect = UiRect{x, curY, availWidth, style_.rowHeight};
        const bool showClear{ti.searchBox || !ti.text.empty()};
        ti.clearRect = showClear ? UiRect{x + availWidth - 22.0f, curY + 3.0f, 18.0f, 18.0f} : UiRect{};
        const float leftPad{ti.searchBox ? 24.0f : 8.0f};
        const float rightPad{showClear ? 24.0f : 8.0f};
        const float maxTextW{std::max(16.0f, availWidth - leftPad - rightPad)};
        if (ti.text.empty() && !ti.placeholder.empty()) {
            EnsureShapedText(ti.placeholderCache, ti.placeholder, effFont, maxTextW, style_.textScale);
        } else {
            EnsureShapedText(ti.textCache, ti.text, effFont, maxTextW, style_.textScale);
        }
        const float totalH{(curY - y) + style_.rowHeight};
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::Vec3Edit: {
        auto& v3{std::get<Vec3EditData>(node->payload)};
        float curY{y};
        if (!v3.label.empty()) {
            EnsureShapedText(v3.labelCache, SplitDisplayLabel(v3.label), effFont, availWidth, style_.textScale * 0.90f);
            curY += 16.0f;
        }
        const float colW{std::max(24.0f, (availWidth - 8.0f) / 3.0f)};
        const float vals[3]{v3.value.x, v3.value.y, v3.value.z};
        for (int i{0}; i < 3; ++i) {
            v3.axisRects[static_cast<size_t>(i)] =
                UiRect{x + static_cast<float>(i) * (colW + 4.0f), curY, colW, style_.rowHeight};
            char buf[32]{};
            std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(vals[i]));
            EnsureShapedText(v3.axisCaches[static_cast<size_t>(i)], buf, effFont, std::max(12.0f, colW - 18.0f),
                             style_.textScale * 0.85f);
        }
        const float totalH{(curY - y) + style_.rowHeight};
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::TreeNode: {
        auto& tn{std::get<TreeNodeData>(node->payload)};
        tn.headerRect = UiRect{x, y, availWidth, style_.rowHeight};
        tn.chevronRect = UiRect{x + 2.0f, y + (style_.rowHeight - 16.0f) * 0.5f, 16.0f, 16.0f};
        EnsureShapedText(tn.labelCache, SplitDisplayLabel(tn.label), effFont, std::max(16.0f, availWidth - 24.0f),
                         style_.textScale);
        float curY{y + style_.rowHeight};
        if (tn.expanded) {
            constexpr float kIndent{14.0f};
            const float childAvail{std::max(32.0f, availWidth - kIndent)};
            UiId ch{node->firstChild};
            while (ch.IsValid()) {
                const UiNode* cNode{GetNode(ch)};
                const UiId nx{cNode ? cNode->nextSibling : UiId{}};
                if (cNode && cNode->visible) {
                    curY += style_.itemSpacing;
                    curY += MeasureAndPlaceChild(ch, x + kIndent, curY, childAvail, effFont, effEnabled);
                }
                ch = nx;
            }
        }
        const float totalH{curY - y};
        node->rect = UiRect{x, y, availWidth, totalH};
        node->dirty = UiDirtyFlags::None;
        return totalH;
    }
    case UiNodeKind::Sparkline: {
        auto& sp{std::get<SparklineData>(node->payload)};
        constexpr float kLabelH{17.0f};
        const float boxH{std::max(24.0f, sp.height)};
        sp.boxRect = UiRect{x, y + kLabelH, availWidth, boxH};
        EnsureShapedText(sp.labelCache, SplitDisplayLabel(sp.label), effFont, availWidth - 48.0f,
                         style_.textScale * 0.9f);
        node->rect = UiRect{x, y, availWidth, kLabelH + boxH};
        node->dirty = UiDirtyFlags::None;
        return kLabelH + boxH;
    }
    default:
        node->rect = UiRect{x, y, availWidth, 0.0f};
        node->dirty = UiDirtyFlags::None;
        return 0.0f;
    }
}

void UiContext::EnsureNodeTextCaches(UiNode& node, float maxTextWidth) {
    (void)maxTextWidth;
    if (auto* sl = std::get_if<SliderData>(&node.payload)) {
        UpdateSliderTextCaches(node, *sl);
    } else if (auto* dd = std::get_if<DropdownData>(&node.payload)) {
        const std::string_view curRaw{
            (dd->selectedIndex < dd->options.size()) ? std::string_view{dd->options[dd->selectedIndex]} : ""};
        EnsureShapedText(dd->currentCache, curRaw, node.effectiveFontSlot, std::max(24.0f, dd->anchorRect.w - 30.0f),
                         style_.textScale);
    } else if (auto* pr = std::get_if<ProgressData>(&node.payload)) {
        if (!pr->statusText.empty()) {
            EnsureShapedText(pr->statusCache, pr->statusText, node.effectiveFontSlot, node.rect.w,
                             style_.textScale * 0.88f);
        }
        if (std::isfinite(pr->fraction) && pr->fraction >= 0.0f) {
            char pctBuf[16]{};
            const int pct{static_cast<int>(std::lround(std::clamp(pr->fraction, 0.0f, 1.0f) * 100.0f))};
            std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", pct);
            if (pr->formattedPct != pctBuf || !pr->pctCache.valid) {
                pr->formattedPct.assign(pctBuf);
                EnsureShapedText(pr->pctCache, pr->formattedPct, node.effectiveFontSlot, -1.0f,
                                 style_.textScale * 0.82f);
            }
        }
    } else if (auto* sp = std::get_if<SparklineData>(&node.payload)) {
        EnsureShapedText(sp->labelCache, SplitDisplayLabel(sp->label), node.effectiveFontSlot, node.rect.w - 48.0f,
                         style_.textScale * 0.9f);
    } else if (auto* lb = std::get_if<LoadingBannerData>(&node.payload)) {
        EnsureShapedText(lb->titleCache, lb->title, node.effectiveFontSlot, node.rect.w - 76.0f, style_.textScale);
        EnsureShapedText(lb->detailCache, lb->detailText, node.effectiveFontSlot, node.rect.w - 28.0f,
                         style_.textScale * 0.84f);
    }
}

} // namespace bgl::ui
