#include <rmlui_visual/preferences_editor.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace rmlui_visual {

void PreferencesEditor::open(Workbench& workbench, bool shortcuts, std::string notice) {
    if (workbench.quick_pick_open()) return;
    active_ = true;
    shortcuts_ = shortcuts;
    profiles_.clear();
    browse_query_.clear();
    browse();
    error_ = std::move(notice);
    workbench.open_quick_pick({"Settings", "No matching settings"});
    session_ = workbench.quick_pick_session();
}

void PreferencesEditor::close(Workbench& workbench) {
    if (active_ && workbench.quick_pick_open() && workbench.quick_pick_session() == session_)
        workbench.close_quick_pick();
    session_ = 0;
    active_ = false;
    recording_ = false;
    managing_ = confirming_ = false;
}

void PreferencesEditor::browse() {
    selected_.clear();
    managing_ = confirming_ = false;
    command_.reset();
    input_.clear();
    recording_ = false;
    draft_.clear();
    error_.clear();
    query_ = browse_query_;
}

void PreferencesEditor::record(std::string shortcut) {
    if (!recording_ || shortcut.empty()) return;
    draft_ = std::move(shortcut);
    error_.clear();
}

void PreferencesEditor::configure_profiles(const PortablePreferences& data, const PreferenceFiles& files,
        std::string local_only, bool show) {
    profile_ = data.active;
    profiles_.clear();
    for (const auto& entry : data.profiles) profiles_.push_back(entry.first);
    path_ = files.path().u8string();
    problem_ = files.problem();
    can_restore_ = files.can_restore();
    local_only_ = std::move(local_only);
    if (show) managing_ = true;
}

void PreferencesEditor::profile_rows(Workbench& workbench, const Translate& translate) {
    using Action = PreferenceCommand;
    const auto text = [&](std::string_view title) { return translate ? translate(title) : std::string(title); };
    const auto add = [&](std::string id, std::string title, std::string detail = {}) {
        items_.push_back({std::move(id), std::move(title), {}, {}, {}, std::move(detail), true, {}});
    };
    header_.controls.push_back({":back", text("Back"), 1});
    header_.search = !confirming_;
    if (confirming_) {
        header_.message = text("Replace user profiles? Restore is available until you close the app.");
        add(":cancel", text("Cancel"));
        add(":confirm", text("Confirm"), input_);
    } else if (command_) {
        const auto action = *command_;
        prompt_ = text(action == Action::Create ? "New profile name" : "Full path to a JSON file");
        if (action == Action::Export) header_.message = text("Create a new JSON file. Existing files are never overwritten.");
        if (action == Action::Connect)
            header_.message = text("Use a local or synced JSON file for this session. Edits save automatically; Sync Now checks for changes.");
        add(":continue", text("Continue"));
        items_.back().keywords = workbench.quick_pick_query();
    } else {
        prompt_ = text("Profiles and Settings Sync");
        header_.message = problem_.empty() ? text("Active profile") + ": " + profile_ : text(problem_);
        if (!path_.empty()) {
            add(":sync", text("Sync Now"), path_);
            add(":disconnect", text("Stop Syncing"));
        }
        add(":connect", text("Choose Sync File"),
            text("Use a local or synced JSON file for this session. Edits save automatically; Sync Now checks for changes."));
        add(":export", text("Export Settings"), text("User settings and shortcuts only. Workspace and local-only settings stay here."));
        add(":import", text("Import Settings"), local_only_);
        if (can_restore_) add(":restore", text("Restore Previous Settings"));
        add(":create", text("Create Profile"));
        for (std::size_t i = 0; i < profiles_.size(); ++i) {
            add(":profile/" + std::to_string(i), profiles_[i], text(profiles_[i] == profile_ ? "Active profile" : "Switch Profile"));
            items_.back().category = text("Profile");
        }
    }
}

void PreferencesEditor::profile_result(Workbench& workbench, const Row& item, const ProfileEdit& perform) {
    using Action = PreferenceCommand;
    const auto& id = item.id;
    const auto back = [&] {
        command_.reset();
        confirming_ = false;
        input_.clear();
        query_ = std::string{};
        error_.clear();
    };
    if (id == ":cancel") { back(); return; }
    if (id == ":continue") {
        input_ = workbench.quick_pick_query();
        if (input_.empty()) return;
        error_.clear();
        if (*command_ == Action::Connect || *command_ == Action::Import) {
            confirming_ = true;
            query_ = std::string{};
            return;
        }
    } else if (id != ":confirm") {
        back();
        if (id == ":connect") command_ = Action::Connect;
        else if (id == ":export") command_ = Action::Export;
        else if (id == ":import") command_ = Action::Import;
        else if (id == ":create") command_ = Action::Create;
        else if (id == ":restore") { command_ = Action::Restore; confirming_ = true; }
        else if (id == ":sync") command_ = Action::Sync;
        else if (id == ":disconnect") command_ = Action::Disconnect;
        else if (id.compare(0, 9, ":profile/") == 0) {
            command_ = Action::Switch;
            input_ = item.title;
        }
        if (!command_ || (*command_ != Action::Switch && *command_ != Action::Sync && *command_ != Action::Disconnect))
            return;
    }
    try {
        auto notice = perform(*command_, input_);
        back();
        if (!notice.empty()) error_ = std::move(notice);
        else if (problem_.empty()) error_ = "Settings updated";
    } catch (const std::exception& error) {
        if (confirming_) {
            if (*command_ == Action::Restore) back();
            else { confirming_ = false; query_ = input_; }
        } else if (*command_ != Action::Create && *command_ != Action::Export) back();
        error_ = error.what();
    }
}

