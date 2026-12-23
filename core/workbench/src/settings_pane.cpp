#include <rmlui_visual/settings_pane.hpp>

#include "icon_markup.hpp"
#include "mounted_pane.hpp"
#include "select_menu.hpp"
#include "text_font_engine.hpp"
#include "view_elements.hpp"

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/search_text.hpp>

#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

using Rml::Element;
using Rml::ElementText;
using Field = Rml::ElementFormControlInput;
using view_elements::append;
using view_elements::option_label;
using view_elements::SelectMenu;
using view_elements::value_of;

constexpr std::size_t max_text_bytes = 1024;

// A category of one owner. The framework's owner is empty.
struct SettingGroup {
    std::string owner, category;
    Element *root = nullptr, *entry = nullptr;
    // The owner's name above its first section, in the rows and in the list.
    Element *owner_heading = nullptr, *owner_label = nullptr;
    bool visible = true;
};

struct SettingRow {
    SettingDefinition item;  // A copy, because the store can replace its definitions at any time.
    std::size_t section = 0;
    Element *root = nullptr, *title = nullptr, *marker = nullptr, *reset = nullptr, *control = nullptr;
    ElementText *note = nullptr, *problem = nullptr;
    Field* field = nullptr;
    SelectMenu choice;
    // What the control shows. A field can hold a draft instead.
    std::optional<SettingValue> value;
    bool visible = true, modified = false, session = false, edited = false, invalid = false;
};

// The values that Reset All removed. Any later change of a setting ends the offer to bring them back.
struct ResetValues {
    std::vector<SettingsStore::Change> values;
    std::uint64_t revision;
};

// The word of a query that leaves only modified settings.
constexpr std::string_view modified_filter = "@modified";

void show(Element* element, bool visible) { element->SetClass("rv-hidden", !visible); }

ElementText* text_node(Element* parent) {
    return static_cast<ElementText*>(parent->AppendChild(parent->GetOwnerDocument()->CreateTextNode("")));
}

void set_text(ElementText* node, const std::string& text) {
    if (node->GetText() != text) node->SetText(text);
    show(node->GetParentNode(), !text.empty());
}

std::string number_text(double value) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(std::numeric_limits<double>::digits10) << value;
    return text.str();
}

std::optional<double> parse_number(std::string text) {
    // Many of the display languages write a comma before the decimals.
    std::replace(text.begin(), text.end(), ',', '.');
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double value;
    if (!(input >> value) || !std::isfinite(value) || !(input >> std::ws).eof()) return {};
    return value;
}

std::string value_text(const SettingValue& value) {
    const auto* number = std::get_if<double>(&value);
    return number ? number_text(*number) : std::get<std::string>(value);
}

// Nothing when the text is no valid value for the setting.
std::optional<SettingValue> parse_value(const SettingDefinition& item, const std::string& text) {
    if (std::holds_alternative<std::string>(item.initial)) {
        if (text.size() > max_text_bytes) return {};
        return SettingValue(text);
    }
    const auto number = parse_number(text);
    if (!number || (item.range && (*number < item.range->minimum || *number > item.range->maximum))) return {};
    return SettingValue(*number);
}

std::string value_problem(const SettingDefinition& item) {
    if (std::holds_alternative<std::string>(item.initial))
        return std::string(localize("This text is too long. Use at most 1024 bytes."));
    const bool low = item.range && std::isfinite(item.range->minimum);
    const bool high = item.range && std::isfinite(item.range->maximum);
    const auto minimum = low ? number_text(item.range->minimum) : std::string();
    const auto maximum = high ? number_text(item.range->maximum) : std::string();
    if (low && high)
        return localize("Enter a number from {minimum} to {maximum}.", {{"minimum", minimum}, {"maximum", maximum}});
    if (low) return localize("Enter a number of at least {minimum}.", {{"minimum", minimum}});
    if (high) return localize("Enter a number of at most {maximum}.", {{"maximum", maximum}});
    return std::string(localize("Enter a number."));
}

// Whether a row for one definition is right for the other.
bool same_row(const SettingDefinition& left, const SettingDefinition& right) {
    const auto parts = [](const SettingDefinition& item) {
        return std::tie(item.id, item.title, item.category, item.owner, item.description, item.initial, item.choices,
            item.choice_labels, item.toggle, item.step, item.unit);
    };
    const auto ends = [](const SettingDefinition& item) {
        return item.range ? std::optional(std::pair(item.range->minimum, item.range->maximum)) : std::nullopt;
    };
    return parts(left) == parts(right) && ends(left) == ends(right);
}

const LocaleInfo* find_locale(std::string_view tag) {
    const auto& all = locales();
    const auto found = std::find_if(all.begin(), all.end(), [&](const auto& info) { return info.locale == tag; });
    return found == all.end() ? nullptr : &*found;
}

}

struct SettingsPane::Impl final : Rml::EventListener, MountedPane {
    SettingsStore& store;
    SettingsPane::Options options;
    std::string owner;  // A new one for each opening, so a late request cannot reach a later panel.
    Frame frame;
    SettingScope scope = SettingScope::User;
    std::string query;

    Element *shade, *panel, *close_button, *search_box, *clear, *filter_button, *scopes, *user_scope, *workspace_scope;
    Element *entries, *list, *content, *found, *reset_all, *clear_search, *status;
    Field* search;
    ElementText *found_text, *reset_all_text, *status_text;
    SelectMenu jump;  // The list of sections in a narrow window.
    view_elements::Captions captions, words;  // Those of the panel, and those of its sections and rows.

    std::vector<std::unique_ptr<SettingGroup>> sections;  // In the order shown, as the rows.
    std::vector<std::unique_ptr<SettingRow>> rows;
    std::optional<std::uint64_t> revision;
    std::string default_theme;
    bool contrast = false;
    std::set<std::string> matched;  // The IDs that the query found so far.
    std::optional<ResetValues> undo;
    std::size_t current = 0;  // The section in view.
    // The section that the keyboard entered from the list of sections, and leaves that way with Shift+Tab.
    std::optional<std::size_t> entered;
    // A jump to a short section near the end cannot bring it to the top. It stays marked until the list moves.
    std::optional<float> jumped;
    SelectMenu* browsing = nullptr;  // The list that keys look through, before a choice is made.
    TypeAhead typed;
    bool syncing = false, offers_scope = false;
    bool double_click = false;  // Whether the next click on Reset All is the second of two.
    bool relabeled = false;  // Whether a list shows another label than the one that was last measured.

    Element* button(Element& parent, const char* css, std::string_view label) {
        auto* node = append(parent, "button", "flat");
        if (css) node->SetClass(css, true);
        captions.attribute(node, "aria-label", label);
        return node;
    }

