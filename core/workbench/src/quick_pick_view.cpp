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
#include <RmlUi/Core/StringUtilities.h>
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
#quick-pick.short { overflow-y: auto; }
#quick-pick.view-menu { padding: var(--space-2) 0; border-radius: var(--radius-xl);
    border-color: transparent; background-color: transparent;
    decorator: rv-rounded-box(var(--vscode-menu-background) var(--vscode-menu-border) transparent) border-box;
    color: var(--vscode-menu-foreground); filter: var(--vscode-shadow-lg); }
body.contrast #quick-pick.view-menu { decorator: none; border-color: var(--vscode-contrastBorder);
    background-color: var(--vscode-menu-background); }
#quick-pick-field { display: block; position: relative; margin-bottom: var(--space-2); }
#quick-pick.providers #quick-pick-field { display: flex; align-items: center; gap: var(--space-2); }
#quick-pick-search { display: block; width: 100%; height: var(--size-input); box-sizing: border-box;
    padding: var(--space-2) var(--space-3);
    border: var(--border-width) var(--vscode-input-border); line-height: var(--line-body);
    border-radius: var(--radius-l); background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground); cursor: text; tab-index: auto; }
#quick-pick-search:focus { border-color: var(--vscode-focusBorder); }
#quick-pick-search:placeholder-shown { color: var(--vscode-input-placeholderForeground); }
#quick-pick.providers #quick-pick-search { flex: 1; min-width: 0; width: auto; }
#quick-pick-hint, #quick-pick-help { display: none; }
#quick-pick.providers #quick-pick-hint { position: absolute; left: var(--space-3); right: var(--size-input);
    top: 0; margin-left: var(--font-body); margin-right: var(--space-4); line-height: var(--size-input); white-space: nowrap;
    overflow: hidden; text-overflow: ellipsis; color: var(--vscode-input-placeholderForeground); pointer-events: none; }
#quick-pick.providers #quick-pick-help { display: block; flex-shrink: 0; box-sizing: border-box;
    width: var(--size-input); height: var(--size-input); padding: var(--space-2) 0;
    text-align: center; line-height: var(--line-body);
    border: var(--border-width) var(--vscode-widget-border); border-radius: var(--radius-l);
    color: var(--vscode-icon-foreground); background-color: transparent; cursor: pointer; tab-index: auto; }
#quick-pick.providers #quick-pick-help:hover { background-color: var(--vscode-toolbar-hoverBackground); }
#quick-pick.providers #quick-pick-help.current { background-color: var(--vscode-toolbar-activeBackground);
    border-color: var(--vscode-focusBorder); }
#quick-pick.providers.keyboard #quick-pick-help:focus { border-color: var(--vscode-focusBorder); }
body.contrast #quick-pick.providers #quick-pick-help:hover,
body.contrast #quick-pick.providers #quick-pick-help.current { border-color: var(--vscode-contrastActiveBorder); }
body.contrast #quick-pick.providers.keyboard #quick-pick-help:focus {
    border: var(--border-indicator) var(--vscode-contrastActiveBorder); }
/* RmlUi defaults divs to inline. An empty inline scroller still takes a line above the search field. */
#quick-pick-header, #quick-pick-results { display: block; overflow-y: auto; }
#quick-pick-controls, #quick-pick-message { display: block; }
#quick-pick-controls .picker-controls-row { display: flex; flex-wrap: wrap; gap: var(--space-2);
    margin-bottom: var(--space-2); }
#quick-pick-controls button { flex: 1 0 auto; }
#quick-pick-controls button, #quick-pick-submit { display: block; width: auto; height: auto; box-sizing: border-box;
    padding: var(--space-2) var(--space-3); line-height: var(--line-body);
    border: var(--border-width) var(--vscode-button-secondaryBorder); border-radius: var(--radius);
    color: var(--vscode-button-secondaryForeground); background-color: var(--vscode-button-secondaryBackground);
    word-break: break-word; cursor: pointer; }
#quick-pick-controls button:hover, #quick-pick-submit:hover {
    background-color: var(--vscode-button-secondaryHoverBackground); }
#quick-pick-controls button.current { border-color: var(--vscode-focusBorder);
    background-color: var(--vscode-toolbar-activeBackground); }
#quick-pick.keyboard #quick-pick-controls button:focus,
#quick-pick.keyboard #quick-pick-submit:focus { border-color: var(--vscode-focusBorder); }
#quick-pick-submit { margin-top: var(--space-2); }
#quick-pick-submit:disabled { color: var(--workbench-contrast-menu-muted); cursor: default; }
#quick-pick-message { padding: var(--space-2) var(--space-3); word-break: break-word; }
#quick-pick scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
#quick-pick scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); pointer-events: auto; }
#quick-pick scrollbarvertical sliderbar:hover { background-color: var(--vscode-scrollbarSlider-hoverBackground); }
#quick-pick scrollbarvertical sliderbar:active { background-color: var(--vscode-scrollbarSlider-activeBackground); }
/* A one-line row is exactly --size-row: one row line plus its top and bottom borders. A state fills the whole row,
   border included, and only an outline takes the border a color of its own. */
#quick-pick .quick-pick-row { position: relative; display: block; box-sizing: border-box; width: 100%;
    min-height: var(--size-row); padding: 0 var(--space-3); line-height: var(--line-row);
    border: var(--border-width) transparent;
    border-radius: var(--radius-row); tab-index: none; word-break: break-word; pointer-events: auto; }
#quick-pick.view-menu .quick-pick-row { min-height: var(--size-menu-item); line-height: var(--line-menu-item);
    margin: 0 var(--space-2); width: auto; border-radius: var(--radius-l); white-space: nowrap; }
#quick-pick.view-menu .quick-pick-label { flex-basis: auto; padding-right: var(--space-2);
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#quick-pick .menu-check { display: block; flex-shrink: 0; width: var(--size-icon-s); height: var(--size-icon-s);
    margin-right: var(--space-2); }
