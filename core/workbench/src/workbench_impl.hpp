#pragma once

#include "collection_view.hpp"
#include "contrast_stylesheet.hpp"
#include "default_stylesheet.hpp"
#include "quick_pick_view.hpp"
#include "rml_document.hpp"
#include "status_bar_view.hpp"
#include "title_bar_frame.hpp"
#include "window_accessibility.hpp"
#include "workbench_mounts.hpp"
#include "workbench_runtime.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/EventListener.h>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

struct Workbench::Impl final : Rml::EventListener {
    Options options;
    GLFWwindow* window;
    std::unique_ptr<TitleBarFrame> title_frame;
    TitleBarMount title_bar;
    Frame frame;
    WorkbenchSystem system;
    WindowAccessibility accessibility;
    IconInstancer icon_instancer;
    std::unique_ptr<RenderBackend> backend;
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    Rml::Element *rail_element = nullptr, *toolbar_element = nullptr, *tooltip = nullptr, *activity_element = nullptr;
    Rml::Element *toolbar_title = nullptr, *toolbar_more = nullptr;
    std::string toolbar_caption, toolbar_more_label;
    bool toolbar_extra_actions = false;
    std::vector<std::string> overflowed_tools;
    bool toolbar_fit_dirty = true;
    std::vector<Rml::Element*> buttons;
    std::vector<State> states;
    std::vector<std::string> commands;
    std::map<std::string, HeaderMount, std::less<>> headers;
    StatusBarView status;
    std::map<std::string, std::vector<Rml::Element*>, std::less<>> sashes;
    SashController sash_controller;
    struct SashMount {
        std::vector<Rml::Element*> elements;
        float scale = 0;
    };
    std::map<std::string, SashMount, std::less<>> interactive_sashes;
    std::string last_sash_active_id, last_sash_hovered_id;
    std::pair<float, float> sash_pointer{};
    float rail_placed_scale = 0;
    ActivityBarPosition activity_position = ActivityBarPosition::Side;
    SideBarPosition sidebar_position = SideBarPosition::Left;
    struct ContainerDrag {
        std::string container;
        float x = 0.f, y = 0.f;
        bool moved = false, cancelled = false;
    };
    struct ContainerDrop { ContainerPlacement placement; Rect marker; };
    std::optional<ContainerDrag> container_drag;
    std::optional<ContainerPlacement> pending_container_placement;
    std::vector<ContainerDropZone> container_drop_zones;
    std::vector<EditorDropZone> editor_drop_zones;
    std::map<std::string, BreadcrumbsMount, std::less<>> breadcrumbs;
    std::map<std::string, OverlayMount, std::less<>> overlays;
    std::optional<OverlayEvent> pending_overlay_event;
    std::map<std::string, ActionBarMount, std::less<>> action_bars;
    struct ViewDrag {
        std::string view, container;
        float x, y;
        bool moved = false, cancelled = false;
        bool editor = false;
        bool pinned = false;
    };
    struct ViewDrop { ViewPlacement placement; Rect marker; };
    std::optional<ViewDrag> view_drag;
    std::optional<ViewPlacement> pending_placement;
    std::vector<EditorTabGesture> editor_gestures;
    std::optional<std::pair<std::string, std::string>> middle_tab_press;
    std::vector<ViewDropZone> view_drop_zones;
    Rect drop_indicator;
    Rml::Element* drop_marker = nullptr;
    std::vector<ActivityItem> activities;
    std::vector<Rml::Element*> activity_buttons;
    bool activity_supplied = false;
    std::map<std::string, CollectionView, std::less<>> collections;
    std::unique_ptr<QuickPickView> quick_pick;
    std::uint64_t picker_session = 0;
    // A Menu Quick Pick opened in the frame its menu bar request was taken belongs to the menu bar.
    struct MenuSession {
        std::size_t menu = 0;
        std::uint64_t session = 0;
        std::string id, surface;
        bool escape = false;
        std::optional<std::pair<float, float>> pointer;
    };
    std::optional<std::pair<std::size_t, MenuBarRequest>> menu_request;
    std::optional<MenuSession> menu_session;
    // The focus focus_menu_bar() found, restored when the bar is left: a workbench control, or the host's focus.
    struct MenuReturn {
        std::string control;
        bool keyboard = false;
    };
    std::optional<MenuReturn> menu_return;
    bool menu_bar_return = false;
    // The frame in which a menu bar menu gave way to another, by a switch or a choice in the collapsed menu. Until
    // the next menu opens the session goes on: closing the old menu keeps the bar and the focus to return.
    std::optional<std::uint64_t> menu_handoff;
    std::uint64_t frames = 0;
    std::vector<AccessibilityRequest> picker_requests, collection_requests;
    // The live document's head up to its style element, and the host stylesheet in that element.
    std::string document_head, stylesheet;
    std::shared_ptr<const ColorTheme> color_theme;
    ColorCustomizations color_customizations;
    ResolvedColors theme_colors;
    ColorThemeType theme_type = ColorThemeType::Dark;
    // The design tokens, and what hosts put first in their content documents: the tokens and the icon rule.
    std::string theme_sheet, content_sheet;
    unsigned picker_generation = 0;
    Rml::Element* hover = nullptr;
    Rect rail, toolbar;
    float top_bar_bottom = 0;
    std::string error;
    unsigned generation = 0;
    bool claimed = false, initialized = false;
    bool focused = false, keyboard_navigation = false, toolbar_visible = true, rail_visible = true;