    Impl(Workbench& host, SettingsStore& values, SettingsPane::Options configuration)
        : MountedPane(document(host), PaneOverflow::Visible), store(values), options(std::move(configuration)) {
        root()->SetClass("rv-settings-layer", true);
        shade = append(*root(), "div", "rv-settings-shade");
        panel = append(*root(), "div", "rv-settings");
        panel->SetAttribute("role", "dialog");
        panel->SetAttribute("aria-modal", "true");
        captions.attribute(panel, "aria-label", message("Settings"));

        auto& header = *append(*panel, "div", "rv-settings-header");
        captions.text(append(header, "div", "rv-settings-heading"), message("Settings"));
        close_button = button(header, "square", message("Close"));
        close_button->SetInnerRML(glyph_markup("$(close)"));
        captions.attribute(close_button, "data-help", message("Close"));

        auto& tools = *append(*panel, "div", "rv-settings-search");
        search_box = append(tools, "div", "rv-table-search");
        search = static_cast<Field*>(append(*search_box, "input", "rv-table-filter"));
        search->SetAttribute("type", "text");
        captions.attribute(search, "aria-label", message("Search settings"));
        captions.attribute(search, "placeholder", message("Search settings"));
        append(*search_box, "div", "rv-table-icon")->SetInnerRML(glyph_markup("$(search)"));
        clear = append(*search_box, "button", "rv-table-clear");
        clear->SetInnerRML(glyph_markup("$(close)"));
        captions.attribute(clear, "aria-label", message("Clear Search"));
        filter_button = button(tools, "square", message("Show Modified Settings"));
        filter_button->SetInnerRML(glyph_markup("$(filter_list)"));
        captions.attribute(filter_button, "data-help", message("Show Modified Settings"));
        scopes = append(tools, "div", "rv-settings-scope");
        scopes->SetAttribute("role", "tablist");
        captions.attribute(scopes, "aria-label", message("Settings scope"));
        const auto scope_button = [&](std::string_view label) {
            auto* node = button(*scopes, nullptr, label);
            node->SetAttribute("role", "tab");
            captions.text(append(*node, "span", "action-label"), label);
            return node;
        };
        user_scope = scope_button(message("User"));
        workspace_scope = scope_button(message("Workspace"));

        auto& body = *append(*panel, "div", "rv-settings-body");
        entries = append(body, "div", "rv-settings-sections");
        entries->SetAttribute("role", "listbox");
        captions.attribute(entries, "aria-label", message("Settings sections"));
        // The line above the rows is beside the list of sections, which must not move as results come and go.
        auto& results = *append(body, "div", "rv-settings-results");
        found = append(results, "div", "rv-settings-found");
        found_text = text_node(append(*found, "div", "rv-setting-hint"));
        found_text->GetParentNode()->SetAttribute("role", "status");
        reset_all = append(*found, "button", "flat");
        reset_all->SetClass("rv-setting-reset", true);
        reset_all_text = text_node(append(*reset_all, "span", "action-label"));
        jump.create(*append(results, "div", "rv-settings-jump"));
        captions.attribute(jump.menu, "aria-label", message("Settings sections"));
        list = append(*append(results, "div", "rv-settings-view"), "div", "rv-settings-rows");
        clear_search = append(*append(*list, "div", "rv-settings-empty"), "button", "rv-view-button");
        captions.text(append(*clear_search, "span", "action-label"), message("Clear Search"));
        content = append(*list, "div");
        status = append(*panel, "div", "rv-settings-status");
        status->SetAttribute("role", "alert");
        status_text = text_node(status);
        show(status, false);

        for (const char* type : {"mousedown", "scroll", "keydown", "blur"}) root()->AddEventListener(type, this, true);
        for (const char* type : {"click", "dblclick", "change"}) root()->AddEventListener(type, this);
        attach(host);
    }

    bool modal() const override { return true; }

    std::vector<SelectMenu*> menus() const {
        std::vector<SelectMenu*> result{const_cast<SelectMenu*>(&jump)};
        for (const auto& row : rows)
            if (row->choice.menu) result.push_back(&row->choice);
        return result;
    }

    bool dropdown_open() const override {
        if (!visible) return false;
        const auto all = menus();
        return std::any_of(all.begin(), all.end(), [](const auto* choice) { return choice->menu->IsSelectBoxVisible(); });
    }

    void cancel_browsing() {
        if (auto* choice = std::exchange(browsing, nullptr)) choice->menu->SetSelection(choice->selected);
    }

    bool close_menus() {
        cancel_browsing();
        bool closed = false;
        for (auto* choice : menus()) {
            if (!choice->menu->IsSelectBoxVisible()) continue;
            choice->menu->HideSelectBox();
            closed = true;
        }
        return closed;
    }

    void blur() override {
        if (!visible || !root()) return;
        MountedPane::blur();
        close_menus();
    }

    bool focus_on(Element* element) {
        if (!element->IsVisible(true) || !element->Focus(true)) return false;
        // The description is below the control. In a list shorter than the row, the control comes first.
        if (const auto* row = row_of(element)) row->root->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        element->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        if (element->GetTagName() == "input") static_cast<Field*>(element)->Select();
        return true;
    }

    std::string_view theme_behind_default() const {
        if (!options.default_theme.empty()) return options.default_theme;
        return builtin_color_theme(frame.light ? BuiltinTheme::Light2026 : BuiltinTheme::Dark2026).label;
    }

    // Sections and rows

    // Whether the rows still stand for the store's definitions.
    bool rows_match() const {
        const auto& model = store.settings();
        const auto& all = model.definitions();
        const auto listed = std::count_if(all.begin(), all.end(), [](const auto& item) { return !item.hidden; });
        return rows.size() == static_cast<std::size_t>(listed) &&
            std::all_of(rows.begin(), rows.end(), [&](const auto& row) {
                const auto* item = model.find(row->item.id);
                return item && !item->hidden && same_row(*item, row->item);
            });
    }

