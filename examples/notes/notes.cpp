#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_layout.hpp>
#include <rmlui_visual/view_stack.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/framework_settings.hpp>
#include <rmlui_visual/preferences_editor.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/extension_manager.hpp>
#include <rmlui_visual/jobs.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace {
using namespace rmlui_visual;
using Action = ViewHeaderAction;
constexpr auto panel = ViewArea::Panel;
constexpr auto primary = ViewArea::PrimarySideBar;
constexpr auto secondary = ViewArea::SecondarySideBar;
constexpr auto extension_primary = "notes.extensions.primary";
constexpr auto extension_secondary = "notes.extensions.secondary";
constexpr auto editor_mount = "notes.editor";
constexpr auto checks_view = "notes.outline-checks";
constexpr auto check_outlines = "notes.check-outlines";
constexpr auto more_tools = "notes.more-tools";
constexpr auto draft_index_id = "org.rmlui-visual.draft-index";
constexpr auto draft_source_id = "notes.drafts";
std::filesystem::path draft_index_binary;
constexpr float status_height = 22;
constexpr std::array editor_bodies{editor_mount, "notes.editor.right"};
constexpr std::array editor_headers{"notes.tabs", "notes.tabs.right"};

std::string editor_header_mount(std::size_t group) {
    if (group < editor_headers.size()) return editor_headers[group];
    return "notes.tabs." + std::to_string(group);
}

std::string editor_body_mount(std::size_t group) {
    if (group < editor_bodies.size()) return editor_bodies[group];
    return "notes.editor." + std::to_string(group);
}

std::string draft_control(std::size_t group, std::string_view id, Action action = Action::View) {
    return view_mount_control_id(editor_header_mount(group), view_header_id(action, id));
}

// The mounted control of an editor action in a group's tab strip.
std::string editor_action(std::string_view id, std::size_t group = 0) {
    return view_mount_control_id(editor_header_mount(group), view_header_id(Action::Command, id));
}

void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

// Chooses an entry of a header's open view menu by keyboard. The menu selects its first enabled entry, and Down skips
// disabled ones.
void choose_view_menu_entry(Workbench& workbench, const ViewHeader& header, std::string_view id) {
    std::vector<QuickPickKey> keys;
    bool found = false;
    for (const auto& item : header.items()) {
        if (!item.menu_entry || !item.enabled) continue;
        if (item.id == id) {
            found = true;
            break;
        }
        keys.push_back(QuickPickKey::Down);
    }
    check(found && workbench.quick_pick_open() && workbench.quick_pick_bounds(id).height > 0,
        ("The open view menu has no entry " + std::string(id)).c_str());
    keys.push_back(QuickPickKey::Accept);
    workbench.input_quick_pick({{}, {}, keys});
}

ThemeColor active_color(const Workbench& workbench, const char* id) {
    const auto color = workbench.theme_color(id);
    check(color.has_value(), "A color the check reads has no value in the active theme");
    return *color;
}

std::array<int, 3> rgb_of(const ThemeColor& color) {
    return {static_cast<int>(std::lround(color.r)), static_cast<int>(std::lround(color.g)),
        static_cast<int>(std::lround(color.b))};
}

// The pixel a theme color draws over an opaque pixel: straight alpha blending, so an opaque color hides beneath.
std::array<int, 3> drawn_over(const ThemeColor& top, const std::array<int, 3>& beneath) {
    const auto blend = [&](double above, int below) {
        return static_cast<int>(std::lround(below + (above - below) * top.a));
    };
    return {blend(top.r, beneath[0]), blend(top.g, beneath[1]), blend(top.b, beneath[2])};
}

bool close_to(const unsigned char* pixel, const std::array<int, 3>& rgb) {
    return std::abs(pixel[0] - rgb[0]) <= 2 && std::abs(pixel[1] - rgb[1]) <= 2 && std::abs(pixel[2] - rgb[2]) <= 2;
}

std::filesystem::path executable_path(const char* argument) {
#ifdef _WIN32
    std::wstring name(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    if (length && length < name.size()) return name.substr(0, length);
#elif defined(__linux__)
    std::error_code error;
    const auto path = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) return path;
#endif
    return std::filesystem::absolute(std::filesystem::u8path(argument));
}

bool draft_index_loaded() {
#ifdef _WIN32
    return GetModuleHandleW(draft_index_binary.c_str()) != nullptr;
#else
    const auto handle = dlopen(draft_index_binary.c_str(), RTLD_NOW | RTLD_NOLOAD);
    if (!handle) return false;
    dlclose(handle);
    return true;
#endif
}

std::string note_row(std::string_view view, std::string_view row = {}) {
    return collection_control_id(view, row, view);
}

std::string shortcut_key(int key, int mods) {
    std::string chord;
    constexpr std::pair<int, std::string_view> modifiers[] = {
        {GLFW_MOD_CONTROL, "Ctrl+"}, {GLFW_MOD_ALT, "Alt+"}, {GLFW_MOD_SHIFT, "Shift+"}, {GLFW_MOD_SUPER, "Super+"}};
    for (const auto& [flag, name] : modifiers)
        if (mods & flag) chord += name;
    if ((key >= GLFW_KEY_A && key <= GLFW_KEY_Z) || (key >= GLFW_KEY_0 && key <= GLFW_KEY_9))
        return chord + static_cast<char>(key);
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F24)
        return chord + "F" + std::to_string(key - GLFW_KEY_F1 + 1);
    return {};
}

ViewLayout contributions() {
    ViewLayout layout({{"notes.draft", panel, true, "Draft"}},
        {{"notes.writing", panel, {"notes.draft"}, "Writing"}});
    layout.add_view({"notes.outline", panel, true, "Outline", {"notes.library"}}, "notes.writing");
    layout.add_container("notes.library", panel, "Library");
    layout.add_view({"notes.archive", panel, true, "Archive"}, "notes.library");
    layout.add_container("notes.tasks", panel, "Tasks");
    layout.add_view({checks_view, panel, true, "Outline Checks"}, "notes.tasks");
    layout.add_container(extension_primary, primary, "Primary Side Bar", {true, false, true});
    layout.add_container(extension_secondary, secondary, "Secondary Side Bar", {true, false, true});
    layout.extent(panel).fraction = .64f;
    return layout;
}

struct Notes {
    enum class Picker { Drafts, SeveralDrafts, TabActions, Commands, ExtensionFile, RowActions, Toolbar, MenuBar };
    struct Note {
        std::string id, title;
        std::vector<CollectionRow> outline;
    };

    JobSystem jobs{1};

    struct OutlineCheck {
        struct Result { std::string draft, error; };
        std::uint64_t generation = 0, total = 0;
        std::optional<JobHandle> handle;
        bool delivered = false;
        Result result;

        std::string key() const { return generation ? "outline/" + std::to_string(generation) : std::string{}; }
        bool active() const { return handle && !delivered; }

        void start(JobSystem& jobs, const std::vector<Note>& notes) {
            if (active() || notes.empty()) return;
            const std::uint64_t count = notes.size();
            handle = jobs.submit<Result>([drafts = notes, count](JobProgress& progress) mutable -> Result {
                std::uint64_t done = 0;
                for (auto& note : drafts) {
                    try {
                        CollectionTree tree("outline-check");
                        tree.replace(std::move(note.outline));
                    } catch (const std::invalid_argument& error) {
                        return {note.id, error.what()};
                    }
                    ++done;
                    progress.report(double(done) / double(count),
                        std::to_string(done) + " / " + std::to_string(count) + " drafts");
                }
                return {};
            }, [this](JobResult<Result> outcome) { finish(std::move(outcome)); });
            delivered = false;
            total = count;
            ++generation;
            result = {};
        }

        void finish(JobResult<Result> outcome) {
            result = {};
            if (outcome.cancelled) result.error = "Outline check cancelled";
            else if (!outcome.error.empty()) result.error = std::move(outcome.error);
            else if (outcome.value) result = std::move(*outcome.value);
            delivered = true;
        }

        std::string status() const {
            if (active()) return "Checking outlines";
            if (!result.error.empty()) return "Outline check failed";
            return generation ? "Outlines checked" : "Outline Checks";
        }

        CollectionSnapshot snapshot(bool can_start) const {
            CollectionSnapshot view{checks_view, "Outline Checks"};
            view.scope = generation ? key() : checks_view;
            if (!result.error.empty()) {
                view.state = CollectionState::Error;
                view.message = result.draft.empty() ? result.error : "Draft " + result.draft + " · " + result.error;
            } else if (generation) {
                view.state = CollectionState::Ready;
                const auto progress = handle->status();
                const auto done = std::uint64_t(std::llround(progress.fraction * double(total)));
                auto& row = view.rows.emplace_back(CollectionRow{key(), status(),
                    progress.phase.empty() ? "0 / " + std::to_string(total) + " drafts" : progress.phase});
                if (active()) row.progress = CollectionProgress{done, total};
            } else view.message = "No outline checks yet.";
            if (view.state != CollectionState::Ready)
                view.empty_action = CollectionEmptyAction{check_outlines, "Check Outlines", can_start};
            return view;
        }
    } outline_check;

    ViewLayout layout = contributions();
    SettingsStore store;
    std::optional<SettingsPane> settings_pane;  // Made for the workbench that first opens it.
    Settings keys{std::vector<SettingDefinition>{}};
    std::vector<ShortcutDefinition> builtin_keys;
    PreferencesEditor preferences;
    bool settings_requested = false, shortcuts_requested = false;
    ExtensionManager extension_manager;
    bool manage_extensions_requested = false;
    ContextKeyService context_keys;
    ActionRegistry actions;
    Extensions extensions{layout, actions, [this](auto view) { moved_view_focus = view; }};
    WorkbenchController controller{layout, actions, context_keys, &extensions};
    ViewHeader& header = controller.header(panel);
    ViewHeader& drafts = controller.header(primary);
    ViewHeader& library = controller.header(secondary);
    ViewStack& writing = controller.stack_for("notes.writing");
    ActivityBar& activity = controller.activity_bar();
    bool show_breadcrumbs = false;
    bool show_outline_overlay = false;
    std::vector<std::pair<std::string, bool>> visibility_events;
    std::string last_breadcrumb_clicked;
    std::string last_overlay_action;
    WorkbenchLayout last_geometry{Rect{}};
    Frame last_frame;
    std::size_t max_mounted_groups = 2;
    bool sidebar_mode = false;
    std::vector<Note> notes{{"draft-1", "Camera checklist", {
        {"lens", "Check the <lens> & cap", "Equipment"},
        {"meter", "Meter the scene", "Exposure", "lens"}
    }}};
    EditorGroups<std::string> editors;
    CollectionTree outline{"notes.outline"};
    std::vector<CollectionRow> outline_rows;
    std::string outline_filter, outline_draft;
    Picker picker = Picker::Drafts;
    std::optional<Picker> next_picker;
    std::optional<std::pair<std::size_t, std::string>> tab_action;
    bool focus_draft_tab = false;
    std::string command_center_view;
    std::optional<ExtensionRowContext> row_context;
    std::vector<ActionTarget> picker_targets, editor_tools;
    // The title bar's menus list the actions placed on their surfaces.
    std::vector<MenuBarMenu> menu_bar{{"file", "File", "menubar.file"}, {"edit", "Edit", "menubar.edit"},
        {"view", "View", "menubar.view"}};
    std::optional<MenuBarRequest> menu_request;
    bool toggle_menu_bar = false;
    std::string moved_view_focus;
    Input input;
    std::u32string characters;
    std::vector<QuickPickKey> pick_keys;
    bool alt = false;
    int stack_resize = 0;
    int focus_step = 0;
    std::string pending_shortcut;

    // Without a settings file, as in the check, settings stay in memory and the language is English.
    explicit Notes(const std::filesystem::path& extension_dir = {}, const std::vector<std::string>& disabled = {},
            const std::optional<std::filesystem::path>& settings_file = {})
        : store(settings_file.value_or(std::filesystem::path{})) {
        actions.use_context_keys(&context_keys);
        controller.register_container({"notes.writing", "Writing", "W", panel});
        controller.register_container({"notes.library", "Library", "L", panel});
        controller.register_view({"notes.draft", "notes.writing", "Draft", {}, panel, {}, true, false,
            [this] { return std::make_shared<const CollectionSnapshot>(collection("notes.draft")); }, {},
            [this](const CollectionInteraction& ev) {
                if (ev.action == CollectionAction::Select && find_draft(ev.row)) editors.open(ev.row);
            },
            [this](bool visible) { visibility_events.emplace_back("notes.draft", visible); }});
        controller.register_view({"notes.outline", "notes.writing", "Outline", {}, panel, {"notes.library"}, true, false,
            {}, {},
            [this](const CollectionInteraction& ev) {
                if (ev.action == CollectionAction::ToggleBranch) outline.toggle(ev.row);
            },
            [this](bool visible) { visibility_events.emplace_back("notes.outline", visible); }});
        controller.register_view({"notes.archive", "notes.library", "Archive", {}, panel, {}, true, false,
            [this] { return std::make_shared<const CollectionSnapshot>(collection("notes.archive")); }});
        controller.register_view({checks_view, "notes.tasks", "Outline Checks", {}, panel, {}, true, false,
            [this] { return std::make_shared<const CollectionSnapshot>(outline_check.snapshot(actions.status(check_outlines).enabled)); }, {},
            [this](const CollectionInteraction& ev) {
                if (ev.action == CollectionAction::ActivateEmpty && ev.row == check_outlines &&
                    ev.scope == (outline_check.generation ? outline_check.key() : checks_view))
                    actions.invoke(check_outlines);
            }});
        controller.register_layout_actions("view.layout", "palette");
        editors.open(notes.front().id);
        const auto bind = [&](ActionDefinition action, std::function<void()> invoke) {
            const auto id = action.id;
            builtin_keys.push_back({{id, action.title, action.category, action.shortcut, {}, {}, action.keywords}, {}});
            actions.add(std::move(action), std::move(invoke), {}, [this, id] { return shortcut_label(id); });
        };
        bind({"notes.new", "New note", "Notes", "", "",
                {{"toolbar", 0, 0}, {"palette", 0, 0}, {"menubar.file", 0, 0}}}, [&] {
            notes.insert(notes.begin(), Note{"draft-" + std::to_string(notes.size() + 1), "Untitled", {}});
            layout.reveal("notes.draft");
        });
        bind({"notes.find", "Find draft", "Notes", "Ctrl+P", "", {{"palette", 0, 1}, {"menubar.edit", 0, 0}}}, [&] {
            next_picker = Picker::Drafts;
        });
        bind({"notes.open-several", "Open Several Drafts", "Notes", "", "",
                {{"palette", 0, 2}, {"menubar.file", 0, 1}}}, [&] {
            next_picker = Picker::SeveralDrafts;
        });
        bind({"notes.commands", "Command Palette", "Notes", "Ctrl+Shift+P", "", {{"menubar.view", 0, 0}}}, [&] {
            next_picker = Picker::Commands;
        });
        actions.add({check_outlines, "Check Outlines", "Notes", "", "",
                {{"palette", 0, 3}, {"menubar.edit", 1, 0}}}, [&] {
            outline_check.start(jobs, notes);
        }, [&] { return ActionStatus{true, !outline_check.active() && !notes.empty()}; });
        actions.add({"notes.extensions", "Manage UI Extensions", "Notes", "", "",
                {{"palette", 1, 0}, {"menubar.file", 1, 2}}}, [&] {
            manage_extensions_requested = true;
        });
        bind({"notes.settings", "Settings", "Notes", "", "", {{"palette", 1, 1}, {"menubar.file", 1, 0}}}, [&] {
            settings_requested = true;
        });
        bind({"notes.shortcuts", "Keyboard Shortcuts", "Notes", "", "",
                {{"palette", 1, 2}, {"menubar.file", 1, 1}}}, [&] {
            shortcuts_requested = true;
        });
        actions.add({"notes.stack-views", "Stack Draft and Outline", "View", "", "",
                {{"palette", 1, 2}, {"menubar.view", 1, 0}}}, [&] {
            layout.set_stacked("notes.writing", !layout.stacked("notes.writing"));
        }, [&] { return ActionStatus{true, true, layout.stacked("notes.writing"), {}}; });
        for (const auto step : {1, -1})
            bind({step > 0 ? "workbench.focusNextRegion" : "workbench.focusPreviousRegion",
                    step > 0 ? "Focus Next Region" : "Focus Previous Region", "View", step > 0 ? "Ctrl+F6" : "Ctrl+Shift+F6",
                    {}, {{"palette", 1, step > 0 ? 3 : 4}, {"menubar.view", 2, step > 0 ? 0 : 1}}},
                [this, step] { focus_step = step; });
        extensions.register_native_provider(draft_index_id, draft_index_binary, draft_source_id, {
            [this] {
                auto snapshot = collection("notes.draft");
                snapshot.scope = "drafts";
                return NativeProviderSource::Snapshot{
                    std::make_shared<const CollectionSnapshot>(std::move(snapshot)), active_draft()};
            },
            [this](std::string_view item) { open_draft(item); }});
        extensions.register_action("workbench.document.inspect", [this](const ActionContext& target) {
            open_draft(target.document_item);
        }, [this](const ActionContext& target) {
            const auto available = std::any_of(notes.begin(), notes.end(),
                [&](const auto& note) { return note.id == target.document_item; });
            return ActionStatus{true, available, false, available ? "" : "This draft is unavailable."};
        });
        extensions.restore_disabled(disabled);
        extensions.register_sidebar(primary, extension_primary);
        extensions.register_sidebar(secondary, extension_secondary);
        extensions.reserve_shortcuts([this](auto key) {
            return std::any_of(builtin_keys.begin(), builtin_keys.end(), [&](const auto& row) {
                return configured_shortcut(row,&keys).chord == key;
            });
        });
        extensions.discover(extension_dir);
        auto definitions = framework_settings();
        const auto& contributed = extensions.setting_definitions();
        definitions.insert(definitions.end(), contributed.begin(), contributed.end());
        store.define(std::move(definitions));
        if (!settings_file) store.set(language_setting, std::string("en"), SettingScope::Session);
        extensions.use_settings(store.settings());
        std::vector<SettingDefinition> key_settings;
        for (const auto& row : builtin_keys) key_settings.push_back(row.setting);
        keys = Settings(std::move(key_settings));
        extensions.use_shortcuts(keys);
    }

    std::string shortcut_label(std::string_view id) const {
        const auto builtin = std::find_if(builtin_keys.begin(),builtin_keys.end(), [&](const auto& row) { return row.setting.id == id; });
        return builtin == builtin_keys.end() ? extensions.bound_shortcut(id) : std::string(configured_shortcut(*builtin,&keys).chord);
    }

    std::string edit_shortcut(SettingScope scope,std::string_view id,std::optional<SettingValue> value) {
        auto proposed = keys;
        if (value && !proposed.set(scope,id,*value)) return "This shortcut is reserved or unavailable.";
        if (!value) proposed.reset(scope,id);
        auto entries = extensions.shortcut_definitions();
        entries.insert(entries.end(),builtin_keys.begin(),builtin_keys.end());
        const auto at = std::find_if(entries.begin(),entries.end(),[&](const auto& entry) { return entry.setting.id == id; });
        if (at == entries.end()) return "This shortcut is reserved or unavailable.";
        for (const bool workspace : {false,true}) {
            if (!workspace && scope == SettingScope::Workspace) continue;
            const auto current = configured_shortcut(*at,&proposed,workspace);
            if (!current.overridden || current.chord.empty()) continue;
            if (!valid_contributed_shortcut(current.chord)) return "This shortcut is reserved or unavailable.";
            if (const auto* other = shortcut_conflict(*at,entries,proposed,workspace))
                return "Shortcut already assigned · " + other->setting.title + " (" + std::string(current.chord) + ") · " + other->setting.category;
        }
        proposed.serialize(scope);
        keys = std::move(proposed);
        return {};
    }

    const std::string& active_draft() const { return editors.active(); }
    const Note* find_draft(std::string_view id) const {
        const auto at = std::find_if(notes.begin(), notes.end(), [&](const auto& note) { return note.id == id; });
        return at == notes.end() ? nullptr : &*at;
    }

    void open_draft(std::string_view id) {
        if (find_draft(id) && editors.open(std::string(id))) layout.reveal("notes.outline");
    }

    void show_sidebars() {
        sidebar_mode = true;
        layout.move_container("notes.writing", primary);
        layout.move_container("notes.library", secondary);
        layout.reveal("notes.archive");
        layout.reveal("notes.draft");
        layout.set_collapsed(panel, true);
    }

    CollectionSnapshot collection(std::string_view view) const {
        if (view == "notes.archive")
            return {"notes.archive", "Archive", CollectionState::Empty, "No archived notes."};
        CollectionSnapshot snapshot{"notes.draft", "Drafts", CollectionState::Ready};
        for (const auto& note : notes)
            snapshot.rows.push_back({note.id, note.title, note.outline.empty() ? "Draft" : "Has outline"});
        if (snapshot.rows.empty()) {
            snapshot.state = CollectionState::Empty;
            snapshot.message = "No drafts.";
        }
        return snapshot;
    }

    void present_outline(Workbench& workbench, const Rect& box, ViewArea area) {
        const auto active = std::find_if(notes.begin(), notes.end(), [&](const Note& note) {
            return note.id == active_draft();
        });
        static const std::vector<CollectionRow> empty;
        const auto& rows = active == notes.end() ? empty : active->outline;
        if (outline_draft != active_draft()) {
            outline = CollectionTree("notes.outline");
            outline_rows.clear();
            outline_draft = active_draft();
        }
        if (outline_rows != rows) {
            outline.replace(rows);
            outline_rows = rows;
        }
        workbench.place_collection(outline.snapshot(outline_filter, "Outline",
            "This note has no outline yet.", "No matching headings.", false, active_draft()), box, "notes.outline",
            area);
    }

    void present(Workbench& workbench, Frame frame) {
        FrameworkDefaults defaults;
        defaults.scale = frame.scale;
        apply_framework_settings(store.settings(), defaults, workbench, frame);
        last_frame = frame;
        jobs.drain();
        extensions.set_editor_target("drafts", active_draft());
        controller.sync_context_keys(&workbench, focused_view(workbench),
            editors.active_groups().size(), !active_draft().empty(), frame.blocked);
        workbench.update(frame, {});
        if (settings_pane) settings_pane->present(frame);
        // The editor's actions live in its tab strips, so the workbench toolbar stays hidden.
        workbench.set_toolbar_visible(false);
        workbench.take_accessibility_requests();
        if (!workbench.modal_open())
            if (const auto view = focused_view(workbench); !view.empty()) command_center_view = view;
        const Rect viewport{0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)};
        TitleBarContent title;
        title.app_icon = "$(description)";
        title.labels = {"Find draft", "Search", "Command Palette", "Commands"};
        title.menus = menu_bar;
        WorkbenchInsets insets{workbench.place_title_bar(title), 0, status_height * frame.scale};
        // This fixed three-list editor has no overlay drawers or graph canvas.
        insets.fixed_sidebar_minimum = 96;
        const auto position = layout.activity_bar_position();
        workbench.set_activity_position(position, layout.sidebar_position());
        const bool strip = sidebar_mode && (position == ActivityBarPosition::Side || position == ActivityBarPosition::Bottom);
        drafts.set_activity_strip(strip);
        if (strip) {
            workbench.set_activity(activity.present(extensions.activity_destinations()));
            insets.activity_width = workbench.rail_width();
            insets.activity_height = workbench.rail_height();
        } else workbench.set_activity({});
        auto geometry = WorkbenchLayout::compose(viewport, insets, layout, frame.scale,
            sidebar_mode, sidebar_mode, true, 62);
        last_geometry = geometry;
        workbench.place_rail(strip ? geometry.activity_bar : Rect{});

