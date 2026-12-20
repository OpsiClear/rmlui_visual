#include "window_accessibility.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <atk/atk.h>
#include <atk-bridge.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <future>
#include <mutex>
#include <string_view>
#include <unordered_map>

namespace rmlui_visual {
namespace {

using Action = AccessibleAction;
using Role = AccessibleRole;
using States = std::uint64_t;

constexpr States bit(AtkStateType state) { return States{1} << state; }

AtkRole role_of(const AccessibleControl& c) {
    switch (c.role) {
    case Role::Group: return ATK_ROLE_PANEL;
    case Role::Toolbar: return ATK_ROLE_TOOL_BAR;
    case Role::TabList: return ATK_ROLE_PAGE_TAB_LIST;
    case Role::Tab: return ATK_ROLE_PAGE_TAB;
    case Role::Button: return c.checked ? ATK_ROLE_TOGGLE_BUTTON : ATK_ROLE_PUSH_BUTTON;
    case Role::Edit: return c.multiline ? ATK_ROLE_TEXT : ATK_ROLE_ENTRY;
    case Role::List: return ATK_ROLE_LIST;
    case Role::ListItem: return ATK_ROLE_LIST_ITEM;
    case Role::Tree: return ATK_ROLE_TREE;
    case Role::TreeItem: return ATK_ROLE_TREE_ITEM;
    case Role::Text: return ATK_ROLE_LABEL;
    case Role::Status: return ATK_ROLE_STATUSBAR;
    case Role::Dialog: return ATK_ROLE_DIALOG;
    case Role::Viewer: return ATK_ROLE_VIEWPORT;
    case Role::Menu: return ATK_ROLE_MENU;
    case Role::MenuItem: return c.checked ? ATK_ROLE_CHECK_MENU_ITEM : ATK_ROLE_MENU_ITEM;
    case Role::ProgressBar: return ATK_ROLE_PROGRESS_BAR;
    case Role::CheckBox: return ATK_ROLE_CHECK_BOX;
    case Role::MenuBar: return ATK_ROLE_MENU_BAR;
    }
    return ATK_ROLE_UNKNOWN;
}

enum Interface : unsigned {
    component = 1, window = 2, action = 4, selection = 8, text = 16, editable = 32, value = 64
};

// Quick Pick also marks active header buttons and checked commands. These
// expose state, but activating them is an invocation, not a selection or toggle.
bool selectable(const AccessibleControl& c) {
    return c.selected && (c.role == Role::ListItem || c.role == Role::TreeItem || c.role == Role::Tab);
}

bool toggleable(const AccessibleControl& c) {
    return c.checked && (c.role == Role::CheckBox || c.role == Role::Button);
}

unsigned interfaces(const AccessibleControl& c) {
    unsigned result = component;
    if (c.invokable || toggleable(c) || selectable(c) || c.expanded) result |= action;
    if (c.role == Role::List || c.role == Role::Tree || c.role == Role::TabList) result |= selection;
    if (c.role == Role::Edit) result |= c.read_only ? text : text | editable;
    if (c.range) result |= value;
    return result;
}

struct Surface {
    int x = 0, y = 0, width, height;
    bool screen, visible, active, minimized;
    const char* title;

    explicit Surface(GLFWwindow* handle) {
#if GLFW_VERSION_MAJOR > 3 || GLFW_VERSION_MINOR >= 4
        screen = glfwGetPlatform() == GLFW_PLATFORM_X11;
        title = glfwGetWindowTitle(handle);
#else
        screen = std::strstr(glfwGetVersionString(), "X11") != nullptr;
        title = g_get_application_name();
#endif
        if (!title || !*title) title = "Workbench";
        // Wayland provides local coordinates but not a global window origin.
        if (screen) glfwGetWindowPos(handle, &x, &y);
        glfwGetWindowSize(handle, &width, &height);
        visible = glfwGetWindowAttrib(handle, GLFW_VISIBLE);
        minimized = glfwGetWindowAttrib(handle, GLFW_ICONIFIED);
        active = visible && !minimized && glfwGetWindowAttrib(handle, GLFW_FOCUSED);
    }
};

struct Tree;
struct Node;

struct Object {
    AtkObject base;
    Node* node;
};

Node* node_of(void* object) { return static_cast<Object*>(object)->node; }
GType object_type(unsigned interfaces);

struct Node {
    Tree* tree;
    Node* parent;
    std::uint64_t token;
    AtkObject* object;
    AccessibleControl control{"", "", "", Role::Group, {}};
    AtkRectangle bounds{};
    States states = 0;
    int index = -1;
    bool present = false, announce = false;
    std::vector<Node*> children, next;
    std::unique_ptr<std::string> delivered_edit;