    void build() {
        finish_fields();
        const auto* focus = root()->GetContext()->GetFocusElement();
        const auto* focused_row = row_of(focus);
        const auto restore = focused_row ? focused_row->item.id : std::string();
        // Removing the focused element would leave the focus on its parent.
        const bool focused = belongs_to(focus, content) || belongs_to(focus, entries);
        const auto scroll = list->GetScrollTop();
        browsing = nullptr;
        entered.reset();
        words = {};
        view_elements::clear(*entries);
        view_elements::clear(*content);
        rows.clear();
        sections.clear();

        const auto& all = store.settings().definitions();
        std::vector<std::string_view> owners;
        for (const auto& item : all) {
            if (item.hidden) continue;
            if (std::find(owners.begin(), owners.end(), item.owner) == owners.end()) owners.push_back(item.owner);
            if (std::none_of(sections.begin(), sections.end(), [&](const auto& section) {
                return section->owner == item.owner && section->category == item.category;
            })) {
                auto& section = *sections.emplace_back(std::make_unique<SettingGroup>());
                section.owner = item.owner;
                section.category = item.category;
            }
        }
        const auto rank = [&](const auto& section) {
            return std::find(owners.begin(), owners.end(), section->owner) - owners.begin();
        };
        std::stable_sort(sections.begin(), sections.end(),
            [&](const auto& left, const auto& right) { return rank(left) < rank(right); });
        rows.reserve(all.size());
        for (std::size_t i = 0; i < sections.size(); ++i) {
            auto& section = *sections[i];
            if (!section.owner.empty() && (i == 0 || sections[i - 1]->owner != section.owner)) {
                section.owner_heading = words.text(append(*content, "div", "rv-settings-owner"), section.owner);
                section.owner_label = words.text(append(*entries, "div", "rv-settings-owner"), section.owner);
            }
            section.entry = append(*entries, "button", "rv-settings-entry");
            section.entry->SetAttribute("data-section", static_cast<int>(i));
            section.entry->SetAttribute("role", "option");
            words.attribute(section.entry, "aria-label", section.category);
            words.text(append(*section.entry, "span", "action-label"), section.category);
            section.root = append(*content, "div", "rv-settings-section");
            words.text(append(*section.root, "div", "rv-settings-category"), section.category);
            for (const auto& item : all)
                if (!item.hidden && item.owner == section.owner && item.category == section.category) add_row(i, item);
        }
        sync();
        filter();
        root()->GetOwnerDocument()->UpdateDocument();
        list->SetScrollTop(scroll);
        if (!focused) return;
        const auto row = std::find_if(rows.begin(), rows.end(),
            [&](const auto& item) { return item->item.id == restore && item->visible; });
        (row == rows.end() ? search : (*row)->control)->Focus(true);
    }

    void add_row(std::size_t section, const SettingDefinition& item) {
        auto& row = *rows.emplace_back(std::make_unique<SettingRow>());
        row.item = item;
        row.section = section;
        row.root = append(*sections[section]->root, "div", "rv-setting");
        row.root->SetAttribute("data-setting", static_cast<int>(rows.size() - 1));
        row.root->SetClass("toggle", item.toggle);
        auto& info = *append(*row.root, "div", "rv-setting-info");
        auto& heading = *append(info, "div", "rv-setting-heading");
        row.title = words.text(append(heading, "div", "rv-setting-title"), row.item.title);
        row.marker = words.text(append(heading, "div", "rv-setting-hint"), message("Modified"));
        row.reset = append(heading, "button", "flat");
        row.reset->SetClass("rv-setting-reset", true);
        words.text(append(*row.reset, "span", "action-label"), message("Reset"));
        if (!item.description.empty()) words.text(append(info, "div", "rv-setting-hint"), row.item.description);
        row.note = text_node(append(info, "div", "rv-setting-hint"));
        row.note->GetParentNode()->SetClass("rv-setting-note", true);
        auto& control = *append(*row.root, "div", "rv-setting-control");
        if (item.toggle) {
            row.control = append(control, "button", "flat");
            row.control->SetClass("rv-setting-toggle", true);
            row.control->SetAttribute("role", "checkbox");
            append(*row.control, "span", "rv-check")->SetInnerRML(glyph_markup("$(check)"));
        } else if (!item.choices.empty()) {
            row.choice.create(control);
            row.control = row.choice.menu;
        } else {
            row.field = static_cast<Field*>(append(control, "input", "rv-setting-field"));
            row.field->SetAttribute("type", "text");
            row.control = row.field;
            if (!item.unit.empty()) words.text(append(control, "div", "rv-setting-unit"), row.item.unit);
        }
        words.attribute(row.control, "aria-label", row.item.title);
        row.problem = text_node(append(*row.root, "div", "rv-setting-problem"));
        row.problem->GetParentNode()->SetAttribute("role", "alert");
        set_text(row.problem, {});
    }

    SettingRow* row_of(const Element* element) const {
        for (; element && element != root(); element = element->GetParentNode())
            if (const auto* index = element->GetAttribute("data-setting"))
                return rows[static_cast<std::size_t>(index->Get<int>())].get();
        return nullptr;
    }

    std::string choice_text(const SettingRow& row, std::size_t index, bool& unavailable) const {
        const auto& item = row.item;
        const auto& value = item.choices[index];
        const auto& label = item.choice_labels.empty() ? value : item.choice_labels[index];
        // Themes and languages go by their own names.
        if (item.id == theme_setting)
            return value.empty() ? localize("Default ({name})", {{"name", default_theme}}) : label;
        if (item.id == language_setting && value != "auto") {
            unavailable = !font_covers_language(value);
            const auto* locale = unavailable ? find_locale(value) : nullptr;
            return locale ? localize("{language} (no font installed)", {{"language", locale->english_name}}) : label;
        }
        return std::string(localize(label));
    }

    std::string shown_value(const SettingRow& row, const SettingValue& value) const {
        const auto text = value_text(value);
        if (row.item.toggle) return std::string(localize(text == "on" ? message("On") : message("Off")));
        const auto& choices = row.item.choices;
        const auto at = std::find(choices.begin(), choices.end(), text);
        bool unavailable = false;
        return at == choices.end() ? text :
            choice_text(row, static_cast<std::size_t>(at - choices.begin()), unavailable);
    }

    // What is worth knowing about the value beyond the value itself.
    std::string notes(const SettingRow& row) const {
        const auto& model = store.settings();
        std::string text;
        const auto add = [&](std::string_view line) {
            if (!text.empty()) text += '\n';
            text += line;
        };
        if (row.item.id == language_setting && std::get<std::string>(*row.value) == "auto") {
            const auto* locale = find_locale(current_language());
            add(localize("Now using {language}.", {{"language", locale ? locale->name : current_language()}}));
        }
        if (row.item.id == theme_setting && contrast)
            add(localize("The system's contrast colors are showing. Your choice is kept."));
        const auto* workspace = model.override_value(SettingScope::Workspace, row.item.id);
        if (row.session) add(localize("Set for this session only."));
        else if (workspace && scope == SettingScope::User)
            add(localize("This workspace uses {value} instead.", {{"value", shown_value(row, *workspace)}}));
        return text;
    }

    void set_invalid(SettingRow& row, bool invalid) {
        row.invalid = invalid;
        row.field->SetClass("invalid", invalid);
        row.field->SetAttribute("aria-invalid", invalid ? "true" : "false");
        set_text(row.problem, invalid ? value_problem(row.item) : std::string());
    }

