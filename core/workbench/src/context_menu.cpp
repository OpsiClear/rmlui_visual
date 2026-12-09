#include <rmlui_visual/context_menu.hpp>

#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <utility>

namespace rmlui_visual {

struct ContextMenu::Impl final : Rml::EventListener {
    view_elements::Root root;
    ActionRegistry& actions;
    Rml::Element* menu;
    std::vector<ActionTarget> targets;
    Rml::ObserverPtr<Rml::Element> previous_focus;
    bool opened = false;

    Impl(Rml::Element& parent, ActionRegistry& registry) : root(parent, "rv-context-overlay"), actions(registry) {
        root->SetProperty("display", "none");
        menu = view_elements::append(*root, "div", "rv-context-menu");
        menu->SetAttribute("role", "menu");
        menu->SetAttribute("tabindex", "0");
        root->AddEventListener("mousedown", this);
        root->AddEventListener("click", this);
        root->AddEventListener("keydown", this);
    }

    ~Impl() override { close(); }

    void open(float x, float y, Rect bounds, const std::vector<ContextMenuItem>& items, const ActionContext& context) {
        if (!root) return;
        close();
        if (!(bounds.width > 0.f && bounds.height > 0.f)) return;
        view_elements::clear(*menu);
        targets.clear();
        Rml::Element* first = nullptr;
        for (const auto& item : items) {
            const auto presentation = actions.describe(item.action_id, context);
            if (!presentation || !presentation->status.visible) continue;
            const auto target = actions.capture_action(item.action_id, context);
            if (!target) continue;
            auto* button = view_elements::append(*menu, "button", "rv-context-item",
                item.label.empty() ? presentation->definition.title : item.label);
            button->SetAttribute("role", "menuitem");
            button->SetAttribute("data-action", std::to_string(targets.size()));
            if (!item.enabled || !presentation->status.enabled) button->SetAttribute("disabled", "");
            else if (!first) first = button;
            targets.push_back(*target);
        }
        if (targets.empty()) return;
        if (auto* focused = root->GetContext()->GetFocusElement()) previous_focus = focused->GetObserverPtr();
        opened = true;
        root->RemoveProperty("display");
        set_px(menu, "left", bounds.x);
        set_px(menu, "top", bounds.y);
        set_px(menu, "max-width", bounds.width);
        set_px(menu, "max-height", bounds.height);
        root->GetOwnerDocument()->UpdateDocument();
        const auto size = menu->GetBox().GetSize(Rml::BoxArea::Border);
        set_px(menu, "left", std::clamp(x, bounds.x, bounds.x + std::max(0.f, bounds.width - size.x)));
        set_px(menu, "top", std::clamp(y, bounds.y, bounds.y + std::max(0.f, bounds.height - size.y)));
        (first ? first : menu)->Focus();
    }

    void close() {
        if (!std::exchange(opened, false) || !root) return;
        root->SetProperty("display", "none");
        if (previous_focus) previous_focus->Focus();
        previous_focus = {};
    }

    void ProcessEvent(Rml::Event& event) override {
        if (!opened) return;
        if (event.GetType() == "mousedown" && !belongs_to(event.GetTargetElement(), menu)) {
            event.StopPropagation();
            close();
        } else if (event.GetType() == "keydown") {
            const auto key = event.GetParameter<int>("key_identifier", 0);
            if (key == Rml::Input::KI_ESCAPE) {
                event.StopPropagation();
                close();
                return;
            }
            auto* focused = root->GetContext()->GetFocusElement();
            if (key == Rml::Input::KI_RETURN) {
                event.StopPropagation();
                if (focused && belongs_to(focused, menu)) activate(focused);
                return;
            }
            if (key != Rml::Input::KI_UP && key != Rml::Input::KI_DOWN &&
                    key != Rml::Input::KI_HOME && key != Rml::Input::KI_END) return;
            event.StopPropagation();
            std::vector<Rml::Element*> enabled;
            for (int i = 0; i < menu->GetNumChildren(); ++i) {
                auto* item = menu->GetChild(i);
                if (!item->HasAttribute("disabled")) enabled.push_back(item);
            }
            if (enabled.empty()) return;
            const auto at = std::find(enabled.begin(), enabled.end(), focused);
            if (key == Rml::Input::KI_HOME) enabled.front()->Focus();
            else if (key == Rml::Input::KI_END) enabled.back()->Focus();
            else if (at == enabled.end()) (key == Rml::Input::KI_UP ? enabled.back() : enabled.front())->Focus();
            else if (key == Rml::Input::KI_UP) (at == enabled.begin() ? enabled.back() : *std::prev(at))->Focus();
            else (std::next(at) == enabled.end() ? enabled.front() : *std::next(at))->Focus();
        } else if (event.GetType() == "click") {
            activate(view_elements::find_target(event, menu, "data-action"));
        }
    }

    void activate(Rml::Element* item) {
        if (!item || !item->HasAttribute("data-action") || item->HasAttribute("disabled")) return;
        const auto index = std::stoull(item->GetAttribute<Rml::String>("data-action", ""));
        if (index >= targets.size()) return;
        const auto target = targets[static_cast<std::size_t>(index)];
        close();
        actions.invoke(target);
    }
};

ContextMenu::ContextMenu(Rml::Element& parent, ActionRegistry& registry)
    : impl_(std::make_unique<Impl>(parent, registry)) {}
ContextMenu::~ContextMenu() = default;
void ContextMenu::open(float x, float y, Rect bounds, const std::vector<ContextMenuItem>& items, ActionContext context) {
    impl_->open(x, y, bounds, items, context);
}
void ContextMenu::close() { impl_->close(); }
bool ContextMenu::is_open() const { return impl_->root && impl_->opened; }

}
