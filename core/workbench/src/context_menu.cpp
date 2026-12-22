#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>

#include "icon_markup.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace rmlui_visual {

struct ContextMenu::Impl final : Rml::EventListener {
    view_elements::Root root;
    ActionRegistry& actions;
    Rml::Element* menu;
    std::vector<ActionTarget> targets;
    Rml::ObserverPtr<Rml::Element> previous_focus;
    std::string owner, prefix;
    std::chrono::steady_clock::time_point last_letter;
    bool opened = false;

    Impl(Rml::Element& parent, ActionRegistry& registry) : root(parent, "rv-context-overlay"), actions(registry) {
        root->SetProperty("display", "none");
        menu = view_elements::append(*root, "div", "rv-context-menu");
        menu->SetAttribute("role", "menu");
            menu->SetAttribute("tabindex", "0");
        menu->AddEventListener("mousemove", this);
        root->AddEventListener("mousedown", this);
        root->AddEventListener("click", this);
        root->AddEventListener("keydown", this, true);
        root->AddEventListener("textinput", this);
    }

    ~Impl() override { close(); }

    void open(float x, float y, Rect bounds, const std::vector<ContextMenuItem>& items, const ActionContext& context) {
        if (!root) return;
        close();
        if (!(bounds.width > 0.f && bounds.height > 0.f)) return;
        view_elements::clear(*menu);
        menu->SetAttribute("aria-label", std::string(localize("Actions")));
        targets.clear();
        prefix.clear();
        owner = "host/menu/" + std::to_string(view_elements::next_overlay_session());
        Rml::Element* first = nullptr;
        for (const auto& item : items) {
            const auto presentation = actions.describe(item.action_id, context);
            if (!presentation || !presentation->status.visible) continue;
            auto target = actions.capture_action(item.action_id, context);
            if (!target) continue;
            const auto& definition = presentation->definition;
            const auto& status = presentation->status;
            const auto label = item.label.empty() ? localize(definition.title) : std::string_view(item.label);
            const auto role = definition.toolbar.role;
            const bool checkable = role == ToolbarRole::Choice || role == ToolbarRole::Toggle ||
                (role == ToolbarRole::Legacy && status.checked);
            auto* button = view_elements::append(*menu, "button", "rv-context-item");
            auto markup = label_markup(label);
            if (checkable && status.checked) markup = glyph_markup("$(check)") + " " + markup;
            // Bare text in a RmlUi flex container has no inline formatting context.
            view_elements::append(*button, "span", "rv-context-label")->SetInnerRML(markup);
            if (!definition.shortcut.empty())
                view_elements::append(*button, "span", "rv-context-shortcut", definition.shortcut);
            button->SetAttribute("aria-label", accessible_icon_name(label, item.action_id));
            button->SetAttribute("role", role == ToolbarRole::Choice ? "menuitemradio" :
                checkable ? "menuitemcheckbox" : "menuitem");
            if (checkable) button->SetAttribute("aria-checked", status.checked);
            button->SetId(owner + "/" + std::to_string(targets.size()));
            button->SetAttribute("data-action", static_cast<int>(targets.size()));
            if (!item.enabled || !status.enabled) {
                button->SetAttribute("disabled", "");
                button->SetPseudoClass("disabled", true);
                if (!status.disabled_reason.empty()) 
                    button->SetAttribute("title", std::string(localize(status.disabled_reason)));
            } else {
                if (!first) first = button;
                if (!definition.shortcut.empty()) button->SetAttribute("title", definition.shortcut);
            }
            targets.push_back(std::move(*target));
        }
        if (targets.empty()) return;
        if (auto* focused = root->GetContext()->GetFocusElement()) previous_focus = focused->GetObserverPtr();
        opened = true;
        root->RemoveProperty("display");
        set_px(menu, "left", bounds.x);
        set_px(menu, "top", bounds.y);
        const float ratio = root->GetContext()->GetDensityIndependentPixelRatio();
        set_px(menu, "min-width", std::min(bounds.width, design_metric(*menu, "--size-menu-min") * ratio));
        set_px(menu, "max-width", std::min(bounds.width, design_metric(*menu, "--size-popup-max") * ratio));
        set_px(menu, "max-height", bounds.height);
        root->GetOwnerDocument()->UpdateDocument();
        const auto size = menu->GetBox().GetSize(Rml::BoxArea::Border);
        const float px = (x + size.x > bounds.x + bounds.width && x - size.x >= bounds.x) ? x - size.x : x;
        const float py = (y + size.y > bounds.y + bounds.height && y - size.y >= bounds.y) ? y - size.y : y;
        set_px(menu, "left", std::clamp(px, bounds.x, bounds.x + std::max(0.f, bounds.width - size.x)));
        set_px(menu, "top", std::clamp(py, bounds.y, bounds.y + std::max(0.f, bounds.height - size.y)));
        menu->SetScrollTop(0);
        (first ? first : menu)->Focus(true);
        if (first) first->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
    }

    void close() {
        if (!std::exchange(opened, false) || !root) return;
        const bool restore = belongs_to(root->GetContext()->GetFocusElement(), root.get());
        root->SetProperty("display", "none");
        if (restore && previous_focus) previous_focus->Focus();
        previous_focus = {};
        if (restore && root->GetContext() && belongs_to(root->GetContext()->GetFocusElement(), root.get())) {
            if (auto* doc = root->GetOwnerDocument()) doc->Focus();
            else if (auto* focused = root->GetContext()->GetFocusElement()) focused->Blur();
        }
    }