    Rect place_choices(const std::vector<CommandContribution>& items, const Rect& limits,
            std::optional<Rect> anchor = {}) {
        if (!quick_pick || !quick_pick->is_open()) return {};
        const auto box = quick_pick->present(frame, theme_sheet, theme_type, items, limits, anchor,
            active_menu() != nullptr);
        for (const auto& request : std::exchange(picker_requests, {})) quick_pick->accessibility_request(request);
        return box;
    }

    // The header whose view menu holds the Quick Pick, and the picker session it opened.
    struct ViewMenu {
        std::string mount;
        std::uint64_t session = 0;
        // The menu lists what the header's overflow omits, and its host keeps no state for it.
        bool overflow = false;
    };
    std::optional<ViewMenu> view_menu;

    bool view_menu_live() const {
        return view_menu && quick_pick && quick_pick->is_open() && picker_session == view_menu->session;
    }

    // Forgets a menu that lost the Quick Pick, so a header the host no longer places does not keep other menus closed.
    // Its header asks its host once to close the menu, as its own next placement would.
    void release_stale_view_menu() {
        if (!view_menu || view_menu_live()) return;
        const auto at = headers.find(view_menu->mount);
        if (at != headers.end() && !view_menu->overflow) {
            auto& header = at->second;
            const auto anchor = std::find_if(header.items.begin(), header.items.end(),
                [](const auto& item) { return item.is_menu() && !item.is_overflow() && item.selected; });
            if (anchor != header.items.end() && header.commands.size() < 32) header.commands.push_back(anchor->id);
            header.menu_refused = true;
        }
        view_menu.reset();
    }

    // Shows a header's menu entries in the Quick Pick's menu presentation, anchored under its selected Menu item. When
    // another menu or picker holds the Quick Pick, or the anchor is hidden, the header asks its host once to close the
    // menu, so one menu is open at a time. Closing the popup elsewhere does the same.
    void sync_view_menu(Workbench& self, std::string_view mount) {
        auto& header = headers.find(mount)->second;
        const bool owner = view_menu && view_menu->mount == mount;
        const bool live = owner && view_menu_live();
        if (owner && view_menu->overflow) {
            const auto more = std::find_if(header.items.begin(), header.items.end(),
                [](const auto& item) { return item.is_overflow(); });
            const auto box = more == header.items.end() ? Rect{} :
                button_bounds(header.buttons[static_cast<std::size_t>(more - header.items.begin())]);
            const auto entries = overflow_entries(header);
            if (live && box.width > 0 && box.height > 0 && !entries.empty()) {
                place_choices(entries, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, box);
                return;
            }
            if (live) self.close_quick_pick();
            view_menu.reset();
            return;
        }
        if (header.menu.empty()) {
            if (live) self.close_quick_pick();
            if (owner) view_menu.reset();
            header.menu_refused = false;
            return;
        }
        const auto anchor = std::find_if(header.items.begin(), header.items.end(),
            [](const auto& item) { return item.is_menu() && !item.is_overflow() && item.selected; });
        const auto box = anchor == header.items.end() ? Rect{} :
            button_bounds(header.buttons[static_cast<std::size_t>(anchor - header.items.begin())]);
        if (!live) {
            if (owner) view_menu.reset();
            else release_stale_view_menu();
            // A blocked frame defers the popup until input returns.
            if (header.menu_refused || (!owner && frame.blocked)) return;
            const bool available = !owner && !self.quick_pick_open() && !view_menu && box.width > 0 && box.height > 0;
            if (!available) {
                if (anchor != header.items.end() && header.commands.size() < 32)
                    header.commands.push_back(anchor->id);
                header.menu_refused = true;
                return;
            }
            self.open_quick_pick({anchor->title, {}, QuickPickPresentation::Menu});
            view_menu = ViewMenu{std::string(mount), picker_session};
        }
        // The tabs the row omits come first, containers before views, so every one stays reachable. A menu shows a
        // category change as a separator, never as text.
        std::vector<CommandContribution> entries;
        entries.reserve(header.items.size() + header.menu.size());
        for (const bool containers : {true, false})
            for (std::size_t i = 0; i < header.items.size(); ++i) {
                const auto& item = header.items[i];
                const bool tab = containers ? !item.container_tab().empty() :
                    !item.view_tab().empty() && !item.stack_section();
                if (!tab || !header.buttons[i]->IsClassSet("overflowed")) continue;
                CommandContribution entry{item.id, item.title, "tabs", {}, item.enabled};
                entry.checked = item.selected;
                entries.push_back(entry);
            }
        const std::string_view group = entries.empty() ? std::string_view{} : "actions";
        for (const auto& item : header.menu) {
            CommandContribution entry{item.id, item.title, group, {}, item.enabled};
            entry.disabled_reason = item.disabled_reason;
            entry.checked = item.selected;
            entries.push_back(entry);
        }
        if (box.width > 0 && box.height > 0)
            place_choices(entries, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, box);
    }