    Node(Tree* tree, Node* parent, std::uint64_t token, GType type, AtkRole role)
        : tree(tree), parent(parent), token(token), object(ATK_OBJECT(g_object_new(type, nullptr))) {
        reinterpret_cast<Object*>(object)->node = this;
        atk_object_initialize(object, nullptr);
        atk_object_set_role(object, role);
    }

    ~Node() {
        // AT-SPI leases can keep an object alive after the row or window is gone.
        reinterpret_cast<Object*>(object)->node = nullptr;
        atk_object_notify_state_change(object, ATK_STATE_DEFUNCT, true);
        g_object_unref(object);
    }

    void detach() {
        if (object) reinterpret_cast<Object*>(object)->node = nullptr;
        parent = nullptr;
        children.clear();
        next.clear();
    }

    Node* child(int i) const {
        return i >= 0 && std::size_t(i) < children.size() ? children[i] : nullptr;
    }

    void set_states(States now) {
        const auto changed = states ^ now;
        states = now;
        for (unsigned i = 0; changed >> i; ++i) {
            const auto mask = States{1} << i;
            if (changed & mask) atk_object_notify_state_change(object, i, (now & mask) != 0);
        }
    }

    void reconcile() {
        if (children != next) {
            children.swap(next);
            for (std::size_t i = 0; i < children.size(); ++i) children[i]->index = static_cast<int>(i);
            for (std::size_t i = next.size(); i-- > 0;)
                if (i >= children.size() || next[i] != children[i])
                    g_signal_emit_by_name(object, "children-changed::remove", guint(i), next[i]->object);
            for (std::size_t i = 0; i < children.size(); ++i)
                if (i >= next.size() || next[i] != children[i])
                    g_signal_emit_by_name(object, "children-changed::add", guint(i), children[i]->object);
        }
        next.clear();
    }

    void update(AccessibleControl&& incoming, AtkRectangle rect, States state);
    bool allows(Action request, std::string_view input) const;
    bool enqueue_locked(Action request, std::string input);
    bool enqueue(Action request);
    bool replace_text(int start, int end, std::string_view replacement);
};

struct Pending {
    std::uint64_t token;
    AccessibilityRequest request;
};

struct Tree {
    std::atomic_bool observed{false};
    std::mutex mutex;
    std::vector<Pending> requests;
    std::uint64_t next_token = 1;
    int x = 0, y = 0;
    bool screen = false;
    Node frame;
    Node* focused = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Node>> nodes;

    Tree(Node& application, const Surface& surface)
        : frame(this, &application, 0, object_type(component | window), ATK_ROLE_FRAME) {
        frame.control.focusable = true;
        update_window(surface);
        frame.index = static_cast<int>(application.children.size());
        application.children.push_back(&frame);
        g_signal_emit_by_name(application.object, "children-changed::add", guint(frame.index), frame.object);
        g_signal_emit_by_name(frame.object, "create");
        if (surface.active) g_signal_emit_by_name(frame.object, "activate");
    }

    ~Tree() {
        set_focus(nullptr);
        if (frame.states & bit(ATK_STATE_ACTIVE)) g_signal_emit_by_name(frame.object, "deactivate");
        g_signal_emit_by_name(frame.object, "destroy");
        auto& siblings = frame.parent->children;
        siblings.erase(siblings.begin() + frame.index);
        for (std::size_t i = frame.index; i < siblings.size(); ++i) siblings[i]->index = static_cast<int>(i);
        g_signal_emit_by_name(frame.parent->object, "children-changed::remove", guint(frame.index), frame.object);
        for (auto& [_, n] : nodes) if (n) n->detach();
        frame.detach();
    }

    void observe() {
        if (!observed && !observed.exchange(true)) glfwPostEmptyEvent();
    }

    void set_focus(Node* next) {
        if (focused == next) return;
        if (focused) focused->set_states(focused->states & ~bit(ATK_STATE_FOCUSED));
        focused = next;
        if (focused) focused->set_states(focused->states | bit(ATK_STATE_FOCUSED));
    }

