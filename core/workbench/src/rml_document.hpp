#pragma once

#include <rmlui_visual/workbench.hpp>
#include <RmlUi/Core.h>
#include <RmlUi/Core/StreamMemory.h>
#include <algorithm>
#include <stdexcept>

namespace rmlui_visual {

inline std::string escaped(std::string_view text) {
    std::string result;
    for (const char c : text) {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        default: result += c;
        }
    }
    return result;
}

inline bool set_px(Rml::Element* element, const char* name, float value) {
    const auto* old = element->GetLocalProperty(name);
    if (old && old->unit == Rml::Unit::PX && old->value.Get<float>() == value) return false;
    element->SetProperty(name, std::to_string(value) + "px");
    return true;
}

inline void place(Rml::Element* element, const Rect& rect, float ratio) {
    set_px(element, "left", rect.x * ratio);
    set_px(element, "top", rect.y * ratio);
    if (rect.width > 0) set_px(element, "width", rect.width * ratio);
    if (rect.height > 0) set_px(element, "height", rect.height * ratio);
}

inline bool belongs_to(const Rml::Element* element, const Rml::Element* root) {
    for (; element; element = element->GetParentNode())
        if (element == root) return true;
    return false;
}

inline Rect element_rect(Rml::Element* element, float ratio) {
    if (!element || !element->IsVisible(true)) return {};
    const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
    return {offset.x / ratio, offset.y / ratio, size.x / ratio, size.y / ratio};
}

inline Rect intersect(const Rect& a, const Rect& b) {
    const float left = std::max(a.x, b.x), top = std::max(a.y, b.y);
    return {left, top, std::max(0.f, std::min(a.x + a.width, b.x + b.width) - left),
        std::max(0.f, std::min(a.y + a.height, b.y + b.height) - top)};
}

// Gives a live document the style sheets that loading head would give it, so new sheet text applies without a
// reload. head is RML up to its closing head tag. It is parsed without a context, as RmlUi's ReloadStyleSheet() does,
// so its sheets combine in order and no style resolves until the document takes them.
inline void replace_style_sheets(Rml::ElementDocument& document, const std::string& head) {
    const auto rml = head + "</rml>";
    Rml::StreamMemory stream(reinterpret_cast<const Rml::byte*>(rml.data()), rml.size());
    stream.SetSourceURL(document.GetSourceURL());
    const auto& base_tag = document.GetContext()->GetDocumentsBaseTag();
    const auto parsed = Rml::Factory::InstanceDocumentStream(nullptr, &stream, base_tag);
    const auto* parsed_document = parsed ? rmlui_dynamic_cast<Rml::ElementDocument*>(parsed.get()) : nullptr;
    const auto* sheets = parsed_document ? parsed_document->GetStyleSheetContainer() : nullptr;
    if (!sheets) throw std::runtime_error("Cannot parse the workbench style sheets");
    auto replacement = Rml::MakeShared<Rml::StyleSheetContainer>();
    replacement->MergeStyleSheetContainer(*sheets);
    document.SetStyleSheetContainer(std::move(replacement));
}

}
