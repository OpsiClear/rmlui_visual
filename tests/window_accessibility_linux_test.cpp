#include "check.hpp"
#include "window_accessibility.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <atk/atk.h>

#include <memory>
#include <string_view>

using namespace rmlui_visual;

namespace {

using Object = std::unique_ptr<AtkObject, decltype(&g_object_unref)>;

Object child(AtkObject* parent, int index, AtkRole role) {
    Object item(atk_object_ref_accessible_child(parent, index), g_object_unref);
    check(item && atk_object_get_role(item.get()) == role, "Expected child role");
    check(atk_object_get_parent(item.get()) == parent && atk_object_get_index_in_parent(item.get()) == index,
        "Child points back to its parent and position");
    return item;
}

bool state(AtkObject* object, AtkStateType flag) {
    auto* set = atk_object_ref_state_set(object);
    const bool found = atk_state_set_contains_state(set, flag);
    g_object_unref(set);
    return found;
}

int action(AtkObject* object, std::string_view name) {
    auto* target = ATK_ACTION(object);
    for (int i = 0; i < atk_action_get_n_actions(target); ++i)
        if (name == atk_action_get_name(target, i)) return i;
    return -1;
}

AccessibilityFrame picker() {
    AccessibilityFrame frame;
    frame.modal = true;
    frame.focused = "query";
    auto& rows = frame.controls;
    rows.emplace_back("picker", "", "Find a file", AccessibleRole::Dialog, Rect{10, 8, 140, 86});
    auto& query = rows.emplace_back("query", "picker", "Search", AccessibleRole::Edit, Rect{12, 10, 136, 18});
    query.value = "caf\xc3\xa9";
    query.focusable = true;
    query.edit_bytes = 6;
    rows.emplace_back("list", "picker", "Matches", AccessibleRole::Tree, Rect{12, 30, 136, 44}).multiple = true;
    auto& row = rows.emplace_back("folder", "list", "Documents", AccessibleRole::TreeItem, Rect{14, 32, 120, 16});
    row.help = "Project files";
    row.invokable = row.focusable = true;
    row.selected = row.expanded = false;
    row.level = 1;
    rows.emplace_back("hidden", "picker", "Show hidden", AccessibleRole::CheckBox, Rect{12, 76, 90, 14}).checked = false;
    auto& status = rows.emplace_back("status", "picker", "Searching", AccessibleRole::ProgressBar, Rect{104, 76, 40, 14});
    status.live = true;
    status.range = AccessibleRange{2, 10};
    return frame;
}

void respect_host(GLFWwindow* handle) {
    auto* util = ATK_UTIL_CLASS(g_type_class_ref(ATK_TYPE_UTIL));
    const auto previous = util->get_toolkit_name;
    util->get_toolkit_name = g_get_application_name;
    bool untouched;
    {
        WindowAccessibility embedded(handle);
        untouched = !embedded.observed() && !atk_get_root() && util->get_toolkit_name == g_get_application_name;
    }
    untouched = untouched && util->get_toolkit_name == g_get_application_name;
    util->get_toolkit_name = previous;
    g_type_class_unref(util);
    check(untouched, "An embedded workbench must not claim another toolkit's ATK application");
}

void quick_pick_actions(WindowAccessibility& accessibility, AtkObject* window) {
    AccessibilityFrame frame;
    frame.modal = true;
    const Rect bounds{0, 0, 100, 50};
    frame.controls.emplace_back("picker", "", "Commands", AccessibleRole::Dialog, bounds);
    auto& button = frame.controls.emplace_back("header", "picker", "By name", AccessibleRole::Button, bounds);
    button.selected = button.invokable = true;
    frame.controls.emplace_back("results", "picker", "Results", AccessibleRole::List, bounds);
    auto& result = frame.controls.emplace_back("row", "results", "View", AccessibleRole::ListItem, bounds);
    result.checked = result.invokable = true;
    result.selected = false;
    accessibility.publish(frame, 160, 100);
    auto dialog = child(window, 0, ATK_ROLE_DIALOG);
    auto header = child(dialog.get(), 0, ATK_ROLE_PUSH_BUTTON);
    auto list = child(dialog.get(), 1, ATK_ROLE_LIST);
    auto row = child(list.get(), 0, ATK_ROLE_LIST_ITEM);
    check(action(header.get(), "select") < 0 && !atk_action_do_action(ATK_ACTION(header.get()), 1) &&
        atk_action_do_action(ATK_ACTION(header.get()), action(header.get(), "click")),
        "A selected Quick Pick header button supports invocation, not selection");
    check(action(row.get(), "toggle") < 0 && action(row.get(), "select") >= 0 &&
        atk_action_do_action(ATK_ACTION(row.get()), action(row.get(), "click")),
        "A checked single-choice result can be selected or invoked, not toggled");
    const auto requests = accessibility.take_requests();
    check(requests.size() == 2 && requests[0].id == "header" && requests[1].id == "row" &&
        requests[0].action == AccessibleAction::Invoke && requests[1].action == AccessibleAction::Invoke,
        "The Quick Pick receives its supported actions");

    frame.controls.clear();
    frame.controls.emplace_back("menu", "", "View", AccessibleRole::Menu, bounds);
    auto& command = frame.controls.emplace_back("command", "menu", "By name", AccessibleRole::MenuItem, bounds);
    command.checked = command.invokable = true;
    accessibility.publish(frame, 160, 100);
    auto menu = child(window, 0, ATK_ROLE_MENU);
    auto item = child(menu.get(), 0, ATK_ROLE_CHECK_MENU_ITEM);
    check(state(item.get(), ATK_STATE_CHECKED) && action(item.get(), "toggle") < 0 &&
        !atk_action_do_action(ATK_ACTION(item.get()), 1) &&
        atk_action_do_action(ATK_ACTION(item.get()), action(item.get(), "click")),
        "A menu checkmark conveys state without offering a separate toggle");
    const auto actions = accessibility.take_requests();
    check(actions.size() == 1 && actions[0].action == AccessibleAction::Invoke && actions[0].id == "command",
        "A checked menu entry invokes the command");
}

void verify(GLFWwindow* handle) {
    Object retained(nullptr, g_object_unref);
    {
        WindowAccessibility accessibility(handle);
        auto* root = atk_get_root();
        check(root && atk_object_get_role(root) == ATK_ROLE_APPLICATION, "ATK bridge registered an application root");
        auto window = child(root, 0, ATK_ROLE_FRAME);
        atk_object_get_n_accessible_children(window.get());
        check(accessibility.observed(), "ATK traversal requests the workbench tree");
        auto frame = picker();
        accessibility.publish(frame, 160, 100);
        auto dialog = child(window.get(), 0, ATK_ROLE_DIALOG);
        auto edit = child(dialog.get(), 0, ATK_ROLE_ENTRY);
        auto list = child(dialog.get(), 1, ATK_ROLE_TREE);
        auto row = child(list.get(), 0, ATK_ROLE_TREE_ITEM);
        auto toggle = child(dialog.get(), 2, ATK_ROLE_CHECK_BOX);
        auto progress = child(dialog.get(), 3, ATK_ROLE_PROGRESS_BAR);
        check(std::string_view(atk_object_get_name(row.get())) == "Documents" &&
            std::string_view(atk_object_get_description(row.get())) == "Project files" &&
            std::string_view(atk_object_get_accessible_id(row.get())) == "folder", "ATK identity, label and description");
        check(state(dialog.get(), ATK_STATE_MODAL) && state(list.get(), ATK_STATE_MULTISELECTABLE) &&
            state(row.get(), ATK_STATE_EXPANDABLE) && state(row.get(), ATK_STATE_SELECTABLE) &&
            !state(row.get(), ATK_STATE_EXPANDED) && state(row.get(), ATK_STATE_SHOWING), "Modal tree states");
        const bool active = glfwGetWindowAttrib(handle, GLFW_FOCUSED);
        check(state(window.get(), ATK_STATE_ACTIVE) == active && state(edit.get(), ATK_STATE_FOCUSED) == active,
            "Only the active window reports keyboard focus");
        int x, y, width, height, left, top;
        glfwGetWindowPos(handle, &left, &top);
        atk_component_get_extents(ATK_COMPONENT(row.get()), &x, &y, &width, &height, ATK_XY_SCREEN);
        check(x == left + 28 && y == top + 64 && width == 240 && height == 32, "Scaled screen bounds");
        atk_component_get_extents(ATK_COMPONENT(row.get()), &x, &y, &width, &height, ATK_XY_PARENT);
        check(x == 4 && y == 4, "Parent-relative row bounds");
        Object hit(atk_component_ref_accessible_at_point(ATK_COMPONENT(list.get()), 30, 70, ATK_XY_WINDOW), g_object_unref);
        check(hit == row, "Hit testing resolves the mounted child");
        auto* suffix = atk_text_get_text(ATK_TEXT(edit.get()), 3, -1);
        check(atk_text_get_character_count(ATK_TEXT(edit.get())) == 4 && suffix && std::string_view(suffix) == "\xc3\xa9",
            "ATK text offsets count characters instead of bytes");
        g_free(suffix);
        double current = 0;
        atk_value_get_value_and_text(ATK_VALUE(progress.get()), &current, nullptr);
        auto* range = atk_value_get_range(ATK_VALUE(progress.get()));
        check(current == 2 && range && atk_range_get_upper_limit(range) == 10, "Measured progress has a numeric range");
        atk_range_free(range);

        const auto click = action(row.get(), "click");
        check(atk_component_grab_focus(ATK_COMPONENT(row.get())) && atk_action_do_action(ATK_ACTION(row.get()), click) &&
            atk_selection_add_selection(ATK_SELECTION(list.get()), 0) &&
            atk_action_do_action(ATK_ACTION(row.get()), action(row.get(), "expand")) &&
            atk_action_do_action(ATK_ACTION(toggle.get()), action(toggle.get(), "toggle")), "ATK actions accepted");
        atk_editable_text_set_text_contents(ATK_EDITABLE_TEXT(edit.get()), "bad\n");
        atk_editable_text_set_text_contents(ATK_EDITABLE_TEXT(edit.get()), "toolong");
        atk_editable_text_set_text_contents(ATK_EDITABLE_TEXT(edit.get()), "draft");
        const auto requests = accessibility.take_requests();
        check(requests.size() == 6 && requests[0].id == "folder" && requests[0].action == AccessibleAction::Focus &&
            requests[1].action == AccessibleAction::Invoke && requests[2].action == AccessibleAction::AddSelection &&
            requests[3].action == AccessibleAction::Expand && requests[4].action == AccessibleAction::Toggle &&
            requests[4].id == "hidden" && requests[5].action == AccessibleAction::SetValue &&
            requests[5].id == "query" && requests[5].value == "draft", "Only valid requests reach the UI thread");

        auto* field = ATK_EDITABLE_TEXT(edit.get());
        atk_editable_text_set_text_contents(field, "cat");
        int cursor = 3;
        atk_editable_text_insert_text(field, "\xc3\xa9", 2, &cursor);
        atk_editable_text_insert_text(field, "s", 1, &cursor);
        check(cursor == 5, "Sequential ATK insertions advance by Unicode characters");
        atk_editable_text_delete_text(field, 0, 1);
        const auto composed = accessibility.take_requests();
        check(!composed.empty() && composed.back().value == "at\xc3\xa9s",
            "Insertions and deletion compose on the pending value before publication");
        atk_editable_text_delete_text(field, 1, 2);
        const auto after_drain = accessibility.take_requests();
        check(!after_drain.empty() && after_drain.back().value == "a\xc3\xa9s",
            "Draining the request queue does not revert edits before the next frame");

        int announcements = 0;
#if ATK_CHECK_VERSION(2, 50, 0)
        g_signal_connect(progress.get(), "notification", G_CALLBACK(+[](AtkObject*, const char* text, int priority, gpointer data) {
            if (priority == ATK_LIVE_POLITE && std::string_view(text).find("Indexing") != std::string_view::npos)
                ++*static_cast<int*>(data);
        }), &announcements);
#else
        if (g_signal_lookup("announcement", ATK_TYPE_OBJECT))
            g_signal_connect(progress.get(), "announcement", G_CALLBACK(+[](AtkObject*, const char* text, gpointer data) {
                if (std::string_view(text).find("Indexing") != std::string_view::npos) ++*static_cast<int*>(data);
            }), &announcements);
        else g_signal_connect(progress.get(), "visible-data-changed", G_CALLBACK(+[](AtkObject*, gpointer data) {
            ++*static_cast<int*>(data);
        }), &announcements);
#endif
        frame.focused = "folder";
        frame.controls[1].value = "draft";
        frame.controls[3].selected = frame.controls[3].expanded = true;
        frame.controls[4].checked = true;
        frame.controls[5].name = "Indexing";
        frame.controls[5].range->value = 4;
        accessibility.publish(frame, 160, 100);
        accessibility.publish(frame, 160, 100);
        check(announcements == 1, "Announce changed live content once, not on every render");
        check(state(row.get(), ATK_STATE_FOCUSED) == active && !state(edit.get(), ATK_STATE_FOCUSED) &&
            state(row.get(), ATK_STATE_EXPANDED) && state(toggle.get(), ATK_STATE_CHECKED) &&
            atk_selection_is_child_selected(ATK_SELECTION(list.get()), 0), "Retained ATK objects reflect the next frame");
        check(atk_selection_remove_selection(ATK_SELECTION(list.get()), 0), "Remove the selected child by selection index");
        const auto deselect = accessibility.take_requests();
        check(deselect.size() == 1 && deselect[0].id == "folder" && deselect[0].action == AccessibleAction::RemoveSelection,
            "Selection removal targets the owning row");
        check(atk_action_do_action(ATK_ACTION(row.get()), click), "Queue action before disabling the row");
        frame.controls[3].enabled = false;
        frame.controls[1].read_only = true;
        accessibility.publish(frame, 160, 100);
        auto reader = child(dialog.get(), 0, ATK_ROLE_ENTRY);
        check(state(reader.get(), ATK_STATE_READ_ONLY) && ATK_IS_TEXT(reader.get()) && !ATK_IS_EDITABLE_TEXT(reader.get()),
            "Read-only text is readable without advertising edits");
        check(!atk_action_do_action(ATK_ACTION(row.get()), click) && accessibility.take_requests().empty(),
            "Disable invalidates previously accepted and subsequent actions");
        frame.controls[3].enabled = true;
        accessibility.publish(frame, 160, 100);
        check(atk_action_do_action(ATK_ACTION(row.get()), click), "Queue action before modal replacement");
        accessibility.publish({}, 160, 100);
        accessibility.publish(frame, 160, 100);
        check(state(row.get(), ATK_STATE_DEFUNCT) && !atk_action_do_action(ATK_ACTION(row.get()), click) &&
            accessibility.take_requests().empty(), "A remounted ID cannot receive an old provider's queued or future action");
        quick_pick_actions(accessibility, window.get());
        accessibility.publish(frame, 160, 100);
        retained = child(window.get(), 0, ATK_ROLE_DIALOG);
    }
    check(!atk_get_root() && state(retained.get(), ATK_STATE_DEFUNCT), "Closing the window detaches retained nodes and the application root");
}

}

int main() {
#if GLFW_VERSION_MAJOR > 3 || GLFW_VERSION_MINOR >= 4
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
    if (!glfwInit()) { std::cerr << "GLFW requires an X11 display\n"; return 1; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    auto* handle = glfwCreateWindow(320, 200, "ATK workbench", nullptr, nullptr);
    if (!handle) { glfwTerminate(); return 1; }
    glfwFocusWindow(handle);
    glfwPollEvents();
    const int result = run_cases("window_accessibility_linux", {
        {"Existing ATK owner", [&] { respect_host(handle); }},
        {"ATK workbench", [&] { verify(handle); }}
    });
    glfwDestroyWindow(handle);
    glfwTerminate();
    return result;
}