    void update_window(const Surface& surface) {
        const bool moved = x != surface.x || y != surface.y;
        x = surface.x;
        y = surface.y;
        screen = surface.screen;
        auto state = bit(ATK_STATE_ENABLED) | bit(ATK_STATE_SENSITIVE) | bit(ATK_STATE_FOCUSABLE);
        if (surface.visible) state |= bit(ATK_STATE_VISIBLE);
        if (surface.visible && !surface.minimized) state |= bit(ATK_STATE_SHOWING);
        if (surface.active) state |= bit(ATK_STATE_ACTIVE);
        if (surface.minimized) state |= bit(ATK_STATE_ICONIFIED);
        const bool name = frame.control.name != surface.title;
        const bool resized = frame.bounds.width != surface.width || frame.bounds.height != surface.height;
        if (name) frame.control.name = surface.title;
        frame.bounds = {0, 0, surface.width, surface.height};
        if (frame.index < 0) { frame.states = state; return; }
        if (name) g_object_notify(G_OBJECT(frame.object), "accessible-name");
        if (moved || resized) g_signal_emit_by_name(frame.object, "bounds-changed", &frame.bounds);
        const auto changed = state ^ frame.states;
        frame.set_states(state | (frame.states & bit(ATK_STATE_FOCUSED)));
        if (changed & bit(ATK_STATE_ACTIVE)) g_signal_emit_by_name(frame.object, surface.active ? "activate" : "deactivate");
        if (changed & bit(ATK_STATE_ICONIFIED)) g_signal_emit_by_name(frame.object, surface.minimized ? "minimize" : "restore");
    }

    void publish(AccessibilityFrame& incoming, const Surface& surface, int width, int height);
};

bool Node::allows(Action request, std::string_view input) const {
    if (!control.enabled || !(tree->frame.states & bit(ATK_STATE_SHOWING))) return false;
    switch (request) {
    case Action::Focus: return control.focusable && (tree->screen || (tree->frame.states & bit(ATK_STATE_ACTIVE)));
    case Action::Invoke: return control.invokable;
    case Action::Toggle: return toggleable(control);
    case Action::Select: return selectable(control);
    case Action::AddSelection:
    case Action::RemoveSelection:
        return selectable(control) && parent->control.enabled && parent->control.multiple &&
            *control.selected == (request == Action::RemoveSelection);
    case Action::Expand: return control.expanded == false;
    case Action::Collapse: return control.expanded == true && control.can_collapse;
    case Action::SetValue:
        return control.role == Role::Edit && !control.read_only &&
            (!control.edit_bytes || input.size() <= *control.edit_bytes) &&
            (control.multiline || input.find_first_of("\r\n\t") == std::string_view::npos) &&
            g_utf8_validate(input.data(), static_cast<gssize>(input.size()), nullptr);
    }
    return false;
}

bool Node::enqueue(Action request) {
    const std::lock_guard<std::mutex> lock(tree->mutex);
    return enqueue_locked(request, {});
}

bool Node::enqueue_locked(Action request, std::string input) {
    if (!allows(request, input)) return false;
    if (request == Action::Select && control.role == Role::Tab && *control.selected) return true;
    auto& queue = tree->requests;
    if (request == Action::SetValue && !queue.empty() && queue.back().token == token &&
            queue.back().request.action == Action::SetValue) {
        queue.back().request.value = std::move(input);
        return true;
    }
    if (queue.size() >= 64) return false;
    queue.push_back({token, {request, control.id, std::move(input)}});
    if (queue.size() == 1) glfwPostEmptyEvent();
    return true;
}

AtkObject* reference(Node* node) {
    return node ? ATK_OBJECT(g_object_ref(node->object)) : nullptr;
}

void object_class(gpointer data, gpointer) {
    auto* klass = ATK_OBJECT_CLASS(data);
    klass->get_name = [](AtkObject* self) { auto* n = node_of(self); return n ? n->control.name.c_str() : ""; };
    klass->get_description = [](AtkObject* self) { auto* n = node_of(self); return n ? n->control.help.c_str() : ""; };
    klass->get_parent = [](AtkObject* self) {
        auto* n = node_of(self);
        return n && n->parent ? n->parent->object : nullptr;
    };
    klass->get_index_in_parent = [](AtkObject* self) { auto* n = node_of(self); return n ? n->index : -1; };
    klass->get_n_children = [](AtkObject* self) {
        auto* n = node_of(self);
        if (n && n->tree) n->tree->observe();
        return n ? static_cast<int>(n->children.size()) : 0;
    };
    klass->ref_child = [](AtkObject* self, int index) {
        auto* n = node_of(self);
        if (n && n->tree) n->tree->observe();
        return reference(n ? n->child(index) : nullptr);
    };
    klass->ref_state_set = [](AtkObject* self) {
        auto* n = node_of(self);
        const auto states = n ? n->states : bit(ATK_STATE_DEFUNCT);
        auto* set = atk_state_set_new();
        for (unsigned i = 0; states >> i; ++i)
            if (states & (States{1} << i)) atk_state_set_add_state(set, AtkStateType(i));
        return set;
    };
    klass->get_attributes = [](AtkObject* self) {
        AtkAttributeSet* result = nullptr;
        const auto add = [&](const char* key, char* content) {
            auto* attribute = g_new(AtkAttribute, 1);
            attribute->name = g_strdup(key);
            attribute->value = content;
            result = g_slist_prepend(result, attribute);
        };
        if (auto* n = node_of(self)) {
            if (n->control.level) add("level", g_strdup_printf("%d", *n->control.level));
            if (n->control.live) add("live", g_strdup("polite"));
        }
        return result;
    };
}

AtkRectangle extents(Node* n, AtkCoordType coordinates) {
    if (!n || (coordinates == ATK_XY_SCREEN && !n->tree->screen)) return {-1, -1, -1, -1};
    auto rect = n->bounds;
    if (coordinates == ATK_XY_SCREEN) {
        rect.x += n->tree->x;
        rect.y += n->tree->y;
    } else if (coordinates == ATK_XY_PARENT && n->parent) {
        rect.x -= n->parent->bounds.x;
        rect.y -= n->parent->bounds.y;
    }
    return rect;
}

void component_interface(gpointer data, gpointer) {
    auto* iface = static_cast<AtkComponentIface*>(data);
    iface->get_extents = [](AtkComponent* self, int* x, int* y, int* w, int* h, AtkCoordType coords) {
        const auto rect = extents(node_of(self), coords);
        *x = rect.x;
        *y = rect.y;
        *w = rect.width;
        *h = rect.height;
    };
    iface->grab_focus = [](AtkComponent* self) -> gboolean {
        auto* n = node_of(self);
        return n && n->enqueue(Action::Focus);
    };
    iface->get_layer = [](AtkComponent* self) { return ATK_IS_WINDOW(self) ? ATK_LAYER_WINDOW : ATK_LAYER_WIDGET; };
    iface->ref_accessible_at_point = [](AtkComponent* self, int x, int y, AtkCoordType coords) -> AtkObject* {
        auto* n = node_of(self);
        if (!n) return nullptr;
        const auto area = extents(n, coords);
        if (area.width <= 0 || area.height <= 0) return nullptr;
        x += n->bounds.x - area.x;
        y += n->bounds.y - area.y;
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) {
            const auto& r = (*it)->bounds;
            if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height) return reference(*it);
        }
        return nullptr;
    };
}