    // Resolves the theme that next selects. A changed sheet replaces the one at the front of the live document's
    // style sheets in place, and the Quick Pick takes it when next presented. Returns whether the sheet changed.
    bool use_theme(const Frame& next) {
        auto active = active_theme(color_theme.get(), color_customizations, next);
        auto sheet = design_tokens_stylesheet(active.colors, active.type, !backend || backend->supports_layers());
        const bool changed = sheet != theme_sheet || active.type != theme_type;
        if (changed && document)
            replace_style_sheets(*document, document_head + workbench_style(sheet, stylesheet) + "</head>");
        theme_colors = std::move(active.colors);
        if (!changed) return false;
        theme_sheet = std::move(sheet);
        content_sheet = theme_sheet + icon_stylesheet;
        theme_type = active.type;
        if (!document) return true;
        apply_theme_type(*document, theme_type);
        // The contrast classes can change borders, so placed regions measure again.
        toolbar_fit_dirty = true;
        for (auto& [mount, header] : headers) header.placed_scale = header.measured_scale = 0;
        for (auto& [mount, bc] : breadcrumbs) bc.placed_scale = 0;
        for (auto& [id, ov] : overlays) ov.placed_scale = 0;
        for (auto& [mount, bar] : action_bars) bar.placed_scale = 0;
        return true;
    }

    Impl(GLFWwindow* window, Options configuration)
        : options(std::move(configuration)), window(window), system(window, options.log), accessibility(window),
          icon_instancer(options.build_icon, frame.icon_revision), states(options.controls.size()) {
        use_theme(frame);
    }

    static std::unique_ptr<Impl> create(GLFWwindow* window, Options options) {
        if (!window) throw std::invalid_argument("A GLFW window is required");
        return std::make_unique<Impl>(window, std::move(options));
    }

    ~Impl() {
        // Restoring the native frame resizes the window, and GLFW's size callbacks must not reach a half-destroyed
        // workbench.
        title_frame.reset();
        quick_pick.reset();
        if (initialized) Rml::Shutdown();
        backend.reset();
        if (claimed) {
            Rml::SetRenderInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            runtime_in_use = false;
        }
    }

    bool visible(std::size_t index) const {
        return buttons[index] && states[index].visible && buttons[index]->IsVisible(true) &&
            (options.controls[index].section != Section::Toolbar || toolbar_visible);
    }

    std::optional<std::size_t> find_control(std::string_view id) const {
        const auto& controls = options.controls;
        const auto found = std::find_if(controls.begin(), controls.end(), [&](const auto& control) { return control.id == id; });
        if (found == controls.end()) return {};
        return static_cast<std::size_t>(found - controls.begin());
    }

    Rml::Element* find_button(std::string_view id) const {
        if (const auto index = find_control(id)) return visible(*index) ? buttons[*index] : nullptr;
        if (auto* item = status.element(id, true)) return item;
        if (id == toolbar_overflow_id && toolbar_more && toolbar_more->IsVisible(true)) return toolbar_more;
        for (auto* button : activity_buttons) if (button && button->GetId() == id) return button;
        if (title_bar.visible) {
            for (auto* button : {title_bar.minimize, title_bar.maximize, title_bar.close})
                if (button->GetId() == id) return button->IsVisible(true) ? button : nullptr;
            for (auto* button : title_bar.layout_buttons) if (button->GetId() == id) return button;
            for (std::size_t i = 0; i <= title_bar.menu_titles.size(); ++i) {
                auto* title = title_bar.menu_title(i);
                if (title && title->GetId() == id) return title->IsVisible(true) ? title : nullptr;
            }
        }
        for (const auto& [mount, header] : headers) {
            if (!header.visible) continue;
            for (auto* button : header.buttons) if (button && button->GetId() == id) return button;
        }
        for (const auto& [mount, bc] : breadcrumbs) {
            if (!bc.visible) continue;
            for (auto* button : bc.buttons) if (button && button->GetId() == id) return button;
        }
        for (const auto& [oid, ov] : overlays) {
            if (!ov.visible) continue;
            for (auto* button : ov.buttons) if (button && button->GetId() == id) return button;
        }
        for (const auto& [mount, bar] : action_bars) {
            if (!bar.visible) continue;
            for (auto* button : bar.buttons) if (button && button->GetId() == id) return button;
        }
        return nullptr;
    }