#quick-pick.view-menu .menu-check .icon { display: block; }
#quick-pick .menu-separator { display: block; height: var(--size-menu-separator); pointer-events: none; }
#quick-pick .menu-separator-line { display: block; height: var(--border-width); margin: var(--space-menu-separator) 0;
    background-color: var(--vscode-menu-separatorBackground); }
#quick-pick .quick-pick-separator { display: block; box-sizing: border-box; height: var(--size-quick-pick-separator);
    padding: 0 var(--space-3); border-top: var(--border-width) var(--vscode-pickerGroup-border);
    color: var(--vscode-pickerGroup-foreground); font-size: var(--font-caption);
    line-height: var(--line-quick-pick-separator); white-space: nowrap; overflow: hidden; pointer-events: none; }
#quick-pick .quick-pick-separator.priority-group { border-left: var(--border-width) transparent; }
#quick-pick .quick-pick-separator.first-group { border-top-color: transparent; }
#quick-pick .quick-pick-row.available { cursor: pointer; }
#quick-pick:not(.view-menu) .quick-pick-row.available:not(.selected):hover { background-color: var(--vscode-list-hoverBackground);
    border-color: var(--vscode-list-hoverBackground); }
#quick-pick .quick-pick-row.selected { background-color: var(--vscode-quickInputList-focusBackground);
    border-color: var(--vscode-quickInputList-focusBackground); color: var(--vscode-quickInputList-focusForeground); }
/* Focus and hover share one menu selection. Composite the keyboard ring over the same translucent fill. */
#quick-pick.view-menu .quick-pick-row.selected { background-color: transparent; border-color: transparent;
    color: var(--vscode-menu-selectionForeground); --menu-outline: transparent;
    decorator: rv-rounded-box(var(--vscode-menu-selectionBackground) var(--menu-outline) var(--vscode-menu-background)) border-box; }
#quick-pick.view-menu.keyboard .quick-pick-row.selected { --menu-outline: var(--vscode-menu-selectionBorder); }
body.contrast #quick-pick.view-menu .quick-pick-row.selected { decorator: none;
    background-color: var(--vscode-menu-selectionBackground); border-color: var(--vscode-contrastActiveBorder); }
#quick-pick .quick-pick-row.unavailable { color: var(--workbench-contrast-menu-muted); focus: none; }
#quick-pick .quick-pick-caption { display: flex; align-items: center; }
#quick-pick .quick-pick-label { flex: 1; min-width: 0; padding-right: var(--space-3); }
#quick-pick .quick-pick-label:last-child { padding-right: 0; }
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
/* RmlUi resolves a block's percentage max-width against zero during intrinsic measurement.
   Cap the flex chip instead, so the text contributes its full width before the cap is applied. */
#quick-pick .quick-pick-shortcut { display: flex; margin-left: auto; box-sizing: border-box;
    padding: var(--space-chip-y) var(--space-chip-x); border: var(--border-width) var(--vscode-keybindingLabel-border);
    border-bottom-color: var(--vscode-keybindingLabel-bottomBorder); border-radius: var(--radius-row);
    background-color: var(--vscode-keybindingLabel-background); color: var(--vscode-keybindingLabel-foreground);
    font-size: var(--font-caption); line-height: var(--font-caption); white-space: nowrap; }
#quick-pick:not(.view-menu) .quick-pick-shortcut { flex-shrink: 0; max-width: 45%; }
#quick-pick.view-menu .quick-pick-shortcut { min-width: 0; padding: var(--space-1) var(--space-chip-x);
    line-height: var(--line-badge); }
#quick-pick .quick-pick-shortcut > span { display: block; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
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
#quick-pick.view-menu .quick-pick-row.selected .quick-pick-shortcut { color: var(--vscode-menu-selectionForeground); }
#quick-pick.view-menu .quick-pick-row.selected .quick-pick-shortcut { background-color: transparent; }
body:not(.contrast) #quick-pick.view-menu .quick-pick-shortcut {
    background-color: transparent; border-color: transparent;
    decorator: rv-rounded-box(var(--vscode-keybindingLabel-background) var(--vscode-keybindingLabel-border) var(--vscode-menu-background)) border-box; }
body:not(.contrast) #quick-pick.view-menu .quick-pick-row.selected .quick-pick-shortcut {
    decorator: rv-rounded-box(transparent var(--vscode-keybindingLabel-border) transparent) border-box; }
body.contrast #quick-pick-controls button.current, body.contrast #quick-pick-controls button:hover,
body.contrast #quick-pick-submit:hover { border-color: var(--vscode-contrastActiveBorder); }
body.contrast #quick-pick.keyboard #quick-pick-controls button:focus,
body.contrast #quick-pick.keyboard #quick-pick-submit:focus { border-width: var(--border-indicator); }
)rcss";

// The theme sheet goes first, so the host stylesheet can redefine any of its variables.
std::string head(std::string_view stylesheet, std::string_view theme_sheet) {
    return "<rml><head><style>" + std::string(theme_sheet) + icon_stylesheet + styles + std::string(stylesheet) +
        contrast_stylesheet + "</style></head>";
}

std::string markup(std::string_view family, std::string_view stylesheet, std::string_view theme_sheet) {
    return head(stylesheet, theme_sheet) + "<body style=\"font-family: " + escaped(family) + "\">"
        "<div id=\"quick-pick\" role=\"dialog\" aria-modal=\"true\">"
        "<div id=\"quick-pick-header\">"
        "<div id=\"quick-pick-controls\" />"
        "<div id=\"quick-pick-message\" role=\"status\" />"
        "</div>"
        "<div id=\"quick-pick-field\">"
        "<input id=\"quick-pick-search\" type=\"text\" maxlength=\"383\" role=\"combobox\""
        " aria-expanded=\"true\" aria-controls=\"quick-pick-results\" />"
        "<span id=\"quick-pick-hint\" aria-hidden=\"true\" />"
        "<button id=\"quick-pick-help\" aria-label=\"Quick Open Help\">?</button>"
        "</div>"
        "<div id=\"quick-pick-results\" role=\"listbox\" />"
        "<button id=\"quick-pick-submit\" />"
        "</div></body></rml>";
}