struct Actions {
    struct Entry { Action action; const char* name; } entries[4];
    int count = 0;

    explicit Actions(Node* node) {
        if (!node) return;
        const auto& c = node->control;
        if (c.invokable) entries[count++] = {Action::Invoke, "click"};
        if (toggleable(c)) entries[count++] = {Action::Toggle, "toggle"};
        if (selectable(c)) entries[count++] = {Action::Select, "select"};
        if (c.expanded == false) entries[count++] = {Action::Expand, "expand"};
        if (c.expanded == true && c.can_collapse) entries[count++] = {Action::Collapse, "collapse"};
    }
};

void action_interface(gpointer data, gpointer) {
    auto* iface = static_cast<AtkActionIface*>(data);
    iface->get_n_actions = [](AtkAction* self) { return Actions(node_of(self)).count; };
    iface->get_name = [](AtkAction* self, int i) {
        const Actions actions(node_of(self));
        return i >= 0 && i < actions.count ? actions.entries[i].name : nullptr;
    };
    iface->get_localized_name = iface->get_name;
    iface->get_description = [](AtkAction* self, int i) {
        auto* n = node_of(self);
        return i >= 0 && i < Actions(n).count ? n->control.help.c_str() : nullptr;
    };
    iface->do_action = [](AtkAction* self, int i) -> gboolean {
        auto* n = node_of(self);
        const Actions actions(n);
        return i >= 0 && i < actions.count && n->enqueue(actions.entries[i].action);
    };
}

Node* selected_child(Node* owner, int index) {
    if (owner && index >= 0) for (auto* child : owner->children)
        if (selectable(child->control) && *child->control.selected && index-- == 0) return child;
    return nullptr;
}

void selection_interface(gpointer data, gpointer) {
    auto* iface = static_cast<AtkSelectionIface*>(data);
    iface->get_selection_count = [](AtkSelection* self) {
        int count = 0;
        if (auto* n = node_of(self)) for (auto* child : n->children)
            count += selectable(child->control) && *child->control.selected;
        return count;
    };
    iface->is_child_selected = [](AtkSelection* self, int i) -> gboolean {
        auto* n = node_of(self);
        auto* child = n ? n->child(i) : nullptr;
        return child && selectable(child->control) && *child->control.selected;
    };
    iface->ref_selection = [](AtkSelection* self, int i) { return reference(selected_child(node_of(self), i)); };
    iface->add_selection = [](AtkSelection* self, int i) -> gboolean {
        auto* n = node_of(self);
        auto* child = n ? n->child(i) : nullptr;
        if (!child || !selectable(child->control) || !n->control.enabled || !child->control.enabled) return false;
        return child->control.selected == true || child->enqueue(n->control.multiple ? Action::AddSelection : Action::Select);
    };
    iface->remove_selection = [](AtkSelection* self, int i) -> gboolean {
        auto* child = selected_child(node_of(self), i);
        return child && child->parent->control.enabled && child->enqueue(Action::RemoveSelection);
    };
}