    // A list draws its focused state only while the workbench has keyboard focus, so an open Quick Pick, a blocking
    // host dialog or the host's own focus shows it inactive, as VS Code's lists are when focus leaves them.
    void sync_list_focus() {
        const bool active = focused && !frame.blocked && !(quick_pick && quick_pick->is_open());
        bool changed = false;
        for (auto& [mount, collection] : collections) changed |= collection.sync_focus(active);
        if (changed) context->Update();
    }

    void show_keyboard_navigation(bool visible) {
        if (keyboard_navigation == visible) return;
        keyboard_navigation = visible;
        document->SetClass("keyboard-navigation", visible);
    }

    bool focus_button(Rml::Element* button, bool keyboard = true) {
        if (!button || frame.blocked || button->HasAttribute("disabled") ||
            !button->IsVisible(true) || !button->Focus(keyboard)) return false;
        if (keyboard) button->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
        focused = true;
        show_keyboard_navigation(keyboard);
        hover = button;
        return true;
    }

    MenuSession* active_menu() {
        const bool open = menu_session && quick_pick && quick_pick->is_open() &&
            menu_session->session == picker_session;
        return open ? &*menu_session : nullptr;
    }

    void request_menu(std::size_t index, bool keyboard) {
        const auto anchor = button_bounds(title_bar.shown_title(index));
        if (frame.blocked || anchor.width <= 0 || anchor.height <= 0) return;
        const bool all = index >= title_bar.menus.size();
        menu_request.emplace(index, MenuBarRequest{all ? std::string() : title_bar.menus[index].id,
            all ? std::string(menu_bar_surface) : title_bar.menus[index].surface, anchor, keyboard});
    }

    std::optional<std::size_t> focused_menu() const {
        return focused && title_bar.visible ? title_bar.menu_at(context->GetFocusElement()) : std::nullopt;
    }

    // Keys on a focused menu title: Left and Right move between titles, Down, Enter and Space request the menu, and
    // Escape leaves the bar. Returns whether the title took the input.
    bool menu_bar_key(const Input& input) {
        const auto index = focused_menu();
        if (!index) return false;
        const auto navigation = input.collection_navigation;
        const auto count = title_bar.menus.size();
        if (navigation == CollectionNavigation::Left || navigation == CollectionNavigation::Right) {
            const auto step = navigation == CollectionNavigation::Right ? 1 : count - 1;
            if (!title_bar.collapsed) focus_button(title_bar.menu_title((*index + step) % count));
            return true;
        }
        if (navigation == CollectionNavigation::Next || input.enter || input.space) {
            request_menu(*index, true);
            return true;
        }
        if (input.escape) {
            leave_menu_bar();
            return true;
        }
        return navigation != CollectionNavigation::None;
    }

    // Leaves the bar for the focus focus_menu_bar() found: a workbench control, or the host, which
    // take_menu_bar_return() tells.
    void leave_menu_bar() {
        if (focused_menu()) {
            context->GetFocusElement()->Blur();
            focused = false;
            show_keyboard_navigation(false);
        }
        const auto saved = std::exchange(menu_return, std::nullopt);
        if (!saved || (!saved->control.empty() && restore_button(saved->control, saved->keyboard))) return;
        menu_bar_return = true;
    }

    void open_picker(QuickPickPrompt prompt, bool keyboard) {
        if (view_drag || container_drag) {
            if (view_drag) view_drag->cancelled = true;
            if (container_drag) container_drag->cancelled = true;
            context->ProcessMouseButtonUp(0, 0);
            view_drag.reset();
            container_drag.reset();
            indicate_drop({});
        }
        if (sash_controller.active() || !sash_controller.hovered_id().empty()) {
            sash_controller.clear_active();
            sync_sash_classes(true);
        }
        if (!quick_pick || picker_generation != generation) {
            quick_pick.reset();
            const auto family =
                options.fonts.empty() ? std::string_view{} : std::string_view(options.fonts.front().family);
            system.diagnostic.clear();
            system.loading = true;
            try {
                auto picker = std::make_unique<QuickPickView>(family, stylesheet, theme_sheet, theme_type);
                if (!system.diagnostic.empty())
                    throw std::runtime_error("Invalid Quick Pick resources: " + system.diagnostic);
                quick_pick = std::move(picker);
                picker_generation = generation;
            } catch (...) {
                system.loading = false;
                throw;
            }
            system.loading = false;
        }
        quick_pick->open(prompt, ++picker_session, keyboard);
        menu_session.reset();
        title_bar.set_open({});
        hover = nullptr;
        tooltip->SetProperty("display", "none");
        document->SetClass("keyboard-navigation", false);
        sync_list_focus();
    }