std::optional<std::string_view> PreferencesEditor::choice_label(const SettingDefinition& item, std::string_view choice) {
    if (item.id == theme_setting) {
        if (choice == contract::theme_system) return "System";
        // Hosts with a System option choose a mode, not a specific built-in palette.
        if ((choice == contract::theme_dark || choice == contract::theme_light) &&
                std::find(item.choices.begin(), item.choices.end(), contract::theme_system) != item.choices.end())
            return choice == contract::theme_dark ? "Dark" : "Light";
        if (const auto theme = find_builtin_color_theme(choice))
            return builtin_color_themes().at(static_cast<std::size_t>(*theme)).label;
    }
    if (choice == "on") return "On";
    if (choice == "off") return "Off";
    if (choice == "normal") return "Normal";
    if (choice == "shrink") return "Shrink";
    if (choice == "compact") return "Compact";
    if (choice == "default" && item.id == density_setting) return "Default";
    if (choice == "top") return "Top";
    if (choice == "center") return "Center";
    return {};
}

float PreferencesEditor::present(Workbench& workbench, const Rect& bounds, const Settings& values,
        const Settings& keys, const Translate& translate, const Format& format, const ShortcutLabel& label,
        bool close_button) {
    if (!active_) return 0;
    if (!workbench.quick_pick_open() || workbench.quick_pick_session() != session_) {
        active_ = recording_ = managing_ = confirming_ = false;
        session_ = 0;
        return 0;
    }
    // A host that shows its settings elsewhere passes none, and gets only shortcuts and profiles.
    const bool settings_page = !values.definitions().empty();
    if (!settings_page) shortcuts_ = true;
    const auto text = [&](std::string_view title) { return translate ? translate(title) : std::string(title); };
    const auto caption = [&](const SettingDefinition& item, const SettingValue& value) {
        if (format) if (auto custom = format(item.id, value)) return std::move(*custom);
        if (const auto number = std::get_if<double>(&value)) {
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out << std::setprecision(6) << *number * 100 << '%';
            return out.str();
        }
        const auto& choice = std::get<std::string>(value);
        if (!shortcuts_) if (const auto title = choice_label(item, choice)) return text(*title);
        return choice.empty() ? text("Unassigned") : choice;
    };
    const auto& model = shortcuts_ ? keys : values;
    const auto* focused = model.find(selected_);
    if (!selected_.empty() && !focused) browse();
    const auto empty = text(shortcuts_ ? "No matching shortcuts" : "No matching settings");
    prompt_ = text(focused ? std::string_view(focused->title) : shortcuts_ ? "Search shortcuts" : "Search settings");
    const bool user = scope_ == SettingScope::User;
    header_ = {{{":settings", text("Settings"), 0, !shortcuts_}, {":shortcuts", text("Keyboard Shortcuts"), 0, shortcuts_},
        {":user", text("User"), 1, user}, {":workspace", text("Workspace"), 1, !user}}, {}, !focused};
    if (!settings_page) header_.controls.erase(header_.controls.begin());
    if (close_button) header_.controls.push_back({":close", text("Close"), 1});
    items_.clear();
    const auto add = [&](std::string id, std::string title, std::string detail = {}, bool enabled = true,
            std::optional<SettingValue> choice = {}) {
        items_.push_back({std::move(id), std::move(title), {}, {}, {}, std::move(detail), enabled, std::move(choice)});
    };
    const auto describe = [&](const SettingDefinition& item) {
        const auto* overridden = model.override_value(scope_, item.id);
        auto current = caption(item, overridden ? *overridden : model.inherited(scope_, item.id));
        auto effective = shortcuts_ && label ? caption(item, label(item.id)) : caption(item, model.value(item.id));
        std::string detail = current;
        if (!overridden) detail += " · " + text(user ? "Default value" : "Inherited value");
        else detail += " · " + text("Modified");
        if (current != effective) detail += " · " + text("Effective value") + " " + effective;
        return std::pair{std::move(detail), std::move(effective)};
    };
    if (managing_) profile_rows(workbench, translate);
    else if (!focused) {
        if (!profiles_.empty()) {
            add(":profiles", text("Profiles and Settings Sync"), problem_.empty() ? text("Active profile") + ": " + profile_ : text(problem_));
            items_.back().keywords = "create switch export import restore sync json portable profiles backup";
        }
        const auto search = query_ ? std::string_view(*query_) : workbench.quick_pick_query();
        const bool filters = search.find('@') != std::string_view::npos;
        for (const auto& item : model.definitions()) {
            if (item.hidden) continue;
            auto [detail, effective] = describe(item);
            add(item.id, text(item.title), std::move(detail));
            auto& row = items_.back();
            row.category = text(item.category);
            row.keywords = item.id + " " + item.keywords;
            if (filters) {
                row.keywords += " @id:" + item.id + " @category:" + item.category;
                if (model.override_value(scope_, item.id)) row.keywords += " @modified";
                if (item.id.compare(0, 10, "extension.") == 0) row.keywords += " @extension";
            }
            if (shortcuts_ && effective != text("Unassigned")) row.shortcut = std::move(effective);
        }
    } else {
        header_.controls.push_back({":back", text("Back"), 1});
        header_.message = text(focused->title) + " · " + focused->id + " · " + describe(*focused).first;
        const auto* overridden = model.override_value(scope_, focused->id);
        if (recording_) {
            header_.message += " · " + text("Press the new key combination.") + " " +
                (draft_.empty() ? text("Waiting for keys") : draft_);
            add(":apply", text("Apply Shortcut"), {}, !draft_.empty());
            add(":cancel", text("Cancel recording"));
        } else {
            if (shortcuts_) {
                const auto& choice = overridden ? *overridden : model.inherited(scope_, focused->id);
                add(":record", text("Record Shortcut"));
                add(":remove", text("Remove Shortcut"), {}, !std::get<std::string>(choice).empty());
            } else {
                const auto add_choice = [&](SettingValue value) {
                    auto name = caption(*focused, value);
                    add(":value/" + std::to_string(items_.size()), std::move(name), {}, true, std::move(value));
                };
                if (focused->range) {
                    const auto [min, max] = *focused->range;
                    const double increment = focused->id == scale_setting ? contract::scale_step : .25;
                    const auto steps = static_cast<int>(std::clamp(std::ceil((max - min) / increment), 1., 80.));
                    for (int step = 0; step <= steps; ++step) add_choice(min + (max - min) * step / steps);
                } else for (const auto& choice : focused->choices) add_choice(choice);
            }
            add(":reset", text("Reset"), text(user ? "Default value" : "Inherited value"), overridden != nullptr);
        }
    }
    if (!error_.empty()) {
        if (!header_.message.empty()) header_.message += " · ";
        header_.message += text(error_);
    }
    rows_.clear();
    for (const auto& item : items_) rows_.push_back({item.id, item.title, item.category, item.shortcut,
        item.enabled, item.keywords, {}, item.detail, focused || managing_ ? items_.size() - rows_.size() : 0});
    auto query = std::exchange(query_, {});
    workbench.update_quick_pick({prompt_, empty}, header_, query ? std::optional<std::string_view>{*query} : std::nullopt);
    return workbench.place_quick_pick(rows_, bounds);
}

