#include <rmlui_visual/contrast.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/version.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_check.hpp>
#include <rmlui_visual/workbench_manifest.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include <RmlUi/Core.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace rmlui_visual;

constexpr auto editor_id = "starter.editor";
constexpr auto inspector_id = "starter.inspector";
constexpr auto items_id = "starter.items";
constexpr auto log_id = "starter.log";
constexpr auto summary_setting = "starter.showSummary";
constexpr auto font_family = "IBM Plex Sans";

constexpr char host_rcss[] = R"rcss(
body {
    position: absolute;
    left: 0;
    top: 0;
    width: 100%;
    height: 100%;
    margin: 0;
    font-size: var(--font-body);
    line-height: var(--line-body);
    color: var(--vscode-foreground);
    background-color: var(--vscode-editor-background);
}
div { display: block; }
button > * { pointer-events: none; }
.starter-pane {
    box-sizing: border-box;
    padding: var(--space-4);
    overflow: hidden auto;
    color: var(--vscode-editor-foreground);
    background-color: var(--vscode-editor-background);
}
.starter-pane.side {
    color: var(--vscode-sideBar-foreground);
    background-color: var(--vscode-sideBar-background);
}
.starter-pane:focus-visible {
    border-width: var(--border-indicator);
    border-color: var(--vscode-focusBorder);
}
.starter-heading {
    margin-bottom: var(--space-2);
    font-size: var(--font-caption);
    font-weight: bold;
    line-height: var(--line-tight);
    color: var(--vscode-sideBarSectionHeader-foreground);
}
.starter-title {
    margin-bottom: var(--space-2);
    font-weight: bold;
    word-break: break-word;
}
.starter-summary {
    margin-bottom: var(--space-3);
    padding: var(--space-2) var(--space-3);
    border-width: var(--border-width);
    border-color: var(--vscode-panel-border);
    border-radius: var(--radius);
    background-color: var(--vscode-editorWidget-background);
    color: var(--vscode-descriptionForeground);
}
.starter-summary.hidden { display: none; }
.starter-muted {
    margin-top: var(--space-2);
    font-size: var(--font-small);
    line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground);
    word-break: break-word;
}
.starter-actions { margin-top: var(--space-3); }
)rcss";

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string escape_rml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        if (ch == '&') out += "&amp;";
        else if (ch == '<') out += "&lt;";
        else if (ch == '>') out += "&gt;";
        else if (ch == '"') out += "&quot;";
        else out.push_back(ch);
    }
    return out;
}

std::vector<unsigned char> read_bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};
    require(!bytes.empty(), "Cannot read file: " + path.u8string());
    return bytes;
}

struct Surface {
    int width = 0, height = 0;
    int pixel_width = 0, pixel_height = 0;
    float content_scale = 1.f;

    bool empty() const { return width <= 0 || height <= 0 || pixel_width <= 0 || pixel_height <= 0; }
    float framebuffer_scale() const { return static_cast<float>(pixel_width) / static_cast<float>(width); }
};

Surface measure(GLFWwindow* window) {
    Surface surface;
    glfwGetWindowSize(window, &surface.width, &surface.height);
    glfwGetFramebufferSize(window, &surface.pixel_width, &surface.pixel_height);
    float x = 1.f, y = 1.f;
    glfwGetWindowContentScale(window, &x, &y);
    if (std::isfinite(x) && x > 0.f) surface.content_scale = x;
    return surface;
}

struct GlfwGuard {
    GlfwGuard() { require(glfwInit() == GLFW_TRUE, "Cannot initialize GLFW"); }
    ~GlfwGuard() { glfwTerminate(); }
    GlfwGuard(const GlfwGuard&) = delete;
    GlfwGuard& operator=(const GlfwGuard&) = delete;
};

using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;

Window open_window() {
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
#ifdef __APPLE__
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    Window window(glfwCreateWindow(1100, 720, "Native Starter", nullptr, nullptr), glfwDestroyWindow);
    require(window != nullptr, "Cannot create OpenGL 3.3 window");
    glfwMakeContextCurrent(window.get());
    return window;
}

