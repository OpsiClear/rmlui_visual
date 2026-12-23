#pragma once

#include "icon_markup.hpp"
#include "type_ahead.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual::view_elements {

inline const std::string& value_of(const Rml::Element* element) {
    static const std::string empty;
    const auto* value = element->GetAttribute("value");
    return value ? value->GetReference<Rml::String>() : empty;
}

inline void disable(Rml::Element* element, bool disabled) {
    if (element->HasAttribute("disabled") == disabled) return;
    if (disabled) element->SetAttribute("disabled", "");
    else element->RemoveAttribute("disabled");
    element->SetPseudoClass("disabled", disabled);
}

inline const std::string& option_label(Rml::Element* option) {
    static const std::string empty;
    if (!option) return empty;
    const auto* text = rmlui_dynamic_cast<Rml::ElementText*>(option->GetFirstChild());
    return text ? text->GetText() : empty;
}

// A select control that follows a model. `selected` is the option in effect. The control's own selection leaves it while
// the user looks through the open list.
struct SelectMenu {
    Rml::ElementFormControlSelect* menu = nullptr;
    int selected = -1;

    void create(Rml::Element& parent) {
        auto& field = *append(parent, "div", "rv-select");
        menu = static_cast<Rml::ElementFormControlSelect*>(append(field, "select"));
        append(field, "span", "rv-select-arrow")->SetInnerRML(glyph_markup("$(expand_more)"));
    }

    // `options` calls add(value, label) or add(value, label, unavailable) for each one.
    template<class Options>
    void update(const std::string& active, bool busy, Options options, bool inspect_single = false) {
        int count = 0;
        selected = -1;
        bool changed = false;
        auto add = [&](const std::string& value, const std::string& label, bool unavailable = false) {
            auto* existing = count < menu->GetNumOptions() ? menu->GetOption(count) : nullptr;
            if (!existing || value_of(existing) != value || option_label(existing) != label) {
                if (existing) menu->Remove(count);
                auto* document = menu->GetOwnerDocument();
                auto item = document->CreateElement("option");
                item->SetAttribute("value", value);
                item->AppendChild(document->CreateTextNode(label));
                menu->Add(std::move(item), count);
                changed = true;
            }
            disable(menu->GetOption(count), unavailable);
            if (active == value) selected = count;
            ++count;
        };
        options(add);
        if (selected == -1 && !active.empty()) add(active, active);
        while (menu->GetNumOptions() > count) {
            menu->Remove(count);
            changed = true;
        }
        if (changed || selected != menu->GetSelection()) {
            menu->SetSelection(selected);
            if (selected >= 0) menu->SetAttribute("title", option_label(menu->GetOption(selected)));
        }
        disable(menu, busy || (count < 2 && !inspect_single));
    }

    // The first option at one end of the list that can be chosen, or -1.
    int end(bool last) const {
        const int count = menu->GetNumOptions();
        for (int i = 0; i < count; ++i) {
            const int index = last ? count - 1 - i : i;
            if (!menu->GetOption(index)->HasAttribute("disabled")) return index;
        }
        return -1;
    }

    // The option that the text typed so far names, or -1.
    int find(TypeAhead& typed, std::u32string_view text) const {
        std::string label;
        const auto match = typed.find(text, static_cast<std::size_t>(menu->GetNumOptions()),
            static_cast<std::size_t>(std::max(0, menu->GetSelection())),
            [&](std::size_t index) -> std::optional<std::string_view> {
                auto* option = menu->GetOption(static_cast<int>(index));
                if (option->HasAttribute("disabled")) return {};
                label = fold_search_text(option_label(option));
                return label;
            });
        return match ? static_cast<int>(*match) : -1;
    }
};

}