        editor_tools = actions.capture_actions(editor_title_actions, extensions.action_context(editor_action_view));
        std::vector<ViewHeaderItem> editor_actions;
        editor_actions.emplace_back(Action::Command, "notes.new", "New note", 1, false,
            actions.status("notes.new").enabled).glyph = "$(add)";
        if (!actions.present(editor_tools).empty())
            editor_actions.emplace_back(Action::Command, more_tools, "More tools", 1).glyph = "$(more_horiz)";
        const auto editor_slot = geometry.editor;
        std::vector<SashDescriptor> editor_sashes;
        const auto group_rects = editors.layout_groups(editor_slot, frame.scale, &editor_sashes);
        std::vector<EditorDropZone> editor_drops;
        float tab_height = 0;
        std::set<std::size_t> active_group_set;
        for (const auto& [group_index, column] : group_rects) {
            active_group_set.insert(group_index);
            max_mounted_groups = std::max(max_mounted_groups, group_index + 1);
            std::vector<EditorTab> tabs;
            if (column.width > 0) for (const auto& id : editors.group(group_index).tabs)
                if (const auto* note = find_draft(id))
                    tabs.push_back({id, note->title, id == editors.group(group_index).selected, editors.pinned(id), true});
            const auto hdr_mount = editor_header_mount(group_index);
            if (tabs.empty()) workbench.hide_view_header(hdr_mount);
            else tab_height = std::max(tab_height, workbench.place_view_header(
                editor_tab_header(tabs, "More draft tabs", "Close Draft Tab", frame.blocked, editor_actions),
                column.x, column.y, column.width, 0, hdr_mount, true));
        }
        for (std::size_t g = 0; g < max_mounted_groups; ++g) {
            if (!active_group_set.count(g)) {
                workbench.hide_view_header(editor_header_mount(g));
                workbench.hide_collection(editor_body_mount(g));
                workbench.hide_breadcrumbs(editor_body_mount(g));
            }
        }
        for (const auto& [group_index, column] : group_rects) {
            const auto body_mount = editor_body_mount(group_index);
            float top_offset = tab_height;
            const auto* note = find_draft(editors.group(group_index).selected);
            if (show_breadcrumbs && note && column.width > 0 && column.height > top_offset + 22.f * frame.scale) {
                std::vector<BreadcrumbItem> bc{{"workspace", "Notes"}, {"draft:" + note->id, note->title}};
                if (!note->outline.empty()) bc.push_back({"heading:" + note->outline.front().id, note->outline.front().title});
                top_offset += workbench.place_breadcrumbs(body_mount,
                    {column.x, column.y + top_offset, column.width, 22.f * frame.scale}, bc);
            } else {
                workbench.hide_breadcrumbs(body_mount);
            }
            const auto editor_body = workbench_view_body(column, top_offset);
            editor_drops.push_back({editor_header_mount(group_index), editor_body, true});
            if (editor_body.width <= 0 || editor_body.height <= 0) {
                workbench.hide_collection(body_mount);
                continue;
            }
            CollectionSnapshot draft{body_mount, note ? note->title : "Draft",
                CollectionState::Empty, note ? "This draft is empty." : "Choose a draft to open it."};
            if (note) {
                draft.scope = note->id;
                draft.rows = note->outline;
                if (!draft.rows.empty()) draft.state = CollectionState::Ready;
            }
            workbench.place_collection(draft, editor_body, body_mount, ViewArea::Editor);
        }
        workbench.set_editor_drop_zones(std::move(editor_drops));
        auto region_sashes = geometry.sashes(layout, frame.scale);
        workbench.place_sashes("workbench-regions", region_sashes);
        workbench.place_sashes("editor-grid", editor_sashes);
        if (std::exchange(focus_draft_tab, false) && !workbench.modal_open())
            workbench.focus_control(draft_control(editors.focused(), active_draft()), workbench.focus_origin());

        struct Destination { ViewArea area; ViewHeader& header; Rect box; std::string_view mount; };
        std::array destinations{
            Destination{primary, drafts, geometry.primary_sidebar, "primary"},
            Destination{secondary, library, geometry.secondary_sidebar, "secondary"},
            Destination{panel, header, geometry.panel, {}}};
        std::vector<ViewDropZone> drop_zones;
        std::vector<ContainerDropZone> container_drops;
        for (auto& destination : destinations) {
            auto& box = destination.box;
            if (box.width > 0 && box.height > 0) {
                const auto& items = destination.header.present();
                const float body_minimum = destination.header.content_view().empty() ? 0.f :
                    std::min(box.height / 3, 24 * frame.scale);
                const auto height = workbench.place_view_header(items, box.x, box.y,
                    box.width, std::min(box.height - body_minimum, frame.height * .6f), destination.mount, true,
                    destination.area);
                box = workbench_view_body(box, height);
            } else {
                destination.header.present();
                workbench.hide_view_header(destination.mount);
            }
            if (!sidebar_mode && destination.area != panel) continue;
            auto container = layout.selected_container(destination.area);
            if (container.empty()) {
                const auto available = layout.containers(destination.area);
                if (!available.empty()) container = available.front();
            }
            const auto zone = geometry.view_drop_area(destination.area, layout.panel_alignment(), frame.scale);
            if (zone.width <= 0 || zone.height <= 0) continue;
            container_drops.push_back({destination.area, zone});
            if (destination.area == panel) {
                drop_zones.push_back({std::string(container), zone, panel});
            } else {
                const auto* shared = destination.area == primary ? extension_primary : extension_secondary;
                if (!container.empty() && container != shared) drop_zones.push_back({std::string(container), zone});
                drop_zones.push_back({shared, zone});
            }
        }
        workbench.set_view_drop_zones(std::move(drop_zones));
        workbench.set_container_drop_zones(std::move(container_drops));
        std::set<std::string_view> presented_stacks;
        const auto mount_view = [&](std::string_view view, const Rect& box, ViewArea area) {
            if (box.height <= 0) return;
            if (view == checks_view) {
                workbench.place_collection(outline_check.snapshot(actions.status(check_outlines).enabled), box, view,
                    area);
            } else if (view == "notes.outline") present_outline(workbench, box, area);
            else if (const auto snapshot = extensions.collection_snapshot(view))
                workbench.place_collection(snapshot, box, view, area);
            else workbench.place_collection(collection(view), box, view, area);
            if (view == "notes.draft") workbench.select_collection_row(active_draft(), view);
        };
        for (std::size_t i = 0; i < destinations.size(); ++i) {
            const auto& destination = destinations[i];
            const auto& box = destination.box;
            if (box.width <= 0 || box.height <= 0) continue;
            const auto group = layout.selected_container(destination.area);
            if (group == "notes.writing" && layout.stacked(group)) {
                presented_stacks.insert(group);
                for (const auto& section : writing.present(workbench, box, frame.scale))
                    mount_view(section.view, section.body, destination.area);
            } else if (layout.stacked(group) && extensions.has_view(layout.selected(destination.area))) {
                presented_stacks.insert(group);
                auto& stack = controller.stack_for(group);
                for (const auto& section : stack.present(workbench, box, frame.scale))
                    mount_view(section.view, section.body, destination.area);
            } else if (const auto view = destination.header.content_view(); !view.empty()) {
                mount_view(view, box, destination.area);
            }
        }
        controller.hide_unused_stacks(workbench, presented_stacks);
        workbench.finish_collections();
        if (show_outline_overlay) {
            workbench.place_overlay({"notes-status", "Outline Checks",
                outline_check.result.error.empty() ? "All draft outlines valid." : outline_check.result.error,
                {{"retry", "Re-check", true}}, OverlayAnchor::BottomRight, {},
                outline_check.result.error.empty() ? OverlaySeverity::Info : OverlaySeverity::Error, true},
                {geometry.work_area.x, geometry.work_area.y, geometry.work_area.width, geometry.work_area.height});
        } else {
            workbench.hide_overlay("notes-status");
        }
        const bool failed = !outline_check.result.error.empty();
        workbench.place_status_bar(geometry.status_bar, {"notes/status", "Status Bar", {{"outline-checks",
            outline_check.status(), failed ? "Failed" : "Checks", failed ? outline_check.result.error : "Show outline checks",
            outline_check.key(), true, true, failed}}});
        if (!moved_view_focus.empty()) {
            const auto view = std::exchange(moved_view_focus, {});
            if (!controller.focus_stack_view(workbench, view, workbench.focus_origin()))
                workbench.focus_view_tab(view, workbench.focus_origin());
        }
    }

    void place_picker(Workbench& workbench, Frame frame) {
        if (!workbench.quick_pick_open()) return;
        frame.scale = last_frame.scale;
        std::vector<CommandContribution> items;
        const float width = std::max(1.f, static_cast<float>(frame.width) - 24);
        const auto place = [&] {
            const auto center = workbench.view_header_bounds(command_center_mount);
            const auto y = center.height > 0 ? 6.f * frame.scale : 30.f;
            workbench.place_quick_pick(items, {12, y, width, frame.height * .65f});
        };
        if (preferences.active()) {
            const float room = std::max(1.f,static_cast<float>(frame.width)-24);
            const float width = std::min(600.f*frame.scale,room);
            // The Settings panel holds the settings, so the editor gets none and shows only shortcuts.
            static const Settings none({});
            preferences.present(workbench,{(frame.width-width)*.5f,12,width,std::max(1.f,static_cast<float>(frame.height)-24)},
                none,keys,{},{},[this](auto id) { return shortcut_label(id); });
            return;
        }
        if (extension_manager.active()) {
            const float manager_width = std::max(1.f, std::min(620.f * frame.scale, static_cast<float>(frame.width) - 24));
            extension_manager.present(workbench, {(frame.width - manager_width) * .5f, 24, manager_width,
                std::max(1.f, frame.height * .72f)}, extensions);
            return;
        }
        switch (picker) {
        case Picker::Drafts:
        case Picker::SeveralDrafts:
            for (const auto& note : notes) {
                const bool available = note.id != active_draft();
                items.push_back({note.id, note.title, {}, {}, available, {},
                    available ? "" : "This draft is already open."});
            }
            return place();
        case Picker::TabActions: {
            if (!tab_action) return;
            const auto& [group,id] = *tab_action;
            const auto anchor = workbench.bounds(draft_control(group,id));
            workbench.place_view_menu(editor_tab_menu(editors,id), anchor,
                {8, 8, static_cast<float>(frame.width) - 16, static_cast<float>(frame.height) - 16});
            return;
        }
        case Picker::Commands:
        case Picker::Toolbar:
        case Picker::RowActions: {
            const bool row_actions = picker == Picker::RowActions;
            if (row_actions && !row_context) return place();
            const auto entries = row_actions ? extensions.row_actions(*row_context) : actions.present(picker_targets);
            for (const auto& action : entries) {
                const auto& definition = action.definition;
                items.push_back({definition.id, definition.title, row_actions ? row_context->title() : definition.category, definition.shortcut,
                    action.status.enabled, definition.keywords, action.status.disabled_reason});
            }
            return place();
        }
        case Picker::MenuBar: {
            if (!menu_request) return;
            // Placement groups become categories, which a menu draws as separators. The collapsed menu bar lists
            // the menus.
            const auto entries = actions.present(picker_targets);
            std::vector<std::string> groups;
            for (const auto& action : entries) groups.push_back(std::to_string(action.group));
            for (std::size_t i = 0; i < entries.size(); ++i) {
                const auto& action = entries[i];
                items.push_back({action.definition.id, action.definition.title, groups[i], action.definition.shortcut,
                    action.status.enabled, {}, action.status.disabled_reason, {}, 0, action.status.checked});
            }
            if (menu_request->surface == menu_bar_surface)
                for (const auto& menu : menu_bar) items.push_back({menu.id, menu.title, {}, {}});
            workbench.place_view_menu(items, menu_request->anchor,
                {8, 8, static_cast<float>(frame.width) - 16, static_cast<float>(frame.height) - 16});
            return;
        }
        case Picker::ExtensionFile: {
            const auto path = workbench.quick_pick_query();
            if (!path.empty()) items.push_back({path, path, "Local manifest", {}, true});
            return place();
        }
        }
    }

    static constexpr std::array region_mounts{
        std::tuple{primary, WorkbenchRegion::PrimarySideBar, std::string_view{"primary"}},
        std::tuple{secondary, WorkbenchRegion::SecondarySideBar, std::string_view{"secondary"}},
        std::tuple{panel, WorkbenchRegion::Panel, std::string_view{}}};

    std::pair<WorkbenchRegion, std::string_view> focus_location(const Workbench& workbench) const {
        if (workbench.status_bar_focused()) return {WorkbenchRegion::StatusBar, {}};
        if (workbench.view_header_focused(command_center_mount)) return {WorkbenchRegion::CommandBar, {}};
        for (std::size_t g = 0; g < max_mounted_groups; ++g)
            if (workbench.view_header_focused(editor_header_mount(g))) return {WorkbenchRegion::EditorToolbar, editor_action_view};
        for (std::size_t g = 0; g < max_mounted_groups; ++g)
            if (workbench.collection_focused(editor_body_mount(g))) return {WorkbenchRegion::Editor, editor_action_view};
        if (const auto view = controller.focused_stack_view(workbench); !view.empty())
            for (const auto& [area, region, mount] : region_mounts)
                if (layout.area(view) == area) return {region, view};
        for (const auto& [area, region, mount] : region_mounts) {
            const auto view = layout.selected(area);
            if (!view.empty() && (workbench.view_header_focused(mount) || workbench.collection_focused(view))) return {region, view};
        }
        return {workbench.keyboard_active() ? WorkbenchRegion::ActivityBar : WorkbenchRegion::None, {}};
    }

    std::string_view focused_view(const Workbench& workbench) const { return focus_location(workbench).second; }

    void cycle_regions(Workbench& workbench, int step) {
        if (!step || workbench.modal_open()) return;
        cycle_workbench_focus(focus_location(workbench).first, step, [&](WorkbenchRegion region) {
            if (region == WorkbenchRegion::ActivityBar) return sidebar_mode && workbench.focus_section(Section::Activity);
            if (region == WorkbenchRegion::EditorToolbar)
                return workbench.focus_view_header(editor_header_mount(editors.focused()));
            if (region == WorkbenchRegion::Editor) return workbench.focus_collection(editor_body_mount(editors.focused()));
            if (region == WorkbenchRegion::StatusBar) return workbench.focus_status_bar();
            if (region == WorkbenchRegion::CommandBar) return workbench.focus_view_header(command_center_mount);
            for (const auto& [area, candidate, mount] : region_mounts) {
                if (candidate != region) continue;
                const auto view = layout.selected(area);
                if (view.empty()) return false;
                if (controller.focus_stack_view(workbench, view)) return true;
                return workbench.focus_view_header(mount) || workbench.focus_collection(view);
            }
            return false;
        });
    }

    void dispatch(Workbench& workbench) {
        if (preferences.active()) {
            preferences.dispatch(workbench,[this](auto scope,bool,auto id,auto value) {
                return edit_shortcut(scope,id,std::move(value));
            });
            return;
        }
        if (extension_manager.active()) {
            extension_manager.dispatch(workbench);
            extension_manager.apply(extensions);
            if (extension_manager.take_install_request()) {
                picker = Picker::ExtensionFile;
                workbench.open_quick_pick({"Enter a local .rvis.json path", "Enter the full manifest path."});
            }
            return;
        }
        for (const auto& delta : workbench.take_sash_deltas()) {
            if (delta.id.rfind("editor-grid", 0) == 0) {
                if (delta.reset) editors.reset_sash(delta.id);
                else editors.resize_sash(delta.id, delta.delta, last_geometry.editor, last_frame.scale);
            } else if (delta.reset) {
                if (delta.id == "sash.primary") layout.extent(primary).fraction = .25f;
                else if (delta.id == "sash.secondary") layout.extent(secondary).fraction = .25f;
                else if (delta.id == "sash.panel") layout.extent(panel).fraction = .3f;
            } else {
                last_geometry.apply_sash_delta(layout, delta.id, delta.delta, last_frame.scale);
            }
        }
        if (const auto moved_container = workbench.take_container_placement()) {
            if (layout.place_container(*moved_container)) {
                const auto view = layout.selected(moved_container->area);
                if (!view.empty()) moved_view_focus = view;
            }
        }
        if (const auto ov = workbench.take_overlay_event()) {
            if (ov->dismissed) show_outline_overlay = false;
            else if (ov->action_id == "retry") {
                last_overlay_action = ov->action_id;
                actions.invoke(check_outlines);
            }
        }
        for (const auto& event : workbench.take_status_actions())
            if (event.id == "outline-checks" && event.target == outline_check.key()) layout.reveal(checks_view);
        if (const auto event = workbench.take_collection_interaction(checks_view);
                event && event->action == CollectionAction::ActivateEmpty && event->row == check_outlines &&
                event->scope == (outline_check.generation ? outline_check.key() : checks_view))
            actions.invoke(check_outlines);
        for (std::size_t index = 0; index < max_mounted_groups; ++index) {
            const auto body_mount = editor_body_mount(index);
            const auto hdr_mount = editor_header_mount(index);
            if (const auto crumb = workbench.take_breadcrumb_activation(body_mount)) {
                last_breadcrumb_clicked = *crumb;
                if (*crumb == "workspace") layout.reveal("notes.draft");
                else if (crumb->rfind("heading:", 0) == 0) layout.reveal("notes.outline");
            }
            workbench.take_collection_activation(body_mount);
            if (workbench.collection_focused(body_mount)) editors.focus(index);
            for (const auto& command : workbench.take_view_commands(hdr_mount)) {
                if (command == view_header_id(Action::Overflow, {})) {
                    workbench.open_view_header_overflow(hdr_mount);
                    continue;
                }
                // A group's actions act on that group, so its draft becomes the editor target first.
                if (command == view_header_id(Action::Command, more_tools)) {
                    editors.focus(index);
                    next_picker = Picker::Toolbar;
                    continue;
                }
                if (command == view_header_id(Action::Command, "notes.new")) {
                    editors.focus(index);
                    actions.invoke("notes.new");
                    continue;
                }
                for (const auto& id : editors.group(index).tabs) {
                    if (command == view_header_id(Action::EditorClose, id)) {
                        focus_draft_tab = editors.close(id);
                        break;
                    }
                    if (command == view_header_id(Action::View, id)) {
                        editors.open(id);
                        break;
                    }
                }
            }
        }
        for (const auto& gesture : workbench.take_editor_tab_gestures()) {
            std::optional<std::size_t> source_idx, target_idx;
            for (std::size_t g = 0; g < max_mounted_groups; ++g) {
                const auto m = editor_header_mount(g);
                if (m == gesture.mount) source_idx = g;
                if (m == gesture.target_mount) target_idx = g;
            }
            if (!source_idx || editors.location(gesture.tab) != *source_idx) continue;
            if (gesture.select_only) {
                focus_draft_tab = editors.open(gesture.tab);
            } else if (gesture.anchor.empty() && gesture.target_mount.empty()) {
                tab_action = std::pair{*source_idx, gesture.tab};
                workbench.focus_control(draft_control(*source_idx, gesture.tab), workbench.focus_origin());
                next_picker = Picker::TabActions;
            } else if (gesture.split_direction && target_idx) {
                focus_draft_tab = editors.split_with_tab(gesture.tab, *target_idx, *gesture.split_direction);
            } else if (target_idx && *target_idx != *source_idx) {
                focus_draft_tab = editors.move_tab(gesture.tab, *target_idx, gesture.anchor, gesture.after);
            } else if (!gesture.anchor.empty() && editors.reorder(gesture.tab, gesture.anchor, gesture.after)) {
                focus_draft_tab = editors.open(gesture.tab);
            }
        }
        controller.dispatch_stacks(workbench);
        if (const auto move = workbench.take_view_placement(); move && layout.place_view(*move))
            moved_view_focus = move->view;
        if (auto chosen = workbench.take_collection_activation("notes.draft"); chosen && find_draft(*chosen)) editors.open(*chosen);
        if (const auto event = workbench.take_collection_interaction("notes.outline");
                event && event->action == CollectionAction::ToggleBranch) outline.toggle(event->row);
        const auto row_actions = [&](std::string_view view) {
            if (view.empty()) return;
            if (const auto event = workbench.take_collection_interaction(view);
                    event && event->action == CollectionAction::ShowActions) {
                row_context = extensions.capture_row(view, *event);
                if (row_context) next_picker = Picker::RowActions;
            }
        };
        for (const auto* region : {&header, &drafts, &library}) row_actions(region->content_view());
        for (const auto area : {panel, primary, secondary}) {
            const auto group = layout.selected_container(area);
            if (!group.empty() && layout.stacked(group))
                for (const auto& section : controller.stack_for(group).sections()) row_actions(section.view);
        }
        for (const auto& command : workbench.take_commands()) {
            if (actions.invoke(command)) continue;
            const auto view = activity.activate(command, extensions.activity_destinations());
            if (extensions.has_view(view)) moved_view_focus = view;
        }
        if (auto request = workbench.take_menu_bar_request()) {
            menu_request = std::move(*request);
            next_picker = Picker::MenuBar;
        }
        bool palette_from_center = false;
        for (const auto action : workbench.take_command_center_actions()) {
            if (action == CommandCenterAction::QuickOpen) actions.invoke("notes.find");
            else palette_from_center = actions.invoke("notes.commands");
        }
        const auto dispatch_header = [&](ViewHeader& region, ViewArea area, std::string_view mount) {
            for (const auto& command : workbench.take_view_commands(mount)) {
                const std::string view(layout.selected(area)), container(layout.container(view));
                if (region.invoke(command) && !view.empty() && layout.container(view) != container)
                    moved_view_focus = view;
            }
        };
        dispatch_header(header, panel, {});
        dispatch_header(drafts, primary, "primary");
        dispatch_header(library, secondary, "secondary");
        extensions.set_editor_target("drafts", active_draft());
        const std::string file_input(picker == Picker::ExtensionFile ? workbench.quick_pick_query() : std::string_view{});
        if (const auto picked = workbench.take_quick_pick_result()) {
            if (!picked->dismissed()) switch (picker) {
            case Picker::Drafts:
                open_draft(picked->id);
                break;
            case Picker::SeveralDrafts:
                if (!picked->ids.empty() && std::all_of(picked->ids.begin(), picked->ids.end(),
                        [&](const auto& id) { return find_draft(id) != nullptr; })) {
                    for (const auto& id : picked->ids) editors.open_background(id);
                    open_draft(picked->ids.front());
                }
                break;
            case Picker::TabActions:
                if (tab_action) focus_draft_tab = apply_editor_tab_action(editors,tab_action->second,tab_action->first,picked->id);
                break;
            case Picker::Commands:
            case Picker::Toolbar:
            case Picker::MenuBar: {
                const auto target = std::find_if(picker_targets.begin(), picker_targets.end(),
                    [&](const auto& item) { return item.id() == picked->id; });
                if (target != picker_targets.end()) actions.invoke(*target);
                // The collapsed menu bar opens the chosen menu in its place.
                const auto menu = std::find_if(menu_bar.begin(), menu_bar.end(),
                    [&](const auto& item) { return item.id == picked->id; });
                if (picker == Picker::MenuBar && menu_request && menu_request->surface == menu_bar_surface &&
                        menu != menu_bar.end()) {
                    menu_request = MenuBarRequest{menu->id, menu->surface, menu_request->anchor,
                        menu_request->keyboard};
                    next_picker = Picker::MenuBar;
                }
                break;
            }
            case Picker::ExtensionFile:
                extension_manager.queue_install(file_input == picked->id ? std::filesystem::u8path(picked->id) : std::filesystem::path{});
                extension_manager.apply(extensions);
                break;
            case Picker::RowActions:
                if (row_context) extensions.invoke_row(picked->id, *row_context);
                break;
            }
            row_context.reset();
            tab_action.reset();
            picker_targets.clear();
            if (picker == Picker::ExtensionFile) {
                picker = Picker::Drafts;
                extension_manager.open(workbench);
            }
        }
        if (const auto requested = std::exchange(next_picker, {})) {
            picker = *requested;
            switch (picker) {
            case Picker::Drafts: workbench.open_quick_pick({"Find draft", "No matching drafts."}); break;
            case Picker::SeveralDrafts:
                workbench.open_quick_pick({"Find drafts", "No matching drafts.", QuickPickPresentation::Picker, "Open Selected Drafts"});
                break;
            case Picker::TabActions:
                workbench.open_quick_pick({"Tab Actions", "No available tab actions.", QuickPickPresentation::Menu});
                break;
            case Picker::Commands: {
                const auto view = palette_from_center || workbench.view_header_focused(command_center_mount) ?
                    std::string_view(command_center_view) : focused_view(workbench);
                picker_targets = actions.capture_actions("palette", extensions.action_context(view));
                workbench.open_quick_pick({"Search commands", "No matching commands."});
                break;
            }
            case Picker::Toolbar:
                picker_targets = actions.capture_actions(editor_title_actions,
                    extensions.action_context(editor_action_view));
                workbench.open_quick_pick({"More tools", "No available tools."});
                break;
            case Picker::ExtensionFile: break;
            case Picker::RowActions: workbench.open_quick_pick({"Search row actions", "No available row actions."}); break;
            case Picker::MenuBar:
                picker_targets.clear();
                if (menu_request && menu_request->surface != menu_bar_surface)
                    picker_targets = actions.capture_actions(menu_request->surface,
                        extensions.action_context(focused_view(workbench)));
                if (!menu_request || !workbench.open_menu_bar_menu(*menu_request, {"Menu", "No commands."}))
                    menu_request.reset();
                break;
            }
        }
        if (std::exchange(settings_requested, false)) {
            if (!settings_pane) {
                SettingsPane::Options options;
                options.workspace_values = true;
                settings_pane.emplace(workbench, store, std::move(options));
            }
            settings_pane->open();
        }
        if (std::exchange(shortcuts_requested, false)) preferences.open(workbench, true);
        if (std::exchange(manage_extensions_requested, false)) extension_manager.open(workbench);
        cycle_regions(workbench, std::exchange(focus_step, 0));
    }

    bool dispatch_shortcut(const Workbench& workbench, std::string_view chord) const {
        if (chord.empty() || workbench.modal_open()) return false;
        for (const auto& row : builtin_keys)
            if (configured_shortcut(row,&keys).chord == chord) return actions.invoke(row.setting.id);
        const auto view = focused_view(workbench);
        return extensions.invoke_shortcut(chord, view.empty() && !workbench.keyboard_active() ? editor_action_view : view);
    }
};

