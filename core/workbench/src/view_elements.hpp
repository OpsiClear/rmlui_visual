#pragma once

#include "rml_document.hpp"

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <cstdint>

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

inline void clear(Rml::Element& parent) {
    while (auto* child = parent.GetFirstChild()) parent.RemoveChild(child);
}

inline Rml::Element* find_target(Rml::Event& event, Rml::Element* root, const char* attribute) {
    for (auto* target = event.GetTargetElement(); target && target != root; target = target->GetParentNode()) {
        if (target->HasAttribute(attribute)) return target;
    }
    return nullptr;
}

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
