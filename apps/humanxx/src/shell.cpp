#include "shell.hpp"
#include "studio.hpp"

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/framework_settings.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/workbench_manifest.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hx {

using namespace rmlui_visual;

namespace {

constexpr auto subject_pane = "hx-subject", details_pane = "hx-details";
constexpr auto live_pane = "hx-live", reference_pane = "hx-reference";
// The window width in dp that the manifest's side bar fractions are for.
constexpr float default_width = 1440;

constexpr char manifest_json[] = R"json({
  "ui": {
    "schemaVersion": 1,
    "title": "HumanXX",
    "workbench": {
      "statusBarHeightDp": 25,
      "titleBar": {
        "appIcon": "$(view_in_ar)",
        "menus": [
          { "id": "image", "title": "Image", "surface": "menubar.image" },
          { "id": "view", "title": "View", "surface": "menubar.view" }
        ]
      }
    },
    "contributions": {
      "containers": [
        { "id": "hx-subject", "title": "Subject", "defaultArea": "PrimarySideBar", "activityIcon": "biotech",
          "views": ["hx-subject"] },
        { "id": "hx-details", "title": "Details", "defaultArea": "SecondarySideBar", "activityIcon": "tune",
          "views": ["hx-details"] }
      ],
      "views": [
        { "id": "hx-subject", "title": "Subject", "defaultArea": "PrimarySideBar" },
        { "id": "hx-details", "title": "Details", "defaultArea": "SecondarySideBar" },
        { "id": "hx-live", "title": "Live", "defaultArea": "Editor", "fixedContainer": true },
        { "id": "hx-reference", "title": "Reference", "defaultArea": "Editor", "openByDefault": false }
      ],
      "actions": [
        { "id": "explore", "title": "Explore", "category": "Mode", "toolbar": { "role": "choice", "group": "mode" },
          "placements": [{ "surface": "menubar.image", "group": 0, "order": 0 }, { "surface": "palette" }] },
        { "id": "scan", "title": "Scan", "category": "Mode", "toolbar": { "role": "choice", "group": "mode" },
          "placements": [{ "surface": "menubar.image", "group": 0, "order": 1 }, { "surface": "palette" }] },
        { "id": "compare", "title": "Compare", "category": "Mode", "toolbar": { "role": "choice", "group": "mode" },
          "placements": [{ "surface": "menubar.image", "group": 0, "order": 2 }, { "surface": "palette" }] },
        { "id": "inspect", "title": "Inspect", "category": "Mode", "toolbar": { "role": "choice", "group": "mode" },
          "placements": [{ "surface": "menubar.image", "group": 0, "order": 3 }, { "surface": "palette" }] },
        { "id": "zoomIn", "title": "Zoom In", "category": "Image",
          "placements": [{ "surface": "menubar.image", "group": 1, "order": 0 }, { "surface": "palette" }] },
        { "id": "zoomOut", "title": "Zoom Out", "category": "Image",
          "placements": [{ "surface": "menubar.image", "group": 1, "order": 1 }, { "surface": "palette" }] },
        { "id": "fit", "title": "Fit View", "category": "Image",
          "placements": [{ "surface": "menubar.image", "group": 1, "order": 2 }, { "surface": "palette" }] },
        { "id": "clear", "title": "Clear Point", "category": "Image",
          "placements": [{ "surface": "menubar.image", "group": 2, "order": 0 }, { "surface": "palette" }] },
        { "id": "refresh", "title": "Refresh", "category": "Image", "shortcut": "F5",
          "placements": [{ "surface": "menubar.image", "group": 3, "order": 0 }, { "surface": "palette" }] },
        { "id": "workbench.action.showCommands", "title": "Command Palette", "shortcut": "Ctrl+Shift+P",
          "placements": [{ "surface": "menubar.view", "group": 0 }] },
        { "id": "workbench.action.resetLayout", "title": "Reset Layout", "category": "View",
          "placements": [{ "surface": "menubar.view", "group": 6 }, { "surface": "palette" }] },
        { "id": "settings", "title": "Settings", "category": "View", "shortcut": "Ctrl+,",
          "placements": [{ "surface": "menubar.view", "group": 7 }, { "surface": "palette" }] }
      ]
    }
  },
  "layout": {
    "primaryFraction": 0.167,
    "secondaryFraction": 0.19,
    "layoutControls": ["workbench.action.toggleSidebarVisibility", "workbench.action.toggleAuxiliaryBar"],
    "quickOpenAction": "workbench.action.showCommands",
    "settingsAction": "settings",
    "toolHelp": {
      "hx-subject": "Reference case, region and contrast",
      "explore": "Find a structure in 3D",
      "scan": "Acquire a slice",
      "compare": "Two contrasts, one position",
      "inspect": "Read a point in detail"
    }
  }
})json";