void verify_settings(Workbench& workbench, const std::filesystem::path& packages) {
    const bool contributed = std::filesystem::is_regular_file(packages / "org.rmlui-visual.document-tools.rvis.json");
    struct Folder {
        std::filesystem::path path;
        Folder() {
            static std::atomic<std::uint64_t> counter{0};
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
#ifdef _WIN32
            const auto pid = static_cast<std::uint64_t>(GetCurrentProcessId());
#else
            const auto pid = static_cast<std::uint64_t>(getpid());
#endif
            const auto base = std::filesystem::temp_directory_path();
            for (int attempt = 0; attempt < 64; ++attempt) {
                auto candidate = base / ("rmlui-visual-notes-" + std::to_string(pid) + "-" +
                    std::to_string(stamp) + "-" + std::to_string(++counter));
                std::error_code ec;
                if (std::filesystem::create_directory(candidate, ec)) {
                    path = std::move(candidate);
                    return;
                }
                if (ec && ec != std::errc::file_exists)
                    throw std::filesystem::filesystem_error("Cannot create temporary notes folder", candidate, ec);
            }
            throw std::runtime_error("Cannot create unique temporary notes folder");
        }
        ~Folder() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } folder;
    const auto file = folder.path / "settings.json";
    const auto start = [&](Notes& started) {
        started.store.set(language_setting, std::string("en"), SettingScope::Session);
    };
    Notes notes(contributed ? packages : std::filesystem::path{}, {}, file);
    start(notes);
    const auto localized = notes.store.settings().search(u8"THE\u0300ME", {}, [](const auto& label) {
        return label == "Color theme" ? std::string(u8"Th\u00e8me de couleurs") : label;
    });
    check(localized.size() == 1 && localized.front()->id == theme_setting,
        "A decomposed French settings query lost the exact setting ID");
    const Frame frame{1040, 840};
    const auto refresh = [&] { notes.present(workbench,frame); notes.place_picker(workbench,frame); };
    const auto choose = [&](std::string_view id) {
        const auto row = workbench.quick_pick_bounds(id);
        check(row.width > 0 && row.height > 0, ("The settings editor lost " + std::string(id)).c_str());
        const float x = row.x + row.width / 2, y = row.y + row.height / 2;
        workbench.input_quick_pick({{x, y, 0, true}});
        workbench.input_quick_pick({{x, y, 0, false, true}});
        notes.dispatch(workbench);
        refresh();
    };
    const auto type = [&](std::u32string_view query) {
        QuickPickInput input;
        input.pointer.ctrl = true;
        input.keys = {QuickPickKey::A};
        workbench.input_quick_pick(input);
        workbench.input_quick_pick({{},query});
    };
    const auto record = [&](std::string chord) {
        check(notes.preferences.recording(), "The shared editor did not enter shortcut recording");
        check(!notes.dispatch_shortcut(workbench,chord), "Recording leaked the chord to a command");
        notes.preferences.record(std::move(chord));
        refresh();
        choose(":apply");
    };
    // Works a control of the open panel by the end of its ID, as assistive technology does.
    const auto press = [&](const std::string& id) {
        AccessibilityFrame host;
        workbench.describe_accessibility(host);
        const auto found = std::find_if(host.controls.begin(), host.controls.end(), [&](const auto& node) {
            return node.id.size() > id.size() && node.id.compare(node.id.size() - id.size(), id.size(), id) == 0;
        });
        check(found != host.controls.end() &&
            notes.settings_pane->accessibility_request({AccessibleAction::Invoke, found->id, {}}),
            ("The Settings panel lost " + id).c_str());
        refresh();
    };
    const auto light = [&] { return workbench.theme_type() == ColorThemeType::Light; };
    refresh();
    check(notes.actions.invoke("notes.settings"), "The workbench lost its settings command");
    notes.dispatch(workbench);
    refresh();
    check(notes.settings_pane && notes.settings_pane->is_open() && workbench.modal_open() &&
        !notes.dispatch_shortcut(workbench, "Ctrl+P"), "The Settings panel did not open, or a shortcut ran behind it");
    const auto theme = "/" + std::string(theme_setting);
    press(theme);
    press(theme + "/light");
    check(light(), "A user choice did not update the renderer");
    check(notes.store.set(theme_setting, std::string("dark"), SettingScope::Workspace),
        "The workspace theme was refused");
    refresh();
    check(!light(), "The workspace did not take precedence");
    check(notes.store.reset(theme_setting, SettingScope::Workspace), "The workspace theme could not be reset");
    refresh();
    check(light(), "Reset did not inherit the user choice");
    const auto size = "/" + std::string(text_size_setting);
    press(size);
    press(size + "/120%");
    check(notes.last_frame.appearance.text_size == 1.2f && notes.last_frame.scale == frame.scale,
        "Choosing larger UI text changed interface scale or failed to update the frame");
    check(notes.store.set(text_size_setting, std::string("90%"), SettingScope::Workspace),
        "The workspace text size was refused");
    refresh();
    check(notes.last_frame.appearance.text_size == .9f,
        "The workspace UI text size did not override the user choice");
    check(notes.settings_pane->input({{}, {}, {QuickPickKey::Dismiss}}) && !notes.settings_pane->is_open() &&
        !workbench.modal_open(), "Escape did not close the Settings panel");
    refresh();

    check(notes.actions.invoke("notes.shortcuts"), "The workbench lost its shortcuts command");
    notes.dispatch(workbench);
    refresh();
    check(notes.preferences.prompt() == "Search shortcuts" && workbench.quick_pick_bounds(":settings").width == 0,
        "The shortcuts editor still offers a second Settings page");
    choose(":workspace");
    type(U"New note");
    choose("notes.new");
    choose(":record");
    const auto intact = notes.keys.serialize(SettingScope::Workspace);
    record("Ctrl+P");
    check(notes.preferences.recording() && notes.keys.serialize(SettingScope::Workspace) == intact &&
        notes.preferences.header().message.find("Find draft (Ctrl+P)") != std::string::npos,
        "A conflicting edit was published or omitted its owner");
    record("Ctrl+Shift+Y");
    check(!notes.preferences.recording() && notes.actions.describe("notes.new")->definition.shortcut == "Ctrl+Shift+Y",
        "The previously unbound action did not publish its shared label");
    if (contributed) {
        constexpr auto setting = "extension.org.rmlui-visual.document-tools.inspect";
        type(U"Ctrl+Shift+F12");
        choose(setting);
        choose(":record");
        record("Ctrl+Shift+F11");
        check(!notes.preferences.recording() && notes.shortcut_label(setting) == "Ctrl+Shift+F11",
            "The contributed shortcut was not overridden");
    }
    choose(":close");
    const auto count = notes.notes.size();
    check(notes.dispatch_shortcut(workbench,"Ctrl+Shift+Y") && notes.notes.size() == count + 1,
        "The newly assigned key did not invoke the original Notes action");
    if (contributed) {
        const auto id = "org.rmlui-visual.document-tools.inspect";
        const auto context = notes.extensions.action_context(editor_action_view);
        check(notes.actions.describe(id,context)->definition.shortcut == "Ctrl+Shift+F11",
            "The contributed action did not use its new key label");
        check(workbench.focus_collection(editor_mount), "Focus the exact draft before testing the shortcut");
        notes.layout.reveal("notes.archive");
        refresh();
        check(!notes.dispatch_shortcut(workbench,"Ctrl+Shift+F12") &&
            notes.dispatch_shortcut(workbench,"Ctrl+Shift+F11") && notes.layout.selected(panel) == "notes.outline",
            "The contributed shortcut did not use its new chord in the focused editor");
    }

    Notes reopened(contributed ? packages : std::filesystem::path{}, {}, file);
    start(reopened);
    const auto text_size = [&] {
        reopened.present(workbench, frame);
        return reopened.last_frame.appearance.text_size;
    };
    check(notes.store.problem().empty() && reopened.store.problem().empty() &&
        reopened.keys.restore(SettingScope::Workspace,notes.keys.serialize(SettingScope::Workspace)) &&
        std::get<std::string>(reopened.store.settings().value(theme_setting)) == "light" &&
        reopened.shortcut_label("notes.new") == "Ctrl+Shift+Y",
        "The independent consumer failed to round-trip the settings and bindings");
    check(text_size() == .9f && reopened.store.reset(text_size_setting, SettingScope::Workspace) &&
        text_size() == 1.2f && !reopened.store.set(text_size_setting, std::string("140%")) &&
        reopened.store.reset(text_size_setting) && text_size() == 1.f,
        "UI text size did not round-trip, reject unsupported sizes or reset to inherited and default values");
    // Later checks start from the default theme and text size.
    check(reopened.store.reset(theme_setting), "The theme could not be reset");
    reopened.present(workbench, frame);
    std::cout << "Independent Notes shared settings and shortcuts passed search, layers, reset, recording, conflicts, modal focus and restore\n";
}

// The editor's actions end its tab strip, as VS Code's editor title actions do: 22 px icon buttons 4 px apart that stay
// while narrowing drops tabs into the strip's overflow.
void verify_editor_actions(Workbench& workbench) {
    Notes notes;
    notes.notes.front().title = "A";
    notes.notes.push_back({"draft-2", "Lens", {}});
    notes.notes.push_back({"draft-3", "Tripod", {}});
    for (const auto* id : {"draft-2", "draft-3", "draft-1"}) notes.editors.open(id);
    const Frame wide{1200, 600, 2}, narrow{400, 600, 2};
    const auto add = editor_action("notes.new");
    const auto overflow = draft_control(0, {}, Action::Overflow);
    const auto inside = [](const Rect& box, const Rect& strip) {
        return box.width > 0 && box.x >= strip.x && box.x + box.width <= strip.x + strip.width + .5f &&
            box.y >= strip.y && box.y + box.height <= strip.y + strip.height + .5f;
    };
    const auto press = [&](const Rect& box) {
        Input pointer{box.x + box.width / 2, box.y + box.height / 2};
        pointer.down = true;
        workbench.input(pointer);
        pointer.down = false;
        pointer.up = true;
        workbench.input(pointer);
        notes.dispatch(workbench);
    };
    notes.present(workbench, wide);
    const auto strip = workbench.view_header_bounds(editor_headers[0]);
    const auto button = workbench.bounds(add);
    check(inside(button, strip), "New note lies outside the tab strip");
    const auto last_close = workbench.bounds(draft_control(0, "draft-3", Action::EditorClose));
    const auto first_tab = workbench.bounds(draft_control(0, "draft-1", Action::View));
    check(strip.height == first_tab.height && button.width == 22 * wide.scale && button.height == 22 * wide.scale &&
        button.x >= last_close.x + last_close.width &&
        std::abs(strip.x + strip.width - button.x - button.width - 8 * wide.scale) <= .5f,
        "New note is not a 22 px button 8 px from the end of the tab row, after its tabs");
    const auto first_close = workbench.bounds(draft_control(0, "draft-1", Action::EditorClose));
    check(first_tab.width > 0 && first_close.x + first_close.width - first_tab.x == 120 * wide.scale &&
        first_close.width == 28 * wide.scale, "A short editor tab is not 120 wide with a 28 wide close slot");
    check(std::abs(workbench.collection_bounds(editor_mount).y - strip.y - strip.height) <= .5f,
        "The editor body does not start directly below the tab strip");
    const auto drafts = notes.notes.size();
    press(button);
    check(notes.notes.size() == drafts + 1, "Clicking New note in the tab strip did not create a draft");
    notes.present(workbench, wide);
    check(workbench.focus_control(add), "The tab strip could not focus New note");
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    notes.dispatch(workbench);
    check(notes.notes.size() == drafts + 2, "Enter on New note in the tab strip did not create a draft");

    notes.present(workbench, narrow);
    const auto narrow_strip = workbench.view_header_bounds(editor_headers[0]);
    const auto narrow_button = workbench.bounds(add), more = workbench.bounds(overflow);
    check(inside(narrow_button, narrow_strip) && narrow_button.width == 22 * narrow.scale &&
        workbench.focused_control() == add, "Narrowing the editor hid New note or moved its focus");
    check(workbench.bounds(draft_control(0, "draft-1")).width > 0 &&
        workbench.bounds(draft_control(0, "draft-3")).width == 0 && inside(more, narrow_strip) &&
        more.x + more.width <= narrow_button.x + .5f,
        "Narrowing the editor did not drop its tabs into the overflow before the actions");
    check(workbench.focus_control(overflow), "The tab overflow is not reachable by keyboard");
    workbench.input(enter);
    notes.dispatch(workbench);
    notes.place_picker(workbench, narrow);
    check(workbench.quick_pick_open() &&
        workbench.quick_pick_bounds(view_header_id(Action::View, "draft-3")).height > 0 &&
        workbench.quick_pick_bounds(view_header_id(Action::View, "draft-1")).height == 0,
        "The tab overflow does not list the tabs that do not fit");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    notes.dispatch(workbench);
    check(workbench.focused_control() == overflow && workbench.reload() && workbench.focused_control() == overflow,
        "Closing the tab overflow or reloading lost its focus");
    notes.present(workbench, wide);
    check(workbench.bounds(overflow).width == 0 && workbench.bounds(draft_control(0, "draft-3")).width > 0 &&
        workbench.bounds(add).width > 0, "Widening the editor did not restore its tabs");

    // Each group's actions act on that group, as VS Code's do: New note in the unfocused group focuses it first.
    check(notes.editors.split_with_tab("draft-3", 0, SplitDirection::Right) && notes.editors.focus(0),
        "Could not split the drafts into two groups");
    notes.present(workbench, wide);
    const auto second = workbench.bounds(editor_action("notes.new", 1));
    check(second.width > 0, "The second group's strip has no New note");
    const auto before_split_note = notes.notes.size();
    press(second);
    check(notes.editors.focused() == 1 && notes.notes.size() == before_split_note + 1,
        "New note in the second group did not act on that group");
    workbench.clear_focus();
    std::cout << "Independent Notes editor actions ended the tab strip and outlasted its tabs at 200%\n";
}

void verify_menu_bar(Workbench& workbench) {
    Notes notes;
    const Frame frame{1040, 600};
    const auto refresh = [&] {
        notes.dispatch(workbench);
        notes.place_picker(workbench, frame);
    };
    const auto keys = [&](std::vector<QuickPickKey> pressed) {
        workbench.input_quick_pick({{}, {}, std::move(pressed)});
        refresh();
    };
    notes.present(workbench, frame);
    const auto file = workbench.bounds(menu_bar_title("file"));
    check(file.width > 0 && workbench.bounds(menu_bar_title("view")).width > 0, "Notes did not show its menu bar");
    Input pointer{file.x + file.width / 2, file.y + file.height / 2};
    pointer.down = true;
    workbench.input(pointer);
    pointer.down = false;
    pointer.up = true;
    workbench.input(pointer);
    refresh();
    check(workbench.quick_pick_open() && workbench.quick_pick_bounds("notes.new").width > 0 &&
        workbench.quick_pick_bounds("notes.settings").width > 0 && workbench.quick_pick_bounds("notes.find").width == 0,
        "The File menu does not list the actions on menubar.file");
    check(workbench.quick_pick_bounds("notes.settings", QuickPickPart::Separator).height > 0,
        "The File menu does not separate its placement groups");
    keys({QuickPickKey::Right});
    check(workbench.quick_pick_bounds("notes.find").width > 0 && workbench.quick_pick_bounds("notes.new").width == 0,
        "Right in the File menu did not open the Edit menu");
    keys({QuickPickKey::Right});
    check(workbench.quick_pick_bounds("notes.stack-views").width > 0 &&
        workbench.quick_pick_bounds("workbench.focusNextRegion").width > 0, "Right did not open the View menu");
    keys({QuickPickKey::Accept});
    check(workbench.quick_pick_open() && notes.picker == Notes::Picker::Commands,
        "Command Palette in the View menu did not open the palette");
    keys({QuickPickKey::Dismiss});
    check(workbench.focus_menu_bar() && workbench.focused_control() == menu_bar_title("file"),
        "Alt did not focus the File title");
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    refresh();
    check(workbench.quick_pick_bounds("notes.new").width > 0, "Enter on the File title did not open its menu");
    keys({QuickPickKey::Dismiss});
    check(!workbench.quick_pick_open() && workbench.focused_control() == menu_bar_title("file"),
        "Escape in the File menu did not return to its title");
    Input escape;
    escape.escape = true;
    workbench.input(escape);
    check(!workbench.menu_bar_focused(), "Escape on the File title did not leave the menu bar");

    // A narrow bar collapses into the application menu, and the menu chosen in it keeps the menu bar's behavior.
    const Frame narrow{360, 600};
    notes.present(workbench, narrow);
    const auto more = workbench.bounds(application_menu_id);
    check(more.width > 0 && workbench.bounds(menu_bar_title("file")).width == 0,
        "Notes' narrow menu bar did not collapse");
    pointer = Input{more.x + more.width / 2, more.y + more.height / 2};
    pointer.down = true;
    workbench.input(pointer);
    pointer.down = false;
    pointer.up = true;
    workbench.input(pointer);
    notes.dispatch(workbench);
    notes.place_picker(workbench, narrow);
    check(workbench.quick_pick_bounds("edit").width > 0, "The collapsed menu does not list Notes' menus");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Down, QuickPickKey::Accept}});
    notes.dispatch(workbench);
    notes.place_picker(workbench, narrow);
    const auto find = workbench.quick_pick_bounds("notes.find");
    check(find.width > 0 && find.x >= more.x && find.x < more.x + more.width,
        "Choosing Edit in the collapsed menu did not open it under the collapsed title");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Right}});
    notes.dispatch(workbench);
    notes.place_picker(workbench, narrow);
    check(workbench.quick_pick_bounds("notes.stack-views").width > 0, "Right in the chosen menu did not open View");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    notes.dispatch(workbench);
    check(!workbench.quick_pick_open() && workbench.focused_control() == application_menu_id,
        "Escape in the chosen menu did not return to the collapsed title");
    workbench.clear_focus();
    std::cout << "Notes menu bar listed its File, Edit and View surfaces, moved between menus and ran a command\n";
}

