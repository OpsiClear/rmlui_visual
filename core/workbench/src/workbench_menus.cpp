#include "workbench_impl.hpp"

#include "quick_pick_view.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

std::optional<std::size_t> menu_anchor(const HeaderMount& header, bool overflow) {
    for (std::size_t i = 0; i < header.items.size(); ++i) {
        const auto& item = header.items[i];
        if (overflow ? item.is_overflow() : item.is_menu() && !item.is_overflow() && item.selected) return i;
    }
    return {};
}

void refuse_menu(HeaderMount& header, std::optional<std::size_t> anchor) {
    if (anchor && header.commands.size() < 32) header.commands.push_back(header.items[*anchor].id);
    header.menu_refused = true;
}

// The choices a header's overflow omits: its tabs that do not fit, the selected one checked, then its actions that do
// not fit, each under its own ID so a choice dispatches like the button. A menu shows the change of group as a
// separator.
std::vector<CommandContribution> overflow_entries(const HeaderMount& header) {
    std::vector<CommandContribution> entries;
    for (const bool tabs : {true, false})
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            const bool tab = !item.editor_tab().empty() || part_tab(item);
            // In a narrow split even the active tab and its Close button can be entirely in overflow.
            const bool active_close = i && !item.editor_close().empty() && header.items[i - 1].selected &&
                header.items[i - 1].editor_tab() == item.editor_close();
            if ((tabs ? !tab : !item.is_command() && !active_close) || !header.buttons[i]->IsClassSet("overflowed")) continue;
            CommandContribution entry{item.id, item.title, tabs ? "tabs" : "actions", {}, item.enabled};
            entry.disabled_reason = item.disabled_reason;
            entry.checked = tabs && item.selected;
            entries.push_back(entry);
        }
    return entries;
}

} // namespace

Workbench::Impl::MenuSession* Workbench::Impl::active_menu() {
    const bool open = menu_session && picker_open() && menu_session->session == picker_session;
    return open ? &*menu_session : nullptr;
}

void Workbench::Impl::request_menu(std::size_t index, bool keyboard) {
    const auto anchor = button_bounds(title_bar.shown_title(index));
    if (frame.blocked || anchor.width <= 0 || anchor.height <= 0) return;
    const bool all = index >= title_bar.menus.size();
    menu_request = MenuBarRequest{all ? std::string() : title_bar.menus[index].id,
        all ? std::string(menu_bar_surface) : title_bar.menus[index].surface, anchor, keyboard};
}

std::optional<std::size_t> Workbench::Impl::focused_menu() const {
    return focused && title_bar.visible ? title_bar.menu_at(context->GetFocusElement()) : std::nullopt;
}

