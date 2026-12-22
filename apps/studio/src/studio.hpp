#pragma once

#include "studio_host.hpp"
#include "studio_access.hpp"
#include "studio_agent.hpp"
#include "studio_chrome.hpp"
#include "studio_layout.hpp"
#include "studio_window.hpp"

namespace rmlui_visual {

class StudioObjectTable;
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
class StudioWebBridge;
#endif

// The studio's host state. ~Studio() releases the input router, restores the window callbacks it replaced, detaches the
// modules in reverse order, so the timeline removes its provider and types while the view, the registry and the content
// it borrows still exist, removes the content focus listener and removes the content context. The members then go in
// reverse order, so the evaluated view goes before the document it reads, the workbench and its backend go before the
// device, and the job system goes last.
struct Studio final : StudioHost {
    StudioLayout layout_ui;
    StudioChrome chrome;
    StudioAccess access;
    StudioWindow floating;
    StudioAgent assistant;
    std::unique_ptr<StudioObjectTable> objects;
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    std::unique_ptr<StudioWebBridge> web_bridge;
#endif

    // Throws GpuUnavailable without a Vulkan adapter. The font's bytes outlive the studio.
    Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options = {});
    ~Studio() override;
    Studio(const Studio&) = delete;
    Studio& operator=(const Studio&) = delete;
    std::uint16_t web_bridge_port() const;

    // Draws one frame at a logical size and its framebuffer size. It first drains the jobs' ready completions. Returns
    // false, drawing nothing else, for an empty size or when the device has no frame to draw into.
    bool draw_frame(int width, int height, int framebuffer_width, int framebuffer_height);
    // Whether the next frame must be drawn without waiting: a module asked for one, a job completion is ready, a window
    // event or a change since the last frame placed its parts needs one, or RmlUi needs an update now.
    bool frame_needed() const;
    // Seconds to the next requested frame or RmlUi update across the host's contexts. An infinite delay means
    // all contexts are idle. next_step also accounts for toast expiry.
    double idle_timeout() const;
    // Keep drawing a detached editor while the primary window is minimized. Retry a lost surface shortly.
    LoopDecision next_step(bool drawn, bool empty) const;
    // The GlfwInputOptions::key handler. Profile bindings take precedence over the Studio defaults.
    bool shortcut(int key, int action, int mods) override;
    void add_ui_action(std::string id, std::string title, std::function<void()> run,
        std::function<ActionStatus()> status = {}, std::string shortcut = {}, int view_group = -1) override;
    void run_ui_action(std::string_view id) override;
    void open_picker(std::string_view title, std::vector<StudioPickItem> items,
        std::function<void(std::string_view)> accept, std::function<void()> cancel = {},
        QuickPickPresentation presentation = QuickPickPresentation::Picker, std::string_view menu_anchor = {}) override;
    void ask_ui(PromptQuestion question, std::function<void(const OperatorParams&)> accept) override;
    // All Quick Open providers share a session and the same captured command targets.
    void open_palette(std::string_view prefix = ">") override;
    // Start a load or a save of a file and return true, or return false and start nothing while a file job runs, for a
    // path without a file name, or, for save_as(), when the draft of a focused field is refused (its reason shows as
    // the alert). A relative path resolves against the working directory, and save_as() appends project_extension to
    // a path without it. Neither asks anything: the Open and Save As actions call them after their questions.
    // The load's completion replaces the document, sets path, increments generation and prunes the selection, unless
    // the document changed while the file loaded. The save's completion sets path and marks the undo state that the
    // save copied as saved, unless the document was replaced meanwhile. A refused load or a failed one or save shows
    // its reason as the alert and changes nothing.
    bool open(const std::filesystem::path& file);
    bool save_as(const std::filesystem::path& file);
    // The file's name without its extension, or "Untitled", after "• " while the document has unsaved changes.
    std::string document_title() const override;
    std::string shared_title() const override;
    // Attaches a module of the studio and records it as attached, in the studio's order of ticks. Attaching an attached
    // module throws, and a module whose attach() throws is detached again, so none of its contributions remain.
    void attach(Module& module);
    // Detaches a module and forgets it. A module that is not attached is left alone.
    void detach(Module& module);
    // Routes a request to the active popup or to the host control it names, transferring focus to the content.
    bool route_accessibility(const AccessibilityRequest& request);
    // Ephemeral non-undoable overrides forwarded to ViewportModule and StudioWebBridge.
    bool set_stream_override(std::string_view object, std::string_view property, DocumentValue value);
    bool clear_stream_override(std::string_view object, std::string_view property);
    void clear_stream_overrides(std::string_view object);
    void clear_all_stream_overrides();

    bool toolbar_enabled() const override { return layout_ui.toolbar_visible && !layout_ui.zen; }
    bool toolbar_item_visible(std::string_view id) const override { return toolbar_visible(*this, id); }
    bool in_zen_mode() const override { return layout_ui.zen; }
    void exit_zen() override { exit_studio_zen(*this, layout_ui); }
    bool reader_open() const override { return access.open(); }
    void notify_accessibility(std::string_view message, bool error) override { access.notify(*this, message, error); }
    void notify_message(std::string message, bool error = false, std::string action = {}) override {
        notify(*this, chrome, std::move(message), error, std::move(action));
    }
    std::vector<StudioNotificationSummary> notification_history() const override;
    void dock_floating_editor(std::string_view view) override { floating.dock_containing(view); }
    void enable_assistant() override { assistant.enable(); }
    StudioObjectTable* find_object_table(std::string_view id) override;
    StudioObjectTable& ensure_object_table() override;
};

inline void add_chrome_actions(Studio& studio) { add_chrome_actions(studio, studio.chrome); }
inline StatusBarSnapshot chrome_status_bar(const Studio& studio, std::string_view file_job) {
    return chrome_status_bar(studio, studio.chrome, file_job);
}
inline void notify(Studio& studio, std::string message, bool error = false, std::string action = {}) {
    notify(studio, studio.chrome, std::move(message), error, std::move(action));
}
inline void place_notifications(Studio& studio, float bottom) {
    place_notifications(studio, studio.chrome, bottom);
}

inline void register_side_bar_toggle(Studio& studio, ViewArea area) {
    register_side_bar_toggle(studio, studio.layout_ui, area);
}
inline void register_studio_layout(Studio& studio) { register_studio_layout(studio, studio.layout_ui); }
inline WorkbenchLayout present_studio_layout(Studio& studio, float status_height) {
    return present_studio_layout(studio, studio.layout_ui, status_height);
}
inline void exit_studio_zen(Studio& studio) { exit_studio_zen(studio, studio.layout_ui); }
inline void restore_layout_focus(Studio& studio) { restore_layout_focus(studio, studio.layout_ui); }
inline bool layout_shortcut(Studio& studio, int key, int action, int mods) {
    return layout_shortcut(studio, studio.layout_ui, key, action, mods);
}

// Runs the studio's --check scenario in the window, drawing offscreen. Returns 0 when it passes, 1 when it fails and
// 77 without a Vulkan adapter.
int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font);

}
