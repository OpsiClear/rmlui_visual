#pragma once

#include <rmlui_visual/workbench.hpp>
#include <RmlUi/Core.h>

namespace Rml { class ElementFormControlInput; }

namespace rmlui_visual {

class QuickPickView final : private Rml::EventListener {
    struct Item {
        std::string id, title, category, shortcut, keywords, reason, detail;
        bool enabled;
        std::size_t priority;
        bool checked;

        explicit Item(const CommandContribution&);
        bool matches(const CommandContribution&) const;
        CommandContribution view() const;
        std::string description() const;
    };

    Rml::Context* context_;
    Rml::ElementDocument* document_ = nullptr;
    Rml::ElementFormControlInput* search_ = nullptr;
    Rml::Element *surface_ = nullptr, *list_ = nullptr, *controls_ = nullptr, *message_ = nullptr;
    Rml::Element* submit_ = nullptr;
    QuickPickHeader header_;
    std::vector<Rml::Element*> buttons_;
    std::vector<Item> items_;
    std::vector<CommandContribution> commands_;
    std::vector<Rml::Element*> rows_, separators_;
    QuickPick model_;
    std::optional<QuickPickResult> result_;
    std::string query_, empty_, accessibility_id_;
    std::string selection_action_, submit_caption_;
    std::optional<ContrastColors> contrast_;
    float ratio_ = 1;
    QuickPickPresentation presentation_ = QuickPickPresentation::Picker;
    bool open_ = false, dirty_ = false;
    bool menu() const { return presentation_ == QuickPickPresentation::Menu; }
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
    QuickPickView(std::string_view family, std::string_view stylesheet);
    ~QuickPickView() override;
    QuickPickView(const QuickPickView&) = delete;
    QuickPickView& operator=(const QuickPickView&) = delete;

    void open(QuickPickPrompt prompt, std::uint64_t session);
    void update(QuickPickPrompt, const QuickPickHeader&, std::optional<std::string_view> query);
    bool is_open() const { return open_; }
    std::string_view query() const { return query_; }
    void close();
    Rect present(const Frame&, const std::vector<CommandContribution>& items, const Rect& limits,
        std::optional<Rect> anchor = {});
    void input(const QuickPickInput&);
    std::optional<QuickPickResult> take_result();
    Rect bounds(std::string_view id, QuickPickPart part) const;
    void describe_accessibility(AccessibilityFrame&) const;
    void accessibility_request(const AccessibilityRequest&);
    void render();
};

}