const std::pair<std::string, std::string>* priority_groups(const QuickInput* input) {
    if (!input) return nullptr;
    const auto prefix = input->query().prefix;
    for (const auto& provider : input->providers)
        if (provider.prefix == prefix && !provider.priority_groups.first.empty()) return &provider.priority_groups;
    return nullptr;
}

std::string description(const CommandContribution& item) {
    if (item.disabled_reason.empty()) return std::string(item.detail);
    if (item.detail.empty() || item.detail == item.disabled_reason) return std::string(item.disabled_reason);
    return std::string(item.disabled_reason) + " · " + std::string(item.detail);
}

Rect visible_rect(Rml::Element* element, float ratio) {
    auto rect = element_rect(element, ratio);
    for (auto* parent = element->GetParentNode(); parent; parent = parent->GetParentNode()) {
        if (parent->GetComputedValues().overflow_y() == Rml::Style::Overflow::Auto)
            rect = intersect(rect, element_rect(parent, ratio));
    }
    return rect;
}

void focus_and_reveal(Rml::Element* element) {
    if (element->Focus(true)) element->ScrollIntoView(Rml::ScrollAlignment::Nearest);
}

bool contains(const Rect& box, float x, float y) {
    return x >= box.x && x < box.x + box.width && y >= box.y && y < box.y + box.height;
}

}

Rml::Input::KeyIdentifier quick_pick_key(QuickPickKey key) {
    constexpr std::array map = {
        Rml::Input::KI_UP, Rml::Input::KI_DOWN, Rml::Input::KI_RETURN, Rml::Input::KI_ESCAPE,
        Rml::Input::KI_LEFT, Rml::Input::KI_RIGHT, Rml::Input::KI_HOME, Rml::Input::KI_END,
        Rml::Input::KI_BACK, Rml::Input::KI_DELETE, Rml::Input::KI_A, Rml::Input::KI_C, Rml::Input::KI_V, Rml::Input::KI_X,
        Rml::Input::KI_TAB, Rml::Input::KI_SPACE, Rml::Input::KI_PRIOR, Rml::Input::KI_NEXT
    };
    const auto index = static_cast<std::size_t>(key);
    return index < map.size() ? map[index] : Rml::Input::KI_UNKNOWN;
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

QuickPickView::MenuLabel::MenuLabel(std::string_view title) : text(title) {
    if (title.substr(0, 2) != "$(") return;
    const auto end = title.find(')');
    if (end == std::string_view::npos || !glyph_is_icon(title.substr(0, end + 1))) return;
    icon = title.substr(0, end + 1);
    text.remove_prefix(icon.size());
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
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
        help_ = document_->GetElementById("quick-pick-help");
        hint_ = document_->GetElementById("quick-pick-hint");
        if (!surface_ || !search_ || !list_ || !controls_ || !message_ || !submit_ || !help_ || !hint_)
            throw std::runtime_error("Quick Pick document is missing its controls");
        list_->AddEventListener("click", this);
        controls_->AddEventListener("click", this);
        submit_->AddEventListener("click", this);
        help_->AddEventListener("click", this);
    } catch (...) {
        Rml::RemoveContext(context_name);
        throw;
    }
}

QuickPickView::~QuickPickView() { Rml::RemoveContext(context_name); }

void QuickPickView::open(QuickPickPrompt prompt, std::uint64_t session, bool keyboard) {
    accessibility_id_ = "picker/" + std::to_string(session);
    menu_prefix_.clear();
    menu_labels_.clear();
    commands_.clear();
    items_.clear();
    model_ = {};
    update(prompt, {}, std::string_view{});
    query_.clear();
    result_.reset();
    pointer_.reset();
    show_keyboard_navigation(keyboard);
    dirty_ = true;
    open_ = true;
    document_->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    if (input_) choose_provider(input_->initial_prefix);
}

void QuickPickView::show_keyboard_navigation(bool keyboard) {
    surface_->SetClass("keyboard", keyboard);
    if (auto* target = context_->GetFocusElement(); target && target->GetTagName() == "button")
        target->SetPseudoClass("focus-visible", keyboard);
}

void QuickPickView::choose_provider(std::string_view prefix) {
    query_ = prefix;
    search_->SetValue(query_);
    search_->Focus(true);
    const int end = static_cast<int>(prefix.size());
    search_->SetSelectionRange(end, end);
}

void QuickPickView::toggle_help() {
    choose_provider(input_->query().prefix == "?" ? "" : "?");
}

void QuickPickView::update_provider() {
    const auto prefix = input_->query().prefix;
    const bool help = prefix == "?";
    help_->SetClass("current", help);
    help_->SetAttribute("aria-pressed", help ? "true" : "false");
    help_->SetAttribute("title", help ? "Back to Quick Open" : "Quick Open Help");
    std::string_view label = placeholder_;
    if (prefix == ">") label = "Type a command";
    else if (help) label = "Search Quick Open providers";
    else if (prefix != input_->initial_prefix) {
        for (const auto& provider : input_->providers) {
            if (provider.prefix == prefix) { label = provider.title; break; }
        }
    }
    search_->SetAttribute("aria-label", std::string(label));
    surface_->SetAttribute("aria-label", std::string(label));
    if (prefix.empty()) {
        auto placeholder = std::string(label);
        if (!input_->hint.empty()) placeholder += " · " + input_->hint;
        search_->SetAttribute("placeholder", placeholder);
    }
    // Keep the cue out of copied text and the provider query.
    if (!prefix.empty() && query_ == prefix) {
        hint_->SetInnerRML(help ? "Search providers · Enter to switch" : escaped(label) + " · Backspace for Quick Open");
        hint_->SetProperty("display", "block");
    } else hint_->RemoveProperty("display");
}

