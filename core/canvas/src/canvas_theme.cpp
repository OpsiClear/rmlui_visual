#include "canvas_theme.hpp"

#include <rmlui_visual/color_theme.hpp>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/PropertyDictionary.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

// RmlUi's default colour is opaque black.
const Rml::ColourbPremultiplied clear_paint(0, 0);

// The variable's color, or transparent when the element has no such variable or its value is not a color.
Rml::ColourbPremultiplied read_color(Rml::Element& element, const std::string& variable) {
    const auto* property = element.GetProperty(variable);
    if (!property) return clear_paint;
    Rml::PropertyDictionary dictionary;
    if (!Rml::StyleSheetSpecification::ParsePropertyDeclaration(dictionary, "color", property->ToString()))
        return clear_paint;
    const auto* color = dictionary.GetProperty(Rml::PropertyId::Color);
    if (!color || color->unit != Rml::Unit::COLOUR) return clear_paint;
    return color->Get<Rml::Colourb>().ToPremultiplied();
}

std::optional<Rml::ColourbPremultiplied> visible(Rml::ColourbPremultiplied color) {
    if (color.alpha == 0) return {};
    return color;
}

}

CanvasTheme::CanvasTheme() {
    for (const auto id : {canvas_contrast_border, canvas_contrast_active_border}) {
        add(id);
        entries_.find(id)->second.layers = 1;
    }
}

void CanvasTheme::add(std::string_view id) {
    if (entries_.find(id) != entries_.end()) return;
    Entry entry;
    entry.variable = "--vscode-";
    for (const char c : id) entry.variable += c == '.' ? '-' : c;
    entries_.emplace(std::string(id), std::move(entry));
}

std::vector<std::string> CanvasTheme::ids(const std::vector<CanvasItem>& items) {
    const auto& registry = vscode_color_registry();
    std::vector<std::string> out;
    for (const auto& item : items) {
        const auto& style = item.style;
        for (const auto* id : {&style.fill, &style.stroke, &style.selected_fill, &style.selected_stroke}) {
            if (id->empty() || std::find(out.begin(), out.end(), *id) != out.end()) continue;
            if (!registry.contains(*id)) throw std::invalid_argument("Unknown color ID: " + *id);
            out.push_back(*id);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

void CanvasTheme::use(const std::vector<std::string>& added, const std::vector<std::string>& removed) {
    for (const auto& id : added) {
        add(id);
        ++entries_.find(id)->second.layers;
    }
    for (const auto& id : removed) {
        const auto found = entries_.find(id);
        if (found == entries_.end()) continue;
        if (--found->second.layers == 0) entries_.erase(found);
    }
}

bool CanvasTheme::refresh(Rml::Element& element, std::size_t& resolved) {
    bool changed = false;
    for (auto& [id, entry] : entries_) {
        const auto color = read_color(element, entry.variable);
        ++resolved;
        if (entry.resolved && !(color == entry.color)) changed = true;
        entry.color = color;
        entry.resolved = true;
    }
    return changed;
}

Rml::ColourbPremultiplied CanvasTheme::color(std::string_view id) const {
    if (id.empty()) return clear_paint;
    const auto found = entries_.find(id);
    if (found == entries_.end()) return clear_paint;
    return found->second.color;
}

std::optional<Rml::ColourbPremultiplied> CanvasTheme::contrast_border() const {
    return visible(color(canvas_contrast_border));
}

std::optional<Rml::ColourbPremultiplied> CanvasTheme::contrast_active_border() const {
    return visible(color(canvas_contrast_active_border));
}

}
