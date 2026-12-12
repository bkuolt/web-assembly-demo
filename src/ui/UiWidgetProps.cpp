/**
 * @file UiWidgetProps.cpp
 * @brief UiWidget handle state queries and property mutation methods.
 */
#include "ui/UiContext.hpp"
#include "ui/UiTreeHelpers.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace bgl::ui {

using tree_detail::CopyOptionsToStorage;
using tree_detail::Overloaded;

// --- UiWidget Handle Implementation ---

bool UiWidget::IsValid() const noexcept {
    return ctx_ != nullptr && !token_.expired() && ctx_->GetNode(id_) != nullptr;
}

void UiWidget::Remove() {
    if (IsValid()) {
        ctx_->DestroyNode(id_);
    }
    ctx_ = nullptr;
    token_.reset();
    id_ = {};
}

void UiWidget::ClearChildren() {
    if (IsValid()) {
        ctx_->DestroyChildren(id_);
    }
}

void UiWidget::SetVisible(bool visible) {
    if (!IsValid()) {
        return;
    }
    if (UiNode* node{ctx_->GetNode(id_)}; node && node->visible != visible) {
        node->visible = visible;
        if (!visible) {
            ctx_->ClearActiveRefsFor(id_);
            ctx_->ClearHoverRecursive(id_);
        }
        ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
    }
}

bool UiWidget::IsVisible() const noexcept {
    if (!IsValid()) {
        return false;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    return node ? node->visible : false;
}

void UiWidget::SetEnabled(bool enabled) {
    if (!IsValid()) {
        return;
    }
    if (UiNode* node{ctx_->GetNode(id_)}; node && node->enabled != enabled) {
        node->enabled = enabled;
        if (!enabled) {
            ctx_->ClearActiveRefsFor(id_);
        }
        ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
    }
}

bool UiWidget::IsEnabled() const noexcept {
    if (!IsValid()) {
        return false;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    return node ? node->enabled : false;
}

void UiWidget::SetText(std::string_view text) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }

    bool changed{false};
    bool layoutAffected{false};
    std::visit(Overloaded{
                   [&](WindowData& d) {
                       if (d.title != text) {
                           d.title.assign(text);
                           d.titleCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](PanelData& d) {
                       if (d.title != text) {
                           const bool headerStateChanged{d.title.empty() != text.empty()};
                           d.title.assign(text);
                           d.titleCache.Invalidate();
                           changed = true;
                           layoutAffected = headerStateChanged;
                       }
                   },
                   [&](SectionData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](GroupData& d) {
                       if (d.label != text) {
                           const bool headerChanged{d.label.empty() != text.empty()};
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                           layoutAffected = headerChanged;
                       }
                   },
                   [&](LabelData& d) {
                       if (d.text != text) {
                           d.text.assign(text);
                           d.textCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](TextInputData& d) {
                       if (d.text != text) {
                           d.text.assign(text.substr(0, d.maxLength));
                           d.cursorPos = d.text.size();
                           d.selectAll = false;
                           if (d.bind) {
                               *d.bind = d.text;
                           }
                           d.textCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](ButtonData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](CheckboxData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](ToggleData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](OptionData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](OptionGroupData& d) {
                       if (d.label != text) {
                           const bool hdrChanged{d.label.empty() != text.empty()};
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                           layoutAffected = hdrChanged;
                       }
                   },
                   [&](SliderData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](DropdownData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](ColorPickerData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](ProgressData& d) {
                       if (d.statusText != text) {
                           const bool statusVisChanged{d.statusText.empty() != text.empty()};
                           d.statusText.assign(text);
                           d.statusCache.Invalidate();
                           changed = true;
                           layoutAffected = statusVisChanged;
                       }
                   },
                   [&](SparklineData& d) {
                       if (d.label != text) {
                           d.label.assign(text);
                           d.labelCache.Invalidate();
                           changed = true;
                       }
                   },
                   [&](BadgeData& d) {
                       if (d.text != text) {
                           d.text.assign(text);
                           d.textCache.Invalidate();
                           changed = true;
                           layoutAffected = true;
                       }
                   },
                   [&](LoadingBannerData& d) {
                       if (d.title != text) {
                           d.title.assign(text);
                           d.titleCache.Invalidate();
                           changed = true;
                       }
                   },
                   [](auto&) {},
               },
               node->payload);

    if (changed) {
        ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry |
                                 (layoutAffected ? UiDirtyFlags::Layout : UiDirtyFlags::None));
    }
}

void UiWidget::SetDescription(std::string_view description) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* t = std::get_if<ToggleData>(&node->payload)) {
        if (t->description != description) {
            const bool heightChanged{t->description.empty() != description.empty()};
            t->description.assign(description);
            t->descCache.Invalidate();
            ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry |
                                     (heightChanged ? UiDirtyFlags::Layout : UiDirtyFlags::None));
        }
    } else if (auto* lb = std::get_if<LoadingBannerData>(&node->payload)) {
        if (lb->detailText != description) {
            lb->detailText.assign(description);
            lb->detailCache.Invalidate();
            ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
        }
    }
}