void PreferencesEditor::dispatch(Workbench& workbench, const Edit& edit) {
    dispatch_profiles(workbench, edit, {});
}

void PreferencesEditor::dispatch_profiles(Workbench& workbench, const Edit& edit, const ProfileEdit& perform) {
    if (!active_) return;
    if (!workbench.quick_pick_open() || workbench.quick_pick_session() != session_) {
        active_ = recording_ = managing_ = confirming_ = false;
        session_ = 0;
        return;
    }
    const auto result = workbench.take_quick_pick_result(true, recording_);
    if (!result) return;
    const auto& id = result->id;
    if (recording_ && id.empty()) {
        recording_ = false;
        draft_.clear();
        error_.clear();
        query_ = std::string{};
        return;
    }
    if (id.empty() || id == ":close") { close(workbench); return; }
    if (id == ":settings" || id == ":shortcuts") {
        const bool keys = id == ":shortcuts";
        if (keys != shortcuts_ || managing_) { shortcuts_ = keys; browse_query_.clear(); browse(); }
        return;
    }
    if (id == ":user" || id == ":workspace") {
        const auto scope = id == ":user" ? SettingScope::User : SettingScope::Workspace;
        if (scope != scope_ || managing_) {
            if (selected_.empty() && !managing_) browse_query_ = workbench.quick_pick_query();
            scope_ = scope;
            browse();
        }
        return;
    }
    if (id == ":back") {
        const bool profiles = managing_ && command_.has_value();
        browse();
        if (profiles) { managing_ = true; query_ = std::string{}; }
        return;
    }
    const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& row) { return row.id == id && row.enabled; });
    if (item == items_.end()) return;
    if (managing_) { profile_result(workbench, *item, perform); return; }
    if (id == ":profiles" && perform) {
        browse_query_ = workbench.quick_pick_query();
        managing_ = true;
        query_ = std::string{};
        error_.clear();
        return;
    }
    if (selected_.empty()) {
        browse_query_ = workbench.quick_pick_query();
        selected_ = id;
        query_ = std::string{};
        return;
    }
    if (id == ":record" || id == ":cancel") {
        recording_ = id == ":record";
        draft_.clear();
        error_.clear();
        query_ = std::string{};
        return;
    }
    auto value = item->value;
    if (id == ":apply") value = draft_;
    else if (id == ":remove") value = std::string{};
    error_ = edit(scope_, shortcuts_, selected_, std::move(value));
    if (error_.empty()) browse();
}

}