    void sync(SettingRow& row) {
        const auto& model = store.settings();
        const auto& id = row.item.id;
        const auto* session = model.override_value(SettingScope::Session, id);
        const auto* own = model.override_value(scope, id);
        const SettingValue value = session ? *session : own ? *own : model.inherited(scope, id);
        const bool changed = !row.value || *row.value != value;
        row.value = value;
        row.session = session != nullptr;
        row.modified = own != nullptr;
        row.root->SetClass("modified", row.modified);
        show(row.marker, row.modified);
        show(row.reset, row.modified);
        row.reset->SetAttribute("aria-label", localize("Reset {name}", {{"name", localize(row.item.title)}}));
        set_text(row.note, notes(row));
        if (row.item.toggle) {
            const bool on = std::get<std::string>(value) == "on";
            row.control->SetClass("selected", on);
            row.control->SetAttribute("aria-checked", on ? "true" : "false");
        } else if (row.choice.menu) {
            row.choice.update(std::get<std::string>(value), false, [&](auto add) {
                for (std::size_t i = 0; i < row.item.choices.size(); ++i) {
                    bool unavailable = false;
                    const auto label = choice_text(row, i, unavailable);
                    add(row.item.choices[i], label, unavailable);
                }
            }, true);
        } else {
            // A draft stays until the value changes elsewhere.
            if (changed) row.edited = false;
            if (changed || (!row.edited && !row.invalid)) {
                const auto text = value_text(value);
                if (row.field->GetValue() != text) row.field->SetValue(text);
            }
            set_invalid(row, row.invalid && !changed);
        }
    }

    // Shows the store's values, in the current language.
    void sync() {
        cancel_browsing();
        const auto& model = store.settings();
        const bool workspace = std::any_of(rows.begin(), rows.end(), [&](const auto& row) {
            return model.override_value(SettingScope::Workspace, row->item.id) != nullptr;
        });
        // Removing the workspace's last value must not take the choice away while it is in use.
        offers_scope = offers_scope || options.workspace_values || workspace;
        syncing = true;
        for (const auto& row : rows) sync(*row);
        show(scopes, offers_scope);
        for (auto* tab : {user_scope, workspace_scope}) {
            const bool selected = (tab == workspace_scope) == (scope == SettingScope::Workspace);
            tab->SetClass("selected", selected);
            tab->SetAttribute("aria-selected", selected ? "true" : "false");
        }
        set_text(status_text, store.problem());
        syncing = false;
        relabeled = true;
        revision = store.revision();
    }

    bool filters_modified() const {
        const auto folded = fold_search_text(query);
        const auto words = search_words(folded);
        return std::find(words.begin(), words.end(), modified_filter) != words.end();
    }

    bool offers_undo() const { return undo && undo->revision == store.revision(); }

    // Shows the sections and rows that match the search. A row stays until the query changes, so that adjusting its
    // value never takes it away.
    void filter() {
        const bool only_modified = filters_modified();
        std::set<std::string_view> matches;
        for (const auto* item : store.settings().search(query)) matches.insert(item->id);
        for (const auto& section : sections) section->visible = false;
        std::size_t count = 0;
        bool resettable = false;
        for (const auto& row : rows) {
            // The model counts a value of either scope as modified, and a row only that of the scope shown.
            if (matches.count(row->item.id) && (row->modified || !only_modified)) matched.insert(row->item.id);
            row->visible = matched.count(row->item.id) != 0;
            show(row->root, row->visible);
            if (!row->visible) continue;
            sections[row->section]->visible = true;
            ++count;
            resettable |= row->modified;
        }
        SettingGroup* first = nullptr;  // Of the same owner.
        bool any = false;
        for (const auto& section : sections) {
            show(section->root, section->visible);
            show(section->entry, section->visible);
            if (!first || first->owner != section->owner) {
                first = section.get();
                any = false;
            }
            any = any || section->visible;
            if (!first->owner_heading) continue;
            show(first->owner_heading, any);
            show(first->owner_label, any);
        }
        const bool searching = query.find_first_not_of(' ') != std::string::npos;
        std::string text;
        if (count == 0) text = localize("No matching settings");
        else if (searching) text = count == 1 ? std::string(localize("1 setting found")) :
            localize("{count} settings found", {{"count", std::to_string(count)}});
        set_text(found_text, text);
        show(found, !text.empty());
        show(clear_search->GetParentNode(), count == 0);
        const bool undoes = offers_undo();
        const std::string reset_label(localize("Reset All"));
        set_text(reset_all_text, undoes ? std::string(localize("Undo")) : reset_label);
        reset_all->SetAttribute("aria-label",
            undoes ? localize("Undo: {label}", {{"label", reset_label}}) : reset_label);
        show(reset_all, undoes || (only_modified && resettable));
        filter_button->SetClass("selected", only_modified);
        filter_button->SetAttribute("aria-pressed", only_modified ? "true" : "false");
        search_box->SetClass("filtered", !query.empty());
        mark(current);
    }

    void search_for(std::string text) {
        query = std::move(text);
        matched.clear();
        undo.reset();
        entered.reset();
        if (search->GetValue() != query) {
            syncing = true;
            search->SetValue(query);
            syncing = false;
        }
        filter();
        jumped.reset();
        list->SetScrollTop(0);
        follow_scroll();
    }

    // Adds or removes the word that leaves only modified settings, and keeps the rest of the query.
    void toggle_modified() {
        std::string rest;
        for (const auto word : search_words(query))
            if (fold_search_text(word) != modified_filter) rest.append(rest.empty() ? "" : " ").append(word);
        if (!filters_modified()) rest.insert(0, std::string(modified_filter) + (rest.empty() ? "" : " "));
        search_for(std::move(rest));
    }

    // Marks a section as the one in view, or else the first one that is shown.
    void mark(std::size_t index) {
        relabeled = true;
        if (index >= sections.size() || !sections[index]->visible) {
            const auto first = std::find_if(sections.begin(), sections.end(), [](const auto& item) { return item->visible; });
            index = first == sections.end() ? 0 : static_cast<std::size_t>(first - sections.begin());
        }
        current = index;
        bool any = false;
        for (std::size_t i = 0; i < sections.size(); ++i) {
            auto* entry = sections[i]->entry;
            entry->SetClass("selected", i == index);
            entry->SetAttribute("aria-selected", i == index ? "true" : "false");
            any = any || sections[i]->visible;
        }
        show(jump.menu->GetParentNode(), any);
        if (browsing == &jump) return;
        const bool nested = std::exchange(syncing, true);
        jump.update(any ? std::to_string(index) : std::string(), false, [&](auto add) {
            for (std::size_t i = 0; i < sections.size(); ++i) {
                const auto& section = *sections[i];
                if (!section.visible) continue;
                std::string label;
                if (!section.owner.empty()) label.append(localize(section.owner)).append(" · ");
                add(std::to_string(i), label.append(localize(section.category)));
            }
        });
        syncing = nested;
    }

