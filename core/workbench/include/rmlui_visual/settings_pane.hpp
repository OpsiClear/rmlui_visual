#pragma once

#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/workbench.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

// The Settings panel: every setting of a store in one searchable list, over the dimmed window. A change applies and
// saves at once. While the panel is open, Workbench::modal_open() is true and nothing else gets input. GlfwInput sends
// the window's input here. A host that routes input itself calls input() first.
class SettingsPane {
public:
    struct Options {
        // The name of the theme behind an unset color theme. Empty names the built-in one that Frame::light picks.
        std::string default_theme;
        // Offers values for the workspace beside the user's, even while the workspace has none.
        bool workspace_values = false;
        // Runs a change that the user made. `interaction` is "settings.change" or "settings.reset", for a story
        // recorder. Omitted runs the change directly.
        std::function<void(std::string_view interaction, const std::function<void()>& change)> perform;
    };

    // The store must outlive the pane.
    SettingsPane(Workbench& workbench, SettingsStore& store);
    SettingsPane(Workbench& workbench, SettingsStore& store, Options options);
    ~SettingsPane();
    SettingsPane(const SettingsPane&) = delete;
    SettingsPane& operator=(const SettingsPane&) = delete;

    void open();
    // Returns the focus to where it was. An unfinished valid edit is kept, and an invalid one is dropped.
    void close();
    bool is_open() const;
    // Call each frame after Workbench::update(). It follows the store, the language and the window while open.
    void present(const Frame& frame);

    // True for every event while the panel is open, also for the one that closes it: the host sends it to nothing else.
    // False under a Quick Pick or a host dialog, which come first.
    bool input(const QuickPickInput& input);
    std::optional<Rect> caret() const;
    // Workbench describes the open panel and passes requests to it, so only a host with its own tree calls these. A
    // setting's control has the ID "settings/<session>/<setting ID>" and the setting's title as its name.
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale = 1) const;
    bool accessibility_request(const AccessibilityRequest& request);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