struct ContentContext {
    Rml::Context* ptr = Rml::CreateContext("starter", {1, 1});
    ContentContext() { require(ptr != nullptr, "Cannot create host RmlUi context"); }
    ~ContentContext() { Rml::RemoveContext("starter"); }
    ContentContext(const ContentContext&) = delete;
    ContentContext& operator=(const ContentContext&) = delete;
    Rml::Context* operator->() const { return ptr; }
    Rml::Context& operator*() const { return *ptr; }
};

struct StarterState {
    std::vector<std::string> items{"Sample A", "Sample B"};
    std::vector<std::string> logs{"Starter initialized."};
    std::string selected = "item-1";
    bool show_summary = true;

    void add_item() {
        const std::string id = "item-" + std::to_string(items.size() + 1);
        const std::string title = "Sample " + std::to_string(items.size() + 1);
        items.push_back(title);
        selected = id;
        logs.push_back("Added " + title + ".");
    }

    void clear_selection() {
        if (selected.empty()) return;
        selected.clear();
        logs.push_back("Selection cleared.");
    }

    std::string selected_title() const {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if ("item-" + std::to_string(i + 1) == selected) return items[i];
        }
        return {};
    }
};

struct StarterHost final : Rml::EventListener {
    // Members destroyed in reverse: font bytes, log, manifest, store, controller, and registration outlive Workbench;
    // ContentContext, Document, RmlPanes, and GlfwInput are destroyed before Workbench.
    GLFWwindow* window;
    std::vector<unsigned char> font_regular;
    std::vector<unsigned char> font_bold;
    std::vector<std::string> log_messages;
    WorkbenchManifest manifest;
    SettingsStore store;
    ViewLayout layout{{}};
    ContextKeyService context_keys;
    ActionRegistry actions;
    WorkbenchController controller{layout, actions, context_keys};
    WorkbenchRegistration registration{manifest};
    std::string default_layout;
    StarterState state;
    bool ui_ready = false;
    Workbench workbench;
    ContentContext content;
    Rml::ElementDocument* document = nullptr;
    RmlPanes panes;
    GlfwInput input;
    std::string applied_theme;
    float framebuffer_scale = 1.f;
    std::size_t check_log_index = 0;

    static WorkbenchManifest load_manifest(const std::filesystem::path& path) {
        auto loaded = load_workbench_manifest_file(path);
        require(static_cast<bool>(loaded), loaded.error);
        return std::move(*loaded.manifest);
    }

    Options make_options() {
        // Call use_settings() before configure() so settings-backed controls and shortcuts are initialized.
        // Use setting_bool() so manifest booleans never require string comparisons.
        registration.use_settings(store, [this](std::string_view id, const SettingValue& value) {
            if (id == summary_setting) {
                state.show_summary = setting_bool(value).value_or(false);
                if (ui_ready) sync_document();
            }
        });
        Options options;
        options.fonts = {
            {font_regular.data(), font_regular.size(), font_family},
            {font_bold.data(), font_bold.size(), font_family, false, true},
        };
        options.log = [this](std::string_view message) { log_messages.emplace_back(message); };
        registration.configure(options);
        return options;
    }

    StarterHost(GLFWwindow* win, const std::filesystem::path& manifest_path,
        const std::filesystem::path& font_dir, const std::filesystem::path& settings_path)
        : window(win),
          font_regular(read_bytes(font_dir / "IBMPlexSans-Regular.ttf")),
          font_bold(read_bytes(font_dir / "IBMPlexSans-Semibold.ttf")),
          manifest(load_manifest(manifest_path)),
          store(settings_path),
          workbench(win, make_options()),
          input(win, workbench, *content, make_input_options()) {
        register_actions();
        registration.register_workbench(controller, actions);
        registration.register_views(controller, [this](ViewPaneDescriptor& view) { return attach_view(view); });
        default_layout = layout.serialize();
        load_document();
        ui_ready = true;
        sync_document();
    }

