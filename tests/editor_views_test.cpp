#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/editor_tabs.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>

#include "check.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <string>

using namespace rmlui_visual;

namespace {

struct CheckedId {
    static std::set<const CheckedId*> live;
    std::string value;

    static const std::string& read(const CheckedId& id) {
        check(live.count(&id) != 0, "an ID was read after its owner was destroyed");
        return id.value;
    }
    CheckedId(std::string value = {}) : value(std::move(value)) { live.insert(this); }
    CheckedId(const CheckedId& other) : value(read(other)) { live.insert(this); }
    ~CheckedId() { live.erase(this); }
    CheckedId& operator=(const CheckedId& other) { value = read(other); return *this; }
    bool operator==(const CheckedId& other) const { return read(*this) == read(other); }
    bool operator!=(const CheckedId& other) const { return !(*this == other); }
    bool operator<(const CheckedId& other) const { return read(*this) < read(other); }
};

std::set<const CheckedId*> CheckedId::live;

struct Fixture {
    ViewLayout layout{{}};
    ActionRegistry actions;
    ContextKeyService keys;
    WorkbenchController views{layout, actions, keys};
};

ViewPaneDescriptor editor_view(std::string id, std::string title) {
    ViewPaneDescriptor view;
    view.id = std::move(id);
    view.title = std::move(title);
    view.default_area = ViewArea::Editor;
    return view;
}

bool holds(const EditorGroups<std::string>& editors, std::size_t group, const std::string& view) {
    const auto& tabs = editors.group(group).tabs;
    return std::find(tabs.begin(), tabs.end(), view) != tabs.end();
}

}

