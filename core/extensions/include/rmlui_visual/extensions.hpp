#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/activity_bar.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/extension_provider_types.hpp>
#include <rmlui_visual/settings.hpp>
#include <rmlui_visual/shortcuts.hpp>
#include <filesystem>
#include <cstdint>
#include <set>

namespace rmlui_visual {

struct ExtensionInfo {
    std::filesystem::path manifest;
    std::string id, title, error;
    bool enabled = false;
    ViewArea area = ViewArea::Panel;
    std::string activity_glyph;
    std::string version;
    bool present = true;
    bool can_remove = false;
    bool can_rollback = false;
    std::optional<std::string> rollback_version;
    std::string rollback_error;
    // Changes when this session replaces the package or its enabled state.
    std::uint64_t revision = 0;
    // A version 7 manifest's container.activityIcon, a Material Symbols name.
    std::string activity_icon;
    std::string activity_group{};
};

// Inspection parses the manifest and checks host capabilities without activating providers.
struct ExtensionPreview {
    ExtensionInfo info;
    std::string views, commands, settings;
    std::optional<std::string> installed_version;
    bool current = false;

private:
    friend class Extensions;
    std::string bytes_;
    std::uint64_t baseline_ = 0;
};

// Read-only projection for a second presentation of an enabled package. No
// provider callbacks or command bindings escape their owning activation.
struct ExtensionContributions {
    struct View {
        std::string id, title, provider;
    };
    struct Command {
        std::string id, title, reveal_view, handler;
        ActionStatus status;
    };
    std::vector<View> views;
    std::vector<Command> commands;
    ActionContext context;
};

struct ExtensionChange {
    std::string error;
    explicit operator bool() const { return error.empty(); }
};

class ExtensionRowContext {
    friend class Extensions;
    ActionContext target_;
    std::string scope_, title_;
    std::weak_ptr<const void> activation_;

public:
    const std::string& title() const { return title_; }
};

// One session on the UI thread. The layout and action registry outlive it.
// Hosts supply the installation directory and persist the disabled IDs.
class Extensions {
    struct State;
    std::shared_ptr<State> state_;
    bool current(const ExtensionRowContext&) const;
    ExtensionChange install_manifest(const std::filesystem::path&, const ExtensionPreview*);

public:
    Extensions(ViewLayout& layout, ActionRegistry& actions,
        std::function<void(std::string_view)> on_reveal = {});
    ~Extensions();
    Extensions(const Extensions&) = delete;
    Extensions& operator=(const Extensions&) = delete;

    // Register host capabilities before discovery. Each activation owns the
    // returned callbacks until the extension is disabled or the session ends.
    void register_provider(std::string id, LiveCollectionFactory activate);
    // Authorize one absolute binary and source capability for a specific package.
    // Installing or updating a manifest never supplies or selects a binary path.
    void register_native_provider(std::string package, std::filesystem::path binary,
        std::string source_id, NativeProviderSource source);
    void register_action(std::string id, ActionRegistry::Handler invoke, ActionRegistry::Availability status = {});
    void register_sidebar(ViewArea area, std::string container);
    // Call once before restoring the portable layout.
    void discover(const std::filesystem::path& directory);
    // Local mutations and callbacks run on the UI thread between presentations.
    bool can_manage() const;
    std::uint64_t revision() const;
    std::vector<ExtensionPreview> inspect_catalog(const std::filesystem::path& directory) const;
    // Inspect just the approved file, never its siblings.
    ExtensionPreview inspect_manifest(const std::filesystem::path& manifest) const;
    // Refuse a replaced catalog file or a changed installation since inspection.
    ExtensionChange install_preview(const ExtensionPreview&);
    ExtensionChange install(const std::filesystem::path& manifest);
    ExtensionChange remove(std::string_view id);
    ExtensionChange rollback(std::string_view id);
    std::vector<ExtensionInfo> installed() const;
    // Pass the view selected in the alternate presentation, or the editor.
    ExtensionContributions contributions(std::string_view id, std::string_view view = editor_action_view) const;
    std::vector<ActivityDestination> activity_destinations() const;
    std::optional<ViewArea> sidebar_area(std::string_view container) const;
    const std::vector<SettingDefinition>& setting_definitions() const;
    // The attached model must outlive the session. It includes the declared settings.
    void use_settings(Settings&);
    void use_settings(const Settings&);
    // The shortcut profile uses the same layers and retains saved IDs when a package is absent.
    void use_shortcuts(Settings&);
    std::vector<ShortcutDefinition> shortcut_definitions() const;
    std::string bound_shortcut(std::string_view setting) const;
    void reserve_shortcuts(std::function<bool(std::string_view)> reserved);
    bool has_shortcuts() const;
    bool invoke_shortcut(std::string_view key, std::string_view view) const;
    void restore_disabled(const std::vector<std::string>& ids);
    const std::set<std::string, std::less<>>& disabled_ids() const;
    bool set_enabled(std::string_view id, bool enabled);
    void set_blocked(bool blocked);
    // The host supplies an opaque scope and stable document ID, independent
    // of its title. An empty target represents an editor without a document.
    void set_editor_target(std::string scope = {}, std::string item = {});
    ActionContext action_context(std::string_view view) const;
    bool has_view(std::string_view view) const;
    const CollectionSnapshot* collection(std::string_view view) const;
    std::shared_ptr<const CollectionSnapshot> collection_snapshot(std::string_view view) const;
    std::optional<ExtensionRowContext> capture_row(std::string_view view, const CollectionInteraction&) const;
    std::vector<ActionPresentation> row_actions(const ExtensionRowContext&) const;
    bool invoke_row(std::string_view id, const ExtensionRowContext&) const;
};

}
