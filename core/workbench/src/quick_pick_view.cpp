#include "quick_pick_view.hpp"
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/search_text.hpp>
#include "contrast_stylesheet.hpp"
#include "default_stylesheet.hpp"
#include "icon_markup.hpp"
#include "rml_document.hpp"

#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto context_name = "rmlui-visual-quick-pick";
constexpr char styles[] = R"rcss(
#quick-pick { position: absolute; box-sizing: border-box; overflow: hidden;
    padding: var(--space-3); border: var(--border-width) var(--vscode-widget-border); border-radius: var(--radius-xxl);
    background-color: var(--vscode-quickInput-background); color: var(--vscode-quickInput-foreground);
    font-size: var(--font-body); pointer-events: auto; filter: var(--vscode-shadow-xl); }
#quick-pick.view-menu { padding: var(--space-2) 0; border-radius: var(--radius-xl);
    border-color: var(--vscode-menu-border); background-color: var(--vscode-menu-background);
    color: var(--vscode-menu-foreground); filter: var(--vscode-shadow-lg); }
#quick-pick-search { display: block; width: 100%; height: var(--size-input); box-sizing: border-box;
    margin-bottom: var(--space-2); padding: var(--space-2) var(--space-3);
    border: var(--border-width) var(--vscode-input-border); line-height: var(--line-body);
    border-radius: var(--radius-l); background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground); cursor: text; tab-index: auto; }
#quick-pick-search:focus { border-color: var(--vscode-focusBorder); }
#quick-pick-search:placeholder-shown { color: var(--vscode-input-placeholderForeground); }
#quick-pick.view-menu #quick-pick-search { display: none; }
#quick-pick-controls .picker-controls-row { display: flex; margin-bottom: var(--space-2); }
#quick-pick-controls button, #quick-pick-submit { flex: 1; min-width: 0; box-sizing: border-box;
    padding: var(--space-2) var(--space-3); margin-right: var(--space-2);
    border: var(--border-width) var(--vscode-button-secondaryBorder); border-radius: var(--radius);
    color: var(--vscode-button-secondaryForeground); background-color: var(--vscode-button-secondaryBackground);
    word-break: break-word; cursor: pointer; }
#quick-pick-controls button:hover, #quick-pick-submit:hover {
    background-color: var(--vscode-button-secondaryHoverBackground); }
#quick-pick-controls button.current { border-color: var(--vscode-focusBorder);
    background-color: var(--vscode-toolbar-activeBackground); }
#quick-pick-controls button:focus, #quick-pick-submit:focus { border-color: var(--vscode-focusBorder); }
#quick-pick-submit { display: block; margin-top: var(--space-2); word-break: break-word; }
#quick-pick-submit:disabled { color: var(--vscode-disabledForeground); cursor: default; }
#quick-pick-message { padding: var(--space-2) var(--space-3); word-break: break-word; }
#quick-pick-results { overflow-y: auto; }
#quick-pick-results scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
#quick-pick-results scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); pointer-events: auto; }
#quick-pick-results scrollbarvertical sliderbar:hover {
    background-color: var(--vscode-scrollbarSlider-hoverBackground); }
#quick-pick-results scrollbarvertical sliderbar:active {
    background-color: var(--vscode-scrollbarSlider-activeBackground); }
/* A one-line row is exactly --size-row: one row line plus its top and bottom borders. A state fills the whole row,
   border included, and only an outline takes the border a color of its own. */
#quick-pick .quick-pick-row { position: relative; display: block; box-sizing: border-box; width: 100%;
    padding: 0 var(--space-3); line-height: var(--line-row); border: var(--border-width) transparent;
    border-radius: var(--radius-row); tab-index: none; word-break: break-word; pointer-events: auto; }
#quick-pick.view-menu .quick-pick-row { min-height: var(--size-menu-item); line-height: var(--line-menu-item);
    margin: 0 var(--space-2); width: auto; border-radius: var(--radius-l); white-space: nowrap; }
#quick-pick.view-menu .quick-pick-label { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#quick-pick .menu-check { display: block; flex-shrink: 0; width: var(--size-icon-s); height: var(--size-icon-s);
    margin-right: var(--space-2); }
#quick-pick .menu-separator { display: block; height: var(--size-menu-separator); pointer-events: none; }
#quick-pick .menu-separator-line { display: block; height: var(--border-width); margin: var(--space-menu-separator) 0;
    background-color: var(--vscode-menu-separatorBackground); }
#quick-pick .quick-pick-separator { display: block; box-sizing: border-box; height: var(--size-quick-pick-separator);
    padding: 0 var(--space-3); border-top: var(--border-width) var(--vscode-pickerGroup-border);
    color: var(--vscode-pickerGroup-foreground); font-size: var(--font-caption);
    line-height: var(--line-quick-pick-separator); white-space: nowrap; overflow: hidden; pointer-events: none; }
#quick-pick .quick-pick-row.available { cursor: pointer; }
#quick-pick:not(.view-menu) .quick-pick-row.available:hover { background-color: var(--vscode-list-hoverBackground);
    border-color: var(--vscode-list-hoverBackground); }
#quick-pick .quick-pick-row.selected { background-color: var(--vscode-quickInputList-focusBackground);
    border-color: var(--vscode-quickInputList-focusBackground); color: var(--vscode-quickInputList-focusForeground); }