    void fit_toolbar() {
        if (!toolbar_fit_dirty || !toolbar_visible) return;
        toolbar_fit_dirty = false;
        const bool compact = !toolbar_more_label.empty();
        auto* focus = context->GetFocusElement();
        toolbar_element->SetClass("compact-toolbar", compact);
        overflowed_tools.clear();
        toolbar_title->SetProperty("display", "none");
        toolbar_more->SetProperty("display", "none");
        for (std::size_t i = 0; i < buttons.size(); ++i)
            if (buttons[i] && options.controls[i].section == Section::Toolbar) buttons[i]->SetClass("overflowed", false);
        if (!compact) { context->Update(); return; }

        if (!toolbar_caption.empty()) {
            toolbar_title->SetInnerRML(escaped(toolbar_caption));
            toolbar_title->SetAttribute("aria-label", toolbar_caption);
            toolbar_title->RemoveProperty("display");
        }
        apply_state(toolbar_more, {}, {toolbar_more_label, !frame.blocked}, true);
        toolbar_more->RemoveProperty("width");
        context->Update();
        const float available = toolbar_element->GetBox().GetSize(Rml::BoxArea::Content).x;
        const float title_room = std::min(available * .32f, toolbar_title_max_dp * frame.scale * frame.framebuffer_scale);
        const float title_width = toolbar_caption.empty() ? 0.f : std::min(title_room,
            static_cast<float>(Rml::ElementUtilities::GetStringWidth(toolbar_title, toolbar_caption)) +
                design_metric(*toolbar_title, "--space-3") * frame.scale * frame.framebuffer_scale);
        set_px(toolbar_title, "width", std::max(1.f, title_width));
        const float more_width = toolbar_more->GetBox().GetSize(Rml::BoxArea::Margin).x;

        std::vector<std::size_t> candidates;
        float required = title_width;
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            if (options.controls[i].section != Section::Toolbar || !visible(i)) continue;
            candidates.push_back(i);
            required += buttons[i]->GetBox().GetSize(Rml::BoxArea::Margin).x;
        }
        if (required > available || toolbar_extra_actions) {
            // The active tool gets first claim on space. The visible controls
            // still follow the application's original order in the document.
            std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b) {
                const auto rank = [&](auto i) { return std::pair{!states[i].selected, options.controls[i].overflow_priority}; };
                return rank(a) < rank(b);
            });
            float remaining = available - title_width - more_width;
            for (const auto i : candidates) {
                const float width = buttons[i]->GetBox().GetSize(Rml::BoxArea::Margin).x;
                if (width <= remaining) remaining -= width;
                else {
                    buttons[i]->SetClass("overflowed", true);
                    overflowed_tools.push_back(options.controls[i].id);
                }
            }
            if (available < title_width + more_width) toolbar_title->SetProperty("display", "none");
            if (more_width > available) set_px(toolbar_more, "width", std::max(1.f, available));
        } else toolbar_more->SetProperty("display", "none");
        context->Update();
        if (focused && belongs_to(focus, toolbar_element) && !focus->IsVisible(true)) {
            if (!focus_button(toolbar_more, keyboard_navigation))
                for (auto* button : buttons)
                    if (belongs_to(button, toolbar_element) && focus_button(button, keyboard_navigation)) break;
        }
    }

    void sync_activity(bool blocked) {
        for (std::size_t i = 0; i < activities.size(); ++i)
            apply_state(activity_buttons[i], {}, {activities[i].title, !blocked, activities[i].selected, true}, true);
    }

    CollectionView& collection_mount(std::string_view mount) {
        if (!mount.empty() && !valid_id(mount)) throw std::invalid_argument("Invalid collection mount ID");
        auto [at, inserted] = collections.try_emplace(std::string(mount));
        if (inserted) {
            try { at->second.attach(*document, mount, frame); }
            catch (...) { collections.erase(at); throw; }
        }
        return at->second;
    }

    void sync_collection_rows() {
        bool changed = false;
        for (auto& [mount, collection] : collections) changed |= collection.sync_rows();
        if (changed) context->Update();
    }

    bool restore_button(std::string_view id, bool keyboard, bool reveal_collection = true) {
        if (id.empty()) return false;
        if (focus_button(find_button(id), keyboard)) return true;
        for (auto& [mount, collection] : collections) {
            if (!collection.focus(id, keyboard, reveal_collection)) continue;
            focused = true;
            show_keyboard_navigation(keyboard);
            return true;
        }
        return false;
    }

    Rect element_bounds(Rml::Element* element) const {
        return element_rect(element, frame.framebuffer_scale);
    }

    Rect bounds(std::size_t index) const { return visible(index) ? element_bounds(buttons[index]) : Rect{}; }

    Rect button_bounds(Rml::Element* button) const {
        if (!button || !button->IsVisible(true)) return {};
        const auto rect = element_bounds(button);
        if (belongs_to(button, toolbar_element)) return intersect(rect, element_bounds(toolbar_element));
        if (activity_element && belongs_to(button, activity_element))
            return intersect(rect, element_bounds(activity_element));
        for (const auto& [mount, header] : headers)
            if (header.visible && belongs_to(button, header.root)) return intersect(rect, element_bounds(header.root));
        return rect;
    }

    void submit_collection_accessibility(CollectionView& view) {
        for (auto& request : collection_requests) {
            if (!request.id.empty() && view.accessibility_request(request)) {
                context->Update();
                focused = true;
                show_keyboard_navigation(true);
                request.id.clear();
                // Collection interactions are delivered one at a time.
                if (request.action != AccessibleAction::Focus) break;
            }
        }
    }

    struct HeaderHit { const ViewHeaderItem* item = nullptr; Rect bounds; std::string_view mount; };

    HeaderHit header_at(const Rml::Element* target) const {
        for (const auto& [mount, header] : headers) {
            if (!header.visible || !belongs_to(target, header.root)) continue;
            for (std::size_t i = 0; i < header.items.size(); ++i) {
                if (!header.items[i].enabled || !belongs_to(target, header.buttons[i])) continue;
                const auto rect = button_bounds(header.buttons[i]);
                if (rect.width > 0 && rect.height > 0) return {&header.items[i], rect, mount};
            }
        }
        return {};
    }

    HeaderHit header_at(float x, float y) const {
        const auto hit = header_at(context->GetHoverElement());
        return point_in(hit.bounds, x, y) ? hit : HeaderHit{};
    }

    bool editor_drag_valid(const ViewDrag& drag) const {
        const auto at = headers.find(drag.container);
        return at != headers.end() && at->second.visible &&
            std::any_of(at->second.items.begin(), at->second.items.end(), [&](const auto& item) {
                return item.enabled && item.draggable && item.editor_tab() == drag.view && item.pinned == drag.pinned;
            });
    }

    std::optional<ContainerDrop> container_drop_at(const ViewLayout& layout, float x, float y) const {
        const auto& drag = *container_drag;
        for (std::size_t i = 0; i < activity_buttons.size() && i < activities.size(); ++i) {
            const auto b = button_bounds(activity_buttons[i]);
            if (b.width <= 0.f || b.height <= 0.f || !point_in(b, x, y)) continue;
            const auto& target_id = activities[i].id;
            if (target_id == drag.container) return {};
            const auto target_area = layout.container_area(target_id);
            if (!target_area) continue;
            const bool horizontal = activity_position == ActivityBarPosition::Top;
            const bool after = horizontal ? x >= b.x + b.width * 0.5f : y >= b.y + b.height * 0.5f;
            ContainerPlacement placement{drag.container, *target_area, target_id, after};
            if (layout.can_place_container(placement)) {
                auto marker = b;
                if (horizontal) {
                    if (after) marker.x += marker.width;
                    marker.width = std::max(2.f, 2.f * frame.scale);
                } else {
                    if (after) marker.y += marker.height;
                    marker.height = std::max(2.f, 2.f * frame.scale);
                }
                return ContainerDrop{std::move(placement), marker};
            }
        }
        for (const auto& zone : container_drop_zones) {
            if (!point_in(zone.bounds, x, y)) continue;
            ContainerPlacement placement{drag.container, zone.area, {}, false};
            if (layout.can_place_container(placement))
                return ContainerDrop{std::move(placement), zone.bounds};
        }
        return {};
    }

    std::string_view activity_at(float x, float y) const {
        for (std::size_t i = 0; i < activity_buttons.size() && i < activities.size(); ++i) {
            if (point_in(button_bounds(activity_buttons[i]), x, y)) return activities[i].id;
        }
        return {};
    }

    bool sync_sash_classes(bool force = false) {
        const auto active_id = sash_controller.active_id();
        const auto hovered_id = sash_controller.hovered_id();
        if (!force && active_id == last_sash_active_id && hovered_id == last_sash_hovered_id)
            return false;
        last_sash_active_id = active_id;
        last_sash_hovered_id = hovered_id;
        for (const auto& [mount, list] : sash_controller.mounts()) {
            const auto it = interactive_sashes.find(mount);
            if (it == interactive_sashes.end()) continue;
            auto& elements = it->second.elements;
            for (std::size_t i = 0; i < list.size() && i < elements.size(); ++i) {
                elements[i]->SetClass("active", list[i].id == active_id);
                elements[i]->SetClass("hovered", list[i].id == hovered_id);
            }
        }
        return true;
    }

    std::optional<ViewDrop> drop_at(const ViewLayout& layout, float x, float y) const {
        const auto& drag = *view_drag;
        if (const auto hit = header_at(x, y); hit.item) {
            const auto anchor = hit.item->view_tab();
            const auto container = anchor.empty() ? hit.item->container_tab() : layout.container(anchor);
            if (!container.empty()) {
                const bool vertical = hit.item->stack_section();
                const bool after = vertical ? y >= hit.bounds.y + hit.bounds.height / 2 : x >= hit.bounds.x + hit.bounds.width / 2;
                ViewPlacement placement{drag.view, std::string(container), std::string(anchor), after};
                if (layout.can_place_view(placement)) {
                    auto marker = hit.bounds;
                    if (vertical) {
                        if (after) marker.y += marker.height;
                        marker.height = std::max(2.f, 2 * frame.scale);
                    } else if (!anchor.empty()) {
                        if (after) marker.x += marker.width;
                        marker.width = std::max(2.f, 2 * frame.scale);
                    }
                    return ViewDrop{std::move(placement), marker};
                }
                if (container == drag.container) return {};
            }
        }
        for (const auto& zone : view_drop_zones) {
            if (!point_in(zone.bounds, x, y)) continue;
            ViewPlacement placement{drag.view, zone.container, {}};
            if (layout.can_place_view(placement)) return ViewDrop{std::move(placement), zone.bounds};
            if (zone.home_area) {
                placement.container = layout.home_in(drag.view, *zone.home_area);
                if (layout.can_place_view(placement)) return ViewDrop{std::move(placement), zone.bounds};
            }
        }
        return {};
    }

    void indicate_drop(Rect box) {
        drop_indicator = box;
        if (!options.render_drop_indicator) return;
        if (box.width <= 0 || box.height <= 0) {
            if (drop_marker) drop_marker->SetProperty("display", "none");
            return;
        }
        if (!drop_marker) {
            auto marker = document->CreateElement("div");
            marker->SetClass("workbench-view-drop", true);
            drop_marker = document->AppendChild(std::move(marker));
        }
        drop_marker->RemoveProperty("display");
        place(drop_marker, box, frame.framebuffer_scale);
    }

    void observe_button(const Rml::Event& event, Rml::Element* button, std::vector<std::string>& pending,
            std::string_view command) {
        const auto& type = event.GetType();
        if (type == "click" && !frame.blocked && !button->HasAttribute("disabled") &&
            button->IsVisible(true) && pending.size() < 32 &&
            !(view_drag && (view_drag->moved || view_drag->cancelled)) &&
            !(container_drag && (container_drag->moved || container_drag->cancelled))) pending.emplace_back(command);
        if (type == "mouseover" || type == "focus") hover = button;
        if ((type == "mouseout" || type == "blur") && hover == button) hover = nullptr;
    }

    void act_on_window(Rml::Element* button) {
        if (button == title_bar.minimize) glfwIconifyWindow(window);
        else if (button == title_bar.maximize && glfwGetWindowAttrib(window, GLFW_MAXIMIZED)) glfwRestoreWindow(window);
        else if (button == title_bar.maximize) glfwMaximizeWindow(window);
        else if (button == title_bar.close) glfwSetWindowShouldClose(window, GLFW_TRUE);
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetCurrentElement() != document) return;
        if (auto* item = status.handle(event)) {
            const auto& type = event.GetType();
            if (type == "mouseover" || type == "focus") hover = item;
            if ((type == "mouseout" || type == "blur") && hover == item) hover = nullptr;
            return;
        }
        for (auto& [mount, collection] : collections)
            if (collection.handle(event)) {
                hover = nullptr;
                return;
            }
        for (auto* target = event.GetTargetElement(); target && target != document;
             target = target->GetParentNode()) {
            if (target == toolbar_title && (event.GetType() == "mouseover" || event.GetType() == "mouseout")) {
                hover = event.GetType() == "mouseover" ? target : nullptr;
                return;
            }
            if (target->GetTagName() != "button") continue;
            if (title_bar.owns(target)) {
                const auto& type = event.GetType();
                if (const auto menu = title_bar.menu_at(target)) {
                    if (type == "click" && !frame.blocked) request_menu(*menu, false);
                    if (type == "mouseover" || type == "focus") hover = target;
                    if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                    return;
                }
                const auto at = std::find(title_bar.layout_buttons.begin(), title_bar.layout_buttons.end(), target);
                if (at != title_bar.layout_buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - title_bar.layout_buttons.begin());
                    observe_button(event, target, commands, title_bar.layout_ids[index]);
                    return;
                }
                if (type == "click" && target->IsVisible(true)) act_on_window(target);
                if (type == "mouseover" || type == "focus") hover = target;
                if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                return;
            }
            if (target == toolbar_more || std::find(buttons.begin(), buttons.end(), target) != buttons.end() ||
                std::find(activity_buttons.begin(), activity_buttons.end(), target) != activity_buttons.end()) {
                observe_button(event, target, commands, target->GetId());
                return;
            }
            for (auto& [mount, header] : headers) {
                if (!header.visible || !belongs_to(target, header.root)) continue;
                const auto at = std::find(header.buttons.begin(), header.buttons.end(), target);
                if (at != header.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - header.buttons.begin());
                    observe_button(event, target, header.commands, header.items[index].id);
                    return;
                }
            }
            for (auto& [mount, bc] : breadcrumbs) {
                if (!bc.visible || !belongs_to(target, bc.root)) continue;
                const auto at = std::find(bc.buttons.begin(), bc.buttons.end(), target);
                if (at != bc.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - bc.buttons.begin());
                    const auto& type = event.GetType();
                    if (type == "click" && !frame.blocked && !target->HasAttribute("disabled"))
                        bc.activated = bc.items[index].id;
                    if (type == "mouseover" || type == "focus") hover = target;
                    if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                    return;
                }
            }
            for (auto& [oid, ov] : overlays) {
                if (!ov.visible || !belongs_to(target, ov.root)) continue;
                const auto at = std::find(ov.buttons.begin(), ov.buttons.end(), target);
                if (at != ov.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - ov.buttons.begin());
                    const auto& type = event.GetType();
                    if (type == "click" && !frame.blocked && !target->HasAttribute("disabled")) {
                        const auto& act = ov.button_actions[index];
                        pending_overlay_event = OverlayEvent{ov.spec.id, act, act.empty()};
                    }
                    if (type == "mouseover" || type == "focus") hover = target;
                    if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                    return;
                }
            }
            for (auto& [mount, bar] : action_bars) {
                if (!bar.visible || !belongs_to(target, bar.root)) continue;
                const auto at = std::find(bar.buttons.begin(), bar.buttons.end(), target);
                if (at != bar.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - bar.buttons.begin());
                    observe_button(event, target, bar.commands, bar.items[index].id);
                    return;
                }
            }
        }
    }

    void update_tooltip() {
        auto* focus = focused && keyboard_navigation ? context->GetFocusElement() : nullptr;
        auto* target = focus && focus->GetTagName() == "button" && focus->HasAttribute("aria-label") ? focus : hover;
        const auto anchor = button_bounds(target);
        if (frame.blocked || anchor.width <= 0 || anchor.height <= 0 || title_bar.menu_at(target)) {
            tooltip->SetProperty("display", "none");
            return;
        }
        const bool activity = belongs_to(target, rail_element);
        const bool view_header = !activity && !belongs_to(target, toolbar_element);
        const auto caption = target->GetAttribute<Rml::String>("aria-label", "");
        const auto help = target->GetAttribute<Rml::String>("data-help", "");
        if (caption.empty() || (view_header && help.empty() &&
                Rml::ElementUtilities::GetStringWidth(target, caption) <= target->GetBox().GetSize(Rml::BoxArea::Content).x)) {
            tooltip->SetProperty("display", "none");
            return;
        }
        tooltip->SetProperty("display", "block");
        const auto& shown = help.empty() ? caption : help;
        const auto text = target->HasAttribute("data-icons") ? label_markup(shown) : escaped(shown);
        if (tooltip->GetInnerRML() != text) tooltip->SetInnerRML(text);
        context->Update();
        const auto size = tooltip->GetBox().GetSize(Rml::BoxArea::Border);
        const auto ratio = frame.framebuffer_scale;
        const auto scale = frame.scale * ratio;
        const float top = top_bar_bottom * ratio, bottom = frame.height * ratio - size.y;
        if (bottom < top) { tooltip->SetProperty("display", "none"); return; }
        const float gap = options.toolbar_tooltip_gap * scale;
        const float above = anchor.y * ratio - size.y - gap;
        const float below = (anchor.y + anchor.height) * ratio + gap;
        const auto fits = [=](float y) { return y >= top && y <= bottom; };
        const float preferred = view_header ? above : below;
        const float alternate = view_header ? below : above;
        float y = preferred;
        if (activity) y = std::clamp((anchor.y + anchor.height / 2) * ratio - size.y / 2, top, bottom);
        else if (!fits(preferred)) {
            if (!fits(alternate)) { tooltip->SetProperty("display", "none"); return; }
            y = alternate;
        }
        const float x = activity ? (anchor.x + anchor.width) * ratio + options.activity_tooltip_gap * scale
                                 : anchor.x * ratio;
        set_px(tooltip, "left", std::max(0.f, std::min(x, frame.width * ratio - size.x)));
        set_px(tooltip, "top", y);
    }
};

} // namespace rmlui_visual