int characters(const std::string& s) { return static_cast<int>(g_utf8_strlen(s.c_str(), s.size())); }

void text_interface(gpointer data, gpointer) {
    auto* iface = static_cast<AtkTextIface*>(data);
    iface->get_text = [](AtkText* self, int start, int end) -> char* {
        auto* n = node_of(self);
        if (!n) return nullptr;
        const auto& input = n->control.value;
        const int size = characters(input);
        if (start < 0 || start > size || (end >= 0 && end < start)) return nullptr;
        return g_utf8_substring(input.c_str(), start, end < 0 ? size : std::min(end, size));
    };
    iface->get_character_count = [](AtkText* self) { auto* n = node_of(self); return n ? characters(n->control.value) : 0; };
    iface->get_character_at_offset = [](AtkText* self, int at) -> gunichar {
        auto* n = node_of(self);
        if (!n || at < 0 || at >= characters(n->control.value)) return 0;
        return g_utf8_get_char(g_utf8_offset_to_pointer(n->control.value.c_str(), at));
    };
}

bool Node::replace_text(int start, int end, std::string_view replacement) {
    if (start < 0 || (end != -1 && end < start)) return false;
    const std::lock_guard<std::mutex> lock(tree->mutex);
    if (start == 0 && end == -1) return enqueue_locked(Action::SetValue, std::string(replacement));

    // ATK offsets are character positions in the result of preceding edits,
    // even between the UI draining its queue and publishing the next frame.
    const auto& pending = tree->requests;
    const auto latest = std::find_if(pending.rbegin(), pending.rend(), [&](const Pending& item) {
        return item.token == token && item.request.action == Action::SetValue;
    });
    const auto& input = latest != pending.rend() ? latest->request.value :
        delivered_edit ? *delivered_edit : control.value;
    const int size = characters(input);
    if (end == -1) end = size;
    if (start > end || end > size) return false;
    const auto* first = g_utf8_offset_to_pointer(input.c_str(), start);
    const auto* last = g_utf8_offset_to_pointer(first, end - start);
    std::string result;
    result.reserve(input.size() - (last - first) + replacement.size());
    result.append(input.c_str(), first - input.c_str());
    if (!replacement.empty()) result.append(replacement);
    result.append(last);
    return enqueue_locked(Action::SetValue, std::move(result));
}

void editable_interface(gpointer data, gpointer) {
    auto* iface = static_cast<AtkEditableTextIface*>(data);
    iface->set_text_contents = [](AtkEditableText* self, const char* input) {
        if (auto* n = node_of(self); n && input) n->replace_text(0, -1, input);
    };
    iface->insert_text = [](AtkEditableText* self, const char* input, int length, int* position) {
        auto* n = node_of(self);
        if (!n || !input || !position) return;
        const auto size = std::strlen(input);
        const auto bytes = length < 0 ? size : std::size_t(length);
        if (bytes <= size && n->replace_text(*position, *position, {input, bytes}))
            *position += static_cast<int>(g_utf8_strlen(input, bytes));
    };
    iface->delete_text = [](AtkEditableText* self, int start, int end) {
        if (auto* n = node_of(self)) n->replace_text(start, end, {});
    };
}

void value_interface(gpointer data, gpointer) {
    auto* iface = static_cast<AtkValueIface*>(data);
    iface->get_value_and_text = [](AtkValue* self, double* current, char** label) {
        auto* n = node_of(self);
        const auto* range = n && n->control.range ? &*n->control.range : nullptr;
        if (current) *current = range ? range->value : 0;
        if (label) *label = n && !n->control.value.empty() ? g_strdup(n->control.value.c_str()) : nullptr;
    };
    iface->get_range = [](AtkValue* self) {
        auto* n = node_of(self);
        const auto* range = n && n->control.range ? &*n->control.range : nullptr;
        return range ? atk_range_new(0, range->maximum, nullptr) : nullptr;
    };
    // AtkObject still obtains the accessible-value property through this hook.
    iface->get_current_value = [](AtkValue* self, GValue* current) {
        if (!current) return;
        auto* n = node_of(self);
        const auto* range = n && n->control.range ? &*n->control.range : nullptr;
        g_value_init(current, G_TYPE_DOUBLE);
        g_value_set_double(current, range ? range->value : 0);
    };
}