/* Menus select with the list hover colors, as VS Code's do, and the pointer moves the selection, so one item is filled.
   The selected item has a menu.selectionBorder outline only while the keyboard moves the selection. High-contrast
   themes outline it always. */
#quick-pick.view-menu .quick-pick-row.selected { background-color: var(--vscode-list-hoverBackground);
    border-color: var(--vscode-list-hoverBackground); color: var(--vscode-list-hoverForeground); }
#quick-pick.view-menu.keyboard .quick-pick-row.selected { border-color: var(--vscode-menu-selectionBorder); }
#quick-pick .quick-pick-row.unavailable { color: var(--vscode-disabledForeground); focus: none; }
#quick-pick .quick-pick-caption { display: flex; align-items: center; }
#quick-pick .quick-pick-label { flex: 1; min-width: 0; padding-right: var(--space-3); }
#quick-pick .quick-pick-category { color: var(--vscode-descriptionForeground); }
/* VS Code bolds a match. With one font weight loaded, a one-border shadow in the match color thickens its strokes, so a
   match stays distinct on the selected row, whose highlight color can equal its label color. */
#quick-pick .available .quick-pick-match { color: var(--vscode-list-highlightForeground);
    font-effect: shadow(var(--border-width) 0 var(--vscode-list-highlightForeground)); }
#quick-pick .quick-pick-check { display: block; flex-shrink: 0; width: var(--size-check); height: var(--size-check);
    margin-right: var(--space-3); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); }
#quick-pick .quick-pick-check.checked { background-color: var(--vscode-focusBorder);
    border-color: var(--vscode-focusBorder); }
#quick-pick .quick-pick-shortcut { display: block; flex-shrink: 0; margin-left: auto;
    padding: var(--space-chip-y) var(--space-chip-x); border: var(--border-width) var(--vscode-keybindingLabel-border);
    border-bottom-color: var(--vscode-keybindingLabel-bottomBorder); border-radius: var(--radius-row);
    background-color: var(--vscode-keybindingLabel-background); color: var(--vscode-keybindingLabel-foreground);
    font-size: var(--font-caption); line-height: var(--font-caption); white-space: nowrap; }
#quick-pick .quick-pick-reason, #quick-pick .quick-pick-empty { display: block;
    color: var(--vscode-descriptionForeground); font-size: var(--font-body); }
#quick-pick .quick-pick-reason { line-height: var(--line-detail); }
#quick-pick .quick-pick-empty { padding: var(--space-2) var(--space-3); word-break: break-word; }
/* The selected row's text and marks take its focus foreground, as VS Code's do, so they stay legible on its fill. */
#quick-pick .quick-pick-row.selected .quick-pick-category, #quick-pick .quick-pick-row.selected .quick-pick-reason,
#quick-pick .quick-pick-row.selected .quick-pick-shortcut { color: var(--vscode-quickInputList-focusForeground); }
#quick-pick .quick-pick-row.selected .quick-pick-match { color: var(--vscode-quickInputList-focusHighlightForeground);
    font-effect: shadow(var(--border-width) 0 var(--vscode-quickInputList-focusHighlightForeground)); }
#quick-pick .quick-pick-row.selected .quick-pick-check { border-color: var(--vscode-quickInputList-focusForeground); }
#quick-pick .quick-pick-row.selected .quick-pick-check.checked {
    background-color: var(--vscode-quickInputList-focusForeground); }
#quick-pick.view-menu .quick-pick-row.selected .quick-pick-category,
#quick-pick.view-menu .quick-pick-row.selected .quick-pick-reason,
#quick-pick.view-menu .quick-pick-row.selected .quick-pick-shortcut { color: var(--vscode-list-hoverForeground); }
body.contrast #quick-pick-controls button.current, body.contrast #quick-pick-controls button:hover,
body.contrast #quick-pick-submit:hover { border-color: var(--vscode-contrastActiveBorder); }
body.contrast #quick-pick-controls button:focus, body.contrast #quick-pick-submit:focus { border-width: var(--border-indicator); }
)rcss";

// The theme sheet goes first, so the host stylesheet can redefine any of its variables.
std::string head(std::string_view stylesheet, std::string_view theme_sheet) {
    return "<rml><head><style>" + std::string(theme_sheet) + icon_stylesheet + styles + std::string(stylesheet) +
        contrast_stylesheet + "</style></head>";
}

std::string markup(std::string_view family, std::string_view stylesheet, std::string_view theme_sheet) {
    return head(stylesheet, theme_sheet) + "<body style=\"font-family: " + escaped(family) + "\">"
        "<div id=\"quick-pick\" role=\"dialog\" aria-modal=\"true\">"
        "<div id=\"quick-pick-controls\" />"
        "<div id=\"quick-pick-message\" role=\"status\" />"
        "<input id=\"quick-pick-search\" type=\"text\" maxlength=\"383\" role=\"combobox\""
        " aria-expanded=\"true\" aria-controls=\"quick-pick-results\" />"
        "<div id=\"quick-pick-results\" role=\"listbox\" />"
        "<button id=\"quick-pick-submit\" />"
        "</div></body></rml>";
}

bool contains(const Rect& box, float x, float y) {
    return x >= box.x && x < box.x + box.width && y >= box.y && y < box.y + box.height;
}

