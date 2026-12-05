/**
 * @file UiTree.cpp
 * @brief Generational SlotPool node allocation, tree manipulation, dirty propagation, and UiWidget handle API.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace bgl::ui {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

void CopyOptionsToStorage(std::vector<std::string>& dst, std::vector<CachedText>& caches,
                          std::span<const std::string_view> src) {
    dst.clear();
    dst.reserve(src.size());
    for (std::string_view opt : src) {
        dst.emplace_back(opt);
    }
    caches.assign(dst.size(), CachedText{});
}

} // namespace

UiContext::UiContext() : lifetimeToken_{std::make_shared<detail::ContextLifetimeToken>()} {
    EnsureDefaultFontSlot();
}

UiContext::~UiContext() {
    lifetimeToken_.reset();
    Shutdown();
}

std::string_view UiContext::SplitDisplayLabel(std::string_view label) noexcept {
    const size_t sep{label.find("##")};
    return (sep == std::string_view::npos) ? label : label.substr(0, sep);
}

void UiContext::ClearActiveRefsFor(UiId id) noexcept {
    if (hoveredId_ == id) {
        hoveredId_ = {};
    }
    if (activeDragWindowId_ == id) {
        activeDragWindowId_ = {};
    }
    if (activeButtonId_ == id) {
        activeButtonId_ = {};
    }
    if (activeSliderId_ == id) {
        activeSliderId_ = {};
    }
    if (activeScrollbarId_ == id) {
        activeScrollbarId_ = {};
    }
    if (activeDropdownScrollId_ == id) {
        activeDropdownScrollId_ = {};
    }
    if (activeColorSvId_ == id) {
        activeColorSvId_ = {};
    }
    if (activeColorHueId_ == id) {
        activeColorHueId_ = {};
    }
    if (openDropdownId_ == id) {
        openDropdownId_ = {};
    }
    if (openColorId_ == id) {
        openColorId_ = {};
    }
}

UiId UiContext::AllocateNode(UiNodeKind kind, NodePayload payload, UiId parentId) {
    if (parentId.IsValid() && !GetNode(parentId)) {
        return {};
    }

    uint32_t idx{0};
    uint32_t gen{1u};
    if (!freeIndices_.empty()) {
        idx = freeIndices_.back();
        freeIndices_.pop_back();
        gen = nodes_[idx].generation;
    } else {
        idx = static_cast<uint32_t>(nodes_.size());
        nodes_.emplace_back();
        gen = nodes_[idx].generation;
    }

    const UiId newId{idx, gen};
    NodeSlot& slot{nodes_[idx]};
    slot.alive = true;
    slot.node = UiNode{};
    slot.node.id = newId;
    slot.node.kind = kind;
    slot.node.payload = std::move(payload);
    slot.node.dirty = UiDirtyFlags::All;

    ++activeNodeCount_;

    if (parentId.IsValid()) {
        AppendChild(parentId, newId);
    } else {
        topLevelRoots_.push_back(newId);
    }

    layoutDirty_ = true;
    geometryDirty_ = true;
    return newId;
}

void UiContext::AppendChild(UiId parentId, UiId childId) {
    UiNode* parent{GetNode(parentId)};
    UiNode* child{GetNode(childId)};
    if (!parent || !child) {
        return;
    }

    child->parent = parentId;
    child->prevSibling = parent->lastChild;
    child->nextSibling = {};

    if (parent->lastChild.IsValid()) {
        if (UiNode * prev{GetNode(parent->lastChild)}) {
            prev->nextSibling = childId;
        }
    } else {
        parent->firstChild = childId;
    }
    parent->lastChild = childId;
}

void UiContext::DestroyChildren(UiId parentId) {
    UiNode* parent{GetNode(parentId)};
    if (!parent) {
        return;
    }
    UiId child{parent->firstChild};
    while (child.IsValid()) {
        UiId next{};
        if (const UiNode* c{GetNode(child)}) {
            next = c->nextSibling;
        }
        DestroyNode(child);
        child = next;
    }
    if (UiNode * refreshed{GetNode(parentId)}) {
        refreshed->firstChild = {};
        refreshed->lastChild = {};
        MarkDirty(parentId, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
    }
}

void UiContext::DestroyNode(UiId id) {
    UiNode* node{GetNode(id)};
    if (!node) {
        return;
    }

    // Recursively destroy children first
    UiId child{node->firstChild};
    while (child.IsValid()) {
        UiId next{};
        if (const UiNode* c{GetNode(child)}) {
            next = c->nextSibling;
        }
        DestroyNode(child);
        child = next;
    }

    // Re-acquire pointer in case recursive destroys mutated vector (freeIndices only, no reallocation, but clean)
    node = GetNode(id);
    if (!node) {
        return;
    }

    const UiId parentId{node->parent};
    const UiId prevId{node->prevSibling};
    const UiId nextId{node->nextSibling};

    if (parentId.IsValid()) {
        if (UiNode * parent{GetNode(parentId)}) {
            if (parent->firstChild == id) {
                parent->firstChild = nextId;
            }
            if (parent->lastChild == id) {
                parent->lastChild = prevId;
            }
            MarkDirty(parentId, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    } else {
        std::erase(topLevelRoots_, id);
    }

    if (prevId.IsValid()) {
        if (UiNode * prev{GetNode(prevId)}) {
            prev->nextSibling = nextId;
        }
    }
    if (nextId.IsValid()) {
        if (UiNode * next{GetNode(nextId)}) {
            next->prevSibling = prevId;
        }
    }

    ClearActiveRefsFor(id);

    NodeSlot& slot{nodes_[id.index]};
    slot.alive = false;
    slot.node = UiNode{};
    ++slot.generation;
    if (slot.generation == 0u) {
        slot.generation = 1u;
    }
    freeIndices_.push_back(id.index);
    if (activeNodeCount_ > 0) {
        --activeNodeCount_;
    }

    layoutDirty_ = true;
    geometryDirty_ = true;
}

void UiContext::Clear() noexcept {
    for (uint32_t i{0}; i < nodes_.size(); ++i) {
        NodeSlot& slot{nodes_[i]};
        if (slot.alive) {
            slot.alive = false;
            slot.node = UiNode{};
            ++slot.generation;
            if (slot.generation == 0u) {
                slot.generation = 1u;
            }
            freeIndices_.push_back(i);
        }
    }
    topLevelRoots_.clear();
    activeNodeCount_ = 0;

    hoveredId_ = {};
    activeDragWindowId_ = {};
    activeButtonId_ = {};
    activeSliderId_ = {};
    activeScrollbarId_ = {};
    activeDropdownScrollId_ = {};
    activeColorSvId_ = {};
    activeColorHueId_ = {};
    openDropdownId_ = {};
    openColorId_ = {};

    layoutDirty_ = true;
    geometryDirty_ = true;
}

void UiContext::BringToFront(UiId rootId) {
    if (!rootId.IsValid() || topLevelRoots_.size() <= 1u) {
        return;
    }
    auto it{std::find(topLevelRoots_.begin(), topLevelRoots_.end(), rootId)};
    if (it != topLevelRoots_.end() && std::next(it) != topLevelRoots_.end()) {
        std::rotate(it, std::next(it), topLevelRoots_.end());
        geometryDirty_ = true;
    }
}

void UiContext::MarkDirty(UiId id, UiDirtyFlags flags) noexcept {
    UiNode* node{GetNode(id)};
    if (!node) {
        return;
    }
    node->dirty |= flags;
    if (HasDirtyFlag(flags, UiDirtyFlags::Layout)) {
        layoutDirty_ = true;
        geometryDirty_ = true;
        UiId anc{node->parent};
        while (anc.IsValid()) {
            UiNode* p{GetNode(anc)};
            if (!p) {
                break;
            }
            p->dirty |= UiDirtyFlags::Layout | UiDirtyFlags::Geometry;
            anc = p->parent;
        }
    } else if (HasDirtyFlag(flags, UiDirtyFlags::Geometry) || HasDirtyFlag(flags, UiDirtyFlags::Text)) {
        geometryDirty_ = true;
    }
}

void UiContext::MarkAllTextDirty() noexcept {
    for (auto& slot : nodes_) {
        if (!slot.alive) {
            continue;
        }
        slot.node.dirty |= UiDirtyFlags::All;
        auto& p{slot.node.payload};
        if (auto* d = std::get_if<WindowData>(&p)) {
            d->titleCache.Invalidate();
        } else if (auto* d = std::get_if<PanelData>(&p)) {
            d->titleCache.Invalidate();
        } else if (auto* d = std::get_if<SectionData>(&p)) {
            d->labelCache.Invalidate();
        } else if (auto* d = std::get_if<GroupData>(&p)) {
            d->labelCache.Invalidate();
        } else if (auto* d = std::get_if<LabelData>(&p)) {
            d->textCache.Invalidate();
        } else if (auto* d = std::get_if<ButtonData>(&p)) {
            d->labelCache.Invalidate();
        } else if (auto* d = std::get_if<CheckboxData>(&p)) {
            d->labelCache.Invalidate();
        } else if (auto* d = std::get_if<ToggleData>(&p)) {
            d->labelCache.Invalidate();
            d->descCache.Invalidate();
        } else if (auto* d = std::get_if<OptionData>(&p)) {
            d->labelCache.Invalidate();
        } else if (auto* d = std::get_if<OptionGroupData>(&p)) {
            d->labelCache.Invalidate();
            for (auto& c : d->optionCaches) {
                c.Invalidate();
            }
        } else if (auto* d = std::get_if<SliderData>(&p)) {
            d->labelCache.Invalidate();
            d->valueCache.Invalidate();
        } else if (auto* d = std::get_if<DropdownData>(&p)) {
            d->labelCache.Invalidate();
            d->currentCache.Invalidate();
            for (auto& c : d->optionCaches) {
                c.Invalidate();
            }
        } else if (auto* d = std::get_if<ColorPickerData>(&p)) {
            d->labelCache.Invalidate();
        } else if (auto* d = std::get_if<ProgressData>(&p)) {
            d->statusCache.Invalidate();
            d->pctCache.Invalidate();
        } else if (auto* d = std::get_if<SparklineData>(&p)) {
            d->labelCache.Invalidate();
            d->readoutCache.Invalidate();
        } else if (auto* d = std::get_if<BadgeData>(&p)) {
            d->textCache.Invalidate();
        } else if (auto* d = std::get_if<LoadingBannerData>(&p)) {
            d->titleCache.Invalidate();
            d->detailCache.Invalidate();
        }
    }
    layoutDirty_ = true;
    geometryDirty_ = true;
}

UiWidget UiContext::Wrap(UiId id) noexcept {
    return id.IsValid() ? UiWidget{this, lifetimeToken_, id} : UiWidget{};
}

UiRect UiContext::GetNodeRect(UiId id) const noexcept {
    const UiNode* node{GetNode(id)};
    return node ? node->rect : UiRect{};
}

// --- Top-Level Factories ---

UiWidget UiContext::CreateWindow(const WindowDesc& desc) {
    WindowData data{};
    data.title = desc.title;
    data.x = desc.x;
    data.y = desc.y;
    data.width = std::max(80.0f, desc.width);
    data.anchor = desc.anchor;
    data.draggable = desc.draggable;

    const UiId id{AllocateNode(UiNodeKind::Window, std::move(data), {})};
    if (UiNode * node{GetNode(id)}) {
        node->visible = desc.visible;
    }
    return Wrap(id);
}

UiWidget UiContext::CreateWindow(std::string_view title, float x, float y, float width) {
    return CreateWindow(WindowDesc{.title = std::string{title}, .x = x, .y = y, .width = width});
}

UiWidget UiContext::CreatePanel(const PanelDesc& desc) {
    PanelData data{};
    data.title = desc.title;
    data.x = desc.x;
    data.y = desc.y;
    data.width = std::max(48.0f, desc.width);
    data.height = std::max(0.0f, desc.height);
    data.anchor = desc.anchor;
    data.collapsible = desc.collapsible;
    data.open = desc.open;
    data.frosted = desc.frosted;
    data.showShadow = desc.showShadow;
    data.hoverable = desc.hoverable;
    data.standalone = true;
    data.padding = desc.padding;
    data.cornerRadius = desc.cornerRadius;
    data.backgroundColor = desc.backgroundColor;
    data.borderColor = desc.borderColor;

    const UiId id{AllocateNode(UiNodeKind::Panel, std::move(data), {})};
    if (UiNode * node{GetNode(id)}) {
        node->visible = desc.visible;
    }
    return Wrap(id);
}

UiWidget UiContext::CreateBadge(const BadgeDesc& desc) {
    BadgeData data{};
    data.x = desc.x;
    data.y = desc.y;
    data.text = desc.text;
    data.accentColor = desc.accentColor;

    const UiId id{AllocateNode(UiNodeKind::Badge, std::move(data), {})};
    if (UiNode * node{GetNode(id)}) {
        node->visible = desc.visible;
    }
    return Wrap(id);
}

UiWidget UiContext::CreateLoadingBanner(const LoadingBannerDesc& desc) {
    LoadingBannerData data{};
    data.title = desc.title;
    data.detailText = desc.detailText;
    data.fraction = desc.fraction;
    data.isError = desc.isError;
    data.alpha = std::clamp(desc.alpha, 0.0f, 1.0f);

    const UiId id{AllocateNode(UiNodeKind::LoadingBanner, std::move(data), {})};
    if (UiNode * node{GetNode(id)}) {
        node->visible = desc.visible;
    }
    return Wrap(id);
}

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

void UiWidget::SetBool(bool value) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    std::visit(Overloaded{
                   [&](CheckboxData& d) {
                       if (d.value != value) {
                           d.value = value;
                           if (d.bind) {
                               *d.bind = value;
                           }
                           ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
                       }
                   },
                   [&](ToggleData& d) {
                       if (d.value != value) {
                           d.value = value;
                           if (d.bind) {
                               *d.bind = value;
                           }
                           ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
                       }
                   },
                   [&](OptionData& d) {
                       if (d.selected != value) {
                           d.selected = value;
                           ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
                       }
                   },
                   [&](SectionData& d) {
                       if (d.open != value) {
                           d.open = value;
                           ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                       }
                   },
                   [&](PanelData& d) {
                       if (d.open != value) {
                           d.open = value;
                           ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                       }
                   },
                   [](auto&) {},
               },
               node->payload);
}

bool UiWidget::GetBool() const noexcept {
    if (!IsValid()) {
        return false;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return false;
    }
    if (const auto* d = std::get_if<CheckboxData>(&node->payload)) {
        return d->value;
    }
    if (const auto* d = std::get_if<ToggleData>(&node->payload)) {
        return d->value;
    }
    if (const auto* d = std::get_if<OptionData>(&node->payload)) {
        return d->selected;
    }
    if (const auto* d = std::get_if<SectionData>(&node->payload)) {
        return d->open;
    }
    if (const auto* d = std::get_if<PanelData>(&node->payload)) {
        return d->open;
    }
    return false;
}

void UiWidget::SetFloat(float value) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* s = std::get_if<SliderData>(&node->payload)) {
        const float safeMax{s->maxVal > s->minVal ? s->maxVal : (s->minVal + 1e-4f)};
        float clamped{std::isfinite(value) ? std::clamp(value, s->minVal, safeMax) : s->minVal};
        if (s->step > 0.0f) {
            clamped = std::clamp(s->minVal + std::round((clamped - s->minVal) / s->step) * s->step, s->minVal, safeMax);
        }
        if (std::abs(s->value - clamped) > 1e-6f) {
            s->value = clamped;
            if (s->bind) {
                *s->bind = clamped;
            }
            s->valueCache.Invalidate();
            ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
        }
    } else if (auto* p = std::get_if<ProgressData>(&node->payload)) {
        if (std::abs(p->fraction - value) > 1e-5f) {
            p->fraction = value;
            p->pctCache.Invalidate();
            ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
        }
    }
}

float UiWidget::GetFloat() const noexcept {
    if (!IsValid()) {
        return 0.0f;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return 0.0f;
    }
    if (const auto* s = std::get_if<SliderData>(&node->payload)) {
        return s->value;
    }
    if (const auto* p = std::get_if<ProgressData>(&node->payload)) {
        return p->fraction;
    }
    return 0.0f;
}

void UiWidget::SetSelectedIndex(size_t index) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* dd = std::get_if<DropdownData>(&node->payload)) {
        const size_t clamped{dd->options.empty() ? 0u : std::min(index, dd->options.size() - 1u)};
        if (dd->selectedIndex != clamped) {
            dd->selectedIndex = clamped;
            if (dd->bind) {
                *dd->bind = clamped;
            }
            dd->currentCache.Invalidate();
            ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
        }
    } else if (auto* og = std::get_if<OptionGroupData>(&node->payload)) {
        const size_t clamped{og->options.empty() ? 0u : std::min(index, og->options.size() - 1u)};
        if (og->selectedIndex != clamped) {
            og->selectedIndex = clamped;
            if (og->bind) {
                *og->bind = clamped;
            }
            ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
        }
    }
}

size_t UiWidget::GetSelectedIndex() const noexcept {
    if (!IsValid()) {
        return 0u;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return 0u;
    }
    if (const auto* dd = std::get_if<DropdownData>(&node->payload)) {
        return dd->selectedIndex;
    }
    if (const auto* og = std::get_if<OptionGroupData>(&node->payload)) {
        return og->selectedIndex;
    }
    return 0u;
}

void UiWidget::SetColor3(const glm::vec3& rgb) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* cp = std::get_if<ColorPickerData>(&node->payload)) {
        const glm::vec3 safe{std::isfinite(rgb.r) ? std::clamp(rgb.r, 0.0f, 1.0f) : 0.0f,
                             std::isfinite(rgb.g) ? std::clamp(rgb.g, 0.0f, 1.0f) : 0.0f,
                             std::isfinite(rgb.b) ? std::clamp(rgb.b, 0.0f, 1.0f) : 0.0f};
        if (glm::length(cp->color - safe) > 1e-4f) {
            cp->color = safe;
            cp->hsv = UiContext::RgbToHsv(safe);
            if (cp->bind) {
                *cp->bind = safe;
            }
            ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
        }
    }
}

glm::vec3 UiWidget::GetColor3() const noexcept {
    if (!IsValid()) {
        return glm::vec3{0.0f};
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return glm::vec3{0.0f};
    }
    if (const auto* cp = std::get_if<ColorPickerData>(&node->payload)) {
        return cp->color;
    }
    return glm::vec3{0.0f};
}

void UiWidget::SetOptions(std::span<const std::string_view> options) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* dd = std::get_if<DropdownData>(&node->payload)) {
        CopyOptionsToStorage(dd->options, dd->optionCaches, options);
        dd->selectedIndex = dd->options.empty() ? 0u : std::min(dd->selectedIndex, dd->options.size() - 1u);
        dd->currentCache.Invalidate();
        ctx_->MarkDirty(id_, UiDirtyFlags::All);
    } else if (auto* og = std::get_if<OptionGroupData>(&node->payload)) {
        CopyOptionsToStorage(og->options, og->optionCaches, options);
        og->selectedIndex = og->options.empty() ? 0u : std::min(og->selectedIndex, og->options.size() - 1u);
        og->itemRects.resize(og->options.size());
        og->itemHoverMix.assign(og->options.size(), 0.0f);
        ctx_->MarkDirty(id_, UiDirtyFlags::All);
    }
}

void UiWidget::SetOptions(std::span<const char* const> options) {
    std::vector<std::string_view> views;
    views.reserve(options.size());
    for (const char* opt : options) {
        views.emplace_back(opt ? std::string_view{opt} : std::string_view{});
    }
    SetOptions(std::span<const std::string_view>{views});
}

void UiWidget::SetOptions(std::span<const std::string> options) {
    std::vector<std::string_view> views;
    views.reserve(options.size());
    for (const auto& s : options) {
        views.emplace_back(s);
    }
    SetOptions(std::span<const std::string_view>{views});
}

void UiWidget::SetValues(std::span<const float> values) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* sp = std::get_if<SparklineData>(&node->payload)) {
        if (sp->values.size() == values.size() && std::equal(sp->values.begin(), sp->values.end(), values.begin())) {
            return;
        }
        sp->values.assign(values.begin(), values.end());
        sp->readoutCache.Invalidate();
        ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
    }
}

void UiWidget::SetProgress(float fraction, std::string_view statusText) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* p = std::get_if<ProgressData>(&node->payload)) {
        const bool fracChanged{std::abs(p->fraction - fraction) > 1e-5f};
        const bool statusChanged{p->statusText != statusText};
        if (!fracChanged && !statusChanged) {
            return;
        }
        const bool layoutChanged{p->statusText.empty() != statusText.empty()};
        p->fraction = fraction;
        if (statusChanged) {
            p->statusText.assign(statusText);
            p->statusCache.Invalidate();
        }
        if (fracChanged) {
            p->pctCache.Invalidate();
        }
        ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry |
                                 (layoutChanged ? UiDirtyFlags::Layout : UiDirtyFlags::None));
    } else if (auto* lb = std::get_if<LoadingBannerData>(&node->payload)) {
        SetLoadingBanner(fraction, statusText, lb->isError, lb->alpha);
    }
}

void UiWidget::SetLoadingBanner(float fraction, std::string_view detailText, bool isError, float alpha) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* lb = std::get_if<LoadingBannerData>(&node->payload)) {
        const float clampedAlpha{std::clamp(alpha, 0.0f, 1.0f)};
        if (std::abs(lb->fraction - fraction) <= 1e-5f && lb->detailText == detailText && lb->isError == isError &&
            std::abs(lb->alpha - clampedAlpha) <= 1e-4f) {
            return;
        }
        lb->fraction = fraction;
        if (lb->detailText != detailText) {
            lb->detailText.assign(detailText);
            lb->detailCache.Invalidate();
        }
        lb->isError = isError;
        lb->alpha = clampedAlpha;
        ctx_->MarkDirty(id_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
    }
}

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
    data.onChange = desc.onChange;
    data.itemRects.resize(data.options.size());
    data.itemHoverMix.assign(data.options.size(), 0.0f);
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
    data.fraction = desc.fraction;
    data.statusText = desc.statusText;
    data.height = std::max(14.0f, desc.height);
    data.fillColor = desc.fillColor;
    const UiId child{ctx_->AllocateNode(UiNodeKind::Progress, std::move(data), id_)};
    if (UiNode * n{ctx_->GetNode(child)}) {
        n->visible = desc.visible;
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

} // namespace bgl::ui