int main() {
    return run_cases("editor_views_test.cpp", {
        {"empty_split_can_receive_focus", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            const auto created = editors.split_group(0, SplitDirection::Right);
            check(created != 0 && editors.active_groups().size() == 2, "empty split setup");
            const auto menu = editor_tab_menu(editors, std::string("A"));
            check(std::any_of(menu.begin(), menu.end(), [](const auto& row) { return row.id == "focus"; }),
                "the empty split has no focus action");
            check(apply_editor_tab_action(editors, std::string("A"), 0, "focus"), "empty split refused focus");
            check(editors.focused() == created && editors.open("B") && editors.location("B") == created,
                "a new document did not open in the empty split");
        }},
        {"refused_split_preserves_group_count", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            const auto grid = editors.grid().serialize();
            const auto count = editors.group_count();
            check(editors.is_canonical_two_column(), "canonical split setup");
            check(!editors.split_with_tab("A", 1, SplitDirection::Right), "split into an unused slot succeeded");
            check(editors.group_count() == count && editors.grid().serialize() == grid && editors.focused() == 0 &&
                editors.group(0).tabs == std::vector<std::string>{"A"} && editors.group(1).tabs.empty() &&
                editors.active() == "A" && editors.is_canonical_two_column(), "a refused split changed the editors");
        }},
        {"restore_rejects_aliases_of_group_ids", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            const auto before = editors.grid().serialize();
            Grid grid("0");
            check(grid.split("0", SplitDirection::Right, "00"), "alias grid setup");
            std::vector<EditorGroups<std::string>::Group> groups{{{"A"}, "A"}, {}};
            check(!editors.restore_grid(groups, 0, {}, grid.serialize()), "aliased group IDs were accepted");
            check(editors.grid().serialize() == before && editors.group_count() == 2 &&
                editors.focused() == 0 && editors.active() == "A" && editors.group(0).tabs == std::vector<std::string>{"A"},
                "a refused restore changed the editors");
        }},
        {"bulk_close_accepts_borrowed_ids", [] {
            for (const bool others : {false, true}) {
                EditorGroups<CheckedId> editors;
                editors.open(CheckedId{"A"});
                editors.open(CheckedId{"B"});
                const auto& borrowed = editors.group(0).tabs.front();
                check(others ? editors.close_others(borrowed) : editors.close_to_right(borrowed), "bulk close failed");
                check(editors.active().value == "A" && editors.group(0).tabs.size() == 1, "wrong survivor");
            }
        }},
        {"split_accepts_borrowed_ids", [] {
            for (const bool with_tab : {false, true}) {
                EditorGroups<CheckedId> editors;
                editors.open(CheckedId{"A"});
                editors.open(CheckedId{"B"});
                editors.split_group(0, SplitDirection::Right);
                const auto& borrowed = editors.active();
                if (with_tab) check(editors.split_with_tab(borrowed, 0, SplitDirection::Down), "split failed");
                else check(editors.split_group(0, SplitDirection::Down, borrowed) == 2, "split failed");
                check(editors.active().value == "B" && editors.location(CheckedId{"B"}) == 2, "wrong moved tab");
            }
        }},
        {"editor_views_open_in_groups_not_in_the_layout", [] {
            Fixture f;
            ViewPaneDescriptor view;
            view.id = "viewport";
            view.title = "Viewport";
            view.default_area = ViewArea::Editor;
            f.views.register_view(view);
            check(!f.layout.has_view("viewport") && f.views.editors().group(0).tabs.size() == 1,
                "editor view placement");
            check(f.views.editors().group(0).selected == "viewport", "the opened view is not selected");
            auto hidden = editor_view("notes", "Notes");
            hidden.open_by_default = false;
            f.views.register_view(hidden);
            check(f.views.editors().group(0).tabs.size() == 1, "a view without open_by_default opened");
            check(f.views.open_editor("notes") && f.views.editors().group(0).selected == "notes",
                "open_editor did not open and select the view");
            check(f.views.open_editor("viewport") && f.views.editors().group(0).tabs.size() == 2 &&
                f.views.editors().group(0).selected == "viewport", "open_editor did not select the open tab");
            check(!f.views.open_editor("missing"), "open_editor opened an unregistered view");
        }},
        {"a_single_tab_splits_through_its_duplicate", [] {
            Fixture f;
            int closed = 0;
            auto view = editor_view("viewport", "Viewport");
            view.duplicate = [&f, &closed]() -> std::optional<std::string> {
                auto copy = editor_view("viewport.2", "Viewport");
                copy.on_close = [&f, &closed] {
                    ++closed;
                    f.views.unregister_view("viewport.2");
                };
                f.views.register_view(std::move(copy));
                return std::string("viewport.2");
            };
            f.views.register_view(std::move(view));
            check(f.views.split_editor("viewport", SplitDirection::Right), "the split failed");
            const auto& editors = f.views.editors();
            const auto groups = editors.active_groups();
            check(groups.size() == 2, "the split did not give two groups");
            const auto original = editors.location("viewport"), copy = editors.location("viewport.2");
            check(original && copy && *original != *copy, "the original and its copy share a group");
            check(editors.group(*original).tabs.size() == 1 && editors.group(*copy).tabs.size() == 1,
                "a group holds more than its view");
            check(editors.focused() == *copy && editors.group(*copy).selected == "viewport.2",
                "the copy is not focused");
            check(f.views.close_editor("viewport.2") && closed == 1, "on_close did not run once");
            check(!editors.location("viewport.2") && editors.active_groups().size() == 1 &&
                holds(editors, *editors.location("viewport"), "viewport"), "closing the copy left its group");
            check(!f.views.close_editor("viewport.2") && closed == 1, "closing a closed view ran on_close");
        }},
        {"split_without_duplicate_fails", [] {
            Fixture f;
            f.views.register_view(editor_view("viewport", "Viewport"));
            check(!f.views.split_editor("viewport", SplitDirection::Down), "a lone tab split without a duplicate");
            check(f.views.editors().active_groups().size() == 1 && f.views.editors().group(0).tabs.size() == 1,
                "the failed split changed the groups");
            f.views.register_view(editor_view("notes", "Notes"));
            check(f.views.split_editor("viewport", SplitDirection::Down) &&
                f.views.editors().active_groups().size() == 2, "a group of two tabs did not split");
            check(!f.views.split_editor("missing", SplitDirection::Right), "an unknown view split");
        }},
        {"unregister_closes_the_tab", [] {
            Fixture f;
            int closed = 0;
            auto view = editor_view("viewport", "Viewport");
            view.on_close = [&closed] { ++closed; };
            f.views.register_view(std::move(view));
            f.views.register_view(editor_view("notes", "Notes"));
            check(f.views.unregister_view("viewport"), "unregister_view failed");
            check(!f.views.editors().location("viewport") && f.views.editors().group(0).tabs.size() == 1,
                "unregister_view left the tab open");
            check(closed == 0, "unregister_view ran on_close");
            check(!f.views.open_editor("viewport"), "an unregistered view opened");
        }},
    });
}