void QuickPickView::update(QuickPickPrompt prompt, const QuickPickHeader& header, std::optional<std::string_view> query) {
    const bool was_multiple = multiple();
    const bool was_menu = menu();
    dirty_ |= presentation_ != prompt.presentation || empty_ != prompt.empty || selection_action_ != prompt.accept_selection;
    empty_ = prompt.empty;
    presentation_ = prompt.presentation;
    selection_action_ = prompt.accept_selection;
    dirty_ |= input_ != prompt.input;
    input_ = menu() || multiple() ? nullptr : std::move(prompt.input);
    if (was_menu != menu() || was_multiple != multiple() || (query && !multiple())) {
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
    surface_->SetClass("providers", input_ != nullptr);
    if (placeholder_ != prompt.placeholder) dirty_ = true;
    placeholder_ = prompt.placeholder;
    if (!input_) {
        hint_->RemoveProperty("display");
        search_->SetAttribute("placeholder", placeholder_);
        search_->SetAttribute("aria-label", placeholder_);
        surface_->SetAttribute("aria-label", placeholder_);
    }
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
        if (focus.empty() || query) controls_->GetParentNode()->SetScrollTop(0);
        controls_->SetInnerRML(content);
        buttons_.clear();
        for (int j = 0; j < controls_->GetNumChildren(); ++j) {
            const auto* group = controls_->GetChild(j);
            for (int k = 0; k < group->GetNumChildren(); ++k) buttons_.push_back(group->GetChild(k));
        }
        for (std::size_t i = 0; i < buttons_.size(); ++i)
            if (header.controls[i].id == focus && !query) buttons_[i]->Focus(surface_->IsClassSet("keyboard"));
    }
    if (header_.message != header.message) message_->SetInnerRML(escaped(header.message));
    header_ = header;
    if (header_.controls.empty()) controls_->SetProperty("display", "none");
    else controls_->RemoveProperty("display");
    if (header_.message.empty()) message_->SetProperty("display", "none");
    else message_->RemoveProperty("display");
    auto* field = search_->GetParentNode();
    if (search_visible()) field->RemoveProperty("display");
    else {
        if (belongs_to(context_->GetFocusElement(), field)) context_->GetFocusElement()->Blur();
        field->SetProperty("display", "none");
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
    menu_prefix_.clear();
    menu_labels_.clear();
    input_.reset();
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
    const auto query = menu() ? Rml::String{} : search_->GetValue();
    const bool loaded = input_ && input_->update(query);
    if (!dirty_ && !loaded && query == query_) return false;
    dirty_ = false;
    query_ = query;
    if (input_) {
        update_provider();
        model_.update(*input_);
        empty_ = input_->message();
    } else {
        model_.update(query_, commands_, presentation_);
    }
    menu_labels_.clear();
    if (menu()) {
        menu_prefix_.clear();
        menu_labels_.reserve(items_.size());
        for (const auto& item : items_) menu_labels_.emplace_back(item.title);
    }
    const auto folded_query = fold_search_text(input_ ? input_->query().text : std::string_view(query_));
    const auto terms = search_words(folded_query);
    std::string contents;
    std::string_view prev_category;
    const auto* groups = priority_groups(input_.get());
    bool prioritized = false;
    // A separator is a list child of its own, so rows record where their element sits.
    std::vector<std::pair<int, int>> positions;
    int children = 0;
    for (const auto index : model_.results()) {
        const auto& item = commands()[index];
        std::string_view heading;
        if (groups) {
            if (prioritized != (item.priority > 0)) {
                prioritized = item.priority > 0;
                heading = prioritized ? groups->first : groups->second;
            }
        } else if (!prev_category.empty() && item.category != prev_category) {
            heading = item.category;
        }
        prev_category = item.category;
        int separator = -1;
        if (!heading.empty()) {
            separator = children++;
            if (menu()) contents += "<div class=\"menu-separator\" role=\"separator\"><div class=\"menu-separator-line\" /></div>";
            else {
                contents += "<div class=\"quick-pick-separator";
                if (groups) contents += separator == 0 ? " priority-group first-group" : " priority-group";
                contents += "\" role=\"separator\">" + escaped(heading) + "</div>";
            }
        }
        positions.emplace_back(separator, children++);
        contents += menu() ? "<div role=\"menuitem\" class=\"quick-pick-row " : "<div role=\"option\" class=\"quick-pick-row ";
        contents += item.enabled ? "available" : "unavailable";
        contents += item.enabled ? "\">" : "\" aria-disabled=\"true\">";
        contents += "<div class=\"quick-pick-caption\">";
        if (multiple()) contents += "<span class=\"quick-pick-check\" />";
        else if (menu() || item.checked) {
            contents += "<span class=\"menu-check\">";
            auto icon = menu() ? menu_labels_[index].icon : std::string_view{};
            if (item.checked && icon != "$(check_circle)") icon = "$(check)";
            if (!icon.empty()) contents += label_markup(icon);
            contents += "</span>";
        }
        contents += "<span class=\"quick-pick-label\">";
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
        const auto append_matches = [&](std::string_view text) {
            const auto matches = search_match_ranges(text, terms, presentation_ == QuickPickPresentation::Search);
            std::size_t offset = 0;
            for (const auto& [first, last] : matches) {
                contents += escaped_inline(text.substr(offset, first - offset), offset > 0, true);
                contents += "<span class=\"quick-pick-match\">" + escaped(text.substr(first, last - first)) + "</span>";
                offset = last;
            }
            contents += escaped_inline(text.substr(offset), !matches.empty(), false);
        };
        if (!item.category.empty() && !menu()) {
            contents += "<span class=\"quick-pick-category\">";
            if (input_) append_matches(item.category);
            else contents += escaped(item.category);
            contents += " · </span>";
        }
        // A match must never split an icon token.
        const auto title = menu() ? menu_labels_[index].text : item.title;
        if (title.find("$(") != std::string_view::npos) contents += label_markup(title);
        else append_matches(title);
        contents += "</span>";
        if (!item.shortcut.empty())
            contents += "<span class=\"quick-pick-shortcut\"><span>" + escaped(item.shortcut) + "</span></span>";
        contents += "</div>";
        const auto reason = description(item);
        if (!reason.empty()) contents += "<div class=\"quick-pick-reason\">" + escaped(reason) + "</div>";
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
        if (!multiple() && commands()[index].checked) row->SetAttribute("aria-checked", "true");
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
    if (selected) {
        if (selected == rows_.front() && (input_ || separators_.front())) list_->SetScrollTop(0);
        selected->ScrollIntoView(input_ ? Rml::ScrollAlignment::Nearest : Rml::ScrollAlignment::Adaptive);
    } else if (input_) list_->SetScrollTop(0);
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
    } else if (index < commands().size() && commands()[index].enabled) {
        const auto id = commands()[index].id;
        if (input_ && input_->query().prefix == "?") choose_provider(id.substr(1));
        else result_ = QuickPickResult{std::string(id)};
    }
}

void QuickPickView::ProcessEvent(Rml::Event& event) {
    if (event.GetCurrentElement() == help_) {
        toggle_help();
        return;
    }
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
        const std::vector<CommandContribution>& items, const Rect& limits, std::optional<Rect> anchor, bool menu_bar,
        bool centered) {
    if (!open_) return {};
    if (!(limits.width > 0 && limits.height > 0) || !std::isfinite(limits.x) || !std::isfinite(limits.y) ||
        !std::isfinite(limits.width) || !std::isfinite(limits.height))
        throw std::invalid_argument("Invalid Quick Pick placement");
    if (anchor && (!(anchor->width > 0 && anchor->height > 0) || !std::isfinite(anchor->x + anchor->width) ||
            !std::isfinite(anchor->y + anchor->height)))
        throw std::invalid_argument("Invalid view menu anchor");
    const auto old_size = list_->GetBox().GetSize();
    auto* header = controls_->GetParentNode();
    const auto old_header_size = header->GetBox().GetSize();
    ratio_ = frame.framebuffer_scale;
    context_->SetDimensions({std::max(1, static_cast<int>(frame.width * ratio_)),
        std::max(1, static_cast<int>(frame.height * ratio_))});
    if (context_->GetDensityIndependentPixelRatio() != frame.scale * ratio_) {
        context_->SetDensityIndependentPixelRatio(frame.scale * ratio_);
        refresh_design_metrics(*document_);
    }
    if (reduced_motion_ != frame.appearance.reduced_motion) {
        reduced_motion_ = frame.appearance.reduced_motion;
        set_reduced_motion(*context_, reduced_motion_);
    }
    if (theme_sheet != theme_sheet_ || theme_type != theme_type_) {
        replace_style_sheets(*document_, head(stylesheet_, theme_sheet));
        theme_sheet_ = theme_sheet;
        theme_type_ = theme_type;
        apply_theme_type(*document_, theme_type);
        document_->UpdateDocument();
    }
    if (contrast_ != frame.contrast) {
        apply_contrast(*document_, frame.contrast);
        contrast_ = frame.contrast;
    }
    if (!input_) dirty_ |= set_items(items);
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
            auto* first = rows_.front()->GetFirstChild()->GetFirstChild();
            if (first->IsClassSet("menu-check")) slot = first->GetBox().GetSize(Rml::BoxArea::Margin).x;
        }
        const float insets = (chrome(surface_) + row_chrome + slot) / ratio_;
        float width = metric("--size-menu-min");
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const auto& item = items_[i];
            const auto label = menu() ? menu_labels_[i].text : std::string_view(item.title);
            float ink = Rml::ElementUtilities::GetStringWidth(surface_, {label.data(), label.data() + label.size()}) / ratio_;
            if (!item.shortcut.empty()) {
                if (menu()) {
                    // Menu rows keep snapshot order. Measure the chip in its own face and include the label gap.
                    auto* chip = rows_[i]->GetFirstChild()->GetLastChild();
                    ink += (Rml::ElementUtilities::GetStringWidth(chip, item.shortcut) + chrome(chip) +
                        chrome(chip->GetPreviousSibling())) / ratio_;
                } else ink += Rml::ElementUtilities::GetStringWidth(surface_, item.shortcut) / ratio_ + metric("--space-4");
            }
            width = std::max(width, ink + insets);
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
        // A narrow window needs its full width for labels, shortcuts and the input.
        const auto metric = [&](const char* name) { return design_metric(*document_, name) * frame.scale; };
        const float width = std::min({limits.width, metric("--size-quick-pick"),
            std::max(metric("--size-popup-max"), .62f * static_cast<float>(frame.width))});
        area.x = limits.x + (limits.width - width) * .5f;
        area.width = width;
    }
    set_px(surface_, "left", area.x * ratio_);
    set_px(surface_, "width", area.width * ratio_);
    if (!anchor && !centered) set_px(surface_, "top", area.y * ratio_);
    set_px(surface_, "max-height", area.height * ratio_);
    context_->Update();
    const auto& box = surface_->GetBox();
    const auto reserve = [](Rml::Element* element) {
        return element->IsVisible() ? element->GetBox().GetSize(Rml::BoxArea::Margin).y : 0.f;
    };
    const auto reserved = box.GetSize(Rml::BoxArea::Border).y - box.GetSize(Rml::BoxArea::Content).y +
        reserve(search_->GetParentNode()) + reserve(submit_);
    const float available = area.height * ratio_ - reserved;
    const float row = menu() ? 1.f : std::ceil(design_metric(*document_, "--size-row") * frame.scale * ratio_);
    if (!header_.controls.empty() || !header_.message.empty()) {
        // A wrapped header scrolls independently. Keep room for two results, sharing tighter spaces with the list.
        const float first = buttons_.empty() ? row : reserve(buttons_.front());
        const float cap = std::max(first, available - std::min(2 * row, available * .5f));
        if (set_px(header, "max-height", cap)) context_->Update();
    }
    const float remaining = available - reserve(header);
    // Only scroll the whole picker if even one result and the fixed controls cannot fit together.
    const bool short_picker = !menu() && remaining < row;
    const bool mode_changed = surface_->IsClassSet("short") != short_picker;
    if (mode_changed) surface_->SetClass("short", short_picker);
    const auto list_limit = [&] {
        if (!short_picker && input_) {
            // A heading belongs to the row below it. Never shrink past the height of a wrapped result.
            float height = 0;
            for (std::size_t i = 0; i < rows_.size(); ++i) {
                const float item = reserve(rows_[i]);
                const float next = height + (separators_[i] ? reserve(separators_[i]) : 0.f) + item;
                if (next > remaining) return height >= item ? height : remaining;
                height = next;
            }
        }
        return std::max(row, remaining);
    };
    const auto width = list_->GetClientWidth();
    if (set_px(list_, "max-height", list_limit()) || mode_changed) {
        context_->Update();
        // A scrollbar can change which labels wrap on the first layout.
        if (width != list_->GetClientWidth() && set_px(list_, "max-height", list_limit())) context_->Update();
    }
    if (anchor || centered) {
        const auto height = element_rect(surface_, ratio_).height;
        const auto y = !anchor ? limits.y + (limits.height - height) * .5f :
            below >= height || above < below ? bottom_start : top_end - height;
        if (set_px(surface_, "top", std::clamp(y, limits.y, std::max(limits.y, limits.y + limits.height - height)) * ratio_))
            context_->Update();
    }
    const bool refocus = search_visible() &&
            std::find(buttons_.begin(), buttons_.end(), context_->GetFocusElement()) == buttons_.end() &&
            context_->GetFocusElement() != search_ &&
            !(input_ && context_->GetFocusElement() == help_) &&
            !(multiple() && !model_.checked().empty() && context_->GetFocusElement() == submit_);
    if (refocus) search_->Focus(true);
    // An update after the focus change requests the caret's blink, so next_update_delay() sees it this frame.
    if (changed || old_size != list_->GetBox().GetSize()) highlight();
    else if (refocus) context_->Update();
    if (old_header_size != header->GetBox().GetSize() || mode_changed) {
        auto* focused = context_->GetFocusElement();
        if (focused == search_ || focused == help_ || focused == submit_ || belongs_to(focused, controls_))
            focused->ScrollIntoView(Rml::ScrollAlignment::Nearest);
    }
    return element_rect(surface_, ratio_);
}