    void reveal(std::size_t index) {
        auto* target = sections[index]->root;
        const bool nested = std::exchange(syncing, true);
        list->SetScrollTop(list->GetScrollTop() + target->GetAbsoluteTop() - list->GetAbsoluteTop());
        syncing = nested;
        jumped = list->GetScrollTop();
        mark(index);
    }

    void follow_scroll() {
        const float scroll = list->GetScrollTop();
        if (jumped && *jumped == scroll) return;
        jumped.reset();
        const float height = list->GetClientHeight(), edge = list->GetAbsoluteTop() + height / 4;
        const bool end = scroll > 0 && scroll + height >= list->GetScrollHeight() - 1;
        std::optional<std::size_t> last;
        for (std::size_t i = 0; i < sections.size(); ++i) {
            if (!sections[i]->visible) continue;
            if (last && !end && (scroll <= 0 || sections[i]->root->GetAbsoluteTop() > edge)) break;
            last = i;
        }
        if (last && *last != current) mark(*last);
    }

    // Changes

    void perform(std::string_view interaction, const std::function<void()>& change) {
        if (options.perform) options.perform(interaction, change);
        else change();
        // A changed set of rows waits for the next frame, since this can run in an event of one of them.
        if (!visible || !rows_match()) return;
        sync();
        if (!query.empty()) filter();
    }

    void commit(SettingRow& row, const SettingValue& value) {
        if (row.value == value && !row.session) return sync(row);
        perform("settings.change", [&] { store.set(row.item.id, value, scope); });
    }

    // Saves an edited field. Text that does not fit stays in it, with the reason below.
    void finish(SettingRow& row) {
        if (!std::exchange(row.edited, false)) return;
        const auto value = parse_value(row.item, row.field->GetValue());
        set_invalid(row, !value);
        if (value) commit(row, *value);
    }

    void finish_fields() {
        for (const auto& row : rows)
            if (row->field) finish(*row);
    }

    void step(SettingRow& row, int direction) {
        const auto draft = parse_value(row.item, row.field->GetValue());
        const double size = row.item.step > 0 ? row.item.step : 1;
        double next = std::get<double>(draft ? *draft : *row.value) + direction * size;
        if (row.item.range) next = std::clamp(next, row.item.range->minimum, row.item.range->maximum);
        row.edited = false;
        set_invalid(row, false);
        // Reading the text back drops the noise of binary fractions, as in 0.1 + 0.2.
        commit(row, SettingValue(parse_number(number_text(next)).value_or(next)));
    }

    void reset(SettingRow& row) {
        row.edited = row.invalid = false;
        row.value.reset();
        perform("settings.reset", [&] { store.reset(row.item.id, scope); });
        focus_on(row.control);
    }

    // Resets the modified settings among the results, or brings back what that removed.
    void reset_results() {
        if (offers_undo()) {
            const auto removed = std::move(std::exchange(undo, std::nullopt)->values);
            return perform("settings.change", [&] { store.apply(removed, scope); });
        }
        std::vector<SettingsStore::Change> resets, values;
        for (const auto& row : rows) {
            if (!row->visible || !row->modified) continue;
            resets.push_back({row->item.id, {}});
            values.push_back({row->item.id, *store.settings().override_value(scope, row->item.id)});
            row->edited = row->invalid = false;
            row->value.reset();
        }
        perform("settings.reset", [&] {
            store.apply(resets, scope);
            undo = ResetValues{std::move(values), store.revision()};
        });
    }

    void choose(SelectMenu& choice) {
        const int index = choice.menu->GetSelection();
        if (&choice == browsing || index < 0 || index == choice.selected) return;
        const auto value = value_of(choice.menu->GetOption(index));
        if (&choice == &jump) return reveal(static_cast<std::size_t>(std::stoul(value)));
        if (auto* row = row_of(choice.menu)) commit(*row, SettingValue(value));
    }

    void choose_scope(SettingScope next) {
        if (scope == next) return;
        finish_fields();
        scope = next;
        matched.clear();
        undo.reset();
        for (const auto& row : rows) {
            row->invalid = false;
            row->value.reset();
        }
        sync();
        filter();
    }

    std::optional<std::size_t> section_of(const Element* element) const {
        for (std::size_t i = 0; i < sections.size(); ++i)
            if (belongs_to(element, sections[i]->entry)) return i;
        return {};
    }

    void activate(Element* target) {
        if (belongs_to(target, close_button)) return close();
        if (belongs_to(target, clear) || belongs_to(target, clear_search)) {
            search_for({});
            focus_on(search);
            return;
        }
        if (belongs_to(target, filter_button)) return toggle_modified();
        if (belongs_to(target, user_scope)) return choose_scope(SettingScope::User);
        if (belongs_to(target, workspace_scope)) return choose_scope(SettingScope::Workspace);
        if (belongs_to(target, reset_all)) return reset_results();
        if (const auto section = section_of(target)) return reveal(*section);
        auto* row = row_of(target);
        if (!row) return;
        if (belongs_to(target, row->reset)) return reset(*row);
        const bool title = belongs_to(target, row->title);
        // The title belongs to the control, as a label does.
        if (title) focus_on(row->control);
        if (row->item.toggle && (title || belongs_to(target, row->control)))
            commit(*row, SettingValue(std::string(std::get<std::string>(*row->value) == "on" ? "off" : "on")));
    }

    // Keyboard and pointer

    // The Tab order. It stays inside the panel, and the list of sections is a single stop.
    std::vector<Element*> stops() const {
        std::vector<Element*> result;
        const auto add = [&](Element* element) {
            if (element->IsVisible(true) && !element->HasAttribute("disabled")) result.push_back(element);
        };
        // Tab skips from a section to its rows, so what belongs to all of them comes before the sections.
        for (auto* element : {static_cast<Element*>(search), clear, filter_button, user_scope, workspace_scope,
                reset_all, clear_search, static_cast<Element*>(jump.menu)}) add(element);
        if (current < sections.size()) add(sections[current]->entry);
        for (const auto& row : rows) {
            add(row->reset);
            add(row->control);
        }
        add(close_button);
        return result;
    }

    // Goes to the first setting of a section. Its Reset button is before it, where a second press must not land.
    bool enter_section(std::size_t index) {
        const auto first = std::find_if(rows.begin(), rows.end(),
            [&](const auto& row) { return row->section == index && row->visible; });
        if (first == rows.end()) return false;
        reveal(index);
        focus_on((*first)->control);
        entered = index;
        return true;
    }