WorkbenchManifest load_manifest() {
    auto loaded = load_workbench_manifest_json(manifest_json);
    if (!loaded) throw std::logic_error(loaded.error);
    return std::move(*loaded.manifest);
}

// The host handles these keys itself, because they follow the keyboard layout and the focused control. The menus and
// tooltips only show them.
struct Mode {
    Intent intent;
    const char *id, *glyph, *key;
};

constexpr Mode modes[] = {
    {Intent::Explore, "explore", "$(3d_rotation)", "1"},
    {Intent::Scan, "scan", "$(layers)", "2"},
    {Intent::Compare, "compare", "$(splitscreen)", "3"},
    {Intent::Inspect, "inspect", "$(search)", "4"},
};

struct Command {
    const char *id, *action;
    double amount;
    const char* key;
    bool (*enabled)(const Display&);
};

bool has_image(const Display& d) { return d.connected && d.live; }

constexpr Command commands[] = {
    {"zoomIn", "wheel", 1, "+", has_image},
    {"zoomOut", "wheel", -1, "-", has_image},
    {"fit", "fit", 0, "R", has_image},
    {"clear", "clear", 0, "Esc", [](const Display& d) { return !d.probe.empty(); }},
    {"refresh", "refresh", 0, "F5", [](const Display&) { return true; }},
};

// Why the mode cannot change now, or nothing.
const char* mode_refusal(const Display& d) {
    if (!d.connected) return "Connect to HumanXX Studio first.";
    if (!d.confirmation.empty()) return "Answer the question in Subject first.";
    return "";
}

StatusBarSnapshot status_bar(const Display& d) {
    StatusBarSnapshot bar{"humanxx", "Status Bar", {}};
    bar.items.reserve(4);
    const auto add = [&](const char* id, std::string label, bool alert) {
        auto& item = bar.items.emplace_back();
        item.id = id;
        item.label = std::move(label);
        item.action = false;
        item.alert = alert;
    };
    const bool failed = !d.error.empty();
    add("connection", d.connected ? "$(link) Connected" : d.busy ? "Connecting" : "$(warning) Offline",
        !d.connected && !d.busy);
    auto& refresh = bar.items.emplace_back();
    refresh.id = refresh.target = "refresh";
    refresh.label = !d.connected ? "$(refresh) Reconnect" : failed ? "$(refresh) Retry" : "$(refresh) Refresh";
    refresh.description = "Read the subject and acquire the image again (F5)";
    // Without an image, the live pane explains the error.
    const bool explained = failed && !d.live;
    add("status", failed && !explained ? d.error : d.status, failed && !explained);
    if (!d.guidance.empty()) add("guidance", "$(info) " + d.guidance, false);
    return bar;
}

}

struct Shell::Impl {
    Session& session;
    const WorkbenchManifest manifest = load_manifest();
    WorkbenchRegistration registration{manifest};
    ViewLayout layout{{}};
    ContextKeyService keys;
    ActionRegistry actions;
    WorkbenchController controller{layout, actions, keys};
    std::string default_layout;
    float width = default_width;
    SettingsStore store;
    std::optional<SettingsPane> settings;
    RmlPanes panes;
    std::vector<ControlState> states;
    // Actions and layout callbacks run only inside present() and key(), which set these.
    Workbench* workbench = nullptr;
    float framebuffer_scale = 1;
    // The state of the display that the layout already shows.
    Intent intent = Intent::Scan;
    bool asking = false;