    ~StarterHost() override {
        if (document) {
            document->RemoveEventListener(Rml::EventId::Click, this);
            document->Close();
        }
    }

    GlfwInputOptions make_input_options() {
        GlfwInputOptions options;
        options.controller = &controller;
        options.key = [this](int key, int action, int mods) {
            return action == GLFW_PRESS && registration.dispatch_shortcut(actions, key, mods,
                [this] { registration.open_palette(workbench, actions); });
        };
        return options;
    }

    void register_actions() {
        actions.add(manifest.action("starter.addItem"), [this] {
            state.add_item();
            sync_document();
        });
        actions.add(manifest.action("starter.clearSelection"), [this] {
            state.clear_selection();
            sync_document();
        }, [this] { return ActionStatus{true, !state.selected.empty()}; });
        actions.add(manifest.action("starter.resetLayout"), [this] {
            layout.restore(default_layout);
            controller.layout_state().set_sidebar_preference(SideBarPreference::Automatic);
            controller.set_editor_maximized(false);
            controller.reset_editor_sizes();
        });
    }

    bool attach_view(ViewPaneDescriptor& view) {
        if (view.id == items_id) {
            view.collection = [this] { return items_snapshot(); };
            view.on_interaction = [this](const CollectionInteraction& interaction) {
                if (interaction.action == CollectionAction::Select ||
                    interaction.action == CollectionAction::Activate) {
                    state.selected = interaction.row;
                    sync_document();
                }
            };
            return true;
        }
        if (view.id == log_id) {
            view.collection = [this] { return log_snapshot(); };
            return true;
        }
        panes.bind(view, workbench, framebuffer_scale);
        return true;
    }

    std::shared_ptr<const CollectionSnapshot> items_snapshot() const {
        auto snapshot = std::make_shared<CollectionSnapshot>();
        snapshot->id = items_id;
        snapshot->label = "Items";
        snapshot->state = state.items.empty() ? CollectionState::Empty : CollectionState::Ready;
        snapshot->message = "No items yet.";
        snapshot->primary_id = state.selected;
        if (!state.selected.empty()) snapshot->selected_ids = {state.selected};
        for (std::size_t i = 0; i < state.items.size(); ++i) {
            CollectionRow row;
            row.id = "item-" + std::to_string(i + 1);
            row.title = state.items[i];
            row.detail = "Item " + std::to_string(i + 1);
            snapshot->rows.push_back(std::move(row));
        }
        return snapshot;
    }

    std::shared_ptr<const CollectionSnapshot> log_snapshot() const {
        auto snapshot = std::make_shared<CollectionSnapshot>();
        snapshot->id = log_id;
        snapshot->label = "Log";
        snapshot->state = CollectionState::Ready;
        for (std::size_t i = 0; i < state.logs.size(); ++i) {
            CollectionRow row;
            row.id = "log-" + std::to_string(i + 1);
            row.title = state.logs[i];
            snapshot->rows.push_back(std::move(row));
        }
        return snapshot;
    }