    void move_focus(const Element* from, bool backward) {
        const auto listed = section_of(from);
        if (!backward && (listed || from == jump.menu) && enter_section(listed.value_or(current))) return;
        if (listed) from = sections[current]->entry;
        const auto all = stops();
        const auto within = [&](const Element* stop) {
            const auto* row = row_of(stop);
            return row && row->section == *entered;
        };
        if (backward && entered) {
            const auto first = std::find_if(all.begin(), all.end(), within);
            if (first != all.end() && *first == from) {
                auto* entry = sections[*std::exchange(entered, std::nullopt)]->entry;
                focus_on(jump.menu->IsVisible(true) ? static_cast<Element*>(jump.menu) : entry);
                return;
            }
        }
        const auto at = static_cast<std::size_t>(std::find(all.begin(), all.end(), from) - all.begin());
        const auto next = backward ? (at == 0 || at == all.size() ? all.size() - 1 : at - 1) :
            at + 1 < all.size() ? at + 1 : 0;
        auto* stop = all[at == all.size() && !backward ? 0 : next];
        if (entered && !within(stop)) entered.reset();
        focus_on(stop);
    }

    bool move_section(const Element* from, int key) {
        const auto section = section_of(from);
        if (!section) return false;
        std::vector<std::size_t> shown;
        for (std::size_t i = 0; i < sections.size(); ++i)
            if (sections[i]->visible) shown.push_back(i);
        const auto at = std::find(shown.begin(), shown.end(), *section);
        if (at == shown.end()) return false;
        auto next = at;
        if (key == Rml::Input::KI_HOME) next = shown.begin();
        else if (key == Rml::Input::KI_END) next = shown.end() - 1;
        else if (key == Rml::Input::KI_UP) next = at == shown.begin() ? at : at - 1;
        else if (key == Rml::Input::KI_DOWN) next = at + 1 == shown.end() ? at : at + 1;
        else return false;
        reveal(*next);
        focus_on(sections[*next]->entry);
        return true;
    }

    SelectMenu* menu_of(const Element* element) const {
        for (auto* choice : menus())
            if (belongs_to(element, choice->menu)) return choice;
        return nullptr;
    }

    // Looks through a list, as the arrow keys do. The setting changes once the user accepts.
    void browse(SelectMenu& choice, int option) {
        if (option < 0) return;
        browsing = &choice;
        choice.menu->ShowSelectBox();
        choice.menu->SetSelection(option);
    }

    void type(std::u32string_view text) override {
        if (auto* choice = menu_of(root()->GetContext()->GetFocusElement())) browse(*choice, choice->find(typed, text));
    }