Rml::Input::KeyIdentifier editing_key(QuickPickKey key) {
    using Rml::Input::KeyIdentifier;
    constexpr std::array<KeyIdentifier,14> map = {
        Rml::Input::KI_UNKNOWN, Rml::Input::KI_UNKNOWN, Rml::Input::KI_UNKNOWN, Rml::Input::KI_UNKNOWN,
        Rml::Input::KI_LEFT, Rml::Input::KI_RIGHT, Rml::Input::KI_HOME, Rml::Input::KI_END,
        Rml::Input::KI_BACK, Rml::Input::KI_DELETE, Rml::Input::KI_A, Rml::Input::KI_C, Rml::Input::KI_V, Rml::Input::KI_X
    };
    const auto index = static_cast<std::size_t>(key);
    return index < map.size() ? map[index] : Rml::Input::KI_UNKNOWN;
}

}

QuickPickView::Item::Item(const CommandContribution& item)
    : id(item.id), title(item.title), category(item.category), shortcut(item.shortcut),
      keywords(item.keywords), reason(item.disabled_reason), detail(item.detail), enabled(item.enabled),
      priority(item.priority), checked(item.checked) {}

bool QuickPickView::Item::matches(const CommandContribution& item) const {
    return id == item.id && title == item.title && category == item.category && shortcut == item.shortcut &&
        keywords == item.keywords && reason == item.disabled_reason && detail == item.detail &&
        enabled == item.enabled && priority == item.priority && checked == item.checked;
}

CommandContribution QuickPickView::Item::view() const {
    return {id, title, category, shortcut, enabled, keywords, reason, detail, priority, checked};
}

std::string QuickPickView::Item::description() const {
    if (reason.empty()) return detail;
    return detail.empty() ? reason : reason + " · " + detail;
}

QuickPickView::QuickPickView(std::string_view family, std::string_view stylesheet, std::string_view theme_sheet,
        ColorThemeType theme_type)
    : context_(Rml::CreateContext(context_name, {1, 1})), stylesheet_(stylesheet), theme_sheet_(theme_sheet),
      theme_type_(theme_type) {
    if (!context_) throw std::runtime_error("Cannot create the Quick Pick context");
    try {
        document_ = context_->LoadDocumentFromMemory(markup(family, stylesheet, theme_sheet),
            "rmlui_visual/quick_pick.rml");
        if (!document_) throw std::runtime_error("Cannot load the Quick Pick document");
        apply_theme_type(*document_, theme_type);
        surface_ = document_->GetElementById("quick-pick");
        search_ = rmlui_dynamic_cast<Rml::ElementFormControlInput*>(document_->GetElementById("quick-pick-search"));
        list_ = document_->GetElementById("quick-pick-results");
        controls_ = document_->GetElementById("quick-pick-controls");
        message_ = document_->GetElementById("quick-pick-message");
        submit_ = document_->GetElementById("quick-pick-submit");
        if (!surface_ || !search_ || !list_ || !controls_ || !message_ || !submit_)
            throw std::runtime_error("Quick Pick document is missing its controls");
        list_->AddEventListener("click", this);
        controls_->AddEventListener("click", this);
        submit_->AddEventListener("click", this);
    } catch (...) {
        Rml::RemoveContext(context_name);
        throw;
    }
}

QuickPickView::~QuickPickView() { Rml::RemoveContext(context_name); }

void QuickPickView::open(QuickPickPrompt prompt, std::uint64_t session, bool keyboard) {
    accessibility_id_ = "picker/" + std::to_string(session);
    commands_.clear();
    items_.clear();
    model_ = {};
    update(prompt, {}, std::string_view{});
    query_.clear();
    result_.reset();
    pointer_.reset();
    if (surface_) surface_->SetClass("keyboard", keyboard && menu());
    dirty_ = true;
    open_ = true;
    document_->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
}

void QuickPickView::update(QuickPickPrompt prompt, const QuickPickHeader& header, std::optional<std::string_view> query) {
    const bool was_multiple = multiple();
    dirty_ |= presentation_ != prompt.presentation || empty_ != prompt.empty || selection_action_ != prompt.accept_selection;
    empty_ = prompt.empty;
    presentation_ = prompt.presentation;
    selection_action_ = prompt.accept_selection;
    if (was_multiple != multiple() || (query && !multiple())) {
        model_ = {};
        rows_.clear();
        separators_.clear();
        list_->SetInnerRML("");
        dirty_ = true;
    }
    surface_->SetClass("view-menu", menu());
    surface_->SetAttribute("role", menu() ? "menu" : "dialog");
    list_->SetAttribute("role", menu() ? "group" : "listbox");
    if (multiple()) {
        submit_->RemoveProperty("display");
        list_->SetAttribute("aria-multiselectable", "true");
    } else {
        submit_->SetProperty("display", "none");
        list_->RemoveAttribute("aria-multiselectable");
    }
    search_->SetAttribute("placeholder", std::string(prompt.placeholder));
    search_->SetAttribute("aria-label", std::string(prompt.placeholder));
    surface_->SetAttribute("aria-label", std::string(prompt.placeholder));
    if (header_.controls != header.controls) {
        std::string focus;
        const auto previous = std::find(buttons_.begin(), buttons_.end(), context_->GetFocusElement());
        if (previous != buttons_.end()) focus = header_.controls[previous - buttons_.begin()].id;
        std::string content;
        std::optional<unsigned> row;
        for (std::size_t index = 0; index < header.controls.size(); ++index) {
            const auto& button = header.controls[index];
            if (row != button.row) {
                if (row) content += "</div>";
                row = button.row;
                content += "<div class=\"picker-controls-row\">";
            }
            content += "<button control=\"" + std::to_string(index) + "\"";
            if (button.selected) content += " class=\"current\" aria-pressed=\"true\"";
            content += ">" + escaped(button.label) + "</button>";
        }
        if (row) content += "</div>";
        controls_->SetInnerRML(content);
        buttons_.clear();
        for (int j = 0; j < controls_->GetNumChildren(); ++j) {
            const auto* group = controls_->GetChild(j);
            for (int k = 0; k < group->GetNumChildren(); ++k) buttons_.push_back(group->GetChild(k));
        }
        for (std::size_t i = 0; i < buttons_.size(); ++i)
            if (header.controls[i].id == focus && !query) buttons_[i]->Focus(true);
    }
    if (header_.message != header.message) message_->SetInnerRML(escaped(header.message));
    header_ = header;
    if (header_.controls.empty()) controls_->SetProperty("display", "none");
    else controls_->RemoveProperty("display");
    if (header_.message.empty()) message_->SetProperty("display", "none");
    else message_->RemoveProperty("display");
    if (search_visible()) search_->RemoveProperty("display");
    else {
        if (context_->GetFocusElement() == search_) search_->Blur();
        search_->SetProperty("display", "none");
    }
    if (query) {
        search_->SetValue(std::string(*query));
        dirty_ = true;
        if (auto* focused = context_->GetFocusElement(); focused && focused != search_) focused->Blur();
    }
}