    Impl(Session& source, std::filesystem::path settings_file) : session(source), store(std::move(settings_file)) {
        auto definitions = framework_settings();
        // HumanXX's own text is English only, so another display language would translate just half of the window.
        definitions.erase(std::remove_if(definitions.begin(), definitions.end(),
            [](const auto& setting) { return setting.id == language_setting; }), definitions.end());
        store.define(std::move(definitions));
        add_actions();
        registration.register_workbench(controller, actions);
        registration.register_views(controller, [this](ViewPaneDescriptor& view) { return attach(view); });
        default_layout = layout.serialize();
    }

    void add_actions() {
        for (const auto& mode : modes)
            actions.add(manifest.action(mode.id), [this, mode] { session.command(mode.id); }, [this, mode] {
                const auto& d = session.display();
                const std::string reason = mode_refusal(d);
                return ActionStatus{true, reason.empty(), d.intent == mode.intent, reason};
            }, [mode] { return std::string(mode.key); });
        for (const auto& command : commands)
            actions.add(manifest.action(command.id),
                [this, command] { session.command(command.action, command.amount); },
                [this, command] { return ActionStatus{true, command.enabled(session.display())}; },
                [command] { return std::string(command.key); });
        actions.add(manifest.action("workbench.action.showCommands"),
            [this] { registration.open_palette(*workbench, actions); });
        actions.add(manifest.action("workbench.action.resetLayout"), [this] { reset_layout(); });
        actions.add(manifest.action("settings"), [this] {
            if (!settings) settings.emplace(*workbench, store, SettingsPane::Options{});
            settings->open();
        });
    }

    bool attach(ViewPaneDescriptor& view) {
        view.on_layout = [this, id = view.id](const Rect& bounds) {
            panes.place(id, bounds, framebuffer_scale);
            panes.set_visible(id, true);
        };
        view.on_visibility_changed = [this, id = view.id](bool visible) {
            if (!visible) panes.set_visible(id, false);
        };
        view.on_focus = [this, id = view.id] {
            auto* pane = panes.element(id);
            if (!pane) return false;
            pane->GetOwnerDocument()->UpdateDocument();  // The pane may have become visible in this frame.
            return pane->Focus(workbench->focus_origin() == FocusOrigin::Keyboard);
        };
        // Leaving Compare closes the reference too, and has then already chosen the next mode.
        if (view.id == reference_pane) view.on_close = [this] {
            if (session.display().intent == Intent::Compare) session.command("scan");
        };
        return true;
    }

    void show_reference() {
        controller.open_editor_beside(reference_pane, live_pane, SplitDirection::Left);
        controller.open_editor(live_pane);  // The live image stays the active one.
    }

    void reveal(std::string_view view) {
        layout.reveal(view);
        controller.layout_state().prefer_sidebar(layout.area(view));  // A narrow window has room for only one.
    }

    void reset_layout() {
        layout.restore(default_layout);
        width = default_width;
        controller.layout_state().set_sidebar_preference(SideBarPreference::Automatic);
        controller.set_editor_maximized(false);
        controller.reset_editor_sizes();
        if (intent == Intent::Compare) show_reference();
    }

    // Keys and the panes change the mode too, so the layout follows the display and not the native commands.
    void follow(const Display& d) {
        if (d.intent != intent) {
            if (d.intent == Intent::Compare) show_reference();
            else if (intent == Intent::Compare) controller.close_editor(reference_pane);
            if (d.intent == Intent::Inspect) reveal(details_pane);
            intent = d.intent;
        }
        const bool question = !d.confirmation.empty();
        if (question && !asking) reveal(subject_pane);
        asking = question;
    }

    // The layout saves the side bars as shares of the window. A resize keeps their widths, so that the images take or
    // give the difference and the controls stay usable in a small window.
    void keep_side_bar_widths(float next) {
        if (next == width) return;
        for (const auto area : {ViewArea::PrimarySideBar, ViewArea::SecondarySideBar})
            layout.extent(area).fraction *= width / next;
        width = next;
    }

