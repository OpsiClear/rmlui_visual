#include "mounted_pane.hpp"

#include "quick_pick_view.hpp"
#include "workbench_impl.hpp"

#include <utility>

namespace rmlui_visual {

MountedPane::MountedPane(Rml::Element& parent, PaneOverflow overflow) {
    panes_.create("pane", parent, {}, overflow);
    panes_.set_visible("pane", false);
}

Rml::Element& MountedPane::document(Workbench& host) { return host.impl_->pane_document(); }
Rml::Element* MountedPane::root() const { return panes_.element("pane"); }

void MountedPane::attach(Workbench& host) {
    host.impl_->mounted_panes.push_back(this);
    workbench = &host;
}

void MountedPane::detach() {
    set_visible(false);
    visible = false;
    panes_.clear();
    if (auto* host = std::exchange(workbench, nullptr)) host->impl_->remove_pane(this);
}

bool MountedPane::place(Rect bounds, float framebuffer_scale) {
    return panes_.place("pane", bounds, framebuffer_scale);
}

void MountedPane::set_visible(bool show) {
    if (show == visible || !root()) return;
    const bool covering = workbench && modal();
    if (covering && show) workbench->impl_->cover_panes();
    if (!show && workbench) {
        blur();
        // No frame updates the context after its last pane hides, so the tooltip under the pointer would stay.
        auto& context = *root()->GetContext();
        if (belongs_to(context.GetHoverElement(), root())) context.ProcessMouseLeave();
    }
    visible = show;
    panes_.set_visible("pane", show);
    if (!covering) return;
    if (!show) return workbench->impl_->uncover_panes();
    workbench->impl_->release_chrome();
    workbench->impl_->context->ProcessMouseLeave();
}

bool MountedPane::covered() const {
    const auto& host = *workbench->impl_;
    const auto* above = host.modal_pane();
    return host.frame.blocked || host.picker_open() || (above && above != this);
}

void MountedPane::focus(Rml::Element* target) {
    if (!visible || !root()) return;
    if (workbench) {
        if (covered()) return;
        if (!modal()) workbench->clear_focus();
        workbench->set_focus_origin(FocusOrigin::Keyboard);
        root()->GetOwnerDocument()->UpdateDocument();
    }
    if (target->Focus(true) && workbench) target->ScrollIntoView(Rml::ScrollAlignment::Nearest);
}

void MountedPane::cancel_press() {
    if (!std::exchange(pressed_, false)) return;
    auto& context = *root()->GetContext();
    context.ProcessMouseLeave();
    context.ProcessMouseButtonUp(0, 0);
}

void MountedPane::blur() {
    if (!visible || !root()) return;
    cancel_press();
    if (belongs_to(root()->GetContext()->GetFocusElement(), root())) root()->GetOwnerDocument()->Focus();
}

bool MountedPane::keyboard_active() const {
    if (!visible || !root()) return false;
    if (workbench && (covered() || workbench->keyboard_active())) return false;
    return belongs_to(root()->GetContext()->GetFocusElement(), root());
}

std::optional<Rect> MountedPane::caret() const {
    if (!workbench || !keyboard_active() || !focused_text()) return {};
    return workbench->impl_->logical_caret();
}

Rml::Element* MountedPane::focused_text() const {
    auto* element = root() ? root()->GetContext()->GetFocusElement() : nullptr;
    if (!element || !belongs_to(element, root())) return nullptr;
    const auto& tag = element->GetTagName();
    const bool field = tag == "textarea" || (tag == "input" && element->GetAttribute<Rml::String>("type", "text") == "text");
    return field ? element : nullptr;
}

bool MountedPane::interactive() const {
    return workbench && visible && !covered() && !workbench->view_drag_active() && !workbench->sash_active();
}

void MountedPane::scroll_wheel(float wheel, int modifiers) {
    root()->GetContext()->ProcessMouseWheel(-wheel, modifiers);
}

bool MountedPane::input(const QuickPickInput& input) {
    if (!interactive()) return false;
    const auto& frame = workbench->impl_->frame;
    const auto& point = input.pointer;
    const int mods = (point.ctrl ? Rml::Input::KM_CTRL : 0) | (point.shift ? Rml::Input::KM_SHIFT : 0) |
        (input.alt ? Rml::Input::KM_ALT : 0);
    auto& context = *root()->GetContext();
    if (point.down || point.up || point.wheel != 0) root()->GetOwnerDocument()->UpdateDocument();
    if (point.x >= 0 && point.x < frame.width && point.y >= 0 && point.y < frame.height)
        context.ProcessMouseMove(int(point.x * frame.framebuffer_scale), int(point.y * frame.framebuffer_scale), mods);
    else context.ProcessMouseLeave();
    // Select options may extend above the pane and over chrome. Hit the actual hovered element.
    const bool covering = modal();
    const bool inside = belongs_to(context.GetHoverElement(), root()) &&
        (covering || dropdown_open() || !workbench->contains(point.x, point.y));
    const bool captured = inside || pressed_ || covering;
    if (point.down && inside) {
        if (!covering) workbench->clear_focus();
        workbench->set_focus_origin(FocusOrigin::Pointer);
        pressed_ = true;
        context.ProcessMouseButtonDown(0, mods);
    } else if (!inside && !covering && (point.down || point.middle_down || point.context_click)) blur();
    if (point.up && std::exchange(pressed_, false)) {
        if (!inside) context.ProcessMouseLeave();
        context.ProcessMouseButtonUp(0, mods);
    }
    if (inside && point.wheel != 0) scroll_wheel(point.wheel, mods);
    // A press can have closed the pane.
    if (!keyboard_active()) return captured;
    if (workbench->impl_->pane_keyboard_handed_to == this) {
        workbench->impl_->pane_keyboard_handed_to = nullptr;
        return captured;
    }

    if (!input.text.empty() || !input.keys.empty() || point.space) workbench->set_focus_origin(FocusOrigin::Keyboard);
    const bool editing = focused_text() != nullptr;
    if (!editing && !input.text.empty() && !point.ctrl && !input.alt) type(input.text);
    if (editing && (!point.ctrl || input.alt)) {
        for (const char32_t character : input.text)
            if (character >= U' ' && character != U'\x7f') context.ProcessTextInput(static_cast<Rml::Character>(character));
    }
    const auto press = [&](Rml::Input::KeyIdentifier key) {
        if (context.ProcessKeyDown(key, mods) && key == Rml::Input::KI_ESCAPE) blur();
        // Match GLFW's separate newline event for multiline editors, including Shift+Enter.
        const auto* editor = focused_text();
        if (key == Rml::Input::KI_RETURN && editor && editor->GetTagName() == "textarea")
            context.ProcessTextInput('\n');
        context.ProcessKeyUp(key, mods);
        suppress_input = 0;
    };
    if (point.space && !editing) press(Rml::Input::KI_SPACE);
    for (const auto key : input.keys) {
        if (!keyboard_active()) break;
        press(quick_pick_key(key));
    }
    // The caller sends what a covering pane takes to no other pane, not even when the key closed it.
    if (!covering && !keyboard_active()) {
        if (auto* focused = context.GetFocusElement()) {
            for (auto* other : workbench->impl_->mounted_panes) {
                if (other != this && belongs_to(focused, other->root())) {
                    workbench->impl_->pane_keyboard_handed_to = other;
                    break;
                }
            }
        }
    }
    return captured;
}

}
