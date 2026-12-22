#include "studio_reader.hpp"
#include "studio_host.hpp"

#include <rmlui_visual/design_tokens.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/StyleSheetContainer.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto context_name = "studio-reader";
constexpr auto instructions = message("Up/Down and Page Up/Down to read. Tab for actions. Esc to return.");
constexpr char styles[] = R"rcss(
body { position: absolute; left: 0; top: 0; width: 100%; height: 100%; margin: 0;
    font-family: Studio Sans; font-size: var(--font-body); line-height: var(--line-body); }
#reader { position: absolute; display: flex; flex-direction: column; box-sizing: border-box; overflow-y: auto;
    padding: var(--space-3); border: var(--border-width) var(--vscode-focusBorder); border-radius: var(--radius-l);
    background-color: var(--vscode-quickInput-background); color: var(--vscode-quickInput-foreground);
    word-break: break-word; }
#reader.locked { background-color: var(--vscode-editorHoverWidget-background);
    color: var(--vscode-editorHoverWidget-foreground); }
#reader-title, #reader-hint, #reader-buttons { flex: none; }
#reader-text { flex: 1; min-height: var(--size-row); overflow-y: auto; white-space: pre-wrap;
    padding: var(--space-2); margin: var(--space-2) 0; tab-index: auto; border: var(--border-indicator) transparent;
    background-color: var(--vscode-input-background); color: var(--vscode-input-foreground); }
#reader-buttons { display: flex; margin-top: var(--space-2); }
#reader button { flex: 1; min-width: 0; padding: var(--space-2); cursor: pointer; tab-index: auto;
    border: var(--border-indicator) transparent; border-radius: var(--radius-s); text-align: center;
    background-color: var(--vscode-button-secondaryBackground); color: var(--vscode-button-secondaryForeground); }
#reader-close { margin-left: var(--space-2); }
#reader button:hover { background-color: var(--vscode-button-secondaryHoverBackground); }
#reader button:focus, #reader-text:focus { border-color: var(--vscode-focusBorder); }
scrollbarvertical, scrollbarvertical sliderbar { width: var(--size-scrollbar); }
scrollbarvertical sliderbar { min-height: var(--space-5); background-color: var(--vscode-scrollbarSlider-background); }
scrollbarvertical sliderbar:hover { background-color: var(--vscode-scrollbarSlider-hoverBackground); }
)rcss";

std::string caption(ReaderMode mode) {
    if (mode == ReaderMode::Help) return std::string(localize("Accessibility Help"));
    if (mode == ReaderMode::Hover) return std::string(localize("Locked Hover"));
    return std::string(localize("Accessible View"));
}

std::string action_name(ReaderMode mode) {
    if (mode == ReaderMode::Hover) return std::string(localize("Open Accessible View"));
    return std::string(localize("Copy Text")) + " (Ctrl+C)";
}

Rect bounds(Rml::Element& element, float ratio) {
    const auto top = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return {top.x / ratio, top.y / ratio, size.x / ratio, size.y / ratio};
}

}

StudioReader::StudioReader(StudioHost& studio) : studio_(studio), context_(Rml::CreateContext(context_name,
        studio.content->GetDimensions())), sheet_(studio.workbench.theme_stylesheet()) {
    if (!context_) throw std::runtime_error("Cannot create the Accessible View context");
    const auto markup = "<rml><head><style>" + sheet_ + styles + "</style></head><body>"
        "<div id=\"reader\" role=\"dialog\" aria-modal=\"true\"><div id=\"reader-title\"/>"
        "<div id=\"reader-text\" role=\"textbox\" aria-multiline=\"true\" aria-readonly=\"true\"/>"
        "<div id=\"reader-hint\"/><div id=\"reader-buttons\">"
        "<button id=\"reader-action\"/><button id=\"reader-close\"/></div></div></body></rml>";
    document_ = context_->LoadDocumentFromMemory(markup);
    if (!document_) {
        Rml::RemoveContext(context_name);
        throw std::runtime_error("Cannot load the Accessible View document");
    }
    panel_ = document_->GetElementById("reader");
    title_ = document_->GetElementById("reader-title");
    text_ = document_->GetElementById("reader-text");
    hint_ = document_->GetElementById("reader-hint");
    action_ = document_->GetElementById("reader-action");
    close_ = document_->GetElementById("reader-close");
    document_->AddEventListener("keydown", this, true);
    document_->AddEventListener("click", this);
}

