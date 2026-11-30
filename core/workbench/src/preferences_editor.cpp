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
    browse_query_.clear();
    browse();
    error_ = std::move(notice);
    workbench.open_quick_pick({"Settings", "No matching settings"});
}

void PreferencesEditor::close(Workbench& workbench) {
    if (active_) workbench.close_quick_pick();
    active_ = false;
    recording_ = false;
}

void PreferencesEditor::browse() {
    selected_.clear();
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

float PreferencesEditor::present(Workbench& workbench, const Rect& bounds, const Settings& values,
        const Settings& keys, const Translate& translate, const Format& format, const ShortcutLabel& label,
        bool close_button) {
    if (!active_ || !workbench.quick_pick_open()) return 0;
    const auto text = [&](std::string_view title) { return translate ? translate(title) : std::string(title); };
    const auto caption = [&](std::string_view id, const SettingValue& value) {
        if (format) if (auto custom = format(id, value)) return std::move(*custom);
        if (const auto number = std::get_if<double>(&value)) {
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out << std::setprecision(6) << *number * 100 << '%';
            return out.str();
        }
        const auto& choice = std::get<std::string>(value);
        if (id == theme_setting) return text(choice == "dark" ? "Dark" : choice == "light" ? "Light" : "System");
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
    if (close_button) header_.controls.push_back({":close", text("Close"), 1});
    items_.clear();
    const auto add = [&](std::string id, std::string title, std::string detail = {}, bool enabled = true,
            std::optional<SettingValue> choice = {}) {
        items_.push_back({std::move(id), std::move(title), {}, {}, {}, std::move(detail), enabled, std::move(choice)});
    };
    const auto describe = [&](const SettingDefinition& item) {
        const auto* overridden = model.override_value(scope_, item.id);
        auto current = caption(item.id, overridden ? *overridden : model.inherited(scope_, item.id));
        auto effective = shortcuts_ && label ? caption(item.id, label(item.id)) : caption(item.id, model.value(item.id));
        std::string detail = current;
        if (!overridden) detail += " · " + text(user ? "Default value" : "Inherited value");
        if (current != effective) detail += " · " + text("Effective value") + " " + effective;
        return std::pair{std::move(detail), std::move(effective)};
    };
    if (!focused) {
        for (const auto& item : model.definitions()) {
            auto [detail, effective] = describe(item);
            add(item.id, text(item.title), std::move(detail));
            auto& row = items_.back();
            row.category = text(item.category);
            row.keywords = item.id + " " + item.keywords;
            if (shortcuts_ && effective != text("Unassigned")) row.shortcut = std::move(effective);
        }
    } else {
        header_.controls.push_back({":back", text("Back"), 1});
        header_.message = text(focused->title) + " · " + describe(*focused).first;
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
                    auto name = caption(focused->id, value);
                    add(":value/" + std::to_string(items_.size()), std::move(name), {}, true, std::move(value));
                };
                if (focused->range) {
                    const auto [min, max] = *focused->range;
                    const auto steps = static_cast<int>(std::clamp(std::ceil((max - min) * 4), 1., 80.));
                    for (int step = 0; step <= steps; ++step) add_choice(min + (max - min) * step / steps);
                } else for (const auto& choice : focused->choices) add_choice(choice);
            }
            add(":reset", text("Reset"), text(user ? "Default value" : "Inherited value"), overridden != nullptr);
        }
    }
    if (!error_.empty()) {
        if (!header_.message.empty()) header_.message += " · ";
        header_.message += error_;
    }
    rows_.clear();
    for (const auto& item : items_) rows_.push_back({item.id, item.title, item.category, item.shortcut,
        item.enabled, item.keywords, {}, item.detail, focused ? items_.size() - rows_.size() : 0});
    auto query = std::exchange(query_, {});
    workbench.update_quick_pick({prompt_, empty}, header_, query ? std::optional<std::string_view>{*query} : std::nullopt);
    return workbench.place_quick_pick(rows_, bounds);
}

void PreferencesEditor::dispatch(Workbench& workbench, const Edit& edit) {
    if (!active_) return;
    const auto result = workbench.take_quick_pick_result(true);
    if (!result) return;
    const auto& id = result->id;
    if (id.empty() || id == ":close") { close(workbench); return; }
    if (id == ":settings" || id == ":shortcuts") {
        const bool keys = id == ":shortcuts";
        if (keys != shortcuts_) { shortcuts_ = keys; browse_query_.clear(); browse(); }
        return;
    }
    if (id == ":user" || id == ":workspace") {
        const auto scope = id == ":user" ? SettingScope::User : SettingScope::Workspace;
        if (scope != scope_) {
            if (selected_.empty()) browse_query_ = workbench.quick_pick_query();
            scope_ = scope;
            browse();
        }
        return;
    }
    if (id == ":back") { browse(); return; }
    const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& row) { return row.id == id && row.enabled; });
    if (item == items_.end()) return;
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