    void load_document() {
        std::string markup = R"rml(<rml><head><title>Native Starter</title></head>
<body style="font-family: IBM Plex Sans">
<div id="starter.editor" class="starter-pane" style="tab-index: auto">
  <div class="starter-title">Workspace</div>
  <div id="summary" class="starter-summary"></div>
  <div class="rv-view-actions starter-actions">)rml";
        append_view_button(markup, "starter.addItem", "Add Item", true);
        append_view_button(markup, "starter.clearSelection", "Clear Selection");
        markup += R"rml(</div>
  <div id="workspace-status" class="starter-muted"></div>
</div>
<div id="starter.inspector" class="starter-pane side" style="tab-index: auto">
  <div class="starter-heading">DETAILS</div>
  <div id="inspector-title" class="starter-title"></div>
  <div id="inspector-detail" class="starter-muted"></div>
</div>
</body></rml>)rml";
        document = content->LoadDocumentFromMemory(markup, "native_starter");
        require(document != nullptr, "Cannot load starter RML document");
        document->AddEventListener(Rml::EventId::Click, this);
        for (const auto* id : {editor_id, inspector_id}) {
            auto* element = document->GetElementById(id);
            require(element != nullptr, std::string("Missing pane element: ") + id);
            panes.mount(id, *element);
            panes.set_visible(id, false);
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        for (auto* el = event.GetTargetElement(); el; el = el->GetParentNode()) {
            const auto action = el->GetAttribute<Rml::String>("data-action", "");
            if (!action.empty()) {
                actions.invoke(action, {}, ActionTrigger::Click);
                return;
            }
        }
    }

    void sync_document() {
        if (!document) return;
        const auto title = state.selected_title();
        auto* summary = document->GetElementById("summary");
        summary->SetClass("hidden", !state.show_summary);
        summary->SetInnerRML(escape_rml(std::to_string(state.items.size()) + " items registered."));
        document->GetElementById("workspace-status")->SetInnerRML(
            escape_rml(title.empty() ? "No item selected." : "Selected: " + title));
        document->GetElementById("inspector-title")->SetInnerRML(escape_rml(title.empty() ? "None" : title));
        document->GetElementById("inspector-detail")->SetInnerRML(
            escape_rml(title.empty() ? "Pick an item in Explorer or add one." : "Active ID: " + state.selected));
    }

    StatusBarSnapshot status_bar() const {
        StatusBarSnapshot bar{"starter", "Status Bar", {}};
        StatusItem count;
        count.id = "count";
        count.label = "$(layers) " + std::to_string(state.items.size()) + " items";
        count.action = false;
        bar.items.push_back(std::move(count));
        StatusItem add;
        add.id = "add";
        add.target = "starter.addItem";
        add.label = "$(add) Add Item";
        add.description = "Add an item (Ctrl+N)";
        bar.items.push_back(std::move(add));
        return bar;
    }

    bool draw() {
        const auto surface = measure(window);
        if (surface.empty()) return false;

        // 1. Drain assistive-technology requests.
        workbench.take_accessibility_requests();

        // 2. Dispatch chrome commands and status bar actions from the previous frame.
        controller.dispatch(workbench);
        for (const auto& item : workbench.take_status_actions()) {
            actions.invoke(item.target, {}, ActionTrigger::Click);
        }

        // 3. Build a fresh Frame and apply user settings.
        Frame frame;
        frame.width = surface.width;
        frame.height = surface.height;
        frame.framebuffer_scale = surface.framebuffer_scale();
        // On Windows/X11 framebuffer_scale is 1 and content_scale carries DPI; on macOS Retina both equal 2.
        frame.scale = surface.content_scale / frame.framebuffer_scale;
        frame.contrast = system_contrast_colors();
        registration.apply_settings(workbench, frame, controller);
        framebuffer_scale = frame.framebuffer_scale;

        // 4. Update chrome, Settings panel, title bar, and popups (single pass handles chained pickers).
        registration.update(workbench, frame, controller, actions);
        const auto insets = registration.insets(workbench, frame);
        registration.dispatch_title(workbench, actions);
        registration.present_popups(workbench, actions, frame, insets.command_height);

        // 5. Lay out docked regions, editors, and status bar.
        const auto geometry = controller.present(workbench, frame, insets, {}, true, true);
        controller.place_editors(workbench, geometry.editor);
        workbench.place_status_bar(geometry.status_bar, status_bar());

        // 6. Sync host document dimensions, DPI scale, reduced motion, and active theme tokens.
        sync_host_document(workbench, frame, *content, *document, host_rcss, applied_theme,
            surface.pixel_width, surface.pixel_height);
        content->Update();
        workbench.publish_accessibility();
        workbench.render(surface.pixel_width, surface.pixel_height, *content);
        workbench.render_quick_pick(surface.pixel_width, surface.pixel_height);
        return true;
    }

    double next_delay() const {
        constexpr double max_wait = 0.25;
        return std::min(max_wait, std::min(content->GetNextUpdateDelay(), workbench.next_update_delay()));
    }

    void assert_no_logs() {
        if (check_log_index < log_messages.size()) {
            const auto first = log_messages[check_log_index];
            check_log_index = log_messages.size();
            throw std::runtime_error("Unexpected RmlUi log: " + first);
        }
    }

    void run_check() {
        WorkbenchSmokeOptions options;
        options.required_panes = {editor_id, inspector_id};
        options.settings_action = "starter.settings";
        options.check_palette = true;
        options.sweep_themes = true;
        options.take_log_error = [this]() -> std::string {
            if (check_log_index >= log_messages.size()) return {};
            auto first = log_messages[check_log_index];
            check_log_index = log_messages.size();
            return first;
        };
        const auto report = run_workbench_smoke_check(
            workbench, controller, actions, registration, &panes, [this] { return draw(); }, options);
        if (!report.passed) {
            throw std::runtime_error(report.errors.front());
        }
        require(registration.dispatch(controller, actions, "starter.addItem"), "starter.addItem failed");
        require(state.items.size() == 3 && state.selected == "item-3", "Item state did not update");
        require(draw(), "Post-add frame did not render");
        require(store.set(summary_setting, make_bool_setting(false)), "Failed to disable summary setting");
        require(draw() && document->GetElementById("summary")->IsClassSet("hidden"),
            "Summary banner did not hide when starter.showSummary was turned off");
        require(store.set(summary_setting, make_bool_setting(true)), "Failed to enable summary setting");
        require(draw() && !document->GetElementById("summary")->IsClassSet("hidden"),
            "Summary banner did not reappear when starter.showSummary was turned on");
        require(registration.dispatch(controller, actions, "starter.resetLayout"), "starter.resetLayout failed");
        require(draw(), "Post-reset frame did not render");
        assert_no_logs();
        std::printf("native_starter check passed (contract v%d, %d smoke frames)\n",
            contract_version, report.frames_rendered);
    }
};

} // namespace