GType object_type(unsigned flags) {
    // Interfaces are immutable on a GType. Don't advertise editable text on a
    // read-only viewer, or give passive labels a spurious Action interface.
    static GType types[128]{};
    auto& type = types[flags];
    if (type) return type;
    char name[48];
    g_snprintf(name, sizeof(name), "RmluiVisualAccessible%u", flags);
    type = g_type_register_static_simple(ATK_TYPE_OBJECT, name, sizeof(AtkObjectClass), object_class,
        sizeof(Object), nullptr, GTypeFlags(0));
    const auto add = [&](GType interface_type, GInterfaceInitFunc init) {
        const GInterfaceInfo info{init, nullptr, nullptr};
        g_type_add_interface_static(type, interface_type, &info);
    };
    if (flags & component) add(ATK_TYPE_COMPONENT, component_interface);
    if (flags & window) add(ATK_TYPE_WINDOW, nullptr);
    if (flags & action) add(ATK_TYPE_ACTION, action_interface);
    if (flags & selection) add(ATK_TYPE_SELECTION, selection_interface);
    if (flags & text) add(ATK_TYPE_TEXT, text_interface);
    if (flags & editable) add(ATK_TYPE_EDITABLE_TEXT, editable_interface);
    if (flags & value) add(ATK_TYPE_VALUE, value_interface);
    return type;
}

States control_states(const AccessibleControl& c, bool modal, const Node& frame, const AtkRectangle& rect) {
    auto flags = frame.states & bit(ATK_STATE_VISIBLE);
    if ((frame.states & bit(ATK_STATE_SHOWING)) && rect.width > 0 && rect.height > 0 &&
            rect.x < frame.bounds.width && rect.y < frame.bounds.height && rect.x + rect.width > 0 && rect.y + rect.height > 0)
        flags |= bit(ATK_STATE_SHOWING);
    if (c.enabled) flags |= bit(ATK_STATE_ENABLED) | bit(ATK_STATE_SENSITIVE);
    if (c.focusable) flags |= bit(ATK_STATE_FOCUSABLE);
    if (c.multiple) flags |= bit(ATK_STATE_MULTISELECTABLE);
    if (selectable(c)) flags |= bit(ATK_STATE_SELECTABLE);
    if (c.selected == true) flags |= bit(ATK_STATE_SELECTED);
    if (c.checked) flags |= bit(ATK_STATE_CHECKABLE);
    if (c.checked == true) flags |= bit(ATK_STATE_CHECKED);
    if (c.expanded) flags |= bit(ATK_STATE_EXPANDABLE);
    if (c.expanded == true) flags |= bit(ATK_STATE_EXPANDED);
#if ATK_CHECK_VERSION(2, 38, 0)
    if (c.expanded == false) flags |= bit(ATK_STATE_COLLAPSED);
#endif
    if (modal && (c.role == Role::Dialog || c.role == Role::Menu)) flags |= bit(ATK_STATE_MODAL);
    if (c.role == Role::Edit) {
        flags |= bit(c.read_only ? ATK_STATE_READ_ONLY : ATK_STATE_EDITABLE);
        flags |= bit(c.multiline ? ATK_STATE_MULTI_LINE : ATK_STATE_SINGLE_LINE);
    }
    return flags;
}

void Node::update(AccessibleControl&& incoming, AtkRectangle rect, States state) {
    const bool fresh = index < 0;
    const bool name = incoming.name != control.name, help = incoming.help != control.help;
    const bool changed = incoming.value != control.value;
    const bool range = incoming.range && (!control.range || incoming.range->value != control.range->value ||
        incoming.range->maximum != control.range->maximum);
    const bool moved = rect.x != bounds.x || rect.y != bounds.y || rect.width != bounds.width || rect.height != bounds.height;
    announce = incoming.live && (fresh || !control.live || name || changed || range);
    const bool selection_changed = incoming.selected != control.selected;
    std::string previous;
    if (changed && incoming.role == Role::Edit) previous = std::move(control.value);
    control = std::move(incoming);
    delivered_edit.reset();
    bounds = rect;
    present = true;
    if (fresh) {
        states = state;
        atk_object_set_accessible_id(object, control.id.c_str());
        return;
    }
    set_states(state | (states & bit(ATK_STATE_FOCUSED)));
    if (moved) g_signal_emit_by_name(object, "bounds-changed", &bounds);
    if (name) g_object_notify(G_OBJECT(object), "accessible-name");
    if (help) g_object_notify(G_OBJECT(object), "accessible-description");
    if (selection_changed && ATK_IS_SELECTION(parent->object)) g_signal_emit_by_name(parent->object, "selection-changed");
    if (changed && control.role == Role::Edit) {
        if (!previous.empty()) g_signal_emit_by_name(object, "text-remove", 0, characters(previous), previous.c_str());
        if (!control.value.empty()) g_signal_emit_by_name(object, "text-insert", 0, characters(control.value), control.value.c_str());
    }
    if (range) {
        g_object_notify(G_OBJECT(object), "accessible-value");
        g_signal_emit_by_name(object, "value-changed", control.range->value, control.value.c_str());
    }
}

