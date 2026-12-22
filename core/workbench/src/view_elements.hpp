#pragma once

#include "rml_document.hpp"

#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual::view_elements {

// A queued assistive action must not address a new overlay, even if it reuses the same ID and revision.
inline std::uint64_t next_overlay_session() {
    static std::uint64_t next = 0;
    return ++next;
}

inline Rml::Element* append(Rml::Element& parent, const char* tag, const char* css = nullptr,
        const std::string& text = {}) {
    auto& doc = *parent.GetOwnerDocument();
    auto element = doc.CreateElement(tag);
    if (css) element->SetClass(css, true);
    if (!text.empty()) element->AppendChild(doc.CreateTextNode(text));
    return parent.AppendChild(std::move(element));
}

inline Rml::Element* append_button(Rml::Element& parent, const std::string& caption,
        const std::string& icon_markup = {}) {
    auto* button = append(parent, "button", "rv-view-button");
    if (!icon_markup.empty()) button->SetInnerRML(icon_markup);
    if (!caption.empty()) append(*button, "span", "action-label", caption);
    return button;
}

inline void clear(Rml::Element& parent) {
    while (auto* child = parent.GetFirstChild()) parent.RemoveChild(child);
}

inline Rml::Element* find_target(Rml::Event& event, Rml::Element* root, const char* attribute) {
    for (auto* target = event.GetTargetElement(); target && target != root; target = target->GetParentNode()) {
        if (target->HasAttribute(attribute)) return target;
    }
    return nullptr;
}

// The words of a retained view that never depend on its data, shown in the selected language and again after it changes.
// The sources are literals marked with message().
class Captions {
    struct Caption {
        Rml::Element* element;
        const char* attribute;  // Null for a text node.
        std::string_view source;
    };
    std::vector<Caption> captions_;
    std::uint64_t language_ = language_revision();

    static void show(const Caption& caption) {
        std::string text(localize(caption.source));
        if (caption.attribute) caption.element->SetAttribute(caption.attribute, text);
        else static_cast<Rml::ElementText*>(caption.element)->SetText(text);
    }

public:
    void attribute(Rml::Element* element, const char* name, std::string_view source) {
        const std::string_view attribute(name);
        const auto known = std::find_if(captions_.begin(), captions_.end(), [&](const Caption& caption) {
            return caption.element == element && caption.attribute && attribute == caption.attribute;
        });
        if (known == captions_.end()) show(captions_.emplace_back(Caption{element, name, source}));
        else {
            known->source = source;
            show(*known);
        }
    }

    // Appends a text node and returns the element that got it.
    Rml::Element* text(Rml::Element* element, std::string_view source) {
        auto* node = element->AppendChild(element->GetOwnerDocument()->CreateTextNode(""));
        show(captions_.emplace_back(Caption{node, nullptr, source}));
        return element;
    }

    // Call before removing elements under the parent.
    void forget(const Rml::Element& parent) {
        captions_.erase(std::remove_if(captions_.begin(), captions_.end(), [&](const Caption& caption) {
            return belongs_to(caption.element, &parent);
        }), captions_.end());
    }

    // Returns whether the language changed since the captions were last shown.
    bool follow_language() {
        const auto language = language_revision();
        if (language == language_) return false;
        language_ = language;
        for (const auto& caption : captions_) show(caption);
        return true;
    }
};

class Root {
    Rml::ObserverPtr<Rml::Element> element_;

public:
    Root(Rml::Element& parent, const char* css) : element_(append(parent, "div", css)->GetObserverPtr()) {}
    ~Root() {
        if (element_ && element_->GetParentNode()) element_->GetParentNode()->RemoveChild(element_.get());
    }
    Rml::Element* get() const { return element_.get(); }
    Rml::Element& operator*() const { return *element_.get(); }
    Rml::Element* operator->() const { return element_.get(); }
    explicit operator bool() const { return static_cast<bool>(element_); }
};

}
