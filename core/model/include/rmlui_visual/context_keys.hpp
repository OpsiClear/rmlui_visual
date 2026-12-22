#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

using ContextValue = std::variant<bool, double, std::string>;

inline constexpr std::string_view ctx_sidebar_visible = "sideBarVisible";
inline constexpr std::string_view ctx_auxiliary_visible = "auxiliaryBarVisible";
inline constexpr std::string_view ctx_panel_visible = "panelVisible";
inline constexpr std::string_view ctx_panel_maximized = "panelMaximized";
inline constexpr std::string_view ctx_zen_mode = "inZenMode";
inline constexpr std::string_view ctx_panel_position = "panelPosition";
inline constexpr std::string_view ctx_panel_alignment = "panelAlignment";
inline constexpr std::string_view ctx_activity_bar_position = "activityBarPosition";
inline constexpr std::string_view ctx_sidebar_position = "sideBarPosition";
inline constexpr std::string_view ctx_focused_view = "focusedView";
inline constexpr std::string_view ctx_active_viewlet = "activeViewlet";
inline constexpr std::string_view ctx_active_panel = "activePanel";
inline constexpr std::string_view ctx_active_auxiliary = "activeAuxiliary";
inline constexpr std::string_view ctx_editor_group_count = "editorGroupCount";
inline constexpr std::string_view ctx_multiple_editor_groups = "multipleEditorGroups";
inline constexpr std::string_view ctx_editor_has_document = "editorHasDocument";
inline constexpr std::string_view ctx_in_quick_open = "inQuickOpen";
inline constexpr std::string_view ctx_modal_open = "modalOpen";
inline constexpr std::string_view ctx_settings_open = "settingsOpen";
// A setting's value is at this prefix followed by its ID. See publish_settings().
inline constexpr std::string_view ctx_config_prefix = "config.";

// Hierarchical key-value store for VS Code-style `when` clauses.
class ContextKeyService {
    const ContextKeyService* parent_ = nullptr;
    std::map<std::string, ContextValue, std::less<>> values_;
    std::uint64_t revision_ = 0;

    const ContextValue* find(std::string_view key) const;
    friend class WhenClause;

public:
    explicit ContextKeyService(const ContextKeyService* parent = nullptr) : parent_(parent) {}

    const ContextKeyService* parent() const { return parent_; }
    std::uint64_t revision() const { return revision_; }
    std::uint64_t effective_revision() const { return revision_ + (parent_ ? parent_->effective_revision() : 0); }
    void set(std::string_view key, ContextValue value);
    void set(std::string_view key, bool value) { set(key, ContextValue{value}); }
    void set(std::string_view key, double value) { set(key, ContextValue{value}); }
    void set(std::string_view key, const std::string& value) { set_string(key, value); }
    void set(std::string_view key, const char* value) { set_string(key, value); }
    void set_string(std::string_view key, std::string_view value);
    bool remove(std::string_view key);
    void clear();
    std::optional<ContextValue> get(std::string_view key) const;
    bool truthy(std::string_view key) const;
    std::map<std::string, ContextValue, std::less<>> flatten() const;
};

// Compiled boolean expression over ContextKeyService.
// Supports boolean operators, equality, numeric < <= > >=, and bare keys.
// Numeric relations accept doubles and booleans (0 or 1). Missing keys and strings fail.
// `in` tests a string key against a quoted comma-separated list. `not in` negates
// that result, including for missing or non-string keys.
class WhenClause {
public:
    struct Node;

private:
    std::shared_ptr<const Node> root_;
    explicit WhenClause(std::shared_ptr<const Node> root) : root_(std::move(root)) {}

public:
    WhenClause() = default;
    static std::optional<WhenClause> parse(std::string_view expression);
    bool empty() const { return !root_; }
    bool evaluate(const ContextKeyService& context) const;
};

}