void QuickPickView::close() {
    if (!open_) return;
    if (auto* focused = context_->GetFocusElement()) focused->Blur();
    document_->Hide();
    open_ = false;
    result_.reset();
}

bool QuickPickView::set_items(const std::vector<CommandContribution>& items) {
    if (items.size() == items_.size() && std::equal(items_.begin(), items_.end(), items.begin(),
            [](const Item& current, const CommandContribution& next) { return current.matches(next); })) return false;
    commands_.clear();
    items_.clear();
    items_.reserve(items.size());
    commands_.reserve(items.size());
    for (const auto& item : items) if (!item.id.empty()) items_.emplace_back(item);
    for (const auto& item : items_) commands_.push_back(item.view());
    return true;
}

bool QuickPickView::refresh() {
    const auto query = search_->GetValue();
    if (!dirty_ && query == query_) return false;
    dirty_ = false;
    query_ = query;
    model_.update(query_, commands_, presentation_);
    const auto folded_query = fold_search_text(query_);
    const auto terms = search_words(folded_query);
    std::string contents;
    std::string_view prev_category;
    // A separator is a list child of its own, so rows record where their element sits.
    std::vector<std::pair<int, int>> positions;
    int children = 0;
    for (const auto index : model_.results()) {
        const auto& item = items_[index];
        const bool category_start = !item.category.empty() && !prev_category.empty() && item.category != prev_category;
        prev_category = item.category;
        int separator = -1;
        if (category_start) {
            separator = children++;
            contents += menu() ? "<div class=\"menu-separator\" role=\"separator\"><div class=\"menu-separator-line\" /></div>"
                               : "<div class=\"quick-pick-separator\" role=\"separator\">" + escaped(item.category) + "</div>";
        }
        positions.emplace_back(separator, children++);
        contents += menu() ? "<div role=\"menuitem\" class=\"quick-pick-row " : "<div role=\"option\" class=\"quick-pick-row ";
        contents += item.enabled ? "available" : "unavailable";
        contents += item.enabled ? "\">" : "\" aria-disabled=\"true\">";
        contents += "<div class=\"quick-pick-caption\">";
        if (multiple()) contents += "<span class=\"quick-pick-check\" />";
        if (menu()) contents += std::string("<span class=\"menu-check\">") + (item.checked ? label_markup("$(check)") : "") + "</span>";
        contents += "<span class=\"quick-pick-label\">";
        // A menu's categories only group its rows: a change of category draws a separator.
        if (!item.category.empty() && !menu())
            contents += "<span class=\"quick-pick-category\">" + escaped(item.category) + " · </span>";
        const std::string_view title = item.title;
        const auto escaped_inline = [](std::string_view fragment, bool after_tag, bool before_tag) {
            std::string out;
            out.reserve(fragment.size());
            const bool only_spaces = std::all_of(fragment.begin(), fragment.end(), [](char ch) { return ch == ' '; });
            for (std::size_t idx = 0; idx < fragment.size(); ++idx) {
                const char c = fragment[idx];
                const bool nbsp = c == ' ' && ((after_tag && idx == 0) || (before_tag && idx + 1 == fragment.size()) || only_spaces);
                if (nbsp) { out += "&#160;"; continue; }
                switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += "&quot;"; break;
                default: out += c;
                }
            }
            return out;
        };
        // A title with icon tokens shows without match highlighting, so a match never splits a token.
        const bool has_icons = title.find("$(") != std::string_view::npos;
        const auto matches = has_icons ? std::vector<std::pair<std::size_t, std::size_t>>{}
            : search_match_ranges(title, terms, presentation_ == QuickPickPresentation::Search);
        std::size_t offset = 0;
        for (const auto& [first, last] : matches) {
            contents += escaped_inline(title.substr(offset, first - offset), offset > 0, true);
            contents += "<span class=\"quick-pick-match\">" + escaped(title.substr(first, last - first)) + "</span>";
            offset = last;
        }
        contents += (has_icons ? label_markup(title) : escaped_inline(title.substr(offset), !matches.empty(), false)) + "</span>";
        if (!item.shortcut.empty())
            contents += "<span class=\"quick-pick-shortcut\">" + escaped(item.shortcut) + "</span>";
        contents += "</div>";
        const auto description = item.description();
        if (!description.empty()) contents += "<div class=\"quick-pick-reason\">" + escaped(description) + "</div>";
        contents += "</div>";
    }
    if (contents.empty()) contents = "<div class=\"quick-pick-empty\" role=\"status\">" + escaped(empty_) + "</div>";
    list_->SetInnerRML(contents);
    rows_.clear();
    separators_.clear();
    for (const auto index : model_.results()) {
        const auto [separator, child] = positions[rows_.size()];
        separators_.push_back(separator < 0 ? nullptr : list_->GetChild(separator));
        auto* row = list_->GetChild(child);
        row->SetId("quick-pick-row-" + std::to_string(index));
        row->SetAttribute("pick-index", static_cast<int>(index));
        rows_.push_back(row);
    }
    update_submit();
    return true;
}