int main(int argc, char** argv) {
    bool check_mode = false;
    std::filesystem::path manifest_path = std::filesystem::u8path(STARTER_MANIFEST_PATH);
    std::filesystem::path font_dir = std::filesystem::u8path(STARTER_FONT_DIR);
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--check") check_mode = true;
        else if (arg == "--manifest" && i + 1 < argc) manifest_path = std::filesystem::u8path(argv[++i]);
        else if (arg == "--font-dir" && i + 1 < argc) font_dir = std::filesystem::u8path(argv[++i]);
        else {
            std::fprintf(stderr, "Usage: %s [--check] [--manifest <file>] [--font-dir <dir>]\n", argv[0]);
            return 2;
        }
    }
    try {
        GlfwGuard glfw;
        Window window = open_window();
        glfwSwapInterval(check_mode ? 0 : 1);
        const auto settings_path = check_mode ? std::filesystem::path{} : user_settings_file("native_starter");
        StarterHost host(window.get(), manifest_path, font_dir, settings_path);
        if (check_mode) {
            host.run_check();
            return 0;
        }
        // Keep the window hidden until the first rendered frame and repaint during live resize drags.
        glfwSetWindowUserPointer(window.get(), &host);
        glfwSetWindowRefreshCallback(window.get(), [](GLFWwindow* resized) {
            if (static_cast<StarterHost*>(glfwGetWindowUserPointer(resized))->draw()) glfwSwapBuffers(resized);
        });
        bool shown = false;
        while (!glfwWindowShouldClose(window.get())) {
            if (host.draw()) glfwSwapBuffers(window.get());
            if (!std::exchange(shown, true)) glfwShowWindow(window.get());
            glfwWaitEventsTimeout(host.next_delay());
        }
        glfwSetWindowRefreshCallback(window.get(), nullptr);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "native_starter error: %s\n", error.what());
        return 1;
    }
}
