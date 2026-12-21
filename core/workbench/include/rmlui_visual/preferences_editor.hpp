#pragma once

#include <rmlui_visual/portable_preferences.hpp>
#include <rmlui_visual/workbench.hpp>

#include <utility>

namespace rmlui_visual {

// The host owns persistence and physical key input. Both pages use the same
// search and layer selection, and retain the search when a row is edited.
class PreferencesEditor {
public:
    using Edit = std::function<std::string(SettingScope, bool shortcuts, std::string_view, std::optional<SettingValue>)>;
    using Translate = std::function<std::string(std::string_view)>;
    using Format = std::function<std::optional<std::string>(std::string_view, const SettingValue&)>;
    using ShortcutLabel = std::function<std::string(std::string_view)>;
    using ProfileEdit = std::function<std::string(PreferenceCommand, std::string_view)>;

    // Share the settings editor's display labels with standalone pickers. Otherwise show the choice verbatim.
    static std::optional<std::string_view> choice_label(const SettingDefinition&, std::string_view choice);

    void open(Workbench&, bool shortcuts = false, std::string notice = {});
    void close(Workbench&);
    bool active() const { return active_; }
    bool recording() const { return recording_; }
    void record(std::string shortcut);
    void notice(std::string message) { error_ = std::move(message); }
    float present(Workbench&, const Rect&, const Settings& values, const Settings& keys,
        const Translate& = {}, const Format& = {}, const ShortcutLabel& = {}, bool close_button = true);
    void dispatch(Workbench&, const Edit&);
    // Opt in after open(), and refresh after a successful profile operation.
    void configure_profiles(const PortablePreferences&, const PreferenceFiles&, std::string local_only = {},
        bool show = false);
    void dispatch_profiles(Workbench&, const Edit&, const ProfileEdit&);

    const QuickPickHeader& header() const { return header_; }
    const std::vector<CommandContribution>& rows() const { return rows_; }
    const std::string& prompt() const { return prompt_; }

private:
    struct Row {
        std::string id, title, category, shortcut, keywords, detail;
        bool enabled;
        std::optional<SettingValue> value;
    };
    SettingScope scope_ = SettingScope::User;
    bool active_ = false, shortcuts_ = false, recording_ = false;
    std::uint64_t session_ = 0;
    std::string selected_, browse_query_, draft_, prompt_, error_;
    std::optional<std::string> query_;
    QuickPickHeader header_;
    std::vector<Row> items_;
    std::vector<CommandContribution> rows_;
    std::vector<std::string> profiles_;
    std::string profile_, path_, problem_, local_only_, input_;
    bool managing_ = false, can_restore_ = false, confirming_ = false;
    std::optional<PreferenceCommand> command_;

    void profile_rows(Workbench&, const Translate&);
    void profile_result(Workbench&, const Row&, const ProfileEdit&);

    void browse();
};

}