void QuickPickView::move_page(bool down) {
    const auto& results = model_.results();
    const auto selected = model_.selected();
    if (!selected) return;
    const auto current = std::find(results.begin(), results.end(), *selected);
    auto i = static_cast<std::size_t>(current - results.begin());
    const auto top = [&](std::size_t row) { return rows_[row]->GetAbsoluteOffset(Rml::BoxArea::Border).y; };
    const auto edge = top(i) + (down ? list_->GetClientHeight() : -list_->GetClientHeight());
    auto target = *selected;
    while (down ? i + 1 < rows_.size() : i > 0) {
        i = down ? i + 1 : i - 1;
        if (!commands()[results[i]].enabled) continue;
        target = results[i];
        if (down ? top(i) >= edge : top(i) <= edge) break;
    }
    if (target != *selected) model_.select(target, commands());
}

bool QuickPickView::type_menu(std::u32string_view text, bool space) {
    const auto selected = model_.selected();
    if (!selected) return false;
    const auto now = std::chrono::steady_clock::now();
    if (now - last_menu_text_ >= std::chrono::milliseconds(700)) menu_prefix_.clear();
    // Only a key press can invoke a command. Text can contain spaces, including a second event from that same key.
    if (space && text.empty()) text = U" ";
    if (space && text == U" " && menu_prefix_.empty()) {
        activate(*selected);
        return false;
    }
    std::string typed;
    for (const auto character : text)
        if (character >= U' ' && character != U'\x7f')
            typed += Rml::StringUtilities::ToUTF8(static_cast<Rml::Character>(character));
    if (typed.empty()) return false;
    auto fragment = fold_search_text(typed);
    if (fragment == " " && (menu_prefix_.empty() || menu_prefix_.back() == ' ')) return false;
    last_menu_text_ = now;

    const auto& results = model_.results();
    const auto current = std::find(results.begin(), results.end(), *selected);
    const auto find = [&](bool refine) -> std::optional<std::size_t> {
        auto cursor = refine ? current : current + 1;
        std::optional<std::size_t> word, substring;
        for (std::size_t i = 0; i < results.size(); ++i) {
            if (cursor == results.end()) cursor = results.begin();
            const auto index = *cursor++;
            if (!commands_[index].enabled) continue;
            auto& label = menu_labels_[index];
            if (label.folded.empty()) {
                label.folded = label.text.find("$(") == std::string_view::npos ?
                    fold_search_text(label.text) : fold_search_text(strip_icons(label.text));
            }
            const auto at = label.folded.find(menu_prefix_);
            if (at == 0) return index;
            if (at == std::string::npos) continue;
            if (!word && label.folded[at - 1] == ' ') word = index;
            if (!substring) substring = index;
        }
        return word ? word : substring;
    };

    // Refine from the current row. Repeating an initial or starting a new phrase cycles from the next row.
    if (!menu_prefix_.empty() && menu_prefix_ != fragment) {
        menu_prefix_ += fragment;
        // A combining mark may arrive in a separate character callback from its base.
        if (static_cast<unsigned char>(fragment.front()) >= 0x80) menu_prefix_ = fold_search_text(menu_prefix_);
        if (const auto match = find(true)) return model_.select(*match, commands_);
        if (fragment == " ") return false;
    }
    menu_prefix_ = std::move(fragment);
    const auto match = find(false);
    return match && model_.select(*match, commands_);
}