void UiWidget::SetColor(const glm::vec4& color) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    bool changed{false};
    if (auto* l = std::get_if<LabelData>(&node->payload)) {
        if (l->color != color) {
            l->color = color;
            changed = true;
        }
    } else if (auto* p = std::get_if<ProgressData>(&node->payload)) {
        if (p->fillColor != color) {
            p->fillColor = color;
            changed = true;
        }
    } else if (auto* s = std::get_if<SparklineData>(&node->payload)) {
        if (s->lineColor != color) {
            s->lineColor = color;
            changed = true;
        }
    } else if (auto* b = std::get_if<BadgeData>(&node->payload)) {
        if (b->accentColor != color) {
            b->accentColor = color;
            changed = true;
        }
    }
    if (changed) {
        ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
    }
}

void UiWidget::SetPosition(float x, float y) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    bool changed{false};
    if (auto* w = std::get_if<WindowData>(&node->payload)) {
        if (w->x != x || w->y != y || w->dragOffset != glm::vec2{0.0f}) {
            w->x = x;
            w->y = y;
            w->dragOffset = {0.0f, 0.0f};
            w->anchor = Anchor::Custom;
            changed = true;
        }
    } else if (auto* p = std::get_if<PanelData>(&node->payload)) {
        if (p->x != x || p->y != y) {
            p->x = x;
            p->y = y;
            p->anchor = Anchor::Custom;
            changed = true;
        }
    } else if (auto* b = std::get_if<BadgeData>(&node->payload)) {
        if (std::abs(b->x - x) > 0.01f || std::abs(b->y - y) > 0.01f) {
            b->x = x;
            b->y = y;
            changed = true;
        }
    }
    if (changed) {
        ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
    }
}

void UiWidget::SetSize(float width, float height) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    bool changed{false};
    if (auto* w = std::get_if<WindowData>(&node->payload)) {
        const float nw{std::max(80.0f, width)};
        if (w->width != nw) {
            w->width = nw;
            w->titleCache.Invalidate();
            changed = true;
        }
    } else if (auto* p = std::get_if<PanelData>(&node->payload)) {
        const float nw{std::max(48.0f, width)};
        const float nh{std::max(0.0f, height)};
        if (p->width != nw || p->height != nh) {
            p->width = nw;
            p->height = nh;
            p->titleCache.Invalidate();
            changed = true;
        }
    } else if (auto* c = std::get_if<ContainerData>(&node->payload)) {
        if (c->width != width || c->height != height) {
            c->width = width;
            c->height = height;
            changed = true;
        }
    } else if (auto* s = std::get_if<ScrollData>(&node->payload)) {
        const float nh{std::max(40.0f, height)};
        if (s->maxHeight != nh) {
            s->maxHeight = nh;
            changed = true;
        }
    }
    if (changed) {
        ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
    }
}

void UiWidget::SetTooltip(std::string_view tooltip) {
    if (!IsValid()) {
        return;
    }
    if (UiNode* node{ctx_->GetNode(id_)}; node && node->tooltip != tooltip) {
        node->tooltip.assign(tooltip);
        if (node->hovered) {
            ctx_->geometryDirty_ = true;
        }
    }
}

void UiWidget::SetFont(std::string_view slotName) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    const uint32_t slotIdx{ctx_->FindFontSlot(slotName)};
    if (!node->hasExplicitFont || node->fontSlot != slotIdx) {
        node->hasExplicitFont = !slotName.empty();
        node->fontSlot = slotIdx;
        ctx_->MarkDirty(id_, UiDirtyFlags::All);
    }
}

void UiWidget::SetHoverEnabled(bool enabled) {
    if (!IsValid()) {
        return;
    }
    if (UiNode* node{ctx_->GetNode(id_)}; node && node->hoverEffects != enabled) {
        node->hoverEffects = enabled;
        if (!enabled) {
            node->hoverMix = 0.0f;
        }
        ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
    }
}