StudioReader::~StudioReader() { Rml::RemoveContext(context_name); }

void StudioReader::open(ReaderMode mode, std::string message, Rect anchor) {
    auto& workbench = studio_.workbench;
    if (!workbench.modal_open()) {
        if (workbench.keyboard_active()) return_control_ = workbench.focused_control();
        else if (auto* focused = studio_.content->GetFocusElement()) {
            if (focused == studio_.content_parked.get() && studio_.content_return)
                focused = studio_.content_return.get();
            return_content_ = focused->GetObserverPtr();
        }
    }
    anchor_ = anchor;
    message_ = std::move(message);
    text_->SetInnerRML("");
    text_->AppendChild(document_->CreateTextNode(message_));
    visible_ = true;
    document_->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    present(mode, text_);
}

void StudioReader::write_labels() {
    const auto write = [](Rml::Element& element, std::string_view text) {
        element.SetInnerRML(Rml::StringUtilities::EncodeRml(Rml::String(text)));
    };
    const auto name = caption(mode_);
    panel_->SetAttribute("aria-label", name);
    text_->SetAttribute("aria-label", name);
    write(*title_, name);
    write(*hint_, localize(instructions));
    write(*action_, action_name(mode_));
    write(*close_, localize("Close"));
    language_ = language_revision();
}

void StudioReader::present(ReaderMode mode, Rml::Element* focus) {
    mode_ = mode;
    id_ = "host/reader/" + std::to_string(++serial_);
    panel_->SetClass("locked", mode == ReaderMode::Hover);
    write_labels();
    layout();
    panel_->SetScrollTop(0);
    text_->SetScrollTop(focus == action_ ? hover_scroll_ : 0);
    focus->Focus(true);
    focus->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
    ++studio_.ui_revision;
}

void StudioReader::layout() {
    if (language_ != language_revision()) write_labels();
    const auto size = studio_.content->GetDimensions();
    const float scale = studio_.content->GetDensityIndependentPixelRatio();
    set_reduced_motion(*context_, studio_.frame.appearance.reduced_motion);
    if (context_->GetDimensions() != size) context_->SetDimensions(size);
    if (context_->GetDensityIndependentPixelRatio() != scale) {
        context_->SetDensityIndependentPixelRatio(scale);
        refresh_design_metrics(*document_);
    }
    const auto& theme = studio_.workbench.theme_stylesheet();
    if (theme != sheet_) {
        auto replacement = Rml::Factory::InstanceStyleSheetString(theme + styles);
        if (!replacement) throw std::runtime_error("Cannot apply the Accessible View theme");
        document_->SetStyleSheetContainer(std::move(replacement));
        sheet_ = theme;
    }
    const auto metric = [&](const char* name) { return scale * design_metric(*document_, name); };
    const float edge = std::min({metric("--space-4"), size.x * .05f, size.y * .05f});
    const bool hover = mode_ == ReaderMode::Hover;
    const float width = std::min(size.x - 2 * edge, metric(hover ? "--size-popup-max" : "--size-quick-pick"));
    const float height = std::min(size.y - 2 * edge, metric("--line-body") * (hover ? 12 : 22));
    float x = (size.x - width) / 2, y = (size.y - height) / 2;
    if (hover && anchor_.width > 0) {
        const float ratio = studio_.frame.framebuffer_scale;
        x = anchor_.x * ratio;
        y = (anchor_.y + anchor_.height) * ratio;
        if (anchor_.height > 0 && y + height > size.y - edge) y = anchor_.y * ratio - height;
        x = std::clamp(x, edge, std::max(edge, size.x - width - edge));
        y = std::clamp(y, edge, std::max(edge, size.y - height - edge));
    }
    const auto set = [&](Rml::PropertyId id, float value) {
        const auto* old = panel_->GetLocalProperty(id);
        if (!old || old->unit != Rml::Unit::PX || old->value.Get<float>() != value)
            panel_->SetProperty(id, Rml::Property(value, Rml::Unit::PX));
    };
    set(Rml::PropertyId::Left, x);
    set(Rml::PropertyId::Top, y);
    set(Rml::PropertyId::Width, width);
    set(Rml::PropertyId::Height, height);
    context_->Update();
}