    bool move(Rml::Element* item, bool reverse, std::string_view letters = {}) {
        for (int i = 0; i < menu->GetNumChildren(); ++i) {
            if (!item) item = reverse ? menu->GetLastChild() : menu->GetFirstChild();
            if (!item->HasAttribute("disabled") && (letters.empty() ||
                    Rml::StringUtilities::ToLower(item->GetAttribute<Rml::String>("aria-label", "")).find(letters) == 0)) {
                item->Focus(true);
                item->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
                return true;
            }
            item = reverse ? item->GetPreviousSibling() : item->GetNextSibling();
        }
        return false;
    }

    void ProcessEvent(Rml::Event& event) override {
        if (!opened) return;
        if (event.GetType() == "mousemove") {
            auto* item = view_elements::find_target(event, menu, "data-action");
            if (item && !item->HasAttribute("disabled") && item != root->GetContext()->GetFocusElement())
                item->Focus();
        } else if (event.GetType() == "mousedown" && !belongs_to(event.GetTargetElement(), menu)) {
            event.StopPropagation();
            close();
        } else if (event.GetType() == "textinput") {
            event.StopPropagation();
            const auto letter = Rml::StringUtilities::ToLower(event.GetParameter<Rml::String>("text", ""));
            if (letter.empty() || letter == " ") return;
            auto* focused = root->GetContext()->GetFocusElement();
            if (focused == menu) return;
            const auto now = std::chrono::steady_clock::now();
            const bool extend = !prefix.empty() && prefix != letter && now - last_letter < std::chrono::milliseconds(700);
            last_letter = now;
            if (extend) {
                prefix += letter;
                if (move(focused, false, prefix)) return;
            }
            prefix = letter;
            move(focused ? focused->GetNextSibling() : nullptr, false, prefix);
        } else if (event.GetType() == "keydown") {
            const auto key = event.GetParameter<int>("key_identifier", 0);
            if (key == Rml::Input::KI_ESCAPE || key == Rml::Input::KI_TAB) {
                event.StopPropagation();
                close();
                return;
            }
            auto* focused = root->GetContext()->GetFocusElement();
            if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER || key == Rml::Input::KI_SPACE) {
                event.StopPropagation();
                if (focused && belongs_to(focused, menu)) activate(focused);
                return;
            }
            if (key != Rml::Input::KI_UP && key != Rml::Input::KI_DOWN &&
                    key != Rml::Input::KI_HOME && key != Rml::Input::KI_END) return;
            event.StopPropagation();
            prefix.clear();
            const bool reverse = key == Rml::Input::KI_UP || key == Rml::Input::KI_END;
            Rml::Element* next = nullptr;
            if (focused && focused != menu && (key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN))
                next = reverse ? focused->GetPreviousSibling() : focused->GetNextSibling();
            move(next, reverse);
        } else if (event.GetType() == "click") {
            activate(view_elements::find_target(event, menu, "data-action"));
        }
    }

    bool activate(Rml::Element* item) {
        if (!item || !item->HasAttribute("data-action") || item->HasAttribute("disabled")) return false;
        const auto index = static_cast<std::size_t>(item->GetAttribute<int>("data-action", -1));
        if (index >= targets.size()) return false;
        auto target = std::move(targets[index]);
        close();
        return actions.invoke(target, ActionTrigger::Menu);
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

void ContextMenu::describe_accessibility(AccessibilityFrame& frame, float ratio) const {
    const auto& p = *impl_;
    if (frame.modal || !is_open() || !p.menu->IsVisible(true)) return;
    frame.controls.clear();
    frame.focused.clear();
    frame.modal = true;
    const auto clip = element_rect(p.menu, ratio);
    const auto* focus = p.root->GetContext()->GetFocusElement();
    frame.controls.emplace_back(p.owner, "", std::string(localize("Actions")), AccessibleRole::Menu, clip).focusable = true;
    if (focus == p.menu) frame.focused = p.owner;
    for (int i = 0; i < p.menu->GetNumChildren(); ++i) {
        auto* item = p.menu->GetChild(i);
        auto& action = frame.controls.emplace_back(item->GetId(), p.owner,
            item->GetAttribute<Rml::String>("aria-label", ""), AccessibleRole::MenuItem,
            intersect(clip, element_rect(item, ratio)));
        action.enabled = action.focusable = action.invokable = !item->HasAttribute("disabled");
        action.help = item->GetAttribute<Rml::String>("title", "");
        if (item->HasAttribute("aria-checked")) action.checked = item->GetAttribute<bool>("aria-checked", false);
        if (focus == item) frame.focused = action.id;
    }
}

bool ContextMenu::accessibility_request(const AccessibilityRequest& request) {
    auto& p = *impl_;
    if (!is_open() || !p.menu->IsVisible(true)) return false;
    if (request.id == p.owner) return request.action == AccessibleAction::Focus && p.menu->Focus(true);
    for (int i = 0; i < p.menu->GetNumChildren(); ++i) {
        auto* item = p.menu->GetChild(i);
        if (request.id != item->GetId()) continue;
        if (item->HasAttribute("disabled")) return false;
        if (request.action == AccessibleAction::Focus) {
            item->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
            return item->Focus(true);
        }
        if (request.action == AccessibleAction::Invoke ||
                (request.action == AccessibleAction::Toggle && item->HasAttribute("aria-checked")))
            return p.activate(item);
        return false;
    }
    return false;
}

}