void announce_live(Node& node) {
    const auto& c = node.control;
    const auto* message = c.name.empty() ? c.value.c_str() : c.name.c_str();
    char* progress = nullptr;
    if (c.range) {
        progress = g_strdup_printf("%s %.12g / %.12g", message, c.range->value, c.range->maximum);
        message = progress;
    }
#if ATK_CHECK_VERSION(2, 50, 0)
    g_signal_emit_by_name(node.object, "notification", message, ATK_LIVE_POLITE);
#else
    if (g_signal_lookup("announcement", ATK_TYPE_OBJECT)) g_signal_emit_by_name(node.object, "announcement", message);
    else g_signal_emit_by_name(node.object, "visible-data-changed");
#endif
    g_free(progress);
}

void Tree::publish(AccessibilityFrame& incoming, const Surface& surface, int width, int height) {
    update_window(surface);
    const double sx = double(surface.width) / std::max(width, 1);
    const double sy = double(surface.height) / std::max(height, 1);
    std::vector<std::unique_ptr<Node>> replaced;
    Node* target = &frame;
    for (auto& c : incoming.controls) {
        if (c.id.empty()) continue;
        auto& slot = nodes[c.id];
        if (slot && slot->present) continue;
        // A parent must precede its children in this frame, not merely have
        // existed in the last one. This also excludes cycles and self-links.
        auto* parent = &frame;
        if (auto it = nodes.find(c.parent); it != nodes.end() && it->second && it->second->present) parent = it->second.get();
        const auto role = role_of(c);
        const auto type = object_type(interfaces(c));
        // An ATK action is addressed by index. Removing an earlier action must
        // not silently redirect a retained click to a different operation.
        if (slot && (slot->parent != parent || atk_object_get_role(slot->object) != role || G_OBJECT_TYPE(slot->object) != type ||
                slot->control.invokable != c.invokable || toggleable(slot->control) != toggleable(c) ||
                selectable(slot->control) != selectable(c)))
            replaced.push_back(std::move(slot));
        if (!slot) slot = std::make_unique<Node>(this, parent, next_token++, type, role);
        parent->next.push_back(slot.get());
        if (c.id == incoming.focused) target = slot.get();
        const auto& r = c.bounds;
        AtkRectangle rect{int(std::lround(r.x * sx)), int(std::lround(r.y * sy)),
            int(std::lround(r.width * sx)), int(std::lround(r.height * sy))};
        const auto state = control_states(c, incoming.modal, frame, rect);
        slot->update(std::move(c), rect, state);
    }
    frame.reconcile();
    for (auto& item : nodes) if (item.second->present) item.second->reconcile();
    set_focus(surface.active ? target : nullptr);
    std::vector<Node*> announcements;
    for (auto it = nodes.begin(); it != nodes.end();) {
        auto& node = *it->second;
        if (!node.present) {
            replaced.push_back(std::move(it->second));
            it = nodes.erase(it);
            continue;
        }
        if (node.announce) announcements.push_back(&node);
        node.present = false;
        ++it;
    }
    for (const auto& retired : replaced) if (retired) retired->detach();
    replaced.clear();
    for (auto* node : announcements) announce_live(*node);
}

AtkObject* application_root = nullptr;
AtkObject* get_root() { return application_root; }
const char* toolkit_name() { return "rmlui_visual"; }

// A GLFW host may sleep indefinitely in glfwWaitEvents. Serve requests on a
// private context, never by dispatching the embedding application's GLib loop.
struct Bridge {
    AtkUtilClass* util = ATK_UTIL_CLASS(g_type_class_ref(ATK_TYPE_UTIL));
    std::unique_ptr<Node> application;
    GMainContext* context = nullptr;
    GMainLoop* loop = nullptr;
    GThread* thread = nullptr;