void QuickPickView::highlight() {
    Rml::Element* selected = nullptr;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const bool choose = model_.selected() == model_.results()[i];
        rows_[i]->SetClass("selected", choose);
        if (multiple()) {
            const bool checked = model_.is_checked(items_[model_.results()[i]].id);
            rows_[i]->SetAttribute("aria-selected", checked ? "true" : "false");
            rows_[i]->GetChild(0)->GetChild(0)->SetClass("checked", checked);
        } else rows_[i]->SetAttribute("aria-selected", choose ? "true" : "false");
        if (choose) selected = rows_[i];
    }
    search_->SetAttribute("aria-activedescendant", selected ? selected->GetId() : Rml::String{});
    context_->Update();
    if (selected) selected->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
}

void QuickPickView::update_submit() {
    if (!multiple()) return;
    const auto caption = selection_action_ + " (" + std::to_string(model_.checked().size()) + ")";
    if (submit_caption_ != caption) {
        submit_caption_ = caption;
        submit_->SetInnerRML(escaped(submit_caption_));
    }
    if (model_.checked().empty()) submit_->SetAttribute("disabled", "disabled");
    else submit_->RemoveAttribute("disabled");
}

void QuickPickView::accept_selection() {
    if (multiple() && !model_.checked().empty()) result_ = QuickPickResult{{}, model_.checked()};
}

void QuickPickView::activate(std::size_t index) {
    if (multiple()) {
        if (model_.toggle(index, commands_)) {
            update_submit();
            highlight();
        }
    } else if (index < items_.size() && items_[index].enabled) result_ = QuickPickResult{items_[index].id};
}

void QuickPickView::ProcessEvent(Rml::Event& event) {
    if (event.GetCurrentElement() == submit_) {
        accept_selection();
        return;
    }
    for (auto* target = event.GetTargetElement(); target && target != event.GetCurrentElement(); target = target->GetParentNode()) {
        const auto control = target->GetAttribute("control", -1);
        if (control >= 0 && static_cast<std::size_t>(control) < header_.controls.size()) {
            result_ = QuickPickResult{header_.controls[control].id};
            return;
        }
        const auto index = target->GetAttribute("pick-index", -1);
        if (index >= 0) {
            activate(static_cast<std::size_t>(index));
            return;
        }
    }
}