    void mount(Rml::Context& content) {
        auto* document = content.GetDocument(0);
        for (const auto* id : {subject_pane, details_pane, live_pane, reference_pane}) {
            if (panes.element(id)) continue;
            auto* pane = document ? document->GetElementById(id) : nullptr;
            if (!pane) throw std::logic_error(std::string("The content has no pane ") + id);
            panes.mount(id, *pane);
            panes.set_visible(id, false);  // Until the layout places it
        }
    }

    // In the order of the controls that configure() registers.
    const std::vector<ControlState>& control_states() {
        states = registration.sync(controller, actions);
        // The side bar toggles are in the title bar, which ignores this.
        for (std::size_t i = 0; i < registration.title_bar.layout_controls.size(); ++i) states[i].visible = false;
        const auto& d = session.display();
        const std::string_view reason = mode_refusal(d);
        for (const auto& mode : modes) {
            auto& state = states.emplace_back();
            state.label = state.active_label = manifest.action(mode.id).title;
            state.enabled = reason.empty();
            state.selected = d.intent == mode.intent;
            state.help = reason;
        }
        return states;
    }

    void present(Workbench& host, const Frame& window, Rml::Context& content) {
        workbench = &host;
        mount(content);
        // Input acts on the parts that the last frame placed, and this frame then shows the result.
        controller.dispatch(host);
        for (const auto& item : host.take_status_actions()) actions.invoke(item.target, {}, ActionTrigger::Click);

        auto frame = window;
        apply_framework_settings(store.settings(), {nullptr, window.scale, window.appearance.reduced_motion},
            host, frame);
        framebuffer_scale = frame.framebuffer_scale;
        const float ratio = frame.scale * frame.framebuffer_scale;
        if (content.GetDensityIndependentPixelRatio() != ratio) {
            content.SetDensityIndependentPixelRatio(ratio);
            refresh_design_metrics(*content.GetDocument(0));
        }
        set_reduced_motion(content, frame.appearance.reduced_motion);

        host.update(frame, control_states());
        if (settings) settings->present(frame);
        const auto insets = registration.insets(host, frame);
        registration.dispatch_title(host, actions);
        const auto picker = host.quick_pick_session();
        registration.present_popups(host, actions, frame, insets.command_height);
        // A menu item can open the palette, which needs its own placement before it is drawn.
        if (host.quick_pick_session() != picker)
            registration.present_popups(host, actions, frame, insets.command_height);

        follow(session.display());
        keep_side_bar_widths(static_cast<float>(frame.width) / frame.scale);
        const auto geometry = controller.present(host, frame, insets);
        const auto& editor = geometry.editor;
        const float toolbar = host.place_toolbar(editor.x, editor.y, editor.width, {}, "More Actions");
        controller.place_editors(host,
            {editor.x, editor.y + toolbar, editor.width, std::max(0.f, editor.height - toolbar)});
        host.place_status_bar(geometry.status_bar, status_bar(session.display()));
    }

    bool key(Workbench& host, int key, int action, int mods) {
        if (action != GLFW_PRESS) return false;
        workbench = &host;
        return registration.dispatch_shortcut(actions, key, mods,
            [this] { registration.open_palette(*workbench, actions); });
    }
};

Shell::Shell(Session& session, std::filesystem::path settings_file)
    : impl_(std::make_unique<Impl>(session, std::move(settings_file))) {}

Shell::~Shell() = default;

void Shell::configure(Options& options) {
    const auto& manifest = impl_->manifest;
    impl_->registration.configure(options);
    for (const auto& mode : modes) {
        options.controls.push_back(
            {mode.id, Section::Toolbar, 0, mode.glyph, 1, 0, manifest.action(mode.id).toolbar});
        options.tool_help[mode.id].shortcut = mode.key;
    }
}

WorkbenchController& Shell::controller() { return impl_->controller; }

void Shell::present(Workbench& workbench, const Frame& window, Rml::Context& content) {
    impl_->present(workbench, window, content);
}

bool Shell::key(Workbench& workbench, int key, int action, int mods) {
    return impl_->key(workbench, key, action, mods);
}

}
