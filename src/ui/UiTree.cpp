/**
 * @file UiTree.cpp
 * @brief Generational SlotPool node allocation, tree manipulation, dirty propagation, and top-level factories.
 */
#include "ui/UiContext.hpp"
#include "ui/UiTreeHelpers.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace bgl::ui {

using tree_detail::CopyOptionsToStorage;
using tree_detail::Overloaded;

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
        hoverDurationSec_ = 0.0f;
    }
    if (tooltipCandidateId_ == id) {
        tooltipCandidateId_ = {};
        hoverDurationSec_ = 0.0f;
    }
    if (focusedWidgetId_ == id) {
        focusedWidgetId_ = {};
        focusRingVisible_ = false;
    }
    if (activeDragWindowId_ == id) {
        activeDragWindowId_ = {};
    }
    if (activeResizePanelId_ == id) {
        activeResizePanelId_ = {};
    }
    if (activeButtonId_ == id) {
        activeButtonId_ = {};
    }
    if (activeSliderId_ == id) {
        activeSliderId_ = {};
    }
    if (activeVec3Id_ == id) {
        activeVec3Id_ = {};
        activeVec3Axis_ = -1;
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
    tooltipCandidateId_ = {};
    hoverDurationSec_ = 0.0f;
    focusedWidgetId_ = {};
    focusRingVisible_ = false;
    activeDragWindowId_ = {};
    activeResizePanelId_ = {};
    activeButtonId_ = {};
    activeSliderId_ = {};
    activeVec3Id_ = {};
    activeVec3Axis_ = -1;
    activeScrollbarId_ = {};
    activeDropdownScrollId_ = {};
    activeColorSvId_ = {};
    activeColorHueId_ = {};
    openDropdownId_ = {};
    openColorId_ = {};
    CloseContextMenu();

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

bool UiContext::ValidateInvariants() const noexcept {
    size_t aliveCount{0};
    for (size_t i{0}; i < nodes_.size(); ++i) {
        const NodeSlot& slot{nodes_[i]};
        if (!slot.alive) {
            continue;
        }
        ++aliveCount;
        const UiNode& n{slot.node};
        if (!n.id.IsValid() || n.id.index != i || n.id.generation != slot.generation) {
            return false;
        }
        if (n.parent.IsValid()) {
            const UiNode* parent{GetNode(n.parent)};
            if (!parent) {
                return false;
            }
            bool foundInParent{false};
            UiId cur{parent->firstChild};
            for (size_t steps{0}; cur.IsValid(); ++steps) {
                if (steps > activeNodeCount_) {
                    return false;
                }
                if (cur == n.id) {
                    foundInParent = true;
                    break;
                }
                const UiNode* sib{GetNode(cur)};
                if (!sib) {
                    return false;
                }
                cur = sib->nextSibling;
            }
            if (!foundInParent) {
                return false;
            }
        }
        if (n.prevSibling.IsValid()) {
            const UiNode* prev{GetNode(n.prevSibling)};
            if (!prev || prev->nextSibling != n.id || prev->parent != n.parent) {
                return false;
            }
        }
        if (n.nextSibling.IsValid()) {
            const UiNode* next{GetNode(n.nextSibling)};
            if (!next || next->prevSibling != n.id || next->parent != n.parent) {
                return false;
            }
        }
        if (n.firstChild.IsValid()) {
            UiId prevChild{};
            UiId cur{n.firstChild};
            for (size_t steps{0}; cur.IsValid(); ++steps) {
                if (steps > activeNodeCount_) {
                    return false;
                }
                const UiNode* child{GetNode(cur)};
                if (!child || child->parent != n.id || child->prevSibling != prevChild) {
                    return false;
                }
                prevChild = cur;
                cur = child->nextSibling;
            }
            if (prevChild != n.lastChild) {
                return false;
            }
        } else if (n.lastChild.IsValid()) {
            return false;
        }
    }
    if (aliveCount != activeNodeCount_) {
        return false;
    }
    for (size_t i{0}; i < topLevelRoots_.size(); ++i) {
        const UiNode* root{GetNode(topLevelRoots_[i])};
        if (!root || root->parent.IsValid()) {
            return false;
        }
        for (size_t j{0}; j < i; ++j) {
            if (topLevelRoots_[j] == topLevelRoots_[i]) {
                return false;
            }
        }
    }
    return true;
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
        } else if (auto* d = std::get_if<DialogData>(&p)) {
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
    data.resizable = desc.resizable;
    data.accentBar = desc.accentBar;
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

UiWidget UiContext::CreateDialog(const DialogDesc& desc) {
    DialogData data{};
    data.title = desc.title;
    data.modal = desc.modal;
    data.closeable = desc.closeable;
    data.draggable = desc.draggable;
    data.width = std::max(180.0f, desc.width);
    data.maxHeight = std::max(0.0f, desc.maxHeight);
    data.onClose = desc.onClose;

    const UiId id{AllocateNode(UiNodeKind::Dialog, std::move(data), {})};
    if (UiNode * node{GetNode(id)}) {
        if (MergeWidgetStyle(node->styleOverride, desc.style)) {
            node->hasStyleOverride = true;
        }
    }
    return Wrap(id);
}

void UiContext::CloseDialog(UiWidget& dialog) {
    if (!dialog.IsValid()) {
        return;
    }
    std::function<void()> onCloseCb{};
    if (UiNode * n{GetNode(dialog.Id())}) {
        if (auto* dlg = std::get_if<DialogData>(&n->payload)) {
            onCloseCb = std::move(dlg->onClose);
        }
    }
    dialog.Remove();
    if (onCloseCb) {
        onCloseCb();
    }
}

} // namespace bgl::ui