Rect QuickPickView::present(const Frame& frame, std::string_view theme_sheet, ColorThemeType theme_type,
        const std::vector<CommandContribution>& items, const Rect& limits, std::optional<Rect> anchor, bool menu_bar) {
    if (!open_) return {};
    if (!(limits.width > 0 && limits.height > 0) || !std::isfinite(limits.x) || !std::isfinite(limits.y) ||
        !std::isfinite(limits.width) || !std::isfinite(limits.height))
        throw std::invalid_argument("Invalid Quick Pick placement");
    if (anchor && (!(anchor->width > 0 && anchor->height > 0) || !std::isfinite(anchor->x + anchor->width) ||
            !std::isfinite(anchor->y + anchor->height)))
        throw std::invalid_argument("Invalid view menu anchor");
    ratio_ = frame.framebuffer_scale;
    context_->SetDimensions({std::max(1, static_cast<int>(frame.width * ratio_)),
        std::max(1, static_cast<int>(frame.height * ratio_))});
    if (context_->GetDensityIndependentPixelRatio() != frame.scale * ratio_) {
        context_->SetDensityIndependentPixelRatio(frame.scale * ratio_);
        refresh_design_metrics(*document_);
    }
    if (theme_sheet != theme_sheet_ || theme_type != theme_type_) {
        replace_style_sheets(*document_, head(stylesheet_, theme_sheet));
        theme_sheet_ = theme_sheet;
        theme_type_ = theme_type;
        apply_theme_type(*document_, theme_type);
    }
    if (contrast_ != frame.contrast) {
        apply_contrast(*document_, frame.contrast);
        contrast_ = frame.contrast;
    }
    dirty_ |= set_items(items);
    const bool changed = refresh();
    Rect area = limits;
    float below = 0, above = 0, bottom_start = 0, top_end = 0;
    if (anchor) {
        context_->Update();
        const auto metric = [&](const char* name) { return design_metric(*document_, name) * frame.scale; };
        // A row's text sits inside the popup padding, its own padding and the borders around both.
        const auto chrome = [](Rml::Element* element) {
            const auto& box = element->GetBox();
            return box.GetSize(Rml::BoxArea::Border).x - box.GetSize(Rml::BoxArea::Content).x;
        };
        // Menu rows keep side margins outside their border box.
        const float row_chrome = rows_.empty() ? 0.f :
            rows_.front()->GetBox().GetSize(Rml::BoxArea::Margin).x - rows_.front()->GetBox().GetSize(Rml::BoxArea::Content).x;
        // The check slot's margin box, so a host override of its size or margin stays right.
        float slot = 0;
        if (!rows_.empty()) {
            Rml::ElementList slots;
            rows_.front()->GetElementsByClassName(slots, "menu-check");
            if (!slots.empty()) slot = slots.front()->GetBox().GetSize(Rml::BoxArea::Margin).x;
        }
        float width = metric("--size-menu-min");
        for (const auto& item : items_) {
            const auto& label = item.title;
            float ink = Rml::ElementUtilities::GetStringWidth(surface_, label) / ratio_;
            if (!item.shortcut.empty())
                ink += Rml::ElementUtilities::GetStringWidth(surface_, item.shortcut) / ratio_ + metric("--space-4");
            width = std::max(width, ink + (chrome(surface_) + row_chrome + slot) / ratio_);
        }
        area.width = std::min({width, limits.width, metric("--size-popup-max")});
        // A menu bar menu opens at its title's left edge and meets its bottom, as VS Code's do. Other menus end at
        // their anchor's right edge, a small gap below it.
        const float start = menu_bar ? anchor->x : anchor->x + anchor->width - area.width;
        area.x = std::clamp(start, limits.x, limits.x + limits.width - area.width);
        const auto gap = menu_bar ? 0.f : metric("--space-2");
        bottom_start = std::clamp(anchor->y + anchor->height + gap, limits.y, limits.y + limits.height);
        top_end = std::clamp(anchor->y - gap, limits.y, limits.y + limits.height);
        below = limits.y + limits.height - bottom_start;
        above = top_end - limits.y;
        area.height = std::max(1.f, std::max(below, above));
    } else {
        // The limits are the room the host allows. The palette takes its token width, at most 62% of the window.
        const auto metric = [&](const char* name) { return design_metric(*document_, name) * frame.scale; };
        const float width = std::min({limits.width, metric("--size-quick-pick"), .62f * static_cast<float>(frame.width)});
        area.x = limits.x + (limits.width - width) * .5f;
        area.width = width;
    }
    place(surface_, {area.x, area.y, area.width, 0}, ratio_);
    set_px(surface_, "max-height", area.height * ratio_);
    context_->Update();
    const auto& box = surface_->GetBox();
    const auto reserve = [](Rml::Element* element) {
        return element->IsVisible() ? element->GetBox().GetSize(Rml::BoxArea::Margin).y : 0.f;
    };
    const auto reserved = box.GetSize(Rml::BoxArea::Border).y - box.GetSize(Rml::BoxArea::Content).y +
        reserve(search_) + reserve(controls_) + reserve(message_) + reserve(submit_);
    if (set_px(list_, "max-height", std::max(1.f, area.height * ratio_ - reserved))) context_->Update();
    if (anchor) {
        const auto height = element_rect(surface_, ratio_).height;
        const auto y = below >= height || above < below ? bottom_start : top_end - height;
        if (set_px(surface_, "top", std::clamp(y, limits.y, std::max(limits.y, limits.y + limits.height - height)) * ratio_))
            context_->Update();
    }
    const bool refocus = search_visible() &&
            std::find(buttons_.begin(), buttons_.end(), context_->GetFocusElement()) == buttons_.end() &&
            context_->GetFocusElement() != search_ &&
            !(multiple() && !model_.checked().empty() && context_->GetFocusElement() == submit_);
    if (refocus) search_->Focus(true);
    // An update after the focus change requests the caret's blink, so next_update_delay() sees it this frame.
    if (changed) highlight();
    else if (refocus) context_->Update();
    return element_rect(surface_, ratio_);
}