bool UiWidget::IsHovered() const noexcept {
    if (!IsValid()) {
        return false;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    return node ? node->hovered : false;
}

UiRect UiWidget::Rect() const noexcept {
    return IsValid() ? ctx_->GetNodeRect(id_) : UiRect{};
}

void UiWidget::SetStyle(const WidgetStyle& patch) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (MergeWidgetStyle(node->styleOverride, patch)) {
        node->hasStyleOverride = true;
        ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
    }
}

void UiWidget::ResetStyle() {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node || !node->hasStyleOverride) {
        return;
    }
    node->styleOverride = WidgetStyle{};
    node->hasStyleOverride = false;
    ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
}

void UiWidget::SetRange(float min, float max, float step) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* sl = std::get_if<SliderData>(&node->payload)) {
        sl->minVal = min;
        sl->maxVal = (max > min) ? max : (min + 1e-4f);
        sl->step = std::max(0.0f, step);
        ctx_->ApplySliderValue(id_, *sl, sl->value);
    }
}

void UiWidget::SetFormat(std::string_view format) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* sl = std::get_if<SliderData>(&node->payload)) {
        const std::string nextFmt{format.empty() ? std::string{"{:.2f}"} : std::string{format}};
        if (sl->format != nextFmt) {
            sl->format = nextFmt;
            sl->formattedValue.clear();
            sl->valueCache.Invalidate();
            ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
        }
    }
}

void UiWidget::SetOnClick(std::function<void()> onClick) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* btn = std::get_if<ButtonData>(&node->payload)) {
        btn->onClick = std::move(onClick);
    }
}

void UiWidget::SetScrollRatio(float ratio) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* sc = std::get_if<ScrollData>(&node->payload)) {
        const float maxScroll{std::max(0.0f, sc->contentHeight - node->rect.h)};
        const float nextOff{std::clamp(ratio, 0.0f, 1.0f) * maxScroll};
        if (std::abs(nextOff - sc->scrollOffset) > 0.1f) {
            sc->scrollOffset = nextOff;
            ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    }
}

void UiWidget::ScrollToTop() {
    SetScrollRatio(0.0f);
}

void UiWidget::ScrollToBottom() {
    SetScrollRatio(1.0f);
}

void UiWidget::SetColumns(uint32_t columns) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* c = std::get_if<ContainerData>(&node->payload)) {
        if (c->columns != columns) {
            c->columns = columns;
            ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    }
}

void UiWidget::SetSpacing(float spacing) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* c = std::get_if<ContainerData>(&node->payload)) {
        const float clamped{std::max(0.0f, spacing)};
        if (std::abs(c->spacing - clamped) > 0.01f) {
            c->spacing = clamped;
            ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    }
}

void UiWidget::SetOpen(bool open) {
    SetBool(open);
}

void UiWidget::SetCollapsible(bool collapsible) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* p = std::get_if<PanelData>(&node->payload)) {
        if (p->collapsible != collapsible) {
            p->collapsible = collapsible;
            ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    } else if (auto* g = std::get_if<GroupData>(&node->payload)) {
        if (g->collapsible != collapsible) {
            g->collapsible = collapsible;
            ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    }
}

void UiWidget::SetTag(std::string_view tag) {
    if (!IsValid()) {
        return;
    }
    if (UiNode * node{ctx_->GetNode(id_)}) {
        node->tag.assign(tag);
    }
}

UiWidget UiWidget::FindByTag(std::string_view tag) const {
    if (!IsValid() || tag.empty()) {
        return {};
    }
    const UiNode* root{ctx_->GetNode(id_)};
    if (!root) {
        return {};
    }
    if (root->tag == tag) {
        return ctx_->Wrap(id_);
    }
    UiId child{root->firstChild};
    while (child.IsValid()) {
        if (UiWidget found{ctx_->Wrap(child).FindByTag(tag)}) {
            return found;
        }
        const UiNode* cNode{ctx_->GetNode(child)};
        child = cNode ? cNode->nextSibling : UiId{};
    }
    return {};
}

void UiWidget::Focus() {
    if (!IsValid()) {
        return;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node || !node->visible || !node->effectiveEnabled) {
        return;
    }
    if (ctx_->focusedWidgetId_ != id_ || !ctx_->focusRingVisible_) {
        ctx_->focusedWidgetId_ = id_;
        ctx_->focusRingVisible_ = true;
        ctx_->geometryDirty_ = true;
    }
}

bool UiWidget::IsFocused() const noexcept {
    return IsValid() && ctx_->focusedWidgetId_ == id_;
}

void UiWidget::SetSyncCallback(std::function<void()> callback) {
    if (!IsValid()) {
        return;
    }
    if (UiNode * node{ctx_->GetNode(id_)}) {
        node->syncCallback = std::move(callback);
    }
}

} // namespace bgl::ui