// Keys on a focused menu title: Left and Right move between titles, Down, Enter and Space request the menu, and
// Escape leaves the bar. Returns whether the title took the input.
bool Workbench::Impl::menu_bar_key(const Input& input) {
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

// Restore the previous control, or tell the host to take focus back.
void Workbench::Impl::leave_menu_bar() {
    if (focused_menu()) {
        context->GetFocusElement()->Blur();
        focused = false;
        sync_navigation();
    }
    const auto saved = std::exchange(menu_return, std::nullopt);
    if (!saved || restore_button(*saved, keyboard_navigation)) return;
    menu_bar_return = true;
}

std::optional<MenuBarRequest> Workbench::take_menu_bar_request() {
    return std::exchange(impl_->menu_request, std::nullopt);
}

bool Workbench::open_menu_bar_menu(const MenuBarRequest& request, QuickPickPrompt prompt) {
    auto& p = *impl_;
    const auto& bar = p.title_bar;
    const auto index = [&]() -> std::optional<std::size_t> {
        if (!bar.visible || bar.menus.empty() || p.frame.blocked) return {};
        if (request.menu.empty()) {
            if (request.surface != menu_bar_surface) return {};
            return bar.menus.size();
        }
        const auto found = std::find_if(bar.menus.begin(), bar.menus.end(),
            [&](const auto& menu) { return menu.id == request.menu; });
        if (found == bar.menus.end() || found->surface != request.surface) return {};
        return static_cast<std::size_t>(found - bar.menus.begin());
    }();
    if (!index || p.button_bounds(bar.shown_title(*index)).width <= 0) {
        // A menu that cannot open ends the session it was handed.
        if (std::exchange(p.menu_handoff, std::nullopt) && !p.active_menu()) p.leave_menu_bar();
        return false;
    }
    p.menu_handoff.reset();
    prompt.presentation = QuickPickPresentation::Menu;
    p.open_picker(std::move(prompt), request.keyboard);
    p.menu_session = Impl::MenuSession{*index, p.picker_session, request.menu, request.surface};
    p.title_bar.set_open(index);
    return true;
}

bool Workbench::focus_menu_bar() {
    auto& p = *impl_;
    if (quick_pick_open() || !p.title_bar.visible || p.title_bar.menus.empty()) return false;
    const bool entering = !p.focused_menu();
    std::string saved(focused_control());
    if (!p.focus_button(p.title_bar.shown_title(0))) return false;
    if (entering) {
        p.menu_return = std::move(saved);
        p.menu_bar_return = false;
    }
    return true;
}

bool Workbench::menu_bar_focused() const { return impl_->focused_menu().has_value(); }

bool Workbench::take_menu_bar_return() { return std::exchange(impl_->menu_bar_return, false); }

bool Workbench::Impl::view_menu_live() const {
    return view_menu && picker_open() && picker_session == view_menu->session;
}

// Forgets a menu that lost the Quick Pick, so a header the host no longer places does not keep other menus closed.
// Its header asks its host once to close the menu, as its own next placement would.
void Workbench::Impl::release_stale_view_menu() {
    if (!view_menu || view_menu_live()) return;
    const auto at = headers.find(view_menu->mount);
    if (at != headers.end() && !view_menu->overflow)
        refuse_menu(at->second, menu_anchor(at->second, false));
    view_menu.reset();
}

bool Workbench::Impl::place_overflow(Workbench& self, std::string_view mount, const HeaderMount& header) {
    const auto more = menu_anchor(header, true);
    if (!more) return false;
    const auto box = button_bounds(header.buttons[*more]);
    if (box.width <= 0 || box.height <= 0) return false;
    const auto entries = overflow_entries(header);
    if (entries.empty()) return false;
    if (!view_menu) {
        self.open_quick_pick({header.items[*more].title, {}, QuickPickPresentation::Menu});
        if (!picker_open()) return false;
        view_menu = ViewMenu{std::string(mount), picker_session, true};
    }
    place_choices(entries, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, box);
    return true;
}

// Shows a header's menu entries in the Quick Pick's menu presentation, anchored under its selected Menu item. When
// another menu or picker holds the Quick Pick, or the anchor is hidden, the header asks its host once to close the
// menu, so one menu is open at a time. Closing the popup elsewhere does the same.
void Workbench::Impl::sync_view_menu(Workbench& self, std::string_view mount, HeaderMount& header) {
    const bool owner = view_menu && view_menu->mount == mount;
    const bool live = owner && view_menu_live();
    if (owner && view_menu->overflow) {
        if (live) {
            if (place_overflow(self, mount, header)) return;
            self.close_quick_pick();
        }
        view_menu.reset();
        return;
    }
    if (header.menu.empty()) {
        if (live) self.close_quick_pick();
        if (owner) view_menu.reset();
        header.menu_refused = false;
        return;
    }
    const auto anchor = menu_anchor(header, false);
    const auto box = anchor ? button_bounds(header.buttons[*anchor]) : Rect{};
    if (!live) {
        if (owner) view_menu.reset();
        else release_stale_view_menu();
        // A blocked frame defers the popup until input returns.
        if (header.menu_refused || (!owner && frame.blocked)) return;
        const bool available = !owner && !self.quick_pick_open() && !view_menu && box.width > 0 && box.height > 0;
        if (!available) {
            refuse_menu(header, anchor);
            return;
        }
        self.open_quick_pick({header.items[*anchor].title, {}, QuickPickPresentation::Menu});
        view_menu = ViewMenu{std::string(mount), picker_session};
    }
    if (box.width <= 0 || box.height <= 0) return;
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
    place_choices(entries, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, box);
}

std::vector<std::string> Workbench::take_view_commands(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end()) return {};
    auto& header = at->second;
    // The view menu's choice arrives as its entry's ID, and a dismissal as its Menu item's ID, which closes the menu.
    if (p.view_menu && p.view_menu->mount == mount && p.view_menu_live())
        if (auto result = p.quick_pick->take_result()) {
            close_quick_pick();
            const bool overflow = std::exchange(p.view_menu, std::nullopt)->overflow;
            if (!result->dismissed()) header.commands.push_back(std::move(result->id));
            else if (!overflow) {
                if (const auto anchor = menu_anchor(header, false)) header.commands.push_back(header.items[*anchor].id);
            }
            if (!overflow) header.menu_refused = true;
        }
    return std::exchange(header.commands, {});
}