void QuickPickView::input(const QuickPickInput& input) {
    if (!open_ || result_) return;
    const auto& p = input.pointer;
    const int mods = (p.ctrl ? Rml::Input::KM_CTRL : 0) | (p.shift ? Rml::Input::KM_SHIFT : 0) |
        (input.alt ? Rml::Input::KM_ALT : 0);
    // A navigation key shows keyboard selection; a moved pointer or a click hides it again, as :focus-visible does.
    // The first input after opening only seeds the pointer, so a pointer resting where the surface opens is no move.
    const bool moved = pointer_ && (pointer_->first != p.x || pointer_->second != p.y);
    if (p.down || moved) surface_->SetClass("keyboard", false);
    pointer_ = std::pair{p.x, p.y};
    for (const auto key : input.keys)
        if (key == QuickPickKey::Up || key == QuickPickKey::Down || key == QuickPickKey::Home ||
                key == QuickPickKey::End) surface_->SetClass("keyboard", true);
    const bool inside = contains(element_rect(surface_, ratio_), p.x, p.y);
    context_->ProcessMouseMove(inside ? static_cast<int>(p.x * ratio_) : -10000,
        inside ? static_cast<int>(p.y * ratio_) : -10000, mods);
    // The pointer moves a menu's selection to the item it enters, as VS Code's menus focus the hovered item.
    bool hovered = false;
    if (menu() && inside && moved) {
        for (auto* target = context_->GetHoverElement(); target && target != list_; target = target->GetParentNode()) {
            const auto index = target->GetAttribute("pick-index", -1);
            if (index < 0) continue;
            hovered = model_.selected() != static_cast<std::size_t>(index) &&
                model_.select(static_cast<std::size_t>(index), commands_);
            break;
        }
    }
    if (p.down) {
        if (!inside) {
            if (header_.controls.empty()) result_ = QuickPickResult{};
            return;
        }
        context_->ProcessMouseButtonDown(0, mods);
    }
    if (p.up) context_->ProcessMouseButtonUp(0, mods);
    if (inside && p.wheel != 0) context_->ProcessMouseWheel(-p.wheel, mods);
    if (result_) return;
    if (search_visible() && !input.text.empty()) {
        if (context_->GetFocusElement() != search_) search_->Focus(true);
        const bool toggle = multiple() && p.ctrl &&
            std::find(input.keys.begin(), input.keys.end(), QuickPickKey::ToggleSelection) != input.keys.end();
        for (const char32_t character : input.text)
            if (character >= U' ' && character != U'\x7f' && !(toggle && character == U' '))
                context_->ProcessTextInput(static_cast<Rml::Character>(character));
    }
    bool repaint = (search_visible() && refresh()) || hovered;
    for (const auto key : input.keys) {
        if (key == QuickPickKey::Dismiss) {result_ = QuickPickResult{}; break;}
        const auto focus = std::find(buttons_.begin(), buttons_.end(), context_->GetFocusElement());
        if (key == QuickPickKey::Tab && multiple()) {
            auto stops = buttons_;
            if (search_visible()) stops.push_back(search_);
            if (!model_.checked().empty()) stops.push_back(submit_);
            if (!stops.empty()) {
                const auto at = std::find(stops.begin(), stops.end(), context_->GetFocusElement());
                const auto index = at == stops.end() ? (p.shift ? stops.size() - 1 : 0) :
                    (static_cast<std::size_t>(at - stops.begin()) + (p.shift ? stops.size() - 1 : 1)) % stops.size();
                stops[index]->Focus(true);
            }
            continue;
        }
        if (key == QuickPickKey::Tab && !buttons_.empty()) {
            const auto current = static_cast<std::size_t>(focus - buttons_.begin());
            const auto count = buttons_.size() + 1;
            const auto next = (current + (p.shift ? count - 1 : 1)) % count;
            if (next < buttons_.size()) buttons_[next]->Focus(true);
            else if (search_visible()) search_->Focus(true);
            else if (focus != buttons_.end()) (*focus)->Blur();
            continue;
        }
        if (key == QuickPickKey::Accept) {
            if (focus != buttons_.end()) result_ = QuickPickResult{header_.controls[focus - buttons_.begin()].id};
            else if (multiple()) accept_selection();
            else if (const auto index = model_.selected()) activate(*index);
            break;
        }
        if (key == QuickPickKey::ToggleSelection) {
            if (multiple()) if (const auto index = model_.selected()) activate(*index);
            continue;
        }
        if (key == QuickPickKey::Up || key == QuickPickKey::Down) {
            if (focus != buttons_.end()) (*focus)->Blur();
            if (search_visible()) search_->Focus(true);
            model_.move(key == QuickPickKey::Down ? 1 : -1, commands_);
            repaint = true;
        } else if (menu()) {
            if (key != QuickPickKey::Home && key != QuickPickKey::End) continue;
            const auto& results = model_.results();
            for (std::size_t i = 0; i < results.size(); ++i) {
                const auto index = results[key == QuickPickKey::Home ? i : results.size() - i - 1];
                if (model_.select(index, commands_)) { repaint = true; break; }
            }
        } else if (search_visible() && context_->GetFocusElement() == search_) {
            const auto code = editing_key(key);
            context_->ProcessKeyDown(code, mods);
            context_->ProcessKeyUp(code, mods);
            repaint |= refresh();
        }
    }
    if (repaint) highlight();
    else context_->Update();
}

std::optional<QuickPickResult> QuickPickView::take_result() { return std::exchange(result_, {}); }

Rect QuickPickView::bounds(std::string_view id, QuickPickPart part) const {
    if (!open_) return {};
    if (part == QuickPickPart::AcceptSelection) return multiple() ? element_rect(submit_, ratio_) : Rect{};
    if (id.empty()) return search_visible() ? element_rect(search_, ratio_) : Rect{};
    for (std::size_t i = 0; i < header_.controls.size(); ++i)
        if (id == header_.controls[i].id) return element_rect(buttons_[i], ratio_);
    if (id == ":message" && !header_.message.empty()) return element_rect(message_, ratio_);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (items_[model_.results()[i]].id != id) continue;
        auto* element = rows_[i];
        if (part == QuickPickPart::Separator) {
            if (!separators_[i]) return {};
            element = separators_[i];
        }
        if (part == QuickPickPart::Reason) element = element->GetChild(1);
        if (part == QuickPickPart::Shortcut) {
            element = element->GetChild(0)->GetLastChild();
            if (!element || !element->IsClassSet("quick-pick-shortcut")) return {};
        }
        return intersect(element_rect(element, ratio_), element_rect(list_, ratio_));
    }
    return {};
}

