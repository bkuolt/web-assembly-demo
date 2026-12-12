/**
 * @file UiInputKeyboard.cpp
 * @brief Keyboard focus traversal, shortcut dispatch, and text-input editing.
 */
#include "ui/UiContext.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace bgl::ui {

void UiContext::ProcessKeyboardNavigation(const UiInputState& input) {
    auto isFocusable = [](UiNodeKind k) noexcept {
        return k == UiNodeKind::Button || k == UiNodeKind::Checkbox || k == UiNodeKind::Toggle ||
               k == UiNodeKind::Option || k == UiNodeKind::OptionGroup || k == UiNodeKind::Slider ||
               k == UiNodeKind::Dropdown || k == UiNodeKind::ColorPicker || k == UiNodeKind::Section ||
               k == UiNodeKind::TabBar || k == UiNodeKind::TextInput;
    };

    if (input.tabPressed) {
        std::vector<UiId> focusables;
        auto collect = [&](auto& self, UiId nodeId) -> void {
            const UiNode* n{GetNode(nodeId)};
            if (!n || !n->visible || !n->effectiveEnabled) {
                return;
            }
            if (isFocusable(n->kind)) {
                focusables.push_back(nodeId);
            }
            if (const auto* s = std::get_if<SectionData>(&n->payload); s && !s->open) {
                return;
            }
            if (const auto* p = std::get_if<PanelData>(&n->payload); p && !p->open) {
                return;
            }
            if (const auto* g = std::get_if<GroupData>(&n->payload); g && !g->open) {
                return;
            }
            UiId ch{n->firstChild};
            while (ch.IsValid()) {
                self(self, ch);
                const UiNode* c{GetNode(ch)};
                ch = c ? c->nextSibling : UiId{};
            }
        };

        UiId modalDialogRoot{};
        for (auto it{topLevelRoots_.rbegin()}; it != topLevelRoots_.rend(); ++it) {
            const UiNode* r{GetNode(*it)};
            if (r && r->visible && r->kind == UiNodeKind::Dialog && std::get<DialogData>(r->payload).modal) {
                modalDialogRoot = *it;
                break;
            }
        }

        if (modalDialogRoot.IsValid()) {
            collect(collect, modalDialogRoot);
        } else {
            for (auto it{topLevelRoots_.rbegin()}; it != topLevelRoots_.rend(); ++it) {
                const UiNode* r{GetNode(*it)};
                if (r && r->visible && r->kind != UiNodeKind::Badge && r->kind != UiNodeKind::LoadingBanner) {
                    collect(collect, *it);
                    if (!focusables.empty()) {
                        break;
                    }
                }
            }
        }

        if (!focusables.empty()) {
            auto curIt{std::find(focusables.begin(), focusables.end(), focusedWidgetId_)};
            if (curIt == focusables.end()) {
                focusedWidgetId_ = input.shiftHeld ? focusables.back() : focusables.front();
            } else {
                const size_t idx{static_cast<size_t>(std::distance(focusables.begin(), curIt))};
                const size_t nextIdx{input.shiftHeld ? ((idx == 0) ? (focusables.size() - 1) : (idx - 1))
                                                     : ((idx + 1) % focusables.size())};
                focusedWidgetId_ = focusables[nextIdx];
            }
            focusRingVisible_ = true;
            geometryDirty_ = true;
        }
    }

    if (!focusedWidgetId_.IsValid()) {
        return;
    }
    UiNode* focused{GetNode(focusedWidgetId_)};
    if (!focused || !focused->visible || !focused->effectiveEnabled) {
        focusedWidgetId_ = {};
        focusRingVisible_ = false;
        return;
    }

    if (input.spacePressed || input.enterPressed) {
        if (auto* b = std::get_if<ButtonData>(&focused->payload)) {
            if (b->onClick) {
                b->onClick();
            }
        } else if (auto* cb = std::get_if<CheckboxData>(&focused->payload)) {
            cb->value = !cb->value;
            if (cb->bind) {
                *cb->bind = cb->value;
            }
            geometryDirty_ = true;
            if (cb->onChange) {
                cb->onChange(cb->value);
            }
        } else if (auto* tg = std::get_if<ToggleData>(&focused->payload)) {
            tg->value = !tg->value;
            if (tg->bind) {
                *tg->bind = tg->value;
            }
            geometryDirty_ = true;
            if (tg->onChange) {
                tg->onChange(tg->value);
            }
        } else if (auto* o = std::get_if<OptionData>(&focused->payload)) {
            o->selected = true;
            geometryDirty_ = true;
            if (o->onSelect) {
                o->onSelect();
            }
        } else if (auto* s = std::get_if<SectionData>(&focused->payload)) {
            s->open = !s->open;
            MarkDirty(focusedWidgetId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
        }
    }

    if (input.leftPressed || input.rightPressed) {
        const float dir{input.rightPressed ? 1.0f : -1.0f};
        if (auto* sl = std::get_if<SliderData>(&focused->payload)) {
            const float step{(sl->step > 0.0f) ? sl->step : (sl->maxVal - sl->minVal) * 0.05f};
            ApplySliderValue(focusedWidgetId_, *sl, sl->value + dir * step);
        } else if (auto* og = std::get_if<OptionGroupData>(&focused->payload); !og->options.empty()) {
            const size_t n{og->options.size()};
            const size_t cur{(og->selectedIndex < n) ? og->selectedIndex : 0u};
            const size_t next{input.rightPressed ? ((cur + 1) % n) : ((cur == 0) ? (n - 1) : (cur - 1))};
            og->selectedIndex = next;
            if (og->bind) {
                *og->bind = next;
            }
            geometryDirty_ = true;
            if (og->onChange) {
                og->onChange(next);
            }
        } else if (auto* tb = std::get_if<TabBarData>(&focused->payload); !tb->tabRects.empty()) {
            const size_t n{tb->tabRects.size()};
            const size_t cur{(tb->activeTab < n) ? tb->activeTab : 0u};
            const size_t next{input.rightPressed ? ((cur + 1) % n) : ((cur == 0) ? (n - 1) : (cur - 1))};
            if (tb->activeTab != next) {
                tb->activeTab = next;
                if (tb->bind) {
                    *tb->bind = next;
                }
                MarkDirty(focusedWidgetId_, UiDirtyFlags::Layout | UiDirtyFlags::Geometry);
                if (tb->onChange) {
                    tb->onChange(next);
                }
            }
        }
    }

    if (auto* ti = std::get_if<TextInputData>(&focused->payload)) {
        bool textChanged{false};
        bool caretMoved{false};
        auto insertUtf8 = [&](std::string_view ins) {
            if (ins.empty()) {
                return;
            }
            if (ti->selectAll) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
            }
            const size_t room{(ti->maxLength > ti->text.size()) ? (ti->maxLength - ti->text.size()) : 0u};
            const std::string_view clipped{ins.substr(0, room)};
            if (!clipped.empty()) {
                ti->cursorPos = std::min(ti->cursorPos, ti->text.size());
                ti->text.insert(ti->cursorPos, clipped);
                ti->cursorPos += clipped.size();
                textChanged = true;
            }
        };

        if (!input.textInputUtf8.empty()) {
            insertUtf8(input.textInputUtf8);
        }
        std::string pasteStr{input.pasteTextUtf8};
        if (pasteStr.empty() && input.selectAllPressed) {
            ti->selectAll = true;
            caretMoved = true;
        }
        if (!pasteStr.empty()) {
            insertUtf8(pasteStr);
        }
        if (input.copyPressed && setClipboard_) {
            setClipboard_(ti->text);
        }
        if (input.cutPressed) {
            if (setClipboard_) {
                setClipboard_(ti->text);
            }
            if (!ti->text.empty()) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
                textChanged = true;
            }
        }
        if (input.backspacePressed) {
            if (ti->selectAll) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
                textChanged = true;
            } else if (ti->cursorPos > 0) {
                const size_t prev{PrevUtf8Offset(ti->text, ti->cursorPos)};
                ti->text.erase(prev, ti->cursorPos - prev);
                ti->cursorPos = prev;
                textChanged = true;
            }
        }
        if (input.deletePressed) {
            if (ti->selectAll) {
                ti->text.clear();
                ti->cursorPos = 0;
                ti->selectAll = false;
                textChanged = true;
            } else if (ti->cursorPos < ti->text.size()) {
                const size_t next{NextUtf8Offset(ti->text, ti->cursorPos)};
                ti->text.erase(ti->cursorPos, next - ti->cursorPos);
                textChanged = true;
            }
        }
        if (input.leftPressed) {
            ti->selectAll = false;
            ti->cursorPos = PrevUtf8Offset(ti->text, ti->cursorPos);
            caretMoved = true;
        }
        if (input.rightPressed) {
            ti->selectAll = false;
            ti->cursorPos = NextUtf8Offset(ti->text, ti->cursorPos);
            caretMoved = true;
        }
        if (input.homePressed) {
            ti->selectAll = false;
            ti->cursorPos = 0;
            caretMoved = true;
        }
        if (input.endPressed) {
            ti->selectAll = false;
            ti->cursorPos = ti->text.size();
            caretMoved = true;
        }
        if (textChanged) {
            if (ti->bind) {
                *ti->bind = ti->text;
            }
            ti->textCache.Invalidate();
            caretVisible_ = true;
            caretBlinkTimer_ = 0.0f;
            MarkDirty(focusedWidgetId_, UiDirtyFlags::Text | UiDirtyFlags::Geometry);
            if (ti->onChange) {
                ti->onChange(ti->text);
            }
        } else if (caretMoved) {
            caretVisible_ = true;
            caretBlinkTimer_ = 0.0f;
            geometryDirty_ = true;
        }
        if (input.enterPressed && ti->onSubmit) {
            auto submitCb{ti->onSubmit};
            const std::string textCopy{ti->text};
            submitCb(textCopy);
        }
    }
}

} // namespace bgl::ui
