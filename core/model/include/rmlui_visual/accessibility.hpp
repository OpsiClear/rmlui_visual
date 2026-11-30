#pragma once

#include <rmlui_visual/icon_names.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {

struct Rect {
    float x = 0, y = 0, width = 0, height = 0;
};

enum class AccessibleRole {
    Group, Toolbar, TabList, Tab, Button, Edit, List, ListItem,
    Tree, TreeItem, Text, Status, Dialog, Viewer, Menu, MenuItem, ProgressBar, CheckBox
};

struct AccessibleRange {double value, maximum;};

struct AccessibleControl {
    // The name drops "$(icon)" tokens, so a label written for display reads cleanly.
    // IDs identify mounted controls. Include the owner in the ID whenever
    // the same presentation can be bound to a different document or item.
    std::string id, parent, name;
    AccessibleRole role;
    Rect bounds;
    std::string help, value;
    bool enabled = true, focusable = false, invokable = false;
    bool live = false, multiple = false;
    bool read_only = false, multiline = false;
    std::optional<std::size_t> edit_bytes;
    std::optional<AccessibleRange> range;
    std::optional<bool> selected, expanded, checked;
    std::optional<int> level;

    AccessibleControl(std::string id, std::string parent, std::string name, AccessibleRole role, Rect bounds)
        : id(std::move(id)), parent(std::move(parent)), name(strip_icons(name)), role(role), bounds(bounds) {}
};

struct AccessibilityFrame {
    std::vector<AccessibleControl> controls;
    std::string focused;
    bool modal = false;
};

enum class AccessibleAction { Focus, Invoke, Select, AddSelection, RemoveSelection, Expand, Collapse, SetValue, Toggle };

struct AccessibilityRequest {
    AccessibleAction action;
    std::string id, value;
};

}