void QuickPickView::update_context() {
    if (open_) context_->Update();
}

void QuickPickView::render() {
    if (open_) context_->Render();
}

void QuickPickView::describe_accessibility(AccessibilityFrame& frame) const {
    if (!open_) return;
    const auto label = search_->GetAttribute<Rml::String>("aria-label", "");
    const auto edit = accessibility_id_ + "/input";
    const auto list = accessibility_id_ + "/results";
    frame.controls.emplace_back(accessibility_id_, "", label, menu() ? AccessibleRole::Menu : AccessibleRole::Dialog,
        element_rect(surface_, ratio_));
    const auto clip = element_rect(list_, ratio_);
    const auto& parent = menu() ? accessibility_id_ : list;
    if (!menu()) {
        for (std::size_t i = 0; i < header_.controls.size(); ++i) {
            const auto& item = header_.controls[i];
            auto& control = frame.controls.emplace_back(accessibility_id_ + "/control/" + item.id,
                accessibility_id_, item.label, AccessibleRole::Button, element_rect(buttons_[i], ratio_));
            control.focusable = control.invokable = true;
            control.selected = item.selected;
            if (context_->GetFocusElement() == buttons_[i]) frame.focused = control.id;
        }
        if (!header_.message.empty()) frame.controls.emplace_back(accessibility_id_ + "/message", accessibility_id_,
            header_.message, AccessibleRole::Text, element_rect(message_, ratio_)).live = true;
        if (search_visible()) {
            auto& input = frame.controls.emplace_back(edit, accessibility_id_, label, AccessibleRole::Edit, element_rect(search_, ratio_));
            input.value = query_;
            input.focusable = true;
            if (frame.focused.empty()) frame.focused = edit;
        }
        frame.controls.emplace_back(list, accessibility_id_, "", AccessibleRole::List, clip).multiple = multiple();
        if (multiple()) {
            auto& submit = frame.controls.emplace_back(accessibility_id_ + "/accept", accessibility_id_,
                submit_caption_, AccessibleRole::Button, element_rect(submit_, ratio_));
            submit.enabled = !model_.checked().empty();
            submit.focusable = submit.invokable = submit.enabled;
            if (submit.enabled && context_->GetFocusElement() == submit_) frame.focused = submit.id;
        }
    }
    if (rows_.empty()) {
        frame.controls.emplace_back(list + "/empty", parent, empty_, AccessibleRole::Text, clip).live = true;
        return;
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto index = model_.results()[i];
        const auto& item = items_[index];
        auto& row = frame.controls.emplace_back(list + "/" + item.id, parent,
            item.category.empty() || menu() ? strip_icons(item.title) : item.category + " · " + strip_icons(item.title),
            menu() ? AccessibleRole::MenuItem : multiple() ? AccessibleRole::CheckBox : AccessibleRole::ListItem,
            intersect(element_rect(rows_[i], ratio_), clip));
        row.enabled = item.enabled;
        row.invokable = !multiple();
        if (multiple()) row.checked = model_.is_checked(item.id);
        if (menu() || !search_visible()) {
            row.focusable = item.enabled;
            if (frame.focused.empty() && model_.selected() == index) frame.focused = row.id;
        } else if (!multiple()) row.selected = model_.selected() == index;
        row.help = item.description();
        if (row.help.empty()) row.help = item.shortcut;
    }
}

void QuickPickView::accessibility_request(const AccessibilityRequest& request) {
    if (!open_ || result_) return;
    if (multiple() && request.id == accessibility_id_ + "/accept") {
        if (!model_.checked().empty() && request.action == AccessibleAction::Focus) submit_->Focus(true);
        if (request.action == AccessibleAction::Invoke) accept_selection();
        return;
    }
    if (search_visible() && request.id == accessibility_id_ + "/input") {
        if (request.action == AccessibleAction::Focus) search_->Focus(true);
        if (request.action == AccessibleAction::SetValue) {
            search_->SetValue(request.value);
            if (refresh()) highlight();
        }
        return;
    }
    const auto controls = accessibility_id_ + "/control/";
    if (request.id.compare(0, controls.size(), controls) == 0) {
        for (std::size_t i = 0; i < header_.controls.size(); ++i) {
            if (std::string_view(request.id).substr(controls.size()) != header_.controls[i].id) continue;
            if (request.action == AccessibleAction::Focus) buttons_[i]->Focus(true);
            if (request.action == AccessibleAction::Invoke) result_ = QuickPickResult{header_.controls[i].id};
            return;
        }
    }
    const auto prefix = accessibility_id_ + "/results/";
    const std::string_view id = request.id;
    if (id.substr(0, prefix.size()) != prefix) return;
    for (const auto index : model_.results()) {
        if (id.substr(prefix.size()) != items_[index].id) continue;
        if (request.action == (multiple() ? AccessibleAction::Toggle : AccessibleAction::Invoke)) activate(index);
        const auto choose = menu() || !search_visible() ? AccessibleAction::Focus : AccessibleAction::Select;
        if (request.action == choose && model_.select(index, commands_)) {
            if (auto* focused = context_->GetFocusElement(); focused && focused != search_) focused->Blur();
            highlight();
        }
        return;
    }
}

}