void verify_command_center(Workbench& workbench) {
    Notes notes;
    notes.notes.push_back({"other-draft", "Other draft", {}});
    // At scale 2 the wide pill keeps the full label (38 % of 1600 is over 272 × 2), and the narrow one turns compact
    // while leaving room beside the app icon, the collapsed menu bar and, on Windows, the window controls.
    const Frame wide{1600, 600, 2}, narrow{700, 600, 2};
    const auto search = command_center_control(CommandCenterAction::QuickOpen);
    const auto commands = command_center_control(CommandCenterAction::CommandPalette);
    const auto geometry = [&](const Frame& frame) {
        const auto pill = workbench.view_header_bounds(command_center_mount);
        const auto left = workbench.bounds(search), right = workbench.bounds(commands);
        const auto controls = workbench.bounds(window_minimize_id);
        check(pill.width > 0 && std::abs(pill.height - 22 * frame.scale) <= .5f && pill.y >= 0 &&
            pill.y + pill.height <= 35 * frame.scale, "The command center is not a 22 px pill in the title bar");
        check(left.width > 0 && std::abs(right.width - 22 * frame.scale) <= .5f && left.x >= pill.x &&
            left.x + left.width <= right.x + .5f && right.x + right.width <= pill.x + pill.width + .5f,
            "The command center's search label and palette button are not one pill");
        check(controls.width <= 0 || pill.x + pill.width <= controls.x,
            "The command center overlaps the window controls");
    };
    const auto click = [&](const std::string& id) {
        const auto box = workbench.bounds(id);
        Input pointer{box.x + box.width / 2, box.y + box.height / 2};
        pointer.down = true;
        workbench.input(pointer);
        pointer.down = false;
        pointer.up = true;
        workbench.input(pointer);
        notes.dispatch(workbench);
    };
    notes.present(workbench, wide);
    geometry(wide);
    check(workbench.view_header_bounds(command_center_mount).width >= 272 * wide.scale,
        "The wide command center is already compact");
    click(search);
    notes.place_picker(workbench, wide);
    check(workbench.quick_pick_bounds("other-draft").width > 0, "The header search did not open the draft finder");
    workbench.input_quick_pick({{}, U"Other", {QuickPickKey::Accept}});
    notes.dispatch(workbench);
    check(notes.active_draft() == "other-draft", "The command center opened the wrong draft");
    check(workbench.focus_control(commands), "Could not focus the command center's command button");
    notes.present(workbench, narrow);
    geometry(narrow);
    check(workbench.view_header_bounds(command_center_mount).width < 272 * narrow.scale,
        "The narrow command center did not turn compact");
    check(workbench.focused_control() == commands, "Changing to the compact header lost focus");
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    notes.dispatch(workbench);
    notes.place_picker(workbench, narrow);
    check(workbench.quick_pick_bounds("notes.new").width > 0, "The compact command button did not open the palette");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    notes.dispatch(workbench);
    check(!workbench.quick_pick_open() && workbench.focused_control() == commands, "Escape lost the launcher focus");
    auto blocked = narrow;
    blocked.blocked = true;
    notes.present(workbench, blocked);
    click(search);
    check(!workbench.quick_pick_open(), "A blocked command center opened a picker");

    notes.present(workbench, wide);
    for (const auto mount : editor_headers) workbench.hide_view_header(mount);
    constexpr auto mount = "tooltip-check";
    const auto tab = view_mount_control_id(mount, view_header_id(Action::View, "document"));
    std::vector<ViewHeaderItem> items{{Action::View, "document", "A long slide title that needs room", 0, true}};
    const auto place_tab = [&](float y, float width) { workbench.place_view_header(items, 530, y, width, 0, mount); };
    place_tab(58, 100);
    auto bounds = workbench.bounds(tab);
    workbench.clear_focus();
    workbench.input({bounds.x + 10, bounds.y + 10});
    auto tip = workbench.bounds("tooltip");
    check(tip.height > 0 && tip.y >= bounds.y + bounds.height && tip.y >= 35 * wide.scale,
        "The clipped tab's pointer tooltip covered the top bar");
    place_tab(530, 100);
    check(workbench.focus_control(tab), "Could not focus the clipped bottom tab");
    workbench.input({});
    tip = workbench.bounds("tooltip");
    check(tip.height > 0 && tip.y + tip.height <= workbench.bounds(tab).y,
        "The clipped tab's keyboard tooltip did not fit above the bottom tab");
    items.front().title = "Short title";
    place_tab(58, 280);
    workbench.input({});
    check(workbench.bounds("tooltip").height == 0 && workbench.focused_control() == tab,
        "A full tab label repeated itself or lost its accessible focus");
    workbench.hide_view_header(mount);
    workbench.clear_focus();
    std::cout << "Independent Notes command center passed compact layout, pointer, keyboard, focus, blocked input and tooltip geometry at 200%\n";
}

void verify_view_menu(Workbench& workbench) {
    constexpr auto mount = "overflow-check";
    std::vector<ViewHeaderItem> tabs;
    tabs.emplace_back(Action::View, "outline", "Document outline", 1, true);
    tabs.emplace_back(Action::View, "drafts", "Draft catalogue", 1);
    tabs.emplace_back(Action::Overflow, std::string_view{}, "More views", 1).glyph = u8"\u2026";
    const auto control = [&](std::size_t at) { return view_mount_control_id(mount, tabs[at].id); };
    const auto place = [&](float width) { workbench.place_view_header(tabs, 790 - width, 492, width, 70, mount, true); };
    workbench.update(Frame{800, 600, 2}, {});
    place(600);
    const auto selected = workbench.bounds(control(0));
    check(selected.width > 0 && workbench.bounds(control(2)).width == 0 && workbench.focus_control(control(1)),
        "A wide sidebar hid a reachable tab or exposed redundant overflow");
    place(selected.width + 42);
    const auto more = workbench.bounds(control(2));
    check(more.width > 0 && workbench.bounds(control(0)).width > 0 && workbench.bounds(control(1)).width == 0 &&
        workbench.focused_control() == control(2), "A narrow sidebar lost its tab focus instead of exposing overflow");
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    check(workbench.take_view_commands(mount) == std::vector<std::string>{tabs[2].id}, "Keyboard overflow lost its mounted ID");
    const auto open = [&] {
        workbench.open_quick_pick({"More views", "No matches", QuickPickPresentation::Menu});
        const auto box = workbench.place_view_menu({{"last-name", "Zulu", {}, {}},
            {"unavailable", "Unavailable", {}, {}, false}, {"first-name", "Alpha", {}, {}}}, more, {4, 4, 792, 592});
        check(box.width > 0 && box.x >= 4 && box.x + box.width <= 796 && box.y + box.height <= more.y &&
            workbench.quick_pick_bounds().width == 0, "A bottom-right view menu covered its anchor or exposed a search field");
    };
    open();
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    const auto dismissal = workbench.take_quick_pick_result();
    check(dismissal && dismissal->id.empty() && workbench.focused_control() == control(2),
        "Escape did not return focus to the mounted overflow button");
    open();
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    const auto first = workbench.take_quick_pick_result();
    check(first && first->id == "last-name", "An anchored menu changed the host's choice order");
    open();
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Down, QuickPickKey::Accept}});
    const auto next = workbench.take_quick_pick_result();
    check(next && next->id == "first-name", "Arrow navigation stopped at a disabled menu item");
    place(600);
    check(workbench.bounds(control(2)).width == 0 && workbench.bounds(control(1)).width > 0,
        "Widening the sidebar did not restore its hidden tab");
    workbench.hide_view_header(mount);
    std::cout << "Independent Notes sidebar overflow, anchored menu geometry, choice order and focus passed at 200%\n";
}