bool Workbench::open_view_header_overflow(std::string_view mount) {
    auto& p = *impl_;
    p.release_stale_view_menu();
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible || p.frame.blocked || quick_pick_open() || p.view_menu)
        return false;
    return p.place_overflow(*this, mount, at->second);
}

bool Workbench::Impl::picker_open() const { return quick_pick && quick_pick->is_open(); }

void Workbench::Impl::open_picker(QuickPickPrompt prompt, bool keyboard) {
    cancel_drag();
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
    quick_pick->open(std::move(prompt), ++picker_session, keyboard);
    for (auto& [mount, collection] : collections) collection.release_pointer();
    status.release_pointer();
    menu_session.reset();
    title_bar.set_open({});
    hover = nullptr;
    tooltip->SetProperty("display", "none");
    sync_navigation();
    sync_list_focus();
}

Rect Workbench::Impl::place_choices(const std::vector<CommandContribution>& items, const Rect& limits,
        std::optional<Rect> anchor) {
    if (!picker_open()) return {};
    const auto box = quick_pick->present(frame, theme_sheet, theme_type, items, limits, anchor,
        active_menu() != nullptr, centered_picker);
    for (const auto& request : std::exchange(picker_requests, {})) quick_pick->accessibility_request(request);
    return box;
}

void Workbench::set_quick_pick_centered(bool centered) { impl_->centered_picker = centered; }

void Workbench::open_quick_pick(QuickPickPrompt prompt) {
    auto& p = *impl_;
    if (std::exchange(p.menu_handoff, std::nullopt) && !p.active_menu()) p.leave_menu_bar();
    p.open_picker(std::move(prompt), p.keyboard_navigation);
}

bool Workbench::quick_pick_open() const { return impl_->picker_open(); }

std::uint64_t Workbench::quick_pick_session() const { return impl_->picker_session; }

void Workbench::update_quick_pick(QuickPickPrompt prompt, const QuickPickHeader& header,
        std::optional<std::string_view> query) {
    if (quick_pick_open()) impl_->quick_pick->update(std::move(prompt), header, query);
}

std::string_view Workbench::quick_pick_query() const {
    return quick_pick_open() ? impl_->quick_pick->query() : std::string_view{};
}

void Workbench::close_quick_pick() {
    auto& p = *impl_;
    if (!quick_pick_open()) return;
    const auto* menu = p.active_menu();
    const auto title = menu ? std::optional{menu->menu} : std::nullopt;
    const bool escape = menu && menu->escape;
    p.quick_pick->close();
    p.picker_requests.clear();
    p.sync_navigation();
    p.sync_list_focus();
    if (!title) return;
    // Escape returns to the menu's title, as VS Code's menu bar does. Anything else leaves the bar.
    p.menu_session.reset();
    p.title_bar.set_open({});
    if (escape) p.focus_button(p.title_bar.shown_title(*title));
    else if (!p.menu_handoff) p.leave_menu_bar();
}

