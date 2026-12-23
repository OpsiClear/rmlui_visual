#pragma once

#include "type_ahead.hpp"

#include <rmlui_visual/workbench.hpp>
#include <RmlUi/Core.h>

namespace Rml { class ElementFormControlInput; }

namespace rmlui_visual {

Rml::Input::KeyIdentifier quick_pick_key(QuickPickKey key);

class QuickPickView final : private Rml::EventListener {
    struct Item {
        std::string id, title, category, shortcut, keywords, reason, detail;
        bool enabled;
        std::size_t priority;
        bool checked;
        std::string source_title, source_category;

        explicit Item(const CommandContribution&);
        bool matches(const CommandContribution&) const;
        CommandContribution view() const;
    };

    struct MenuLabel {
        std::string_view text, icon;
        std::string folded;
        explicit MenuLabel(std::string_view title);
    };

    Rml::Context* context_;
    Rml::ElementDocument* document_ = nullptr;
    Rml::ElementFormControlInput* search_ = nullptr;
    Rml::Element *surface_ = nullptr, *list_ = nullptr, *controls_ = nullptr, *message_ = nullptr;
    Rml::Element *submit_ = nullptr, *help_ = nullptr, *hint_ = nullptr;
    QuickPickHeader header_;
    std::vector<Rml::Element*> buttons_;
    std::vector<Item> items_;
    std::vector<MenuLabel> menu_labels_;
    TypeAhead menu_text_;
    bool type_menu(std::u32string_view text, bool space);
    std::vector<CommandContribution> commands_;
    std::shared_ptr<QuickInput> input_;
    const std::vector<CommandContribution>& commands() const { return input_ ? input_->rows() : commands_; }
    void choose_provider(std::string_view prefix);
    void toggle_help();
    void update_provider();
    void move_page(bool down);
    std::vector<Rml::Element*> rows_, separators_;
    QuickPick model_;
    std::optional<QuickPickResult> result_;
    std::string query_, empty_, placeholder_, accessibility_id_;
    std::string selection_action_, submit_caption_;
    std::string stylesheet_, theme_sheet_;
    ColorThemeType theme_type_ = ColorThemeType::Dark;
    std::optional<ContrastColors> contrast_;
    float ratio_ = 1;
    std::uint64_t language_ = 0;
    // A resting pointer must not take a menu's selection from the keyboard.
    std::optional<std::pair<float, float>> pointer_;
    QuickPickPresentation presentation_ = QuickPickPresentation::Picker;
    bool open_ = false, dirty_ = false;
    // Whether the prompt groups its rows, and whether headings show the categories now.
    bool grouped_ = false, headed_ = false;
    bool reduced_motion_ = false;
    bool multiple() const { return !menu() && !selection_action_.empty(); }
    bool search_visible() const { return !menu() && header_.search; }

    bool set_items(const std::vector<CommandContribution>& items);
    bool refresh();
    void highlight();
    void update_submit();
    void accept_selection();
    void activate(std::size_t index);
    void ProcessEvent(Rml::Event& event) override;

public:
    // The theme sheet goes first in the document, before the host stylesheet.
    QuickPickView(std::string_view family, std::string_view stylesheet, std::string_view theme_sheet,
        ColorThemeType theme_type);
    ~QuickPickView() override;
    QuickPickView(const QuickPickView&) = delete;
    QuickPickView& operator=(const QuickPickView&) = delete;

    // A menu opened by keyboard starts in keyboard mode, with its selection border shown.
    void open(QuickPickPrompt prompt, std::uint64_t session, bool keyboard = false);
    void show_keyboard_navigation(bool keyboard);
    void update(QuickPickPrompt, const QuickPickHeader&, std::optional<std::string_view> query);
    bool is_open() const { return open_; }
    bool menu() const { return presentation_ == QuickPickPresentation::Menu; }
    double next_update_delay() const { return context_->GetNextUpdateDelay(); }
    std::string_view query() const { return query_; }
    void close();
    // A theme sheet or type that differs from the document's replaces it in place.
    Rect present(const Frame&, std::string_view theme_sheet, ColorThemeType theme_type,
        const std::vector<CommandContribution>& items, const Rect& limits, std::optional<Rect> anchor = {},
        bool menu_bar = false, bool centered = false);
    void input(const QuickPickInput&);
    std::optional<QuickPickResult> take_result();
    Rect bounds(std::string_view id, QuickPickPart part) const;
    void describe_accessibility(AccessibilityFrame&) const;
    void accessibility_request(const AccessibilityRequest&);
    // Updates the open picker's context, so a change after the last placement is drawn in this frame. Call it before
    // the backend's begin_frame(), as Workbench::render() updates the workbench's context.
    void update_context();
    void render();
};

}