void StudioReader::dismiss() {
    if (std::exchange(from_hover_, false)) return present(ReaderMode::Hover, action_);
    visible_ = false;
    document_->Hide();
    auto& workbench = studio_.workbench;
    if (!workbench.modal_open()) {
        if (!return_control_.empty()) workbench.focus_control(return_control_, workbench.focus_origin());
        else if (return_content_ && return_content_->IsVisible(true) && !workbench.keyboard_active() &&
                studio_.content->GetFocusElement() != return_content_.get())
            return_content_->Focus(workbench.focus_origin() == FocusOrigin::Keyboard);
    }
    return_content_.reset();
    return_control_.clear();
    ++studio_.ui_revision;
}

void StudioReader::activate(Rml::Element* button) {
    if (button == close_) return dismiss();
    if (button != action_) return;
    if (mode_ == ReaderMode::Hover) {
        from_hover_ = true;
        hover_scroll_ = text_->GetScrollTop();
        present(ReaderMode::View, text_);
    } else glfwSetClipboardString(studio_.window, message_.c_str());
}

void StudioReader::ProcessEvent(Rml::Event& event) {
    if (!visible_) return;
    if (event.GetType() == "click") {
        for (auto* target = event.GetTargetElement(); target && target != panel_; target = target->GetParentNode())
            if (target == close_ || target == action_) return activate(target);
        text_->Focus(true);
        return;
    }
    const int key = event.GetParameter<int>("key_identifier", 0);
    if (key == Rml::Input::KI_ESCAPE) {
        event.StopPropagation();
        return dismiss();
    }
    if (key == Rml::Input::KI_C && event.GetParameter<bool>("ctrl_key", false)) {
        event.StopPropagation();
        return glfwSetClipboardString(studio_.window, message_.c_str());
    }
    float scroll = text_->GetScrollTop();
    switch (key) {
    case Rml::Input::KI_UP: case Rml::Input::KI_DOWN:
        scroll += (key == Rml::Input::KI_UP ? -1 : 1) * design_metric(*document_, "--line-body") *
            context_->GetDensityIndependentPixelRatio();
        break;
    case Rml::Input::KI_PRIOR: scroll -= text_->GetClientHeight(); break;
    case Rml::Input::KI_NEXT: scroll += text_->GetClientHeight(); break;
    case Rml::Input::KI_HOME: scroll = 0; break;
    case Rml::Input::KI_END: scroll = text_->GetScrollHeight(); break;
    default: return;
    }
    event.StopPropagation();
    text_->SetScrollTop(scroll);
}

void StudioReader::describe(AccessibilityFrame& frame) {
    layout();
    frame = {};
    frame.modal = true;
    const float ratio = studio_.frame.framebuffer_scale;
    frame.controls.emplace_back(id_, "", caption(mode_), AccessibleRole::Dialog, bounds(*panel_, ratio));
    const auto add = [&](Rml::Element* element, const char* suffix, std::string label, AccessibleRole role)
            -> AccessibleControl& {
        auto& control = frame.controls.emplace_back(id_ + suffix, id_, std::move(label), role, bounds(*element, ratio));
        control.focusable = true;
        control.invokable = role == AccessibleRole::Button;
        if (context_->GetFocusElement() == element) frame.focused = control.id;
        return control;
    };
    auto& text = add(text_, "/text", caption(mode_), AccessibleRole::Edit);
    text.read_only = text.multiline = true;
    text.value = message_;
    text.help = localize(instructions);
    add(action_, "/action", action_name(mode_), AccessibleRole::Button);
    add(close_, "/close", std::string(localize("Close")), AccessibleRole::Button);
}

bool StudioReader::route(const AccessibilityRequest& request) {
    auto* target = request.id == id_ + "/text" ? text_ : request.id == id_ + "/action" ? action_ :
        request.id == id_ + "/close" ? close_ : nullptr;
    if (!target) return false;
    if (request.action == AccessibleAction::Focus) {
        if (!target->Focus(true)) return false;
        target->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
        return true;
    }
    if (request.action != AccessibleAction::Invoke || target == text_) return false;
    activate(target);
    return true;
}

void StudioReader::render(DawnBackend& backend, int width, int height) {
    backend.begin_frame(width, height);
    context_->Render();
    backend.end_frame();
}

}