void verify(Workbench& workbench, Notes& notes) {
    Frame frame{800,600};
    const auto present = [&] { notes.present(workbench, frame); };
    present();
    check(workbench.focus_control(editor_action("notes.new")), "New note in the editor strip has no keyboard focus");
    Input activate;
    activate.enter = true;
    workbench.input(activate);
    notes.dispatch(workbench);
    check(notes.notes.size() == 2 && notes.notes.front().title == "Untitled", "The Notes command did not create its draft");

    const auto click = [&](Action action, const char* target) {
        const auto bounds = workbench.bounds(view_header_id(action, target));
        check(bounds.width > 0 && bounds.height > 0,
            ("Missing Notes view control " + view_header_id(action, target)).c_str());
        const auto x = bounds.x + bounds.width / 2, y = bounds.y + bounds.height / 2;
        check(workbench.contains(x, y), "The Notes hit area omitted its rendered control");
        workbench.input({x, y, 0, true});
        workbench.input({x, y, 0, false, true});
        notes.dispatch(workbench);
        present();
    };
    // The view menu's entries show in a popup under its button, as VS Code's do.
    const auto pick = [&](Action action, const char* target) {
        const auto id = view_header_id(action, target);
        const auto bounds = workbench.quick_pick_bounds(id);
        check(bounds.width > 0 && bounds.height > 0 && workbench.bounds(id).width == 0,
            ("Missing Notes view menu entry " + id).c_str());
        const auto x = bounds.x + bounds.width / 2, y = bounds.y + bounds.height / 2;
        workbench.input_quick_pick({{x, y, 0, true}});
        workbench.input_quick_pick({{x, y, 0, false, true}});
        notes.dispatch(workbench);
        present();
    };
    click(Action::View, "notes.outline");
    check(notes.header.content_view() == "notes.outline" &&
        workbench.bounds(note_row("notes.outline", "lens")).height > 0,
        "The contributed tab did not mount the Notes outline");
    click(Action::Menu, "notes.outline");
    pick(Action::Earlier, "notes.outline");
    check(!workbench.quick_pick_open(), "Choosing a Notes view menu entry left the menu open");
    check(notes.layout.views("notes.writing") == std::vector<std::string_view>{"notes.outline", "notes.draft"},
        "The shared reorder control did not move the outline before the draft");
    click(Action::Menu, "notes.outline");
    pick(Action::Collapse, "notes.outline");
    check(notes.header.content_view().empty() && notes.layout.selected(panel) == "notes.outline",
        "Collapsing a Notes view removed its selection");
    check(workbench.focus_view_header() && workbench.focused_control() == view_header_id(Action::View, "notes.outline"),
        "The shared header did not focus the selected Notes tab");
    workbench.input(activate);
    notes.dispatch(workbench);
    present();
    check(notes.header.content_view() == "notes.outline", "Enter did not reveal the collapsed Notes view");
    click(Action::Menu, "notes.outline");
    pick(Action::Move, "notes.library");
    check(notes.layout.container("notes.outline") == "notes.library" && notes.header.content_view() == "notes.outline",
        "Moving the Notes view lost its content or destination");
    click(Action::Container, "notes.writing");
    check(notes.header.content_view() == "notes.draft", "The original Notes container did not restore its view");
    click(Action::Container, "notes.library");
    const auto snapshot = notes.layout.serialize();
    notes.layout = contributions();
    check(notes.layout.restore(snapshot) && notes.layout.container("notes.outline") == "notes.library" &&
        notes.header.content_view() == "notes.outline", "The independent Notes layout lost the moved view");
    present();
    check(workbench.focus_view_header() && workbench.reload() &&
        workbench.focused_control() == view_header_id(Action::View, "notes.outline"),
        "Reload lost the contributed Notes control or its focus");
    glViewport(0, 0, 800, 600);
    glClearColor(.09f, .11f, .12f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    workbench.render(800,600);
    const auto tab = workbench.bounds(view_header_id(Action::View, "notes.outline"));
    check(tab.width > 50, "The rendered outline tab clipped its label");
    std::array<unsigned char, 4> pixel{};
    glReadPixels(static_cast<int>(tab.x + 4), 599-static_cast<int>(tab.y + 4), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
    // The selected tab's accent blends directly over the panel, even when the tab has keyboard focus.
    check(close_to(pixel.data(), rgb_of(active_color(workbench, "panel.background"))),
        "The selected Notes tab drew a fill");
    glReadPixels(static_cast<int>(tab.x + tab.width / 2), 599 - static_cast<int>(tab.y + tab.height - 2), 1, 1, GL_RGBA,
        GL_UNSIGNED_BYTE, pixel.data());
    check(close_to(pixel.data(), drawn_over(active_color(workbench, "panelTitle.activeBorder"),
        rgb_of(active_color(workbench, "panel.background")))), "The selected Notes tab has no accent underline");
    frame.width = 350;
    frame.height = 300;
    frame.scale = 2;
    present();
    click(Action::Menu, "notes.outline");
    // The title row keeps the selected view's tab readable, and the popup fits the window, scrolling its later
    // entries. It lists the tabs the row omits first, containers before views.
    const auto selected_tab = workbench.bounds(view_header_id(Action::View, "notes.outline"));
    const auto collapse = view_header_id(Action::Collapse, "notes.outline");
    std::string first_entry;
    for (const bool containers : {true, false})
        for (const auto& item : notes.header.items())
            if (first_entry.empty() && (containers ? !item.container_tab().empty() : !item.view_tab().empty()) &&
                    workbench.bounds(item.id).width == 0)
                first_entry = item.id;
    const auto menu_box = workbench.quick_pick_bounds(first_entry.empty() ? collapse : first_entry);
    check(selected_tab.width > 80 && workbench.bounds(collapse).height == 0 && menu_box.height > 0 && menu_box.x >= 0 &&
        menu_box.x + menu_box.width <= 350 && menu_box.y + menu_box.height <= 300,
        "The view menu popup must keep its entries and the header's labels readable at 200% scale");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    notes.dispatch(workbench);
    present();
    check(!workbench.quick_pick_open(), "Escape did not close the Notes view menu");
    workbench.hide_view_header();
    check(!workbench.keyboard_active() && workbench.bounds(view_header_id(Action::View, "notes.outline")).width == 0,
        "The hidden Notes header still owned input");
    std::cout << "Independent Notes rendered contributed view and container, collapse, reorder, move, reveal, keyboard, reload, restore and 200% label geometry passed\n";
}

void verify_collection(Workbench& workbench, Notes& notes) {
    Frame frame{800,600};
    notes.layout.reveal("notes.draft");
    notes.present(workbench, frame);
    const auto first = note_row("notes.draft", "draft-1");
    const auto second = note_row("notes.draft", "draft-2");
    const auto bounds = workbench.bounds(first);
    check(bounds.width > 300 && bounds.height == 22, "The provider draft did not render as one 22 px line");
    const auto x = bounds.x + bounds.width / 2, y = bounds.y + bounds.height / 2;
    workbench.input({x, y, 0, true});
    workbench.input({x, y, 0, false, true});
    notes.dispatch(workbench);
    check(workbench.collection_selection("notes.draft") == "draft-1" && workbench.focused_control() == first,
        "Pointer selection did not reach the provider row");

    Input move;
    move.collection_navigation = CollectionNavigation::First;
    workbench.input(move);
    check(workbench.focused_control() == second && workbench.collection_selection("notes.draft") == "draft-1",
        "Moving focus changed the committed selection");
    Input commit;
    commit.enter = true;
    workbench.input(commit);
    notes.dispatch(workbench);
    check(workbench.collection_selection("notes.draft") == "draft-2", "Enter did not select the focused draft");
    notes.actions.invoke("notes.new");
    notes.present(workbench, frame);
    check(notes.notes[0].title == notes.notes[1].title && workbench.focused_control() == second &&
        workbench.collection_selection("notes.draft") == "draft-2", "Inserting a duplicate title lost the selected row ID or focus");
    check(workbench.reload() && workbench.focused_control() == second &&
        workbench.collection_selection("notes.draft") == "draft-2", "Reload lost the selected draft or focus");

    for (int i = 0; i < 12; ++i) notes.actions.invoke("notes.new");
    frame = {350, 400, 2};
    notes.present(workbench, frame);
    move.collection_navigation = CollectionNavigation::First;
    workbench.input(move);
    check(workbench.bounds(first).height == 0, "The 200% collection did not clip the offscreen row");
    move.collection_navigation = CollectionNavigation::Last;
    workbench.input(move);
    if (workbench.focused_control() != first || workbench.bounds(first).height <= 0) {
        const auto viewport = workbench.collection_viewport("notes.draft");
        throw std::runtime_error("End did not scroll the focused row into the viewport. Focus " +
            std::string(workbench.focused_control()) + ", rows " + std::to_string(viewport.first) +
            " to " + std::to_string(viewport.end));
    }

    notes.layout.reveal("notes.archive");
    notes.present(workbench, frame);
    const auto archive = note_row("notes.archive");
    const auto archive_bounds = workbench.bounds(archive);
    const auto archive_focused = workbench.focus_collection("notes.archive");
    if (!workbench.collection_selection("notes.archive").empty() || archive_bounds.width <= 200 || !archive_focused ||
            workbench.focused_control() != archive)
        throw std::runtime_error("The empty Archive state did not render or focus. Status " +
            std::to_string(archive_bounds.width) + " x " + std::to_string(archive_bounds.height) +
            ", body " + std::to_string(workbench.collection_bounds("notes.archive").height) +
            ", focus " + std::string(workbench.focused_control()));
    auto status = notes.collection("notes.archive");
    const Rect status_box{12, 272, 326, 70};
    status.state = CollectionState::Loading;
    status.message = "Loading archive...";
    workbench.place_collection(status, status_box, "notes.archive");
    check(workbench.focused_control() == archive && workbench.bounds(archive).height > 24, "The loading message lost focus");
    status.state = CollectionState::Error;
    status.message = "Cannot read archive & backups.";
    workbench.place_collection(status, status_box, "notes.archive");
    check(workbench.focused_control() == archive && workbench.bounds(archive).height > 24 &&
        workbench.collection_selection("notes.archive").empty(), "The error state lost focus or exposed a row");
    workbench.hide_collection("notes.archive");
    check(!workbench.keyboard_active() && workbench.focused_control().empty(), "The hidden collection still owns focus");
    check(workbench.bounds(archive).height == 0 && !workbench.contains(150, status_box.y + status_box.height * .75f),
        "The hidden collection still owns pointer input");
    std::cout << "Independent Notes rendered drafts, outline and empty archive; stable duplicate IDs, pointer, keyboard, reload, scroll, loading and error passed\n";
}

void verify_quick_pick(Workbench& workbench, Notes& notes) {
    constexpr char title[] = u8"\u00c9clairage du matin";
    notes.notes.insert(notes.notes.begin(), {
        {"test-draft-a", title, {{"task-a", "Clean the lens", "Setup"}}},
        {"test-draft-b", title, {{"task-b", "Pack the tripod", "Setup"}}}
    });
    notes.editors.open("draft-1");
    notes.layout.reveal("notes.archive");
    Frame frame{800, 600, 2};
    notes.present(workbench, frame);
    const auto open = [&](std::string_view action = "notes.find") {
        check(workbench.focus_control(editor_action("notes.new")),
            "The finder fixture could not focus the originating control");
        check(notes.actions.invoke(action), "The draft picker action could not be invoked");
        notes.dispatch(workbench);
        notes.place_picker(workbench, frame);
        check(workbench.quick_pick_open() && !workbench.keyboard_active() && workbench.quick_pick_caret() &&
            workbench.quick_pick_bounds().height > 40, "The Notes finder did not focus its search field");
    };
    const auto key = [&](QuickPickKey value, bool ctrl = false) {
        QuickPickInput events;
        events.keys = {value};
        events.pointer.ctrl = ctrl;
        workbench.input_quick_pick(events);
    };
    const auto click = [&](std::string_view id, QuickPickPart part = QuickPickPart::Row) {
        const auto box = workbench.quick_pick_bounds(id, part);
        check(box.width > 0 && box.height > 0,
            ("The Notes finder could not show " + (id.empty() ? std::string("the selection button") : std::string(id))).c_str());
        QuickPickInput events;
        events.pointer = {box.x + box.width / 2, box.y + box.height / 2, 0, true};
        workbench.input_quick_pick(events);
        events.pointer.down = false;
        events.pointer.up = true;
        workbench.input_quick_pick(events);
        notes.dispatch(workbench);
    };
    open();
    check(workbench.quick_pick_bounds("draft-1").height > 45, "The disabled draft lost its explanation");
    click("draft-1");
    check(workbench.quick_pick_open() && notes.active_draft() == "draft-1", "A disabled draft was accepted");
    workbench.input_quick_pick({{}, U"No such draft"});
    key(QuickPickKey::Accept);
    check(!workbench.take_quick_pick_result() && workbench.quick_pick_bounds("draft-1").height == 0,
        "An empty search activated a stale row");
    key(QuickPickKey::A, true);
    workbench.input_quick_pick({{}, U"\u00c9clairagex"});
    key(QuickPickKey::Backspace);
    check(workbench.quick_pick_bounds("test-draft-a").height > 0 &&
        workbench.quick_pick_bounds("test-draft-b").height > 0, "Unicode query or editing did not match both drafts");
    key(QuickPickKey::Down);
    key(QuickPickKey::Accept);
    notes.dispatch(workbench);
    check(notes.active_draft() == "test-draft-b" && notes.header.content_view() == "notes.outline",
        "Keyboard acceptance did not open the chosen draft ID");
    check(workbench.keyboard_active() && workbench.focused_control() == editor_action("notes.new"),
        "Accept did not restore Notes focus");
    notes.present(workbench, frame);
    open();
    workbench.input_quick_pick({{}, U"\u00c9clairage"});
    glViewport(0, 0, 800, 600);
    glClearColor(.09f, .11f, .12f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    workbench.render(800, 600);
    workbench.render_quick_pick(800, 600);
    const auto row = workbench.quick_pick_bounds("test-draft-a");
    std::vector<unsigned char> pixels(static_cast<std::size_t>(row.width - 16) * 40 * 4);
    glReadPixels(static_cast<int>(row.x + 8), 600 - static_cast<int>(row.y + 45),
        static_cast<int>(row.width - 16), 40, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    // The first match is selected, so its text draws in quickInputList.focusForeground on the row's
    // quickInputList.focusBackground: count pixels nearer the text color.
    const auto text = active_color(workbench, "quickInputList.focusForeground");
    const auto surface = active_color(workbench, "quickInputList.focusBackground");
    std::array<unsigned char, 4> fill{};
    glReadPixels(static_cast<int>(row.x + row.width - 8), 599 - static_cast<int>(row.y + row.height / 2), 1, 1, GL_RGBA,
        GL_UNSIGNED_BYTE, fill.data());
    check(close_to(fill.data(), rgb_of(surface)), "The 200% picker did not fill its selected row");
    const auto nearer_text = [](unsigned char value, double ink, double paper) {
        return std::abs(value - ink) < std::abs(value - paper);
    };
    std::size_t text_pixels = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4)
        if (nearer_text(pixels[i], text.r, surface.r) && nearer_text(pixels[i + 1], text.g, surface.g) &&
            nearer_text(pixels[i + 2], text.b, surface.b)) ++text_pixels;
    check(text_pixels > 25, "The 200% picker did not paint its row text");
    click("test-draft-a");
    check(notes.active_draft() == "test-draft-a" && !workbench.quick_pick_open(),
        "Pointer acceptance lost the selected draft ID");
    open();
    key(QuickPickKey::Dismiss);
    notes.dispatch(workbench);
    check(workbench.keyboard_active() && workbench.focused_control() == editor_action("notes.new") &&
        notes.active_draft() == "test-draft-a", "Escape lost Notes focus or changed the draft");

    constexpr auto query = U"R\u00c9SUM\u00c9";
    notes.notes.insert(notes.notes.begin(), {
        {"canonical-Z", u8"R\u00e9sum\u00e9", {}}, {"canonical-z", u8"Re\u0301sume\u0301", {}}
    });
    notes.present(workbench, frame);
    open("notes.open-several");
    key(QuickPickKey::Accept);
    check(!workbench.take_quick_pick_result() && workbench.quick_pick_open(), "An empty multi-selection was accepted");
    workbench.input_quick_pick({{}, query});
    click("canonical-Z");
    key(QuickPickKey::Dismiss);
    notes.dispatch(workbench);
    check(!notes.editors.location("canonical-Z") && !notes.editors.location("canonical-z") &&
        workbench.focused_control() == editor_action("notes.new"),
        "Cancelling a multi-selection changed drafts or focus");
    open("notes.open-several");
    workbench.input_quick_pick({{}, query});
    click("canonical-Z");
    key(QuickPickKey::Down);
    QuickPickInput toggle;
    toggle.pointer.ctrl = true;
    toggle.keys = {QuickPickKey::ToggleSelection};
    toggle.text = U" ";
    workbench.input_quick_pick(toggle);
    check(workbench.quick_pick_query() == u8"R\u00c9SUM\u00c9", "The toggle chord inserted a space into the query");
    key(QuickPickKey::A, true);
    workbench.input_quick_pick({{}, U"No match now"});
    notes.place_picker(workbench, frame);
    check(!workbench.quick_pick_bounds("canonical-Z").height && !workbench.quick_pick_bounds("canonical-z").height,
        "The second filter did not hide the checked drafts");
    click({}, QuickPickPart::AcceptSelection);
    check(notes.active_draft() == "canonical-Z" && notes.editors.location("canonical-z") == notes.editors.focused() &&
        !workbench.quick_pick_open() && workbench.focused_control() == editor_action("notes.new"),
        "Accepting the multi-selection lost order, exact IDs, or originating focus");
    std::cout << "Independent Notes Quick Pick Unicode editing, disabled and empty rows, native draft IDs, keyboard, pointer and focus passed\n";
    std::cout << "Independent Notes multi-select preserved canonically equivalent draft labels and exact IDs across filters and cancellation\n";
}

void verify_sidebars(Workbench& workbench) {
    Notes notes;
    notes.show_sidebars();
    const Frame frame{800, 600};
    const auto present = [&] { notes.present(workbench, frame); };
    const auto click = [&](std::string_view id) {
        const auto box = workbench.bounds(id);
        check(box.width > 0 && box.height > 0, "A contributed Notes destination disappeared");
        const float x = box.x + box.width * .5f, y = box.y + box.height * .5f;
        workbench.input({x, y, 0, true});
        workbench.input({x, y, 0, false, true});
        notes.dispatch(workbench);
        present();
    };
    const auto outline = view_mount_control_id("primary", view_header_id(Action::View, "notes.outline"));
    const auto archive = view_mount_control_id("secondary", view_header_id(Action::View, "notes.archive"));
    present();
    check(workbench.bounds(outline).width > 0 && workbench.bounds(archive).x > workbench.bounds(outline).x &&
        workbench.bounds(note_row("notes.draft", "draft-1")).height > 0,
        "Two independently placed Notes headers and the draft provider must mount together");
    click(outline);
    check(notes.layout.selected(primary) == "notes.outline" && notes.layout.selected(secondary) == "notes.archive" &&
        workbench.bounds(note_row("notes.outline", "lens")).height > 0,
        "Pointer selection changed the other sidebar or omitted the outline provider");
    check(workbench.focus_view_header("secondary") && workbench.focused_control() == archive,
        "The secondary Notes header did not expose its own focus");
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    notes.dispatch(workbench);
    present();
    check(workbench.bounds(note_row("notes.archive")).height > 0 &&
        notes.layout.selected(primary) == "notes.outline", "Keyboard selection lost the archive or primary selection");
    const auto workspace = notes.layout.serialize();
    click("notes.writing");
    check(notes.layout.collapsed(primary) && workbench.bounds(outline).height == 0 &&
        workbench.bounds(archive).height > 0, "The selected Activity destination did not collapse only its own sidebar");
    click("notes.writing");
    check(notes.layout.selected(primary) == "notes.outline" && workbench.bounds(outline).height > 0,
        "The Activity destination did not restore the primary view");
    check(workbench.bounds("notes.library").width == 0, "The secondary Library appeared on the primary rail");
    notes.layout.close("notes.archive");
    notes.layout.move_container("notes.library", primary, 0);
    present();
    check(workbench.bounds("notes.library").y < workbench.bounds("notes.writing").y &&
        workbench.bounds(archive).height == 0, "Moving the Library did not update the rail and its old mount");
    click("notes.library");
    check(notes.layout.selected(primary) == "notes.archive" && notes.layout.visible("notes.archive"),
        "The moved Activity destination did not reopen its closed view");
    notes.layout = contributions();
    check(notes.layout.restore(workspace), "A portable layout did not restore into a fresh Notes contribution set");
    present();
    check(notes.layout.selected(primary) == "notes.outline" && notes.layout.selected(secondary) == "notes.archive" &&
        workbench.bounds("notes.writing").width > 0 && workbench.bounds("notes.library").width == 0 &&
        workbench.focus_view_header("primary") && workbench.reload() && workbench.focused_control() == outline,
        "Restore or reload lost the mounted Notes view, rail order or exact focus");
    std::cout << "Independent Notes Activity contributions and two sidebar mounts passed pointer, keyboard, close, placement, restore and reload\n";
}

void verify_workbench_layout(Workbench& workbench) {
    const auto equal = [](float a, float b) { return std::abs(a - b) < 1.f; };
    const auto right = [](Rect rect) { return rect.x + rect.width; };
    const auto bottom = [](Rect rect) { return rect.y + rect.height; };
    WorkbenchLayout slots({20, 40, 920, 600}, {48, 46, 26});
    slots.restore_sidebars(.25f, .30f);
    slots.place_panel(PanelAlignment::FullWidth, 210);
    check(slots.primary_sidebar.width > 0 && slots.secondary_sidebar.width > 0 &&
        equal(right(slots.activity_bar), slots.work_area.x) && equal(bottom(slots.command_bar), slots.editor.y) &&
        equal(right(slots.primary_sidebar), slots.editor.x) && equal(right(slots.editor), slots.secondary_sidebar.x) &&
        equal(slots.panel.x, slots.work_area.x) && equal(bottom(slots.primary_sidebar), slots.panel.y) &&
        equal(bottom(slots.panel), slots.status_bar.y), "Shared regions overlap at a nonzero host origin");

    Notes notes;
    notes.show_sidebars();
    const Frame frame{1280, 840};
    const auto present = [&] { notes.present(workbench, frame); };
    const auto body = [&](std::string_view view) { return workbench.collection_bounds(view); };
    present();
    check(equal(right(body("notes.draft")), body(editor_mount).x) && equal(right(body(editor_mount)), body("notes.archive").x),
        "A Notes sidebar intrudes into its draft editor");
    check(workbench.bounds(note_row(editor_mount, "lens")).width > 0, "The current draft has no dedicated body");
    notes.notes.push_back({"exact-draft", notes.notes.front().title, {{"exact-step", "A different checklist", ""}}});
    present();
    const auto row = workbench.bounds(note_row("notes.draft", "exact-draft"));
    check(row.width > 0 && row.height > 0, "Find the exact new draft row");
    const float x = row.x + row.width * .5f, y = row.y + row.height * .5f;
    workbench.input({x, y, 0, true});
    workbench.input({x, y, 0, false, true});
    notes.dispatch(workbench);
    present();
    const float exact_width = workbench.bounds(note_row(editor_mount, "exact-step")).width;
    const float previous_width = workbench.bounds(note_row(editor_mount, "lens")).width;
    check(notes.active_draft() == "exact-draft" && exact_width > 0 && previous_width == 0,
        ("Wrong draft body: active " + notes.active_draft() + ", exact width " + std::to_string(exact_width) +
        ", previous width " + std::to_string(previous_width)).c_str());

    notes.layout.move_container("notes.library", panel);
    notes.layout.reveal("notes.archive");
    notes.layout.extent(panel).resize(250, 812);
    present();
    const auto wide = workbench.view_header_bounds();
    check(equal(wide.x, body("notes.draft").x) && equal(right(wide), frame.width) &&
        equal(bottom(body("notes.draft")), wide.y) && equal(bottom(body(editor_mount)), wide.y),
        "Full-width Notes Panel did not reserve its shared workbench slot");
    notes.layout.set_panel_alignment(PanelAlignment::EditorWidth);
    present();
    const auto aligned = workbench.view_header_bounds();
    check(aligned.x > wide.x && equal(aligned.x, body(editor_mount).x) && equal(right(aligned), right(body(editor_mount))) &&
        equal(bottom(body(editor_mount)), aligned.y) && equal(bottom(body("notes.draft")), frame.height - status_height * frame.scale),
        "Editor-width Notes Panel did not restore the side column height");

    workbench.clear_focus();
    const auto cycle = [&](int step, WorkbenchRegion expected) {
        check(notes.actions.invoke(step > 0 ? "workbench.focusNextRegion" : "workbench.focusPreviousRegion"), "Find the focus command");
        notes.dispatch(workbench);
        check(notes.focus_location(workbench).first == expected, "The Notes focus command reached the wrong region");
    };
    for (const auto region : {WorkbenchRegion::ActivityBar, WorkbenchRegion::PrimarySideBar, WorkbenchRegion::EditorToolbar,
            WorkbenchRegion::Editor, WorkbenchRegion::Panel, WorkbenchRegion::StatusBar, WorkbenchRegion::CommandBar}) cycle(1, region);
    cycle(-1, WorkbenchRegion::StatusBar);
    notes.layout.set_collapsed(panel, true);
    present();
    check(workbench.collection_bounds("notes.archive").height == 0 &&
        equal(bottom(body(editor_mount)), frame.height - status_height * frame.scale),
        "Closing the Panel left its body mounted or took space from the draft");
    check(workbench.focus_collection(editor_mount), "Focus the reopened draft surface");
    cycle(1, WorkbenchRegion::StatusBar);
    notes.layout.reveal("notes.archive");
    const auto saved = notes.layout.serialize();
    Notes reopened;
    reopened.show_sidebars();
    check(reopened.layout.restore(saved), "Restore the shared Notes layout");
    reopened.present(workbench, frame);
    const auto restored = workbench.view_header_bounds();
    check(equal(restored.x, aligned.x) && equal(restored.y, aligned.y) && equal(restored.width, aligned.width),
        "Portable layout restored the wrong Panel bounds");
    std::cout << "Independent Notes shared workbench regions passed exact draft, Panel alignments, skipped closed regions, forward/reverse focus and portable reopen\n";
}

void verify_status_progress(Workbench& workbench) {
    Notes notes;
    const Frame frame{600, 700, 2};
    notes.layout.extent(panel).fraction = .50f;
    const auto present = [&] { notes.present(workbench, frame); };
    const auto control = status_control_id("outline-checks");
    const auto click = [&](std::string_view id) {
        const auto box = workbench.bounds(id);
        check(box.width > 0 && box.height > 0 && box.x + box.width <= frame.width,
            "The narrow status or empty-state action is outside the workbench");
        const auto x = box.x + box.width * .5f, y = box.y + box.height * .5f;
        workbench.input({x, y, 0, true});
        workbench.input({x, y, 0, false, true});
        notes.dispatch(workbench);
    };
    notes.notes.push_back({"check-target", notes.notes.front().title, {{"orphan", "Invalid heading", {}, "missing"}}});
    present();
    check(workbench.focus_status_bar(), "Find the keyboard status bar action");
    notes.dispatch(workbench);
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    notes.dispatch(workbench);
    present();
    const auto start = collection_empty_action_id(checks_view, checks_view);
    check(notes.header.content_view() == checks_view && workbench.bounds(start).width > 0,
        "Keyboard status action did not show the actionable empty view");
    click(start);
    check(notes.outline_check.active(), "The empty action did not start the outline check");
    notes.layout.set_collapsed(panel, true);
    check(workbench.focus_collection(editor_mount), "Could not focus the editor while an outline check runs");
    const std::string editor_focus(workbench.focused_control());
    notes.outline_check.handle->wait();
    notes.jobs.drain();
    present();
    check(notes.outline_check.result.draft == "check-target" && !notes.outline_check.result.error.empty() &&
        workbench.focused_control() == editor_focus && notes.active_draft() == "draft-1",
        "The background failure changed focus or lost its exact duplicate draft");
    click(control);
    present();
    check(notes.header.content_view() == checks_view && workbench.bounds(note_row(checks_view)).height > 0 &&
        workbench.bounds(start).height > 0, "The status alert did not open the exact failed check and retry action");

    notes.layout.set_collapsed(panel, true);
    present();
    const auto bar = workbench.bounds(control);
    const auto x = bar.x + 16, y = bar.y + bar.height * .5f;
    workbench.input({x, y, 0, true});
    notes.notes.back().outline.clear();
    check(notes.actions.invoke(check_outlines), "Could not submit a replacement check");
    present();
    workbench.input({x, y, 0, false, true});
    notes.dispatch(workbench);
    check(notes.header.content_view().empty(), "Releasing a stale status target opened its replacement");
    notes.outline_check.handle->wait();
    notes.jobs.drain();
    present();
    click(control);
    present();
    check(notes.outline_check.result.error.empty() &&
        workbench.bounds(note_row(checks_view, notes.outline_check.key())).height > 0,
        "The new status action did not show the successful check");
    {
        JobResult<decltype(notes.outline_check)::Result> failure;
        failure.error = "out of memory";
        notes.outline_check.finish(std::move(failure));
        check(notes.outline_check.result.error == "out of memory" && notes.outline_check.status() == "Outline check failed",
            "A non-validation job error was shown as a successful outline check");
        JobResult<decltype(notes.outline_check)::Result> cancelled;
        cancelled.cancelled = true;
        notes.outline_check.finish(std::move(cancelled));
        check(!notes.outline_check.result.error.empty() && notes.outline_check.status() == "Outline check failed",
            "A cancelled outline check was shown as successful");
        notes.outline_check.finish({});
        check(notes.outline_check.result.error.empty() && notes.outline_check.status() == "Outlines checked",
            "Clearing the injected outline check outcomes failed");
    }

    const std::string meter = "test.progress";
    CollectionSnapshot sample{meter, "Progress", CollectionState::Ready};
    sample.rows.push_back({"test", "Working", "1 / 4", {}, 0, {}, {}, CollectionProgress{1, 4}});
    workbench.place_collection(sample, {10, 80, 330, 110}, meter);
    const auto row = workbench.bounds(note_row(meter, "test"));
    glViewport(0, 0, frame.width, frame.height);
    glClear(GL_COLOR_BUFFER_BIT);
    workbench.render(frame.width, frame.height);
    // The fill draws progressBar.background over the row. VS Code's progress bar has no track, so the rest of the bar
    // shows the row itself. The row's one line leaves its right end free of text.
    std::array<unsigned char, 4> beneath{};
    const auto middle_y = frame.height - 1 - static_cast<int>(row.y + row.height * .5f);
    glReadPixels(static_cast<int>(row.x + row.width - 40), middle_y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, beneath.data());
    const std::array<int, 3> row_fill{beneath[0], beneath[1], beneath[2]};
    const auto fill = drawn_over(active_color(workbench, "progressBar.background"), row_fill);
    bool filled = false, unfilled = false;
    for (int offset = 1; offset < 13; ++offset) {
        const auto pixel_y = frame.height - 1 - static_cast<int>(row.y + row.height) + offset;
        std::array<unsigned char, 4> first{}, last{};
        glReadPixels(static_cast<int>(row.x + 40), pixel_y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, first.data());
        glReadPixels(static_cast<int>(row.x + row.width - 40), pixel_y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, last.data());
        if (close_to(first.data(), fill)) {
            filled = true;
            unfilled |= close_to(last.data(), row_fill);
        }
    }
    check(row.width >= 300 && row.height == 22 * frame.scale && filled && unfilled,
        "The measured collection row did not paint its partial progress on one 22 px line");
    workbench.hide_collection(meter);
    workbench.place_status_bar({0, 650, 208, 50}, {"test/status", "Status Bar", {
        {"working", "Checking all the outlines in this workspace", "Jobs", {}, "job-1"},
        {"notice", "Error" , {}, {}, "notice-1", true, true, true}}});
    const auto notice = status_control_id("notice");
    const auto shorter = workbench.bounds(status_control_id("working"));
    const auto other = workbench.bounds(notice);
    check(shorter.width > 50 && other.width > 50 && other.x + other.width <= 208 && workbench.focus_status_bar(),
        "Compact status labels lost one of their actions");
    Input next;
    next.collection_navigation = CollectionNavigation::Right;
    workbench.input(next);
    check(workbench.focused_control() == notice, "Right did not reach the second status action");
    workbench.input(enter);
    const auto actions = workbench.take_status_actions();
    check(actions.size() == 1 && actions.front().id == "notice" && actions.front().target == "notice-1",
        "Horizontal status navigation lost the exact action target");
    std::cout << "Independent Notes status and jobs passed narrow keyboard and pointer access, exact background failure, stale target refusal, fresh result and measured progress\n";
}

void verify_panel_alignment() {
    auto saved = contributions();
    saved.reveal("notes.outline");
    saved.extent(panel).resize(240, 800);
    const auto wide = saved.serialize();
    auto reopened = contributions();
    reopened.set_panel_alignment(PanelAlignment::EditorWidth);
    check(reopened.restore(wide) && reopened.panel_alignment() == PanelAlignment::FullWidth,
        "Older workbench layouts should keep a full-width Panel");

    saved.set_panel_alignment(PanelAlignment::EditorWidth);
    const auto editor = saved.serialize();
    check(reopened.restore(editor) && reopened.panel_alignment() == PanelAlignment::EditorWidth &&
        reopened.selected(panel) == saved.selected(panel) && reopened.extent(panel).fraction == saved.extent(panel).fraction,
        "Panel alignment should round-trip with the selected view and height");
    auto invalid = editor;
    invalid.replace(invalid.find(" editor "), 8, " invalid ");
    check(!reopened.restore(invalid) && reopened.serialize() == editor,
        "Rejecting an unsupported alignment should preserve the open layout");
    reopened.set_panel_alignment(PanelAlignment::FullWidth);
    check(reopened.serialize() == wide, "Returning to full width should preserve the other layout preferences");
    std::cout << "Portable Panel alignment, legacy defaults and transactional restore passed\n";
}

void verify_editor_groups(Workbench& workbench) {
    Notes notes;
    notes.notes.push_back({"exact-a", "Same title", {{"first-step", "Left draft content", {}}}});
    notes.notes.push_back({"exact-b", "Same title", {{"other-step", "Right draft content", {}}}});
    notes.open_draft("exact-a");
    notes.open_draft("exact-b");
    const Frame frame{1280, 900, 2};
    const auto present = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    const auto bounds = [&](std::string_view control) {
        const auto box = workbench.bounds(control);
        check(box.width > 0 && box.height > 0, ("Missing draft control " + std::string(control)).c_str());
        return box;
    };
    const auto click = [&](Rect box, bool context = false) {
        Input pointer{box.x + box.width / 2, box.y + box.height / 2, 0, !context};
        pointer.context_click = context;
        workbench.input(pointer);
        if (!context) {
            pointer.down = false;
            pointer.up = true;
            workbench.input(pointer);
        }
        notes.dispatch(workbench);
        present();
    };
    const auto menu = [&](std::string_view id) {
        const auto row = workbench.quick_pick_bounds(id);
        check(workbench.quick_pick_open() && row.width > 0, ("Missing draft action " + std::string(id)).c_str());
        const float x = row.x + row.width / 2, y = row.y + row.height / 2;
        workbench.input_quick_pick({{x, y, 0, true}});
        workbench.input_quick_pick({{x, y, 0, false, true}});
        notes.dispatch(workbench);
        present();
    };
    present();
    click(bounds(draft_control(0,"exact-a")),true);
    menu("pin");
    check(notes.editors.pinned("exact-a") && notes.active_draft() == "exact-b" &&
        notes.editors.group(0).tabs.front() == "exact-a", "Pin changed the active draft or targeted the wrong duplicate");

    const auto drag_before = [&](std::string_view tab, std::string_view anchor, bool allowed) {
        const auto from = bounds(draft_control(0,tab)), to = bounds(draft_control(0,anchor));
        workbench.input({from.x + from.width / 2, from.y + from.height / 2, 0, true});
        const float x = to.x + to.width / 4, y = to.y + to.height / 2;
        workbench.input({x, y});
        check((workbench.view_drop_indicator().width > 0) == allowed, "The draft drag showed the wrong drop affordance");
        workbench.input({x, y, 0, false, true});
        notes.dispatch(workbench);
        present();
    };
    drag_before("exact-b","exact-a",false);
    drag_before("exact-b","draft-1",true);
    check(notes.editors.group(0).tabs == std::vector<std::string>{"exact-a","exact-b","draft-1"},
        "Dragging did not reorder the exact unpinned tab");

    check(workbench.focus_control(draft_control(0,"exact-b")), "Focus the draft to move by keyboard");
    Input context;
    context.context_key = true;
    workbench.input(context);
    notes.dispatch(workbench);
    present();
    menu("move");
    check(notes.editors.focused() == 1 && notes.active_draft() == "exact-b", "Moving a draft did not focus its group");
    click(bounds(draft_control(0,"exact-a")));
    const auto left = bounds(note_row(editor_bodies[0],"first-step"));
    const auto right = bounds(note_row(editor_bodies[1],"other-step"));
    check(left.x + left.width <= right.x && std::abs(left.y - right.y) < 1 && notes.active_draft() == "exact-a",
        "The two groups failed to mount their own draft content");
    click(right);
    check(notes.active_draft() == "exact-b", "Clicking a draft body did not focus its group");
    click(bounds(draft_control(0,"draft-1",Action::EditorClose)));
    check(!notes.editors.location("draft-1") && notes.active_draft() == "exact-b" &&
        notes.editors.pinned("exact-a"), "A background close affected the other group");

    const EditorGroups<std::string>::Groups saved{notes.editors.group(0),notes.editors.group(1)};
    EditorGroups<std::string> restored;
    check(restored.restore(saved,notes.editors.focused(),notes.editors.pins()) &&
        restored.active() == "exact-b" && restored.pinned("exact-a"), "The shared editor snapshot lost focus or pinning");
    auto invalid = saved;
    invalid[0].tabs.push_back("exact-b");
    check(!restored.restore(invalid,1,notes.editors.pins()) && restored.active() == "exact-b" &&
        restored.group(0).tabs == saved[0].tabs, "A duplicate editor snapshot changed the restored groups");
    std::cout << "Independent Notes passed per-tab close, pin, drag, keyboard tab menu, exact split bodies and focused snapshot restore\n";
}

void verify_stacked_views(Workbench& workbench) {
    constexpr auto draft = "notes.draft", outline = "notes.outline", container = "notes.writing";
    Notes notes;
    const Frame frame{1400, 1010, 2};
    const auto present = [&] { notes.present(workbench, frame); };
    const auto event = [&](const Input& input, int resize = 0) {
        if (!notes.writing.input(workbench, input, resize)) workbench.input(input, &notes.layout);
        notes.dispatch(workbench);
        present();
    };
    const auto id = [&](std::string_view view, Action action = Action::StackSection) {
        return view_mount_control_id("stack.notes.writing." + std::string(view), view_header_id(action, view));
    };
    const auto key = [&](const std::string& control) {
        check(workbench.focus_control(control), "Focus a visible section action");
        Input input;
        input.enter = true;
        event(input);
    };
    const auto boxes = [&] { return std::pair{workbench.collection_bounds(draft), workbench.collection_bounds(outline)}; };
    check(notes.actions.invoke("notes.stack-views"), "Turn the Writing group into a stack");
    present();
    auto [first, second] = boxes();
    check(first.height > 100 && second.height > 100 && first.y + first.height < second.y &&
            workbench.bounds(note_row(draft, "draft-1")).height > 0 && workbench.bounds(note_row(outline, "lens")).height > 0,
        "The shared container must mount both live collections");
    const auto section_mount = "stack.notes.writing." + std::string(draft);
    const auto header_box = workbench.view_header_bounds(section_mount);
    const auto section_box = workbench.bounds(id(draft));
    const auto later_box = workbench.bounds(id(draft, Action::Later));
    // A section's order actions are 20 px, as VS Code's pane actions are: a 16 px icon with 2 px padding.
    check(header_box.height == 22 * frame.scale && section_box.height == 22 * frame.scale &&
        later_box.height == 20 * frame.scale && later_box.y + later_box.height <= header_box.y + header_box.height + .5f &&
        section_box.y >= header_box.y - .5f, "A stack section header is not 22 high or its buttons overflow it");
    check(workbench.bounds(note_row(outline, "lens")).height == 22 * frame.scale, "A one-line row pitch is not 22");
    const auto sash = notes.writing.sections().front().sash;
    const float x = sash.x + 10, y = sash.y + sash.height / 2;
    event({x, y, 0, true});
    event({x, y + 75, 0, false, true});
    check(boxes().first.height > first.height + 50 && boxes().second.height < second.height - 50,
        "Pointer resizing did not redistribute the shared height");
    check(notes.writing.focus(workbench, draft), "Focus Draft to resize by keyboard");
    const float grown = boxes().first.height;
    event({}, -1);
    check(boxes().first.height < grown - 20, "Keyboard sizing did not change the focused section");

    key(id(outline));
    check(boxes().second.height == 0 && boxes().first.height > grown && workbench.focused_control() == id(outline),
        "Collapse removed sibling content or lost the section focus");
    key(id(outline, Action::Earlier));
    check(notes.layout.views(container).front() == outline && notes.layout.view_collapsed(outline) &&
            workbench.focused_control() == id(outline), "Keyboard reorder lost collapse or focus");
    key(id(outline));
    check(boxes().second.y < boxes().first.y, "Reopened Outline should stay in its new location");
    const auto above = workbench.bounds(id(outline)), below = workbench.bounds(id(draft));
    event({below.x + below.width / 2, below.y + below.height / 2, 0, true});
    event({above.x + above.width / 2, above.y + above.height / 4});
    check(workbench.view_drop_indicator().height > 0, "Show a vertical reorder target on the section heading");
    event({above.x + above.width / 2, above.y + above.height / 4, 0, false, true});
    check(notes.layout.views(container).front() == draft && workbench.focused_control() == id(draft),
        "Dragging the section should restore focus at its new position");

    const float saved_height = boxes().first.height;
    const auto saved = notes.layout.serialize();
    Notes reopened;
    check(reopened.layout.restore(saved) && reopened.layout.serialize() == saved &&
            reopened.layout.preferred_view(container) == draft, "Restore the section order, height and focused view");
    check(!reopened.layout.restore(saved.substr(0, saved.rfind(' '))) && reopened.layout.serialize() == saved,
        "Reject an incomplete stack record transactionally");
    reopened.present(workbench, frame);
    check(std::abs(workbench.collection_bounds(draft).height - saved_height) < 1 &&
            reopened.writing.focus(workbench, reopened.layout.preferred_view(container)) && workbench.focused_control() == id(draft),
        "Reopened stack lost its rendered height or focus");
    reopened.writing.hide(workbench);
    std::cout << "Independent Notes stacked Draft and Outline passed simultaneous bodies, drag and keyboard resize/reorder, collapse, focus and portable restore\n";
}

void verify_movable_outline(Workbench& workbench) {
    Notes notes;
    const Frame frame{1400, 920, 2};
    notes.sidebar_mode = true;
    notes.layout.move_container("notes.library", secondary);
    notes.layout.reveal("notes.outline");
    notes.present(workbench, frame);
    const auto bounds = [&](std::string_view id) {
        const auto box = workbench.bounds(id);
        check(box.width > 0 && box.height > 0, "The movable Outline control was not rendered");
        return box;
    };
    const auto present = [&] {
        notes.dispatch(workbench);
        notes.present(workbench, frame);
    };
    const auto click = [&](std::string_view id) {
        const auto box = bounds(id);
        const auto x = box.x + box.width * .5f, y = box.y + box.height * .5f;
        workbench.input({x, y, 0, true}, &notes.layout);
        workbench.input({x, y, 0, false, true}, &notes.layout);
        present();
    };
    const auto enter = [&](std::string_view id) {
        check(workbench.focus_control(id), "Could not focus a view action");
        Input input;
        input.enter = true;
        workbench.input(input, &notes.layout);
        present();
    };
    const auto drag_before = [&](std::string_view from, std::string_view to, bool cancel = false) {
        const auto source = bounds(from), target = bounds(to);
        workbench.input({source.x + source.width * .5f, source.y + source.height * .5f, 0, true}, &notes.layout);
        Input input{target.x + target.width * .25f, target.y + target.height * .5f};
        workbench.input(input, &notes.layout);
        check(workbench.view_drag_active() && workbench.view_drop_indicator().width > 0,
            "Dragging Outline to a valid tab did not show a drop indicator");
        if (cancel) {
            input.cancel_view_drag = true;
            workbench.input(input, &notes.layout);
            check(workbench.view_drop_indicator().width == 0, "Cancel left the drop indicator visible");
            input.cancel_view_drag = false;
        }
        input.up = true;
        workbench.input(input, &notes.layout);
        check(!workbench.view_drag_active() && workbench.view_drop_indicator().width == 0,
            "Releasing Outline left input captured or the drop indicator visible");
        present();
    };
    const auto row = note_row("notes.outline", "meter");
    const auto outline_tab = view_header_id(Action::View, "notes.outline");
    const auto secondary_outline = view_mount_control_id("secondary", outline_tab);
    const auto archive_tab = view_mount_control_id("secondary", view_header_id(Action::View, "notes.archive"));
    click(row);
    drag_before(outline_tab, view_header_id(Action::View, "notes.draft"));
    check(notes.layout.views("notes.writing") == std::vector<std::string_view>{"notes.outline", "notes.draft"} &&
        workbench.focused_control() == outline_tab, "Reordering lost the Outline's requested position or focus");
    drag_before(outline_tab, archive_tab, true);
    check(notes.layout.selected(panel) == "notes.outline" && notes.layout.selected(secondary) == "notes.archive",
        "Cancelling a cross-region drag moved or selected a tab");
    drag_before(outline_tab, archive_tab);
    check(notes.layout.views("notes.library") == std::vector<std::string_view>{"notes.outline", "notes.archive"} &&
        notes.layout.selected(secondary) == "notes.outline" && workbench.focused_control() == secondary_outline &&
        workbench.collection_selection("notes.outline") == "meter" && bounds(row).x > frame.width * .5f,
        "A cross-region move lost the requested position, focus or selected row");

    const auto saved = notes.layout.serialize();
    notes.layout = contributions();
    check(notes.layout.restore(saved) && notes.layout.selected(secondary) == "notes.outline",
        "The independent consumer could not restore the moved Outline");
    notes.present(workbench, frame);
    check(workbench.collection_selection("notes.outline") == "meter" && workbench.focus_control(row) &&
        workbench.reload() && workbench.focused_control() == row,
        "Restoring the moved Outline lost its selected row or focus");
    const auto menu = view_mount_control_id("secondary", view_header_id(Action::Menu, "notes.outline"));
    enter(menu);
    choose_view_menu_entry(workbench, notes.library, view_header_id(Action::Move, "notes.writing"));
    present();
    check(notes.layout.container("notes.outline") == "notes.writing" && workbench.focused_control() == outline_tab,
        "Moving Outline by keyboard lost placement or focus");
    enter(view_header_id(Action::Menu, "notes.outline"));
    choose_view_menu_entry(workbench, notes.header, view_header_id(Action::Reset, "notes.outline"));
    present();
    check(notes.layout.area("notes.outline") == panel &&
        notes.layout.views("notes.writing") == std::vector<std::string_view>{"notes.draft", "notes.outline"} &&
        workbench.collection_selection("notes.outline") == "meter" && bounds(row).x < frame.width * .5f,
        "Reset failed to return the same live Outline to its default region");
    std::cout << "Independent Notes reordered and dragged Outline at 200%, cancelled a drop, restored focus and selection, and moved and reset it by keyboard\n";
}

void verify_concurrent_collections(Workbench& workbench) {
    Notes notes;
    notes.show_sidebars();
    notes.layout.move_view("notes.outline", "notes.library", 0);
    notes.layout.reveal("notes.outline");
    for (int i = 2; i <= 64; ++i)
        notes.notes.push_back({"draft-" + std::to_string(i), "Draft " + std::to_string(i), {}});
    auto& outline = notes.notes.front().outline;
    for (int i = 3; i <= 100000; ++i)
        outline.push_back({"section-" + std::to_string(i), "Section " + std::to_string(i), "Heading"});
    const Frame frame{1080, 760, 2};
    notes.present(workbench, frame);
    const auto left_last = note_row("notes.draft", "draft-64");
    const auto right_last = note_row("notes.outline", "section-100000");
    const auto left_first = note_row("notes.draft", "draft-1");
    const auto right_first = note_row("notes.outline", "lens");
    check(workbench.bounds(left_first).width > 200 && workbench.bounds(right_first).x > 540 &&
        workbench.collection_viewport("notes.outline").rendered_rows < 20,
        "Two live providers did not mount with bounded row rendering");

    Input end;
    end.collection_navigation = CollectionNavigation::Last;
    check(workbench.focus_collection("notes.outline"), "Outline did not receive focus");
    workbench.input(end);
    Input commit;
    commit.enter = true;
    workbench.input(commit);
    check(workbench.focused_control() == right_last && workbench.collection_selection("notes.outline") == "section-100000" &&
        workbench.bounds(right_last).height > 0 && workbench.bounds(left_first).height > 0 &&
        workbench.collection_viewport("notes.outline").rendered_rows < 20,
        "Moving Outline focus and selection scrolled another collection or rendered the whole list");

    check(workbench.focus_collection("notes.draft") && workbench.focused_control() == left_first,
        "Drafts did not retain its own cursor");
    workbench.input(end);
    check(workbench.focused_control() == left_last && workbench.bounds(left_last).height > 0 &&
        workbench.collection_selection("notes.draft") == "draft-1" && workbench.bounds(right_last).height > 0,
        "Draft navigation changed the active note or the Outline scroll position");
    const auto before = workbench.bounds(right_last);
    outline.insert(outline.begin(), {"inserted", "New section", "Heading"});
    notes.present(workbench, frame);
    check(workbench.focused_control() == left_last && workbench.collection_selection("notes.outline") == "section-100000" &&
        std::abs(workbench.bounds(right_last).y - before.y) <= 1 &&
        workbench.collection_viewport("notes.outline").rendered_rows < 20,
        "Refreshing Outline lost its scroll anchor, selection, or independent Draft focus");

    check(workbench.reload() && workbench.focused_control() == left_last && workbench.bounds(right_last).height > 0 &&
        workbench.focus_collection("notes.outline") && workbench.focused_control() == right_last,
        "Reload lost one of the two collection cursors or viewports");
    workbench.hide_collection("notes.draft");
    check(workbench.focused_control() == right_last && workbench.bounds(left_last).height == 0 &&
        workbench.collection_selection("notes.outline") == "section-100000",
        "Hiding Drafts disrupted the visible Outline");
    std::cout << "Independent Notes mounted two live collections at 200%, with 100,000 outline rows and independent selections, cursors and scroll through refresh and reload\n";
}

void verify_outline_tree(Workbench& workbench) {
    Notes notes;
    notes.layout.reveal("notes.outline");
    const Frame frame{1000, 710, 2};
    const auto present = [&] { notes.present(workbench, frame); };
    const auto lens = note_row("notes.outline", "lens");
    const auto meter = note_row("notes.outline", "meter");
    const auto branch = collection_disclosure_id("notes.outline", "lens", "notes.outline");
    const auto click = [&](std::string_view id) {
        const auto box = workbench.bounds(id);
        check(box.width > 0 && box.height > 0, "The Outline tree control has no bounds");
        const auto x = box.x + box.width * .5f, y = box.y + box.height * .5f;
        workbench.input({x, y, 0, true});
        workbench.input({x, y, 0, false, true});
        notes.dispatch(workbench);
        present();
    };
    const auto arrow = [&](CollectionNavigation navigation) {
        Input input;
        input.collection_navigation = navigation;
        workbench.input(input);
        notes.dispatch(workbench);
        present();
    };
    present();
    const auto row = workbench.bounds(meter);
    const auto x = row.x + row.width * .5f, y = row.y + row.height * .5f;
    workbench.input({x, y, 0, true});
    notes.notes.front().outline.front().title = "Check the lens and cap";
    present();
    workbench.input({x, y, 0, false, true});
    present();
    const auto activated = workbench.take_collection_interaction("notes.outline");
    check(activated && activated->row == "meter", "Live provider refresh lost a scoped row click");
    click(branch);
    check(workbench.bounds(meter).height == 0 && workbench.collection_selection("notes.outline") == "meter",
        "Collapsing a heading lost its selected descendant");
    notes.outline_filter = "METER exposure";
    present();
    check(workbench.bounds(lens).height > 0 && workbench.bounds(meter).height > 0 &&
        workbench.collection_selection("notes.outline") == "meter", "Filtering failed to reveal a matching heading and its ancestor");
    notes.outline_filter = "Unmatched heading";
    present();
    check(workbench.bounds(note_row("notes.outline")).height > 0 &&
        workbench.collection_selection("notes.outline") == "meter", "The empty filter result lost its saved heading ID");
    notes.outline_filter.clear();
    present();
    check(workbench.bounds(meter).height == 0 && workbench.focus_control(lens),
        "Clearing the filter failed to restore the collapsed branch");
    arrow(CollectionNavigation::Right);
    arrow(CollectionNavigation::Right);
    check(workbench.focused_control() == meter && workbench.bounds(meter).height > 0 &&
        workbench.reload() && workbench.focused_control() == meter, "Keyboard expand, descent or reload lost the heading");
    arrow(CollectionNavigation::Left);
    check(workbench.focused_control() == lens, "Left did not focus the exact parent heading");
    arrow(CollectionNavigation::Left);
    check(workbench.bounds(meter).height == 0 && workbench.collection_selection("notes.outline") == "meter",
        "Keyboard collapse selected a different heading");

    CollectionTree provider("validation");
    provider.replace({{"child", "Leaf", {}, "parent"}, {"parent", "Heading", {}}});
    const auto original = provider.snapshot("", "Outline", "Empty", "No match");
    check(original->rows.front().id == "parent" && original->rows.back().depth == 1,
        "A provider must resolve parents even when their IDs follow the children");
    for (const auto& invalid : std::vector<std::vector<CollectionRow>>{
            {{"a", "A", {}, "b"}, {"b", "B", {}, "a"}}, {{"a", "A", {}, "missing"}}}) {
        bool rejected = false;
        try { provider.replace(invalid); }
        catch (const std::invalid_argument&) { rejected = true; }
        check(rejected && provider.snapshot("", "Outline", "Empty", "No match") == original,
            "A malformed tree replaced the previous provider snapshot");
    }
    std::cout << "Independent Notes Outline tree passed pointer disclosure, ancestor filtering, stable hidden selection, keyboard descent/collapse and graph validation\n";
}

void verify_extensions(Workbench& workbench, const std::filesystem::path& directory) {
    constexpr auto package = "org.rmlui-visual.session-checklist";
    constexpr auto view = "org.rmlui-visual.session-checklist.checklist";
    constexpr auto command = "org.rmlui-visual.session-checklist.open";
    Notes notes(directory);
    const Frame frame{800, 600};
    const auto refresh = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    const auto key = [&](QuickPickKey key) {
        workbench.input_quick_pick({{}, {}, {key}});
        notes.dispatch(workbench);
        refresh();
    };
    const auto palette = [&] {
        check(workbench.focus_control(command_center_control(CommandCenterAction::CommandPalette)), "Notes palette launcher lost keyboard focus");
        Input enter;
        enter.enter = true;
        workbench.input(enter);
        notes.dispatch(workbench);
        refresh();
    };
    const auto search = [&](std::u32string query) {
        workbench.input_quick_pick({{}, std::move(query)});
        refresh();
    };
    refresh();
    check(notes.header.content_view() == "notes.draft", "The extension supplanted the default Notes view");
    palette();
    search(U"Open Session Checklist");
    check(workbench.quick_pick_bounds(command).height > 0, "The installed extension command is missing from the Notes palette");
    key(QuickPickKey::Accept);
    const auto* provider = notes.extensions.collection(view);
    check(provider && provider->rows.size() == 3 && provider->rows[0].title == "Confirm the source and revision" &&
        notes.header.content_view() == view && notes.layout.container(view) == package &&
        workbench.bounds(note_row(view, "source")).height > 0 &&
        workbench.bounds(note_row("notes.draft", "draft-1")).height == 0,
        "Notes did not mount the extension's own view and data");

    notes.layout.extent(panel).fraction = .42f;
    const auto saved = notes.layout.serialize();
    const auto toggle = [&] {
        palette();
        search(U"Manage UI Extensions");
        key(QuickPickKey::Accept);
        check(workbench.quick_pick_bounds(std::string("package/") + package).height > 0,
            "Notes extension manager lost the installed package");
        search(U"Session Checklist");
        key(QuickPickKey::Accept);
        key(QuickPickKey::Down);
        key(QuickPickKey::Accept);
        key(QuickPickKey::Dismiss);
    };
    toggle();
    check(notes.header.content_view() == "notes.draft" && !notes.actions.invoke(command) &&
        workbench.bounds(note_row(view, "source")).height == 0 && notes.layout.serialize() == saved,
        "Disabling an extension lost layout data or left a callable command");
    palette();
    search(U"Open Session Checklist");
    check(workbench.quick_pick_bounds(command).height == 0, "The disabled command remained in the palette");
    key(QuickPickKey::Dismiss);

    Notes missing;
    missing.extensions.restore_disabled({package});
    check(missing.layout.restore(saved) && missing.header.content_view() == "notes.draft" &&
        missing.extensions.disabled_ids().count(package) == 1, "An absent extension changed the surviving Notes layout");
    Notes reinstalled(directory, {package});
    check(reinstalled.layout.restore(missing.layout.serialize()) && !reinstalled.actions.invoke(command) &&
        reinstalled.header.content_view() == "notes.draft" && reinstalled.layout.extent(panel).fraction == .42f,
        "Restore after reinstall lost the disabled state or Panel extent");
    check(reinstalled.extensions.set_enabled(package, true) && reinstalled.header.content_view() == view,
        "The reinstalled extension lost its saved selection");
    toggle();
    check(notes.header.content_view() == view && workbench.bounds(note_row(view, "source")).height > 0 &&
        notes.layout.serialize() == saved, "Re-enabling did not restore the mounted extension");
    std::cout << "Independent Notes loaded the Session Checklist, invoked it through Quick Pick, toggled it live and restored its missing placement\n";
}

void verify_live_index(Workbench& workbench, const std::filesystem::path& directory) {
    constexpr auto package = draft_index_id;
    constexpr auto view = "org.rmlui-visual.draft-index.drafts";
    constexpr auto open_index = "org.rmlui-visual.draft-index.open";
    constexpr auto open_draft = "org.rmlui-visual.draft-index.drafts.open";
    {
        Notes disabled(directory, {package});
        check(!draft_index_loaded() && !disabled.actions.invoke(open_index),
            "Discovering a disabled Draft Index loaded native code");
    }
    Notes notes(directory);
    check(draft_index_loaded(), "The Draft Index was not loaded from the companion module");
    const Frame frame{1300, 920, 2};
    const auto refresh = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    const auto key = [&](QuickPickKey key) {
        workbench.input_quick_pick({{}, {}, {key}});
        notes.dispatch(workbench);
        refresh();
    };
    check(notes.actions.invoke("notes.new") && notes.actions.invoke(open_index), "Open the contributed Notes index");
    refresh();
    check(workbench.bounds(note_row(view, "draft-2")).height > 0, "Index omitted the first new draft");
    check(notes.actions.invoke("notes.new") && notes.actions.invoke(open_index), "Refresh the live Notes index");
    refresh();
    const auto earlier = workbench.bounds(note_row(view, "draft-2"));
    check(earlier.height > 0 && workbench.bounds(note_row(view, "draft-3")).height > 0 &&
        notes.notes[0].title == notes.notes[1].title, "The index must show both drafts with duplicate titles");

    Input mouse;
    mouse.x = earlier.x + earlier.width / 2;
    mouse.y = earlier.y + earlier.height / 2;
    mouse.context_click = true;
    workbench.input(mouse);
    notes.dispatch(workbench);
    refresh();
    check(workbench.quick_pick_open() && workbench.quick_pick_bounds(open_draft).height > 0,
        "Right click did not open the contributed action for the earlier draft");
    notes.editors.open("draft-3");
    key(QuickPickKey::Accept);
    check(notes.active_draft() == "draft-2" && notes.header.content_view() == "notes.outline",
        "The contributed action rebound to the active draft");

    check(notes.actions.invoke(open_index), "Reveal the live index again");
    refresh();
    check(workbench.focus_control(note_row(view, "draft-2")), "Focus the opened draft row");
    Input context_key;
    context_key.context_key = true;
    workbench.input(context_key);
    notes.dispatch(workbench);
    refresh();
    check(workbench.quick_pick_bounds(open_draft, QuickPickPart::Reason).height > 0,
        "The keyboard row action did not show the active-draft refusal");
    const auto removed = std::find_if(notes.notes.begin(), notes.notes.end(), [](const auto& note) { return note.id == "draft-2"; });
    check(removed != notes.notes.end(), "The refresh fixture lost its earlier draft");
    notes.notes.erase(removed);
    refresh();
    check(workbench.quick_pick_bounds(open_draft).height == 0 && workbench.bounds(note_row(view, "draft-2")).height == 0,
        "The open row menu retained an action after the draft disappeared");
    key(QuickPickKey::Dismiss);

    const auto snapshot = notes.extensions.collection_snapshot(view);
    check(bool(snapshot), "Read the current native collection");
    const auto captured = notes.extensions.capture_row(view,
        {CollectionAction::ShowActions, "draft-3", false, false, snapshot->scope});
    check(bool(captured), "Capture a row action before unloading the provider");
    const auto placement = notes.layout.serialize();
    check(notes.extensions.set_enabled(package, false), "Disable the Notes index");
    refresh();
    check(!draft_index_loaded() && !notes.actions.describe(open_draft) && !notes.extensions.collection_snapshot(view) &&
        !notes.actions.invoke(open_index) && notes.layout.serialize() == placement,
        "Disabled index leaked its live callbacks or lost its placement");
    check(notes.extensions.set_enabled(package, true), "Re-enable the Notes index");
    refresh();
    check(draft_index_loaded() && !notes.extensions.invoke_row(open_draft, *captured) &&
        notes.header.content_view() == view && workbench.bounds(note_row(view, "draft-3")).height > 0 &&
        workbench.bounds(note_row(view, "draft-2")).height == 0 && notes.layout.serialize() == placement,
        "Reactivated Notes index did not restore placement with fresh data");
    std::cout << "Notes native Draft Index passed lazy activation, exact duplicate IDs, row commands, unload, stale row refusal and placement restore\n";

    notes.show_sidebars();
    check(notes.actions.invoke(open_index), "Reveal the live view for placement");
    refresh();
    // A view's tab, or the tab of its single-view container, which stands for it.
    const auto view_tab = [&](std::string_view mount, std::string_view id) {
        const auto tab = view_mount_control_id(mount, view_header_id(Action::View, id));
        if (workbench.bounds(tab).width > 0) return tab;
        return view_mount_control_id(mount, view_header_id(Action::Container, notes.layout.container(id)));
    };
    const auto source = workbench.bounds(view_tab({}, view));
    const auto target = workbench.bounds(view_tab("secondary", "notes.archive"));
    check(source.width > 0 && target.width > 0 && workbench.select_collection_row("draft-3", view),
        "The extension placement fixture needs a Panel tab, sidebar and exact selected row");
    const auto drag = [&](Rect from, float x, float y) {
        workbench.input({from.x + from.width / 2, from.y + from.height / 2, 0, true}, &notes.layout);
        workbench.input({x, y}, &notes.layout);
        workbench.input({x, y, 0, false, true}, &notes.layout);
        notes.dispatch(workbench);
        refresh();
    };
    drag(source, target.x + target.width / 2, target.y + target.height / 2);
    const auto side_tab = view_tab("secondary", view);
    check(notes.layout.container(view) == extension_secondary && notes.library.content_view() == view &&
        workbench.focused_control() == side_tab && workbench.collection_selection(view) == "draft-3",
        "Moving the index lost its exact sidebar, focus or row selection");
    const auto moved = notes.layout.serialize();
    check(notes.extensions.set_enabled(package, false), "Disable the docked index");
    refresh();
    check(workbench.bounds(side_tab).width == 0 && notes.layout.serialize() == moved &&
        notes.extensions.set_enabled(package, true), "An inactive index kept a tab or lost its placement");
    refresh();
    check(workbench.bounds(side_tab).width > 0, "Re-enable did not recover the sidebar tab");

    Notes absent;
    check(absent.layout.restore(moved) && absent.layout.selected(secondary) != view,
        "Opening without the package should leave its sidebar contribution dormant");
    Notes reinstalled(directory);
    check(reinstalled.layout.restore(absent.layout.serialize()) && reinstalled.layout.selected(secondary) == view,
        "Reinstall did not restore the preferred view in a shared container");
    const auto docked = workbench.bounds(side_tab);
    drag(docked, frame.width / 2.f, frame.height - status_height * frame.scale - 12.f);
    check(notes.header.content_view() == view && notes.layout.container(view) == package,
        "Dropping in the Panel did not return the index to its package container");
    std::cout << "Independent Notes moved a declared live view, kept its row and focus, recovered its sidebar after reinstall and dropped it home\n";
}

void verify_contextual_commands(Workbench& workbench, const std::filesystem::path& directory) {
    constexpr auto package = "org.rmlui-visual.draft-index";
    constexpr auto view = "org.rmlui-visual.draft-index.drafts";
    constexpr auto open = "org.rmlui-visual.draft-index.open";
    constexpr auto outline = "org.rmlui-visual.draft-index.outline";
    Notes notes(directory);
    const Frame frame{1400, 910, 2};
    const auto refresh = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    const auto enter = [&](std::string_view control) {
        check(workbench.focus_control(control), "Could not focus the requested Notes action");
        Input input;
        input.enter = true;
        workbench.input(input, &notes.layout);
        notes.dispatch(workbench);
        refresh();
    };
    const auto pick = [&](QuickPickKey key) {
        workbench.input_quick_pick({{}, {}, {key}});
        notes.dispatch(workbench);
        refresh();
    };
    check(notes.actions.invoke("notes.new") && notes.actions.invoke("notes.new") &&
        notes.actions.invoke(open), "Open the contributed view with two drafts of the same name");
    notes.editors.open("draft-2");
    refresh();
    const auto view_action = view_header_id(Action::ContextCommand, outline);
    enter(view_header_id(Action::Menu, view));
    choose_view_menu_entry(workbench, notes.header, view_action);
    notes.dispatch(workbench);
    refresh();
    check(notes.header.content_view() == "notes.outline" && notes.outline_draft == "draft-2",
        "The view action opened the wrong draft");

    check(workbench.bounds(editor_action(more_tools)).width > 0,
        "The editor strip should expose contributed actions through More tools");
    enter(editor_action(more_tools));
    check(workbench.quick_pick_bounds(outline).width > 0, "The editor action was missing");
    notes.editors.open("draft-3");
    refresh();
    check(workbench.quick_pick_bounds(outline, QuickPickPart::Reason).height > 0,
        "An action retained its old enablement after the editor changed");
    pick(QuickPickKey::Accept);
    check(workbench.quick_pick_open() && notes.active_draft() == "draft-3", "A stale action invoked on the new draft");
    pick(QuickPickKey::Dismiss);
    enter(editor_action(more_tools));
    pick(QuickPickKey::Accept);
    check(notes.outline_draft == "draft-3", "A freshly opened editor action lost the new draft");

    const auto editor_context = notes.extensions.action_context(editor_action_view);
    const auto captured = notes.actions.capture_action(outline, editor_context);
    check(captured && notes.actions.status(outline, editor_context).enabled, "Capture an enabled native editor action");
    notes.editors.open("unindexed-draft");
    const auto status = notes.actions.status(outline, editor_context);
    check(status.visible && !status.enabled && status.disabled_reason == "Open a draft to show its outline." &&
        !notes.actions.invoke(*captured), "Stale native type context enabled a captured editor action");
    notes.editors.open("draft-3");
    check(notes.actions.status(outline, editor_context).enabled, "Native type context did not recover with valid source data");

    const auto palette = [&](std::string_view focused) {
        check(workbench.focus_view_tab(focused) && notes.actions.invoke("notes.commands"), "Open the focused view palette");
        notes.dispatch(workbench);
        refresh();
    };
    palette("notes.outline");
    check(workbench.quick_pick_bounds(outline).width == 0, "The command appeared in an unrelated view");
    pick(QuickPickKey::Dismiss);
    check(notes.actions.invoke(open), "Return to the contributed view");
    refresh();
    palette(view);
    check(workbench.quick_pick_bounds(outline).width > 0, "The palette lost the previously focused view");
    check(notes.extensions.set_enabled(package, false) && notes.extensions.set_enabled(package, true) &&
        !notes.actions.invoke(*captured), "Reloading the provider retained an old editor binding");
    refresh();
    check(workbench.quick_pick_bounds(outline).width == 0, "An open palette acquired a replacement action binding");
    pick(QuickPickKey::Dismiss);
    palette(view);
    check(workbench.quick_pick_bounds(outline).width > 0, "A fresh palette lost the re-enabled command");
    pick(QuickPickKey::Dismiss);
    std::cout << "Notes passed contextual view, editor and palette actions, exact duplicate draft IDs, stale target and stale binding refusal\n";
}

void verify_declarative_extensions(Workbench& workbench, const std::filesystem::path& directory) {
    constexpr auto package = "org.rmlui-visual.document-tools";
    constexpr auto view = "org.rmlui-visual.document-tools.summary";
    constexpr auto guidance = "org.rmlui-visual.document-tools.guidance";
    constexpr auto reveal = "org.rmlui-visual.document-tools.open";
    constexpr auto inspect = "org.rmlui-visual.document-tools.inspect";
    constexpr auto setting = "extension.org.rmlui-visual.document-tools.inspection";
    constexpr auto chord = "Ctrl+Shift+F12";
    Notes notes(directory);
    const Frame frame{1440, 1024, 2};
    const auto refresh = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    const auto enter = [&](std::string_view control) {
        check(workbench.focus_control(control), "Could not focus a declarative extension control");
        Input input;
        input.enter = true;
        workbench.input(input, &notes.layout);
        notes.dispatch(workbench);
        refresh();
    };
    const auto pick = [&](QuickPickKey key) {
        workbench.input_quick_pick({{}, {}, {key}});
        notes.dispatch(workbench);
        refresh();
    };
    notes.show_sidebars();
    check(notes.actions.invoke("notes.new") && notes.actions.invoke("notes.new") &&
        notes.actions.invoke(reveal), "Load the same Document Tools manifest in Notes");
    notes.editors.open("draft-2");
    refresh();
    check(notes.layout.selected_container(primary) == package && notes.layout.stacked(package) &&
        workbench.bounds(note_row(view, "details")).width > 0 && workbench.bounds(note_row(guidance, "scope")).width > 0,
        "Both declared bodies must mount in the primary sidebar");
    const auto label = notes.actions.describe(inspect, notes.extensions.action_context(view));
    check(label && label->status.enabled && label->definition.shortcut == chord, "Missing shared action or shortcut label");
    enter(view_mount_control_id("primary", view_header_id(Action::Menu, view)));
    choose_view_menu_entry(workbench, notes.drafts, view_header_id(Action::ContextCommand, inspect));
    notes.dispatch(workbench);
    refresh();
    check(notes.outline_draft == "draft-2", "The sidebar action inspected the wrong draft");

    check(notes.actions.invoke(reveal), "Return to the contributed stack");
    refresh();
    enter(editor_action(more_tools));
    workbench.input_quick_pick({{}, U"Inspect current document", {}});
    refresh();
    notes.editors.open("draft-3");
    refresh();
    check(workbench.quick_pick_bounds(inspect, QuickPickPart::Reason).height > 0 &&
        !notes.dispatch_shortcut(workbench, chord), "A stale editor target or open picker accepted a shortcut");
    pick(QuickPickKey::Accept);
    check(workbench.quick_pick_open() && notes.layout.selected(primary) == view, "The existing menu used the new draft");
    pick(QuickPickKey::Dismiss);
    check(workbench.focus_control(editor_action("notes.new")) &&
        notes.dispatch_shortcut(workbench, shortcut_key(GLFW_KEY_F12, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)),
        "The default shortcut did not use the focused editor binding");
    refresh();
    check(notes.outline_draft == "draft-3", "The default shortcut inspected the wrong draft");
    notes.extensions.set_editor_target();
    check(!notes.actions.status(inspect, notes.extensions.action_context(editor_action_view)).visible,
        "The command appeared without a document");
    refresh();
    check(notes.store.set(setting, std::string("paused")) &&
        notes.store.set(setting, std::string("enabled"), SettingScope::Workspace),
        "The contributed setting could not be changed");
    Notes reopened(directory);
    reopened.store.replace(notes.store.settings());
    reopened.extensions.set_editor_target("draft-list", "draft-1");
    const auto target = reopened.extensions.action_context(editor_action_view);
    check(reopened.actions.status(inspect, target).enabled && reopened.store.reset(setting, SettingScope::Workspace) &&
        !reopened.actions.status(inspect, target).enabled && !reopened.extensions.invoke_shortcut(chord, editor_action_view),
        "Settings precedence did not control the same command and shortcut binding");
    check(notes.extensions.set_enabled(package, false) &&
        !notes.extensions.invoke_shortcut(chord, editor_action_view) && !notes.actions.invoke(reveal) &&
        notes.extensions.set_enabled(package, true) && notes.actions.invoke(reveal),
        "Disabling the package left a callable action or lost its container");
    std::cout << "Notes passed declared stacking, exact draft IDs, stale targets, setting precedence, keyboard routing and package enablement\n";
}

void verify_extension_lifecycle(Workbench& workbench, const std::filesystem::path& directory) {
    namespace fs = std::filesystem;
    constexpr auto package = "org.rmlui-visual.document-tools";
    constexpr auto view = "org.rmlui-visual.document-tools.summary";
    const auto root = fs::canonical(fs::temp_directory_path());
    const auto fixture = root / ("rmlui-visual-lifecycle-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(fixture), "Could not create an owned extension lifecycle fixture");
    struct Cleanup {
        fs::path root, fixture;
        ~Cleanup() {
            if (std::uncaught_exceptions()) {
                std::cerr << "Extension lifecycle fixture: " << fixture << '\n';
                return;
            }
            std::error_code error;
            const auto resolved = fs::canonical(fixture, error);
            if (!error && resolved == fixture && resolved.parent_path() == root) fs::remove_all(resolved, error);
        }
    } cleanup{root, fixture};
    std::ifstream input(directory / (std::string(package) + ".rvis.json"), std::ios::binary);
    std::string manifest{std::istreambuf_iterator<char>(input), {}};
    const auto version = manifest.find("\"apiVersion\": 7");
    check(version != std::string::npos, "Read the packaged Document Tools manifest");
    const auto write_manifest = [&](const fs::path& path, std::string_view bytes) {
        std::ofstream output(path, std::ios::binary);
        output << bytes;
        output.close();
        check(bool(output), "Could not write the local manifest fixture");
        return path;
    };
    const auto payload = [&](const char* name, const char* declaration) {
        auto bytes = manifest;
        bytes.replace(version, std::string_view("\"apiVersion\": 7").size(), declaration);
        return write_manifest(fixture / name, bytes);
    };
    const auto first = payload("first.rvis.json", "\"apiVersion\": 7, \"version\": \"1.0.0\"");
    const auto next = payload("next.rvis.json", "\"apiVersion\": 7, \"version\": \"2.0.0\"");
    const auto bad = payload("future.rvis.json", "\"apiVersion\": 99, \"version\": \"3.0.0\"");
    constexpr auto duplicate = "org.rmlui-visual.second-document";
    constexpr auto unavailable = "org.rmlui-visual.future-document";
    const auto alternate = write_manifest(fixture / "alternate.rvis.json", R"json({"apiVersion":1,
        "id":"org.rmlui-visual.second-document","title":"Document Tools","version":"9.1.0",
        "views":[{"id":"details","title":"Other tools","rows":[{"id":"other","title":"Other document"}]}],
        "commands":[{"id":"open","title":"Open other tools","revealView":"details"}]})json");
    fs::create_directory(fixture / "installed");
    write_manifest(fixture / "installed" / "unsupported.rvis.json", R"json({"apiVersion":99,
        "id":"org.rmlui-visual.future-document","title":"Document Tools","version":"12.0.0"})json");
    Notes notes(fixture / "installed");
    notes.show_sidebars();
    const Frame frame{1440, 1024, 2};
    const auto refresh = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    const auto click = [&](std::string_view id) {
        const auto row = workbench.quick_pick_bounds(id);
        check(row.width > 0, ("The extension manager omitted " + std::string(id)).c_str());
        Input input;
        input.x = row.x + row.width * .5f;
        input.y = row.y + row.height * .5f;
        input.down = true;
        workbench.input_quick_pick({input, {}, {}});
        input.down = false;
        input.up = true;
        workbench.input_quick_pick({input, {}, {}});
    };
    const auto choose = [&](std::string_view id) {
        click(id);
        notes.dispatch(workbench);
        refresh();
    };
    const auto install = [&](const fs::path& path) {
        choose(":install");
        workbench.input_quick_pick({{}, path.u32string(), {}});
        refresh();
        choose(path.u8string());
    };
    const auto info = [](const Extensions& extensions, std::string_view id) {
        const auto packages = extensions.installed();
        const auto package = std::find_if(packages.begin(), packages.end(), [&](const auto& item) { return item.id == id; });
        check(package != packages.end(), "The package store lost an exact package ID");
        return *package;
    };
    const auto current = [&] { return info(notes.extensions, package); };
    const auto browse_id = [](std::string_view id) { return "package/" + std::string(id); };
    const auto operation = [&](std::string_view action) { return std::string(action) + "/" + std::to_string(current().revision); };
    refresh();
    check(notes.actions.invoke("notes.extensions"), "Open Notes extension management");
    notes.dispatch(workbench);
    refresh();
    choose(browse_id(unavailable));
    check(workbench.quick_pick_bounds(":compatibility", QuickPickPart::Reason).height > 0 &&
        notes.extension_manager.header().message.find("12.0.0") != std::string::npos &&
        !workbench.quick_pick_bounds(":toggle/" + std::to_string(info(notes.extensions, unavailable).revision)).height,
        "Invalid packages lost their version, diagnostics or availability");
    choose(":back");
    install(first);
    check(current().version == "1.0.0" && notes.extensions.has_view(view), "Install did not publish the package");
    install(next);
    check(current().version == "2.0.0" && current().rollback_version == "1.0.0", "Upgrade did not retain its exact rollback version");
    install(bad);
    check(current().version == "2.0.0" && workbench.quick_pick_bounds(":message").height > 0 &&
        notes.extension_manager.header().message.find("Unsupported UI extension API version") != std::string::npos,
        "A rejected upgrade changed the live package or hid its diagnostic");
    install(alternate);
    workbench.input_quick_pick({{}, U"DOCUMENT TOOLS"});
    refresh();
    check(workbench.quick_pick_bounds(browse_id(package)).height > 0 &&
        workbench.quick_pick_bounds(browse_id(duplicate)).height > 0, "Search did not retain both packages with the same title");
    QuickPickInput select_all;
    select_all.pointer.ctrl = true;
    select_all.keys = {QuickPickKey::A};
    workbench.input_quick_pick(select_all);
    const auto query = U"org.rmlui-visual.document-tools";
    workbench.input_quick_pick({{}, query});
    refresh();
    const auto enter = [&] {
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
        notes.dispatch(workbench);
        refresh();
    };
    enter();
    check(notes.extension_manager.header().message.find(package) != std::string::npos &&
        notes.extension_manager.header().message.find("Roll Back 1.0.0") != std::string::npos,
        "Keyboard selection did not open the exact package details");
    enter();
    check(workbench.quick_pick_query() == "org.rmlui-visual.document-tools" && current().version == "2.0.0",
        "Back lost the active filter or a repeated Enter executed a package action");
    enter();
    const auto stale_control = operation(":rollback");
    click(stale_control);
    notes.extension_manager.dispatch(workbench);
    check(notes.extensions.set_enabled(package, false), "Change the package while its captured action is pending");
    const auto stale = notes.extension_manager.apply(notes.extensions);
    check(stale && !*stale && current().version == "2.0.0" && info(notes.extensions, duplicate).version == "9.1.0",
        "A stale rollback altered one of the same-titled packages");
    refresh();
    enter();
    check(!workbench.quick_pick_bounds(stale_control).height && workbench.quick_pick_bounds(operation(":rollback")).height > 0,
        "The old rollback button survived the package revision");
    choose(operation(":toggle"));
    check(current().enabled && info(notes.extensions, duplicate).enabled, "Enabling the selected package changed its namesake");
    choose(operation(":rollback"));
    check(current().version == "1.0.0", "Rollback did not return to the first manifest");
    choose(operation(":remove"));
    check(!current().present && !notes.extensions.has_view(view), "Removal left a live contribution");
    Notes reopened(fixture / "installed");
    check(!reopened.extensions.has_view(view) && !info(reopened.extensions, package).present &&
        info(reopened.extensions, package).rollback_version == "1.0.0",
        "A removed extension reappeared on startup");
    install(next);
    check(current().version == "2.0.0" && notes.extensions.has_view(view), "Reinstall did not publish the same view ID");
    choose(":close");
    std::cout << "Notes passed searchable package details, duplicate titles, incompatibility, stale request refusal, install, upgrade, rollback, removal and reinstall\n";

    const auto catalog = fixture / "catalog";
    fs::create_directory(catalog);
    auto offered = manifest;
    offered.replace(version, std::string_view("\"apiVersion\": 7").size(), "\"apiVersion\": 7, \"version\": \"3.0.0\"");
    write_manifest(catalog / "new.rvis.json", offered);
    notes.extension_manager.set_catalogs({{catalog, "Approved"}});
    check(notes.actions.invoke("notes.extensions"), "Open the catalog in Notes");
    notes.dispatch(workbench);
    refresh();
    choose(":updates");
    workbench.input_quick_pick({{}, U"Inspect current document"});
    refresh();
    const auto& offers = notes.extension_manager.rows();
    check(offers.size() == 1 && workbench.quick_pick_bounds(offers.front().id).height > 0,
        "Searching the update catalog by a command did not find its package");
    const std::string offer(offers.front().id);
    choose(offer);
    check(workbench.quick_pick_bounds(":commands", QuickPickPart::Reason).height > 0 &&
        notes.extension_manager.header().message.find("3.0.0") != std::string::npos && current().version == "2.0.0",
        "Previewing an update either hid its contributions or installed it without a decision");
    choose(":acquire/" + offer);
    check(current().version == "3.0.0" && current().rollback_version == "2.0.0" &&
        notes.extension_manager.header().message.find("Updated") != std::string::npos,
        "The catalog did not update the owned package or report the result");
    choose(":close");

    const auto provider_manifest = directory / (std::string(draft_index_id) + ".rvis.json");
    if (!fs::is_regular_file(provider_manifest)) return;
    const auto native = fixture / "native";
    fs::create_directory(native);
    const auto refuse = [&](const fs::path& binary, const char* capability, const char* reason) {
        auto layout = contributions();
        ActionRegistry actions;
        Extensions extensions(layout, actions);
        if (!binary.empty())
            extensions.register_native_provider(draft_index_id, binary, capability,
                {[] { return NativeProviderSource::Snapshot{}; }, [](auto) {}});
        extensions.discover(native);
        const auto change = extensions.install(provider_manifest);
        check(!change && change.error.find(reason) != std::string::npos && extensions.installed().empty() &&
            !draft_index_loaded(), "An unavailable native provider changed the package store or loaded code");
    };
    refuse({}, draft_source_id, "has not authorized");
    refuse(draft_index_binary, "notes.unavailable", "does not provide native provider source notes.drafts");
    refuse(fixture / draft_index_binary.filename(), draft_source_id, "Could not load native provider");

    Notes managed(native);
    check(managed.extensions.install(provider_manifest) && draft_index_loaded(),
        "Installing the native package did not activate its authorized module");
    constexpr auto outline = "org.rmlui-visual.draft-index.outline";
    managed.extensions.set_editor_target("other-draft-list", "draft-1");
    const auto unrelated = managed.extensions.action_context(editor_action_view);
    check(!managed.actions.status(outline, unrelated).enabled && !managed.actions.invoke(outline, unrelated),
        "The native command opened an identical ID from an unrelated source scope");
    managed.extensions.set_editor_target("drafts", "draft-1");
    const auto target = managed.extensions.action_context(editor_action_view);
    const auto captured = managed.actions.capture_action(outline, target);
    check(captured && managed.actions.status(outline, target).enabled, "Capture the installed native command");
    std::ifstream provider_input(provider_manifest, std::ios::binary);
    const std::string provided{std::istreambuf_iterator<char>(provider_input), {}};
    const auto reject_update = [&](const char* original, const char* replacement, const char* reason) {
        auto broken = provided;
        const auto at = broken.find(original);
        check(at != std::string::npos, "Read the packaged provider declaration");
        broken.replace(at, std::string_view(original).size(), replacement);
        const auto change = managed.extensions.install(write_manifest(fixture / "native-update.rvis.json", broken));
        check(!change && change.error.find(reason) != std::string::npos && managed.actions.invoke(*captured),
            "Rejected native update invalidated the working command");
    };
    reject_update("\"providerAction\": \"outline\"", "\"providerAction\": \"unknown\"",
        "does not supply action unknown");
    reject_update("\"provider.current-kind\": \"draft\"", "\"provider.current-kind\": \"unknown\"",
        "Unknown native provider context choice");
    reject_update("\"provider.has-drafts\": true", "\"provider.has-drafts\": \"true\"",
        "Expected a Boolean native provider condition");
    check(managed.extensions.remove(draft_index_id) && !draft_index_loaded() && !managed.actions.invoke(*captured),
        "Removing the native package retained its module or old command");
    check(managed.extensions.rollback(draft_index_id) && draft_index_loaded() &&
        !managed.actions.invoke(*captured) && managed.actions.status(outline, target).enabled,
        "Restoring the native package lost its new binding or revived the old one");
    std::cout << "Notes native provider bindings passed missing authorization, source and module, exact source scope, rejected updates, removal and rollback\n";
}

void verify_widget_management(Workbench& workbench) {
    Notes notes;
    notes.show_sidebars();
    notes.show_breadcrumbs = true;
    notes.show_outline_overlay = true;
    notes.notes.push_back({"split-b", "Second split draft", {{"b-1", "Second heading", "Body"}}});
    notes.notes.push_back({"split-c", "Third split draft", {{"c-1", "Third heading", "Body"}}});
    notes.open_draft("split-b");
    notes.open_draft("split-c");
    const Frame frame{1280, 840, 2};
    const auto present = [&] { notes.present(workbench, frame); notes.place_picker(workbench, frame); };
    present();

    // 1. Interactive region sash drag resizes Primary Side Bar
    const auto primary_before = notes.last_geometry.primary_sidebar.width;
    const auto sashes = notes.last_geometry.sashes(notes.layout, frame.scale);
    const auto prim_sash = std::find_if(sashes.begin(), sashes.end(), [](const auto& s) { return s.id == "sash.primary"; });
    check(prim_sash != sashes.end(), "WorkbenchLayout did not emit sash.primary");
    const float sx = prim_sash->hit_rect.x + prim_sash->hit_rect.width * 0.5f;
    const float sy = prim_sash->hit_rect.y + prim_sash->hit_rect.height * 0.5f;
    workbench.input({sx, sy, 0, true}, &notes.layout);
    check(workbench.sash_active() && workbench.sash_cursor() == SashCursor::ResizeEW, "Sash did not capture pointer");
    workbench.input({sx + 48.f, sy, 0, false, true}, &notes.layout);
    notes.dispatch(workbench);
    present();
    check(notes.last_geometry.primary_sidebar.width > primary_before + 30.f,
        "Dragging sash.primary did not widen the primary sidebar");

    // 2. Drag the primary destination onto the secondary dock itself.
    const auto writing_btn = workbench.bounds("notes.writing");
    const auto library = notes.last_geometry.secondary_sidebar;
    check(writing_btn.width > 0 && library.width > 0, "Missing primary button or secondary drop target");
    const float dock_x = library.x + library.width * .5f, dock_y = library.y + library.height * .5f;
    workbench.input({writing_btn.x + writing_btn.width * .5f, writing_btn.y + writing_btn.height * .5f, 0, true}, &notes.layout);
    workbench.input({dock_x, dock_y}, &notes.layout);
    check(workbench.view_drag_active() && workbench.view_drop_indicator().width > 0,
        "Activity Bar container drag did not show drop indicator");
    workbench.input({dock_x, dock_y, 0, false, true}, &notes.layout);
    notes.dispatch(workbench);
    present();
    check(notes.layout.container_area("notes.writing") == secondary && workbench.bounds("notes.writing").width == 0,
        "Dragging Writing to the secondary side bar did not remove its primary destination");

    // 3. Whole-region layout options (PanelPosition::Right, ActivityBarPosition::Top, SideBarPosition::Right) & v4 persistence
    check(notes.layout.move_container("notes.writing", primary), "Could not return Writing to primary sidebar");
    notes.layout.reveal("notes.draft");
    notes.layout.reveal("notes.archive");
    notes.layout.reveal(checks_view);
    check(notes.actions.invoke("workbench.panel.position.right"), "Panel position right command failed");
    check(notes.actions.invoke("workbench.activityBar.top"), "Activity Bar top command failed");
    check(notes.actions.invoke("workbench.sideBar.position.right"), "SideBar position right command failed");
    present();
    // On top, the activity bar reserves no strip: the primary side bar's title row shows one icon tab per container.
    std::size_t containers = 0, icon_tabs = 0;
    for (const auto container : notes.layout.containers(primary)) containers += !notes.layout.views(container).empty();
    for (const auto& item : notes.drafts.items()) icon_tabs += !item.container_tab().empty() && !item.glyph.empty();
    check(containers > 0 && icon_tabs == containers,"The title row does not hold one icon per primary container");
    check(notes.last_geometry.activity_bar.width == 0 && notes.last_geometry.activity_bar.height == 0 &&
        notes.last_geometry.primary_sidebar.width > 0 &&
        notes.last_geometry.primary_sidebar.x > notes.last_geometry.editor.x &&
        notes.last_geometry.secondary_sidebar.width > 0 &&
        notes.last_geometry.secondary_sidebar.x < notes.last_geometry.editor.x &&
        notes.last_geometry.panel.width > 0 &&
        notes.last_geometry.panel.x >= notes.last_geometry.editor.x + notes.last_geometry.editor.width - 1.f,
        "Whole-region layout options did not reposition activity bar, primary sidebar, and panel");
    const auto v4 = notes.layout.serialize();
    check(v4.rfind("rmlui-visual-layout/4 ", 0) == 0, "Non-default layout did not serialize as v4");
    Notes reopened;
    reopened.show_sidebars();
    check(reopened.layout.restore(v4) && reopened.layout.panel_position() == PanelPosition::Right &&
        reopened.layout.activity_bar_position() == ActivityBarPosition::Top &&
        reopened.layout.sidebar_position() == SideBarPosition::Right, "v4 layout did not restore");

    // 4. Split-edge editor tab drag + editor sash resize + cross-group drag. A narrower Panel leaves the editor room
    // for a tab beside its actions, which keep their place while tabs move into the overflow.
    const auto panel_fraction = std::exchange(notes.layout.extent(panel).fraction, .15f);
    present();
    const auto tab_c = workbench.bounds(draft_control(0, "split-c"));
    const auto ed = notes.last_geometry.editor;
    workbench.input({tab_c.x + tab_c.width * 0.5f, tab_c.y + tab_c.height * 0.5f, 0, true}, &notes.layout);
    const float drop_x = ed.x + ed.width * 0.5f;
    const float drop_y = ed.y + ed.height - 16.f;
    workbench.input({drop_x, drop_y}, &notes.layout);
    check(workbench.view_drag_active() && workbench.view_drop_indicator().height > 0 &&
        workbench.view_drop_indicator().y > ed.y + ed.height * 0.4f, "Split-edge drag did not preview bottom half");
    workbench.input({drop_x, drop_y, 0, false, true}, &notes.layout);
    notes.dispatch(workbench);
    present();
    check(notes.editors.active_groups().size() == 2 && notes.editors.location("split-c") == 1,
        "Split-edge drop did not create vertical split group");

    // Drag split-b tab across into group 1's tab bar
    const auto tab_b = workbench.bounds(draft_control(0, "split-b"));
    const auto tab_c_g1 = workbench.bounds(draft_control(1, "split-c"));
    workbench.input({tab_b.x + tab_b.width * 0.5f, tab_b.y + tab_b.height * 0.5f, 0, true}, &notes.layout);
    workbench.input({tab_c_g1.x + tab_c_g1.width * 0.25f, tab_c_g1.y + tab_c_g1.height * 0.5f}, &notes.layout);
    workbench.input({tab_c_g1.x + tab_c_g1.width * 0.25f, tab_c_g1.y + tab_c_g1.height * 0.5f, 0, false, true}, &notes.layout);
    notes.dispatch(workbench);
    present();
    check(notes.editors.location("split-b") == 1 && notes.editors.group(1).tabs == std::vector<std::string>{"split-b", "split-c"},
        "Cross-group tab drag did not move split-b into group 1");
    notes.layout.extent(panel).fraction = panel_fraction;
    present();

    // 5. Breadcrumbs & OverlayWidget interactions + ContextKey when-clause gating
    const auto bc_box = workbench.bounds("breadcrumb:" + editor_body_mount(0) + ":workspace");
    check(bc_box.width > 0 && bc_box.height > 0, "Breadcrumbs button did not render");
    // The bar is one 22 px line, with a 16 px chevron between items.
    const auto* split_draft = notes.find_draft(notes.editors.group(0).selected);
    check(split_draft != nullptr, "The first group has no selected draft");
    const auto bc_next = workbench.bounds("breadcrumb:" + editor_body_mount(0) + ":draft:" + split_draft->id);
    check(bc_next.width > 0 && bc_next.y == bc_box.y && bc_next.height == bc_box.height &&
        bc_box.height <= 22 * frame.scale && bc_next.x >= bc_box.x + bc_box.width + 16 * frame.scale,
        "The breadcrumbs are not one 22 px line with chevrons between items");
    workbench.input({bc_box.x + bc_box.width * 0.5f, bc_box.y + bc_box.height * 0.5f, 0, true}, &notes.layout);
    workbench.input({bc_box.x + bc_box.width * 0.5f, bc_box.y + bc_box.height * 0.5f, 0, false, true}, &notes.layout);
    notes.dispatch(workbench);
    check(notes.last_breadcrumb_clicked == "workspace", "Breadcrumbs click did not dispatch");

    const auto ov_dismiss = workbench.bounds("overlay:notes-status:dismiss");
    check(ov_dismiss.width > 0 && ov_dismiss.height > 0, "Overlay dismiss button did not render");
    workbench.input({ov_dismiss.x + ov_dismiss.width * 0.5f, ov_dismiss.y + ov_dismiss.height * 0.5f, 0, true}, &notes.layout);
    workbench.input({ov_dismiss.x + ov_dismiss.width * 0.5f, ov_dismiss.y + ov_dismiss.height * 0.5f, 0, false, true}, &notes.layout);
    notes.dispatch(workbench);
    check(!notes.show_outline_overlay, "Overlay dismiss button did not close overlay");

    // Only a horizontal Panel has alignment choices.
    check(!notes.actions.status("workbench.panel.align.left").visible, "ContextKey when clause did not hide bottom alignment when panel is right");
    check(notes.actions.invoke("workbench.panel.position.bottom") && notes.actions.status("workbench.panel.align.left").visible,
        "Switching panel back to bottom did not re-enable alignment action");

    std::cout << "Independent Notes VS Code widget management (sashes, grid splits, container drag, region layout, breadcrumbs, overlay, context keys) passed\n";
}

void run(GLFWwindow* window, const std::vector<unsigned char>& font, bool verify_only,
        const std::filesystem::path& extension_dir, std::vector<ExtensionManager::Catalog> catalogs) {
    // RmlUi messages that the check's workbench logs outside document loading. The check expects none.
    std::vector<std::string> logged;
    Options options;
    options.title_bar = TitleBar::Custom;
    options.fonts = {{font.data(), font.size(), "Notes Sans"}};
    if (verify_only) options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
    Workbench workbench(window, std::move(options));
    Notes notes(verify_only ? std::filesystem::path{} : extension_dir, {},
        verify_only ? std::nullopt : std::optional(user_settings_file("rmlui_visual_notes")));
    if (!verify_only) notes.extension_manager.set_catalogs(std::move(catalogs));
    if (verify_only) {
        verify(workbench, notes); verify_collection(workbench, notes); verify_quick_pick(workbench, notes);
        verify_command_center(workbench);
        verify_menu_bar(workbench);
        verify_editor_actions(workbench);
        verify_view_menu(workbench);
        if (!extension_dir.empty()) {
            verify_extensions(workbench, extension_dir);
            if (std::filesystem::is_regular_file(extension_dir / "org.rmlui-visual.draft-index.rvis.json")) {
                verify_live_index(workbench, extension_dir);
                verify_contextual_commands(workbench, extension_dir);
            }
            if (std::filesystem::is_regular_file(extension_dir / "org.rmlui-visual.document-tools.rvis.json")) {
                verify_declarative_extensions(workbench, extension_dir);
                verify_extension_lifecycle(workbench, extension_dir);
            }
        }
        verify_sidebars(workbench);
        verify_workbench_layout(workbench);
        verify_status_progress(workbench);
        verify_editor_groups(workbench);
        verify_panel_alignment();
        verify_stacked_views(workbench);
        verify_movable_outline(workbench);
        verify_concurrent_collections(workbench);
        verify_outline_tree(workbench);
        verify_settings(workbench,extension_dir);
        verify_widget_management(workbench);
        if (!logged.empty()) throw std::runtime_error("RmlUi logged an unexpected message: " + logged.front());
        return;
    }
    notes.show_sidebars();
    notes.show_breadcrumbs = true;
    glfwSetWindowUserPointer(window, &notes);
    glfwSetMouseButtonCallback(window, [](GLFWwindow* source, int button, int action, int) {
        auto& input = static_cast<Notes*>(glfwGetWindowUserPointer(source))->input;
        if (button == GLFW_MOUSE_BUTTON_LEFT) {
            if (action == GLFW_PRESS) input.down = true;
            if (action == GLFW_RELEASE) input.up = true;
        } else if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_RELEASE) input.context_click = true;
    });
    glfwSetKeyCallback(window, [](GLFWwindow* source, int key, int, int action, int mods) {
        auto& notes = *static_cast<Notes*>(glfwGetWindowUserPointer(source));
        // Alt pressed and released with no other key toggles the menu bar.
        static bool alt_alone = false;
        const bool alt_key = key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT;
        if (action == GLFW_PRESS) alt_alone = alt_key && !(mods & (GLFW_MOD_SHIFT | GLFW_MOD_CONTROL));
        if (alt_key && action == GLFW_RELEASE && std::exchange(alt_alone, false)) notes.toggle_menu_bar = true;
        if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
        auto& input = notes.input;
        input.tab = key == GLFW_KEY_TAB;
        input.enter = key == GLFW_KEY_ENTER;
        input.space = key == GLFW_KEY_SPACE;
        input.shift = (mods & GLFW_MOD_SHIFT) != 0;
        input.ctrl = (mods & GLFW_MOD_CONTROL) != 0;
        notes.alt = (mods & GLFW_MOD_ALT) != 0;
        if (input.ctrl && !notes.alt && !input.shift && (key == GLFW_KEY_UP || key == GLFW_KEY_DOWN))
            notes.stack_resize = key == GLFW_KEY_UP ? -1 : 1;
        if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) input.cancel_view_drag = input.escape = true;
        if (action == GLFW_PRESS && ((!input.ctrl && !notes.alt && input.shift && key == GLFW_KEY_F10) || key == GLFW_KEY_MENU))
            input.context_key = true;
        if (action == GLFW_PRESS) notes.pending_shortcut = shortcut_key(key, mods);
        constexpr std::pair<int, QuickPickKey> keys[] = {
            {GLFW_KEY_UP,QuickPickKey::Up}, {GLFW_KEY_DOWN,QuickPickKey::Down},
            {GLFW_KEY_LEFT,QuickPickKey::Left}, {GLFW_KEY_RIGHT,QuickPickKey::Right},
            {GLFW_KEY_HOME,QuickPickKey::Home}, {GLFW_KEY_END,QuickPickKey::End},
            {GLFW_KEY_ENTER,QuickPickKey::Accept}, {GLFW_KEY_ESCAPE,QuickPickKey::Dismiss},
            {GLFW_KEY_BACKSPACE,QuickPickKey::Backspace}, {GLFW_KEY_DELETE,QuickPickKey::Delete},
            {GLFW_KEY_A,QuickPickKey::A}, {GLFW_KEY_C,QuickPickKey::C},
            {GLFW_KEY_V,QuickPickKey::V}, {GLFW_KEY_X,QuickPickKey::X}, {GLFW_KEY_TAB,QuickPickKey::Tab}
        };
        for (const auto [code, event] : keys)
            if (code == key) notes.pick_keys.push_back(event);
        if (action == GLFW_PRESS && key == GLFW_KEY_SPACE && input.ctrl && !input.shift && !notes.alt)
            notes.pick_keys.push_back(QuickPickKey::ToggleSelection);
        switch (key) {
        case GLFW_KEY_UP: input.collection_navigation = CollectionNavigation::Previous; break;
        case GLFW_KEY_DOWN: input.collection_navigation = CollectionNavigation::Next; break;
        case GLFW_KEY_HOME: input.collection_navigation = CollectionNavigation::First; break;
        case GLFW_KEY_END: input.collection_navigation = CollectionNavigation::Last; break;
        case GLFW_KEY_LEFT: input.collection_navigation = CollectionNavigation::Left; break;
        case GLFW_KEY_RIGHT: input.collection_navigation = CollectionNavigation::Right; break;
        }
    });
    glfwSetScrollCallback(window, [](GLFWwindow* source, double, double y) {
        static_cast<Notes*>(glfwGetWindowUserPointer(source))->input.wheel += static_cast<float>(y);
    });
    glfwSetCharCallback(window, [](GLFWwindow* source, unsigned int character) {
        static_cast<Notes*>(glfwGetWindowUserPointer(source))->characters.push_back(static_cast<char32_t>(character));
    });
    auto contrast = system_contrast_colors();
    double next_contrast_sample = 0;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        auto input = std::exchange(notes.input, {});
        double x, y;
        glfwGetCursorPos(window, &x, &y);
        input.x = static_cast<float>(x);
        input.y = static_cast<float>(y);
        Frame frame;
        int width, height;
        glfwGetWindowSize(window, &frame.width, &frame.height);
        glfwGetFramebufferSize(window, &width, &height);
        if (!width || !height || frame.width <= 24 || !frame.height) { glfwWaitEvents(); continue; }
        frame.framebuffer_scale = static_cast<float>(width) / frame.width;
        const auto now = glfwGetTime();
        if (now >= next_contrast_sample) {
            contrast = system_contrast_colors();
            next_contrast_sample = now + 1;
        }
        frame.contrast = contrast;
        notes.present(workbench, frame);
        if (notes.preferences.recording()) notes.preferences.record(notes.pending_shortcut);
        notes.place_picker(workbench, frame);
        const QuickPickInput modal{input, notes.characters, std::move(notes.pick_keys), notes.alt};
        if (notes.settings_pane && notes.settings_pane->input(modal)) {
            // The panel covers the window, so nothing behind it gets the event.
        } else if (workbench.quick_pick_open()) {
            workbench.input_quick_pick(modal);
        } else {
            input.cancel_view_drag |= !glfwGetWindowAttrib(window, GLFW_FOCUSED);
            if (input.tab && !input.shift && !input.ctrl && !notes.alt)
                if (const auto view = notes.controller.stack_tab_to_body(workbench); !view.empty() && workbench.focus_collection(view))
                    input.tab = false;
            const auto resize = std::exchange(notes.stack_resize, 0);
            if (std::exchange(notes.toggle_menu_bar, false)) {
                // Alt again leaves the bar as Escape does, which restores the focus Alt found.
                if (!workbench.menu_bar_focused()) workbench.focus_menu_bar();
                else input.escape = true;
            }
            if (!notes.controller.input_stacks(workbench, input, resize, false))
                workbench.input(input, &notes.layout);
            if (!notes.pending_shortcut.empty() && !input.cancel_view_drag && !workbench.view_drag_active() && !workbench.sash_active()) {
                workbench.set_focus_origin(FocusOrigin::Keyboard);
                notes.dispatch_shortcut(workbench, notes.pending_shortcut);
            }
        }
        notes.pending_shortcut.clear();
        notes.characters.clear();
        notes.pick_keys.clear();
        notes.stack_resize = 0;
        notes.toggle_menu_bar = false;
        notes.dispatch(workbench);
        notes.place_picker(workbench, frame);
        workbench.publish_accessibility();
        glViewport(0, 0, width, height);
        if (contrast) {
            const auto background = contrast->window;
            glClearColor(((background >> 16) & 255) / 255.f, ((background >> 8) & 255) / 255.f, (background & 255) / 255.f, 1);
        } else glClearColor(.09f, .11f, .12f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        workbench.render(width, height);
        workbench.render_quick_pick(width, height);
        glfwSwapBuffers(window);
    }
    glfwSetWindowUserPointer(window, nullptr);
}
}

