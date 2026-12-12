/**
 * @file UiWidgetValues.cpp
 * @brief Strongly-typed UiWidget control value getters and setters (Vec3, Bool, Float, Index, Color3, Progress).
 */
#include "ui/UiContext.hpp"
#include "ui/UiTreeHelpers.hpp"
#include <algorithm>
#include <cmath>

namespace bgl::ui {

using tree_detail::CopyOptionsToStorage;
using tree_detail::Overloaded;

void UiWidget::SetVec3(const glm::vec3& value) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node || node->kind != UiNodeKind::Vec3Edit) {
        return;
    }
    auto& d{std::get<Vec3EditData>(node->payload)};
    if (d.value != value) {
        d.value = value;
        if (d.bind) {
            *d.bind = value;
        }
        for (auto& c : d.axisCaches) {
            c.Invalidate();
        }
        ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
    }
}

glm::vec3 UiWidget::GetVec3() const noexcept {
    if (!IsValid()) {
        return glm::vec3{0.0f};
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return glm::vec3{0.0f};
    }
    if (const auto* d{std::get_if<Vec3EditData>(&node->payload)}) {
        return d->value;
    }
    return glm::vec3{0.0f};
}

void UiWidget::SetSelected(bool selected) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* t{std::get_if<TreeNodeData>(&node->payload)}) {
        if (t->selected != selected) {
            t->selected = selected;
            ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
        }
    } else if (auto* o{std::get_if<OptionData>(&node->payload)}) {
        if (o->selected != selected) {
            o->selected = selected;
            ctx_->MarkDirty(id_, UiDirtyFlags::Geometry);
        }
    }
}

bool UiWidget::IsSelected() const noexcept {
    if (!IsValid()) {
        return false;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return false;
    }
    if (const auto* t{std::get_if<TreeNodeData>(&node->payload)}) {
        return t->selected;
    }
    if (const auto* o{std::get_if<OptionData>(&node->payload)}) {
        return o->selected;
    }
    return false;
}

void UiWidget::SetExpanded(bool expanded) {
    if (!IsValid()) {
        return;
    }
    UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return;
    }
    if (auto* t{std::get_if<TreeNodeData>(&node->payload)}) {
        if (t->expanded != expanded) {
            t->expanded = expanded;
            ctx_->MarkDirty(id_, UiDirtyFlags::All);
        }
    }
}

bool UiWidget::IsExpanded() const noexcept {
    if (!IsValid()) {
        return false;
    }
    const UiNode* node{ctx_->GetNode(id_)};
    if (!node) {
        return false;
    }
    if (const auto* t{std::get_if<TreeNodeData>(&node->payload)}) {
        return t->expanded;
    }
    return false;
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
                   [&](GroupData& d) {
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
    } else if (auto* tb = std::get_if<TabBarData>(&node->payload)) {
        if (tb->activeTab != index) {
            tb->activeTab = index;
            if (tb->bind) {
                *tb->bind = index;
            }
            ctx_->MarkDirty(id_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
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
    if (const auto* tb = std::get_if<TabBarData>(&node->payload)) {
        return tb->activeTab;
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
        if (!p->smoothAnimation && fraction >= 0.0f) {
            p->visualFraction = std::clamp(fraction, 0.0f, 1.0f);
        }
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

} // namespace bgl::ui