// A view header's menu holds the Quick Pick until it closes, so a host's placement does not replace its entries.
float Workbench::place_quick_pick(const std::vector<CommandContribution>& items, const Rect& limits) {
    if (impl_->view_menu_live()) return 0;
    return impl_->place_choices(items, limits).height;
}

Rect Workbench::place_view_menu(const std::vector<CommandContribution>& items, const Rect& anchor, const Rect& limits) {
    if (impl_->view_menu_live()) return {};
    return impl_->place_choices(items, limits, anchor);
}

void Workbench::input_quick_pick(const QuickPickInput& input) {
    if (!quick_pick_open()) return;
    auto& p = *impl_;
    if (!input.keys.empty() || !input.text.empty()) set_focus_origin(FocusOrigin::Keyboard);
    else if (input.pointer.down || input.pointer.middle_down || input.pointer.context_click)
        set_focus_origin(FocusOrigin::Pointer);
    if (auto* menu = p.active_menu()) {
        // A menu bar menu gives way to the menu whose title the pointer moves onto or Left and Right reach.
        const auto& bar = p.title_bar;
        const std::pair point{input.pointer.x, input.pointer.y};
        const bool moved = menu->pointer && *menu->pointer != point;
        menu->pointer = point;
        std::optional<std::pair<std::size_t, bool>> next;
        for (std::size_t i = 0; moved && !bar.collapsed && i < bar.menu_titles.size(); ++i)
            if (i != menu->menu && point_in(p.button_bounds(bar.menu_titles[i]), point.first, point.second))
                next.emplace(i, false);
        const auto count = bar.menus.size();
        for (const auto key : input.keys) {
            if (key == QuickPickKey::Dismiss) {
                menu->escape = true;
                break;
            }
            if ((key == QuickPickKey::Left || key == QuickPickKey::Right) && menu->menu < count)
                next.emplace((menu->menu + (key == QuickPickKey::Right ? 1 : count - 1)) % count, true);
        }
        if (next && next->first != menu->menu) {
            p.request_menu(next->first, next->second);
            p.menu_handoff = p.frames;
            QuickPickInput dismiss;
            dismiss.pointer = Input{input.pointer.x, input.pointer.y};
            dismiss.keys = {QuickPickKey::Dismiss};
            p.quick_pick->input(dismiss);
            return;
        }
    }
    p.quick_pick->input(input);
}

std::optional<QuickPickResult> Workbench::take_quick_pick_result(bool keep_open, bool keep_on_dismiss) {
    auto& p = *impl_;
    if (!quick_pick_open() || p.view_menu_live()) return {};
    auto result = p.quick_pick->take_result();
    // A menu chosen in the collapsed menu goes on with the session.
    const auto* menu = p.active_menu();
    const auto& menus = p.title_bar.menus;
    if (result && menu && menu->menu == menus.size() && std::any_of(menus.begin(), menus.end(),
            [&](const auto& item) { return item.id == result->id; }))
        p.menu_handoff = p.frames;
    if (result && (!keep_open || (result->dismissed() && !keep_on_dismiss))) close_quick_pick();
    return result;
}

Rect Workbench::quick_pick_bounds(std::string_view id, QuickPickPart part) const {
    return quick_pick_open() ? impl_->quick_pick->bounds(id, part) : Rect{};
}

std::optional<Rect> Workbench::quick_pick_caret() const {
    return quick_pick_open() ? impl_->logical_caret() : std::nullopt;
}

void Workbench::render_quick_pick(int width, int height) {
    if (!quick_pick_open()) return;
    auto& p = *impl_;
    p.quick_pick->update_context();
    render_frame(*p.backend, width, height, [&] { p.quick_pick->render(); });
}

} // namespace rmlui_visual