    explicit Bridge(const char* title) {
        if (util->get_root || util->get_toolkit_name || util->get_toolkit_version || util->add_key_event_listener) return;
        application = std::make_unique<Node>(nullptr, nullptr, 0, object_type(0), ATK_ROLE_APPLICATION);
        const auto* name = g_get_application_name();
        application->control.name = name && *name ? name : title;
        application_root = application->object;
        util->get_root = get_root;
        util->get_toolkit_name = toolkit_name;
        context = g_main_context_new();
        g_main_context_push_thread_default(context);
        const bool initialized = atk_bridge_adaptor_init(nullptr, nullptr) == 0;
        if (initialized) atk_bridge_set_event_context(context);
        g_main_context_pop_thread_default(context);
        if (!initialized) return;
        loop = g_main_loop_new(context, false);
        thread = g_thread_new("workbench-atk", [](gpointer data) -> gpointer {
            auto* loop = static_cast<GMainLoop*>(data);
            auto* context = g_main_loop_get_context(loop);
            g_main_context_push_thread_default(context);
            g_main_loop_run(loop);
            g_main_context_pop_thread_default(context);
            return nullptr;
        }, loop);
    }

    ~Bridge() {
        if (thread) {
            g_main_loop_quit(loop);
            g_thread_join(thread);
            g_main_loop_unref(loop);
            atk_bridge_set_event_context(nullptr);
            if (util->get_root == get_root) atk_bridge_adaptor_cleanup();
        }
        if (context) g_main_context_unref(context);
        if (application) {
            if (util->get_root == get_root) util->get_root = nullptr;
            if (util->get_toolkit_name == toolkit_name) util->get_toolkit_name = nullptr;
            application_root = nullptr;
        }
        g_type_class_unref(util);
    }

    template<class Operation> void dispatch(Operation operation) {
        std::packaged_task<void()> task(std::move(operation));
        auto completion = task.get_future();
        g_main_context_invoke(context, [](gpointer data) -> gboolean {
            auto run = std::move(*static_cast<std::packaged_task<void()>*>(data));
            run();
            return G_SOURCE_REMOVE;
        }, &task);
        completion.get();
    }
};

std::shared_ptr<Bridge> acquire_bridge(const char* title) {
    // GLFW creates and destroys windows on the main thread. ATK has one
    // application per process, shared only for the lifetime of these windows.
    static std::weak_ptr<Bridge> current;
    if (auto shared = current.lock()) return shared;
    auto bridge = std::make_shared<Bridge>(title);
    if (!bridge->thread) return {};
    current = bridge;
    return bridge;
}

}

struct WindowAccessibility::Impl {
    GLFWwindow* handle;
    std::shared_ptr<Bridge> bridge;
    std::unique_ptr<Tree> tree;

    explicit Impl(GLFWwindow* handle) : handle(handle) {
        const Surface surface(handle);
        bridge = acquire_bridge(surface.title);
        if (bridge) bridge->dispatch([&] { tree = std::make_unique<Tree>(*bridge->application, surface); });
    }

    ~Impl() {
        if (bridge) bridge->dispatch([&] { tree.reset(); });
    }
};

WindowAccessibility::WindowAccessibility(GLFWwindow* handle) : impl_(std::make_unique<Impl>(handle)) {}
WindowAccessibility::~WindowAccessibility() = default;
bool WindowAccessibility::observed() const { return impl_->tree && impl_->tree->observed; }

void WindowAccessibility::publish(AccessibilityFrame frame, int width, int height) {
    if (!observed()) return;
    const Surface surface(impl_->handle);
    impl_->bridge->dispatch([&] { impl_->tree->publish(frame, surface, width, height); });
}

std::vector<AccessibilityRequest> WindowAccessibility::take_requests() {
    if (!observed()) return {};
    auto& tree = *impl_->tree;
    std::vector<AccessibilityRequest> result;
    bool focus = false;
    {
        const std::lock_guard<std::mutex> lock(tree.mutex);
        for (auto& item : tree.requests) {
            auto& request = item.request;
            auto* node = &tree.frame;
            if (item.token) {
                const auto it = tree.nodes.find(request.id);
                if (it == tree.nodes.end() || it->second->token != item.token) continue;
                node = it->second.get();
            }
            if (!node->allows(request.action, request.value)) continue;
            if (request.action == Action::Select && node->control.role == Role::Tab && node->control.selected == true) continue;
            if (request.action == Action::SetValue) node->delivered_edit = std::make_unique<std::string>(request.value);
            if (request.action == Action::Focus) focus = true;
            if (item.token) result.push_back(std::move(request));
        }
        tree.requests.clear();
    }
    if (focus && tree.screen && !glfwGetWindowAttrib(impl_->handle, GLFW_FOCUSED)) glfwFocusWindow(impl_->handle);
    return result;
}

}