    void press(Rml::Event& event) {
        auto* target = event.GetTargetElement();
        const int key = event.GetParameter<int>("key_identifier", 0);
        const bool enter = key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER;
        const bool space = key == Rml::Input::KI_SPACE, acts = enter || space;
        if (!space) typed.clear();
        if (key == Rml::Input::KI_ESCAPE) {
            event.StopPropagation();
            if (close_menus()) return;
            if (query.empty()) return close();
            search_for({});
            focus_on(search);
        } else if (key == Rml::Input::KI_TAB) {
            event.StopPropagation();
            close_menus();
            move_focus(target, event.GetParameter<int>("shift_key", 0) > 0);
        } else if (auto* choice = menu_of(target)) {
            // Looking through the list with the arrow keys must not apply each value on the way.
            if (key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN) {
                browsing = choice;
                choice->menu->ShowSelectBox();
            } else if (key == Rml::Input::KI_HOME || key == Rml::Input::KI_END) {
                event.StopPropagation();
                browse(*choice, choice->end(key == Rml::Input::KI_END));
            } else if (space && typed.active()) {
                // The space of a name with several words. Its text event can follow, and then changes nothing.
                event.StopPropagation();
                type(U" ");
            } else if (acts && choice->menu->IsSelectBoxVisible()) {
                event.StopPropagation();
                browsing = nullptr;
                choice->menu->HideSelectBox();
                choose(*choice);
            }
        } else if (key == Rml::Input::KI_PRIOR || key == Rml::Input::KI_NEXT) {
            event.StopPropagation();
            const float page = list->GetClientHeight() - list->GetLineHeight();
            list->SetScrollTop(list->GetScrollTop() + (key == Rml::Input::KI_NEXT ? page : -page));
        } else if (move_section(target, key)) {
            event.StopPropagation();
        } else if (const auto section = enter ? section_of(target) : std::nullopt) {
            event.StopPropagation();
            enter_section(*section);
        } else if (auto* row = row_of(target); row && target == row->field) {
            const bool numeric = std::holds_alternative<double>(row->item.initial);
            const bool up = key == Rml::Input::KI_UP, down = key == Rml::Input::KI_DOWN;
            if (!enter && !(numeric && (up || down))) return;
            event.StopPropagation();
            if (enter) finish(*row);
            else step(*row, up ? 1 : -1);
        } else if (acts && target->GetTagName() == "button") {
            // The default action clicks whatever has the focus at the end of this event, which can be another button.
            event.StopPropagation();
            target->Click();
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        if (!visible || syncing) return;
        auto* target = event.GetTargetElement();
        switch (event.GetId()) {
        case Rml::EventId::Mousedown:
            if (target == shade) {
                event.StopPropagation();
                return close();
            }
            cancel_browsing();
            typed.clear();
            entered.reset();
            double_click = false;
            break;
        case Rml::EventId::Scroll:
            if (browsing && !browsing->menu->IsSelectBoxVisible()) cancel_browsing();
            if (target == list) follow_scroll();
            break;
        case Rml::EventId::Blur:
            if (menu_of(target)) cancel_browsing();
            else if (auto* row = row_of(target); row && target == row->field) finish(*row);
            break;
        case Rml::EventId::Change:
            if (target == search) search_for(search->GetValue());
            else if (auto* choice = menu_of(target)) choose(*choice);
            else if (auto* row = row_of(target); row && target == row->field) {
                row->edited = true;
                if (row->invalid && parse_value(row->item, row->field->GetValue())) set_invalid(*row, false);
            }
            break;
        case Rml::EventId::Dblclick: double_click = belongs_to(target, reset_all); break;
        case Rml::EventId::Click:
            // Reset All turns into Undo, which the second click of a double click must not press.
            if (!std::exchange(double_click, false) || !belongs_to(target, reset_all)) activate(target);
            break;
        case Rml::EventId::Keydown: press(event); break;
        default: break;
        }
    }

    // Opening and frames

    void open() {
        if (!root()) return;
        if (visible) {
            focus_on(search);
            return;
        }
        owner = "settings/" + std::to_string(view_elements::next_overlay_session());
        scope = SettingScope::User;
        offers_scope = false;
        current = 0;
        set_visible(true);
        arrange();
        follow_store();
        search_for({});
        root()->GetOwnerDocument()->UpdateDocument();
        search->Focus(true);
    }

    void close() {
        if (!visible) return;
        finish_fields();
        for (const auto& row : rows) {
            if (!row->invalid) continue;
            row->invalid = false;
            row->value.reset();
        }
        revision.reset();
        set_visible(false);
    }

    void arrange() {
        const float pixel = frame.framebuffer_scale, unit = frame.scale * pixel;
        const float window_width = frame.width * pixel, window_height = frame.height * pixel;
        place({0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, pixel);
        const auto metric = [&](std::string_view name) { return design_metric(*panel, name) * unit; };
        const float list_width = metric("--size-menu-min"), page = metric("--size-quick-pick");
        const float margin = metric(window_width < page ? "--space-3" : "--space-6");
        const float width = std::floor(std::max(0.f, std::min(window_width - 2 * margin, page + list_width)));
        const float height = std::floor(std::max(0.f, std::min(window_height - 2 * margin, page)));
        set_px(panel, "left", std::floor((window_width - width) / 2));
        set_px(panel, "top", std::floor((window_height - height) / 2));
        set_px(panel, "width", width);
        set_px(panel, "height", height);
        panel->SetClass("narrow", width < 2 * list_width + metric("--size-command-center-compact"));
        // Beside the icon, whose size does not follow the density.
        set_px(search, "padding-left", metric("--space-icon") + metric("--size-icon-s") + metric("--space-2"));
    }

    void follow_store() {
        const bool translated = captions.follow_language();
        if (translated) {
            close_menus();
            words.follow_language();
        }
        const auto theme = theme_behind_default();
        const bool default_changed = theme != default_theme, contrast_changed = contrast != frame.contrast.has_value();
        if (default_changed) default_theme = theme;
        contrast = frame.contrast.has_value();
        const bool changed = revision != store.revision();
        if (changed && !rows_match()) return build();
        if (!translated && !default_changed && !contrast_changed && !changed) return;
        sync();
        if (translated || !query.empty()) filter();
    }

    // A closed list cuts a long label off, so its tooltip shows the whole one.
    void explain_elided() {
        root()->GetOwnerDocument()->UpdateDocument();
        for (auto* choice : menus()) {
            auto* menu = choice->menu;
            if (!menu->IsVisible(true)) continue;
            const auto& label = option_label(menu->GetOption(choice->selected));
            // The stylesheet leaves this much room for the arrow.
            const float arrow = design_metric(*menu, "--size-view-header") * frame.scale * frame.framebuffer_scale;
            const float room = menu->GetBox().GetSize(Rml::BoxArea::Border).x - arrow;
            const bool elided = static_cast<float>(Rml::ElementUtilities::GetStringWidth(menu, label)) > room;
            if (elided) menu->SetAttribute("data-help", label);
            else if (menu->HasAttribute("data-help")) menu->RemoveAttribute("data-help");
        }
    }

    void present(const Frame& next) {
        const bool resized = frame.width != next.width || frame.height != next.height || frame.scale != next.scale ||
            frame.framebuffer_scale != next.framebuffer_scale || frame.appearance.text_size != next.appearance.text_size;
        frame = next;
        if (!visible || !root()) return;
        arrange();
        follow_store();
        if (std::exchange(relabeled, false) || resized) {
            explain_elided();
            follow_scroll();
        }
        // Keys go to the panel, whatever a press or a hidden row did to the focus.
        const auto* focus = root()->GetContext()->GetFocusElement();
        if (!belongs_to(focus, root()) || !focus->IsVisible(true)) search->Focus(true);
    }

    // Accessibility

    void describe_accessibility(AccessibilityFrame& tree, float ratio) const override {
        if (tree.modal || !visible || !root() || !root()->IsVisible(true)) return;
        const auto* focus = root()->GetContext()->GetFocusElement();
        const auto clip = element_rect(panel, ratio), viewport = element_rect(list, ratio);
        const auto add = [&](std::string id, const std::string& parent, std::string name, AccessibleRole role,
                Element* element) -> AccessibleControl& {
            const auto box = intersect(element_rect(element, ratio), belongs_to(element, content) ? viewport : clip);
            if (element == focus) tree.focused = id;
            return tree.controls.emplace_back(std::move(id), parent, std::move(name), role, box);
        };
        const auto label = [](const Element* element) { return element->GetAttribute<Rml::String>("aria-label", ""); };
        const auto act = [](AccessibleControl& control) { control.focusable = control.invokable = true; };
        const auto describe_menu = [&](const SelectMenu& choice, const std::string& id, std::string help) {
            auto* menu = choice.menu;
            auto& control = add(id, owner, label(menu), AccessibleRole::List, menu);
            act(control);
            control.help = std::move(help);
            control.expanded = menu->IsSelectBoxVisible();
            if (choice.selected >= 0) control.value = option_label(menu->GetOption(choice.selected));
            if (!menu->IsSelectBoxVisible()) return;
            const int shown = menu->GetSelection();
            for (int i = 0; i < menu->GetNumOptions(); ++i) {
                auto* option = menu->GetOption(i);
                auto& item = tree.controls.emplace_back(id + "/" + value_of(option), id, option_label(option),
                    AccessibleRole::ListItem, element_rect(option, ratio));
                item.selected = i == shown;
                item.enabled = item.invokable = !option->HasAttribute("disabled");
            }
        };

        add(owner, {}, label(panel), AccessibleRole::Dialog, panel);
        auto& field = add(owner + "/search", owner, label(search), AccessibleRole::Edit, search);
        field.focusable = true;
        field.value = query;
        if (!query.empty()) act(add(owner + "/clear", owner, label(clear), AccessibleRole::Button, clear));
        auto& toggle = add(owner + "/modified", owner, label(filter_button), AccessibleRole::Button, filter_button);
        act(toggle);
        toggle.checked = filter_button->IsClassSet("selected");
        if (offers_scope) {
            add(owner + "/scope", owner, label(scopes), AccessibleRole::TabList, scopes);
            for (auto* tab : {user_scope, workspace_scope}) {
                auto& control = add(owner + (tab == user_scope ? "/scope/user" : "/scope/workspace"), owner + "/scope",
                    label(tab), AccessibleRole::Tab, tab);
                act(control);
                control.selected = tab->IsClassSet("selected");
            }
        }
        if (!found_text->GetText().empty())
            add(owner + "/found", owner, found_text->GetText(), AccessibleRole::Status, found).live = true;
        if (reset_all->IsVisible(true))
            act(add(owner + "/reset-all", owner, label(reset_all), AccessibleRole::Button, reset_all));
        if (jump.menu->IsVisible(true)) {
            describe_menu(jump, owner + "/sections", {});
        } else {
            add(owner + "/sections", owner, label(entries), AccessibleRole::List, entries);
            for (std::size_t i = 0; i < sections.size(); ++i) {
                if (!sections[i]->visible) continue;
                auto& control = add(owner + "/sections/" + std::to_string(i), owner + "/sections", label(sections[i]->entry),
                    AccessibleRole::ListItem, sections[i]->entry);
                act(control);
                control.selected = i == current;
            }
        }
        if (clear_search->IsVisible(true))
            act(add(owner + "/clear-search", owner, std::string(localize("Clear Search")), AccessibleRole::Button, clear_search));
        for (const auto& entry : rows) {
            const auto& row = *entry;
            if (!row.visible) continue;
            const auto id = owner + "/" + row.item.id;
            std::string help(localize(row.item.description));
            for (const auto& line : {row.note->GetText(), row.modified ? std::string(localize("Modified")) : std::string(),
                    row.problem->GetText()}) {
                if (line.empty()) continue;
                if (!help.empty()) help += '\n';
                help += line;
            }
            if (row.modified) {
                add(id + "/modified", owner, std::string(localize("Modified")), AccessibleRole::Text, row.marker);
                act(add(id + "/reset", owner, label(row.reset), AccessibleRole::Button, row.reset));
            }
            if (row.choice.menu) {
                describe_menu(row.choice, id, std::move(help));
                continue;
            }
            auto& control = add(id, owner, label(row.control),
                row.item.toggle ? AccessibleRole::CheckBox : AccessibleRole::Edit, row.control);
            control.focusable = true;
            control.help = std::move(help);
            if (row.item.toggle) {
                control.invokable = true;
                control.checked = row.control->IsClassSet("selected");
            } else {
                control.value = row.field->GetValue();
                control.edit_bytes = max_text_bytes;
            }
            if (row.invalid)
                add(id + "/problem", owner, row.problem->GetText(), AccessibleRole::Status, row.problem->GetParentNode()).live = true;
        }
        if (!status_text->GetText().empty())
            add(owner + "/status", owner, status_text->GetText(), AccessibleRole::Status, status).live = true;
        act(add(owner + "/close", owner, label(close_button), AccessibleRole::Button, close_button));
    }

    bool request_button(const AccessibilityRequest& request, Element* element, bool toggle = false) {
        if (!element->IsVisible(true)) return false;
        if (request.action == AccessibleAction::Focus) return focus_on(element);
        if (request.action != AccessibleAction::Invoke && request.action != AccessibleAction::Select &&
                !(toggle && request.action == AccessibleAction::Toggle)) return false;
        activate(element);
        return true;
    }

    // `part` is the value of an option, or null for the control itself.
    bool request_menu(const AccessibilityRequest& request, SelectMenu& choice, const std::string_view* part) {
        auto* menu = choice.menu;
        if (!menu->IsVisible(true) || menu->HasAttribute("disabled")) return false;
        if (part) {
            if (!menu->IsSelectBoxVisible() || (request.action != AccessibleAction::Select &&
                    request.action != AccessibleAction::Invoke)) return false;
            for (int i = 0; i < menu->GetNumOptions(); ++i) {
                if (value_of(menu->GetOption(i)) != *part || menu->GetOption(i)->HasAttribute("disabled")) continue;
                cancel_browsing();
                menu->HideSelectBox();
                menu->SetSelection(i);
                return true;
            }
            return false;
        }
        switch (request.action) {
        case AccessibleAction::Focus: return focus_on(menu);
        case AccessibleAction::Collapse:
            cancel_browsing();
            menu->HideSelectBox();
            return true;
        case AccessibleAction::Expand:
        case AccessibleAction::Invoke:
            if (!focus_on(menu)) return false;
            menu->ShowSelectBox();
            return true;
        default: return false;
        }
    }

    bool request_field(const AccessibilityRequest& request, Field* field) {
        if (!field->IsVisible(true)) return false;
        if (request.action == AccessibleAction::Focus) return focus_on(field);
        if (request.action != AccessibleAction::SetValue) return false;
        if (field == search) {
            search_for(request.value);
            return true;
        }
        auto* row = row_of(field);
        field->SetValue(request.value);
        row->edited = true;
        finish(*row);
        return !row->invalid;
    }

    bool accessibility_request(const AccessibilityRequest& request) override {
        if (!interactive() || request.id.compare(0, owner.size(), owner) || request.id.size() <= owner.size() ||
                request.id[owner.size()] != '/') return false;
        const auto id = std::string_view(request.id).substr(owner.size() + 1);
        if (id == "search") return request_field(request, search);
        if (id == "clear") return request_button(request, clear);
        if (id == "clear-search") return request_button(request, clear_search);
        if (id == "modified") return request_button(request, filter_button, true);
        if (id == "reset-all") return request_button(request, reset_all);
        if (id == "close") return request_button(request, close_button);
        if (id == "scope/user") return request_button(request, user_scope);
        if (id == "scope/workspace") return request_button(request, workspace_scope);
        // Returns the rest of the ID after this control's own, without the slash.
        const auto within = [&](std::string_view name) -> std::optional<std::string_view> {
            if (id.substr(0, name.size()) != name) return {};
            const auto rest = id.substr(name.size());
            if (rest.empty()) return rest;
            return rest.front() == '/' ? std::optional(rest.substr(1)) : std::nullopt;
        };
        if (const auto part = within("sections")) {
            const bool whole = id == "sections";
            if (jump.menu->IsVisible(true)) return request_menu(request, jump, whole ? nullptr : &*part);
            for (std::size_t i = 0; !whole && i < sections.size(); ++i)
                if (*part == std::to_string(i)) return request_button(request, sections[i]->entry);
            return false;
        }
        for (const auto& row : rows) {
            const auto part = within(row->item.id);
            if (!part || !row->visible) continue;
            const bool whole = id.size() == row->item.id.size();
            if (!whole && *part == "reset") return request_button(request, row->reset);
            if (row->choice.menu) return request_menu(request, row->choice, whole ? nullptr : &*part);
            if (!whole) return false;
            return row->field ? request_field(request, row->field) : request_button(request, row->control, true);
        }
        return false;
    }
};

SettingsPane::SettingsPane(Workbench& workbench, SettingsStore& store) : SettingsPane(workbench, store, Options{}) {}

SettingsPane::SettingsPane(Workbench& workbench, SettingsStore& store, Options options)
    : impl_(std::make_unique<Impl>(workbench, store, std::move(options))) {}

SettingsPane::~SettingsPane() { impl_->detach(); }

void SettingsPane::open() { impl_->open(); }
void SettingsPane::close() { impl_->close(); }
bool SettingsPane::is_open() const { return impl_->visible; }
void SettingsPane::present(const Frame& frame) { impl_->present(frame); }
bool SettingsPane::input(const QuickPickInput& input) { return impl_->input(input); }
std::optional<Rect> SettingsPane::caret() const { return impl_->caret(); }

void SettingsPane::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    impl_->describe_accessibility(frame, framebuffer_scale);
}

bool SettingsPane::accessibility_request(const AccessibilityRequest& request) {
    return impl_->accessibility_request(request);
}

}