int main(int argc, char** argv) {
    bool verify_only = false;
    std::filesystem::path extension_dir;
    std::vector<rmlui_visual::ExtensionManager::Catalog> catalogs{{std::filesystem::u8path(WORKBENCH_NOTES_CATALOG), "Notes"}};
    bool valid = argc >= 2;
    for (int i = 2; i < argc && valid; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--check" && !verify_only) verify_only = true;
        else if (argument == "--extensions" && extension_dir.empty() && i+1 < argc)
            extension_dir = std::filesystem::absolute(std::filesystem::u8path(argv[++i]));
        else if (argument == "--extension-catalog" && i+1 < argc)
            catalogs.push_back({std::filesystem::absolute(std::filesystem::u8path(argv[++i])), "Catalog"});
        else valid = false;
    }
    if (!valid) {
        std::cerr << "Usage: workbench_notes font-file [--extensions directory] [--extension-catalog directory] [--check]\n";
        return 2;
    }
    draft_index_binary = executable_path(argv[0]).parent_path() / WORKBENCH_NOTES_DRAFT_INDEX;
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_VISIBLE, verify_only ? GLFW_FALSE : GLFW_TRUE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
#ifdef __APPLE__
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    auto* window = glfwCreateWindow(800, 600, "Notes", nullptr, nullptr);
    int status = 1;
    if (window) {
        glfwMakeContextCurrent(window);
        try {
            std::ifstream stream(argv[1], std::ios::binary);
            const std::vector<unsigned char> font{std::istreambuf_iterator<char>(stream), {}};
            check(!font.empty(), "Font input is empty");
            run(window, font, verify_only, extension_dir, std::move(catalogs));
            status = 0;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
        }
        glfwDestroyWindow(window);
    }
    glfwTerminate();
    return status;
}