void QuickPickView::input(const QuickPickInput& input) {
    if (!open_ || result_) return;
    const auto& p = input.pointer;
    const int mods = (p.ctrl ? Rml::Input::KM_CTRL : 0) | (p.shift ? Rml::Input::KM_SHIFT : 0) |
        (input.alt ? Rml::Input::KM_ALT : 0);
    const bool moved = pointer_ && (pointer_->first != p.x || pointer_->second != p.y);
    pointer_ = std::pair{p.x, p.y};
    const bool keyboard = !input.keys.empty() || !input.text.empty() || (menu() && p.space);
    const bool inside = contains(element_rect(surface_, ratio_), p.x, p.y);
    context_->ProcessMouseMove(inside ? static_cast<int>(p.x * ratio_) : -10000,
        inside ? static_cast<int>(p.y * ratio_) : -10000, mods);
    // The pointer moves a menu's selection to the item it enters, as VS Code's menus focus the hovered item.
    bool hovered = false;
    if (menu() && inside && moved && !keyboard) {
        for (auto* target = context_->GetHoverElement(); target && target != list_; target = target->GetParentNode()) {
            const auto index = target->GetAttribute("pick-index", -1);
            if (index < 0) continue;
            hovered = model_.selected() != static_cast<std::size_t>(index) &&
                model_.select(static_cast<std::size_t>(index), commands_);
            if (hovered) surface_->SetClass("keyboard", false);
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
    const bool space_press = !p.ctrl && !input.alt && (input.text == U" " || (p.space && input.keys.empty()));
    auto* focused_el = context_->GetFocusElement();
    const auto focused_button = std::find(buttons_.begin(), buttons_.end(), focused_el);
    if (space_press && focused_button != buttons_.end()) {
        result_ = QuickPickResult{header_.controls[focused_button - buttons_.begin()].id};
        return;
    }
    if (space_press && multiple() && submit_ && focused_el == submit_ && !submit_->HasAttribute("disabled")) {
        accept_selection();
        return;
    }
    if (input_ && focused_el == help_ && input.text == U" ") toggle_help();
    else if (search_visible() && !input.text.empty()) {
        if (context_->GetFocusElement() != search_) search_->Focus(true);
        const bool toggle = multiple() && p.ctrl &&
            std::find(input.keys.begin(), input.keys.end(), QuickPickKey::ToggleSelection) != input.keys.end();
        for (const char32_t character : input.text)
            if (character >= U' ' && character != U'\x7f' && !(toggle && character == U' '))
                context_->ProcessTextInput(static_cast<Rml::Character>(character));
    }
    bool repaint = (search_visible() && refresh()) || hovered;
    if (menu()) {
        if (!p.ctrl && !input.alt && (p.space || !input.text.empty()))
            repaint |= type_menu(input.text, p.space && input.keys.empty());
        if (hovered || p.down || !input.keys.empty()) menu_prefix_.clear();
    }
    for (const auto key : input.keys) {
        if (key == QuickPickKey::Dismiss) {result_ = QuickPickResult{}; break;}
        const auto focus = std::find(buttons_.begin(), buttons_.end(), context_->GetFocusElement());
        if (key == QuickPickKey::Tab && (multiple() || input_)) {
            auto* action = input_ && search_visible() ? help_ :
                multiple() && !model_.checked().empty() ? submit_ : nullptr;
            const auto count = buttons_.size() + search_visible() + (action != nullptr);
            if (!count) continue;
            auto* focused = context_->GetFocusElement();
            const auto at = focus != buttons_.end() ? static_cast<std::size_t>(focus - buttons_.begin()) :
                focused == search_ ? buttons_.size() : action && focused == action ? count - 1 : count;
            const auto next = at == count ? (p.shift ? count - 1 : 0) : (at + (p.shift ? count - 1 : 1)) % count;
            focus_and_reveal(next < buttons_.size() ? buttons_[next] : action && next == count - 1 ? action : search_);
            continue;
        }
        if (key == QuickPickKey::Tab && !buttons_.empty()) {
            const auto current = static_cast<std::size_t>(focus - buttons_.begin());
            const auto count = buttons_.size() + 1;
            const auto next = (current + (p.shift ? count - 1 : 1)) % count;
            if (next < buttons_.size()) focus_and_reveal(buttons_[next]);
            else if (search_visible()) focus_and_reveal(search_);
            else if (focus != buttons_.end()) (*focus)->Blur();
            continue;
        }
        if (key == QuickPickKey::Accept) {
            if (menu() && (p.ctrl || input.alt)) continue;
            if (focus != buttons_.end()) result_ = QuickPickResult{header_.controls[focus - buttons_.begin()].id};
            else if (input_ && context_->GetFocusElement() == help_) {
                toggle_help();
                repaint |= refresh();
            } else if (multiple()) accept_selection();
            else if (const auto index = model_.selected()) {
                activate(*index);
                if (input_ && !result_) repaint |= refresh();
            }
            break;
        }
        if (key == QuickPickKey::ToggleSelection) {
            if (multiple()) if (const auto index = model_.selected()) activate(*index);
            continue;
        }
        if (key == QuickPickKey::Up || key == QuickPickKey::Down) {
            if (focus != buttons_.end()) (*focus)->Blur();
            if (search_visible()) search_->Focus(true);
            model_.move(key == QuickPickKey::Down ? 1 : -1, commands());
            repaint = true;
        } else if (key == QuickPickKey::PageDown || key == QuickPickKey::PageUp) {
            if (focus != buttons_.end()) (*focus)->Blur();
            if (search_visible()) search_->Focus(true);
            move_page(key == QuickPickKey::PageDown);
            repaint = true;
        } else if (menu() || (input_ && p.ctrl && !p.shift && !input.alt &&
                (key == QuickPickKey::Home || key == QuickPickKey::End))) {
            if (key != QuickPickKey::Home && key != QuickPickKey::End) continue;
            if (focus != buttons_.end()) (*focus)->Blur();
            if (search_visible()) search_->Focus(true);
            const auto& results = model_.results();
            for (std::size_t i = 0; i < results.size(); ++i) {
                const auto index = results[key == QuickPickKey::Home ? i : results.size() - i - 1];
                if (model_.select(index, commands())) { repaint = true; break; }
            }
        } else if (key != QuickPickKey::Tab && search_visible() && context_->GetFocusElement() == search_) {
            const auto code = quick_pick_key(key);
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
    if (part == QuickPickPart::AcceptSelection) return multiple() ? visible_rect(submit_, ratio_) : Rect{};
    if (id.empty()) return search_visible() ? visible_rect(search_, ratio_) : Rect{};
    for (std::size_t i = 0; i < header_.controls.size(); ++i)
        if (id == header_.controls[i].id) return visible_rect(buttons_[i], ratio_);
    if (id == ":message" && !header_.message.empty()) return visible_rect(message_, ratio_);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (commands()[model_.results()[i]].id != id) continue;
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
        return intersect(element_rect(element, ratio_), visible_rect(list_, ratio_));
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
    const auto clip = visible_rect(list_, ratio_);
    const auto& parent = menu() ? accessibility_id_ : list;
    if (!menu()) {
        for (std::size_t i = 0; i < header_.controls.size(); ++i) {
            const auto& item = header_.controls[i];
            auto& control = frame.controls.emplace_back(accessibility_id_ + "/control/" + item.id,
                accessibility_id_, item.label, AccessibleRole::Button, visible_rect(buttons_[i], ratio_));
            control.focusable = control.invokable = true;
            control.selected = item.selected;
            if (context_->GetFocusElement() == buttons_[i]) frame.focused = control.id;
        }
        if (!header_.message.empty()) frame.controls.emplace_back(accessibility_id_ + "/message", accessibility_id_,
            header_.message, AccessibleRole::Text, visible_rect(message_, ratio_)).live = true;
        if (search_visible()) {
            auto& input = frame.controls.emplace_back(edit, accessibility_id_, label, AccessibleRole::Edit, visible_rect(search_, ratio_));
            input.value = query_;
            input.focusable = true;
            if (input_) {
                const auto prefix = input_->query().prefix;
                input.help = prefix.empty() ? input_->hint : prefix == "?" ? "Enter to switch providers" :
                    "Backspace on the prefix to return to Quick Open";
                auto& help = frame.controls.emplace_back(accessibility_id_ + "/help", accessibility_id_,
                    "Quick Open Help", AccessibleRole::Button, visible_rect(help_, ratio_));
                help.focusable = help.invokable = true;
                help.selected = prefix == "?";
                if (context_->GetFocusElement() == help_) frame.focused = help.id;
            }
            if (frame.focused.empty()) frame.focused = edit;
        }
        frame.controls.emplace_back(list, accessibility_id_, "", AccessibleRole::List, clip).multiple = multiple();
        if (multiple()) {
            auto& submit = frame.controls.emplace_back(accessibility_id_ + "/accept", accessibility_id_,
                submit_caption_, AccessibleRole::Button, visible_rect(submit_, ratio_));
            submit.enabled = !model_.checked().empty();
            submit.focusable = submit.invokable = submit.enabled;
            if (submit.enabled && context_->GetFocusElement() == submit_) frame.focused = submit.id;
        }
    }
    if (rows_.empty()) {
        frame.controls.emplace_back(list + "/empty", parent, empty_, AccessibleRole::Text, clip).live = true;
        return;
    }
    const auto* groups = priority_groups(input_.get());
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto index = model_.results()[i];
        const auto& item = commands()[index];
        auto& row = frame.controls.emplace_back(list + "/" + std::string(item.id), parent,
            item.category.empty() || menu() ? strip_icons(item.title) : std::string(item.category) + " · " + strip_icons(item.title),
            menu() ? AccessibleRole::MenuItem : multiple() ? AccessibleRole::CheckBox : AccessibleRole::ListItem,
            intersect(element_rect(rows_[i], ratio_), clip));
        row.enabled = item.enabled;
        row.invokable = !multiple();
        if (multiple()) row.checked = model_.is_checked(item.id);
        else if (item.checked) row.checked = true;
        if (menu() || !search_visible()) {
            row.focusable = item.enabled;
            if (frame.focused.empty() && model_.selected() == index) frame.focused = row.id;
        } else if (!multiple()) row.selected = model_.selected() == index;
        row.help = description(item);
        if (row.help.empty()) row.help = item.shortcut;
        else if (groups && !item.shortcut.empty()) row.help += " · " + std::string(item.shortcut);
        if (groups && item.priority) row.help = row.help.empty() ? groups->first : groups->first + " · " + row.help;
    }
}

void QuickPickView::accessibility_request(const AccessibilityRequest& request) {
    if (!open_ || result_) return;
    if (multiple() && request.id == accessibility_id_ + "/accept") {
        if (!model_.checked().empty() && request.action == AccessibleAction::Focus) focus_and_reveal(submit_);
        if (request.action == AccessibleAction::Invoke) accept_selection();
        return;
    }
    if (input_ && search_visible() && request.id == accessibility_id_ + "/help") {
        if (request.action == AccessibleAction::Focus) focus_and_reveal(help_);
        if (request.action == AccessibleAction::Invoke) {
            toggle_help();
            if (refresh()) highlight();
        }
        return;
    }
    if (search_visible() && request.id == accessibility_id_ + "/input") {
        if (request.action == AccessibleAction::Focus) focus_and_reveal(search_);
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
            if (request.action == AccessibleAction::Focus) focus_and_reveal(buttons_[i]);
            if (request.action == AccessibleAction::Invoke) result_ = QuickPickResult{header_.controls[i].id};
            return;
        }
    }
    const auto prefix = accessibility_id_ + "/results/";
    const std::string_view id = request.id;
    if (id.substr(0, prefix.size()) != prefix) return;
    for (const auto index : model_.results()) {
        if (id.substr(prefix.size()) != commands()[index].id) continue;
        if (request.action == (multiple() ? AccessibleAction::Toggle : AccessibleAction::Invoke)) {
            activate(index);
            if (input_ && !result_ && refresh()) highlight();
            return;
        }
        const auto choose = menu() || !search_visible() ? AccessibleAction::Focus : AccessibleAction::Select;
        if (request.action == choose && model_.select(index, commands())) {
            if (menu()) menu_prefix_.clear();
            if (auto* focused = context_->GetFocusElement(); focused && focused != search_) focused->Blur();
            highlight();
        }
        return;
    }
}

}
