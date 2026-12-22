#include "studio_window.hpp"

#include "studio_host.hpp"
#include "studio_stylesheet.hpp"
#include "studio_table.hpp"

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/StyleSheetContainer.h>
#define GLFW_INCLUDE_NONE
#include <RmlUi_Platform_GLFW.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

bool floating_supported() {
#ifdef GLFW_PLATFORM_WAYLAND
    return glfwGetPlatform() != GLFW_PLATFORM_WAYLAND && glfwGetPlatform() != GLFW_PLATFORM_NULL;
#else
    return true;
#endif
}

StudioObjectTable* table(StudioHost& studio, std::string_view id) {
    return studio.find_object_table(id);
}

Rml::Element* pane_for(StudioHost& studio, std::string_view id) {
    if (auto* view = studio.viewport.find_view(id)) return view->element()->GetParentNode();
    if (auto* grid = table(studio, id)) return grid->pane();
    return nullptr;
}

constexpr auto float_action = "studio.ui.float-editor";
constexpr auto dock_action = "studio.ui.dock-editor";
constexpr auto floating_sheet = R"rcss(
#strip { display: flex; align-items: center; width: 100%; height: var(--size-view-header); box-sizing: border-box;
    padding: 0 var(--space-3); background-color: var(--vscode-editorGroupHeader-tabsBackground);
    border-bottom: var(--border-width) var(--vscode-editorGroupHeader-tabsBorder); }
#strip.compact { height: var(--size-control); padding: 0; }
#strip.compact .optional, #strip.compact #pages .inactive { display: none; }
#pages { display: flex; flex: 1; align-self: flex-start; min-width: 0; overflow: hidden; }
#pages button { position: relative; flex: 0 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
#strip:not(.compact) #pages button { height: var(--size-view-header); line-height: var(--line-view-header); }
#pages button.close { display: flex; flex: none; align-items: center; justify-content: center; width: var(--size-control); padding: 0; }
#pages .icon { width: var(--size-icon-s); height: var(--size-icon-s); pointer-events: none; }
#pages .tab-modified { display: none; }
#pages button.dirty .tab-modified { display: inline; margin-right: var(--space-1); }
#pages .tab-indicator { display: none; position: absolute; bottom: 0;
    left: var(--space-tab-inset); right: var(--space-tab-inset); height: var(--border-indicator);
    background-color: var(--vscode-panelTitle-activeBorder); pointer-events: none; }
#strip.multiple #pages button.selected .tab-indicator { display: block; }
#strip button { height: var(--size-control); box-sizing: border-box; padding: 0 var(--space-2);
    line-height: var(--line-control); color: var(--vscode-foreground); border: var(--border-width) transparent;
    border-radius: var(--radius-s); white-space: nowrap; tab-index: auto; }
#strip > button { flex: 0 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
#strip > button.selected { border-bottom-color: var(--vscode-panelTitle-activeBorder);
    background-color: var(--vscode-list-inactiveSelectionBackground); color: var(--vscode-list-inactiveSelectionForeground); }
#strip button:hover { background-color: var(--vscode-toolbar-hoverBackground); border-color: var(--vscode-contrastActiveBorder); }
#strip button:focus { border-color: var(--vscode-focusBorder); }
)rcss";

struct RemoveContext {
    std::string name;
    void operator()(Rml::Context*) const { Rml::RemoveContext(name); }
};

GLFWwindow* create_window(const StudioHost& studio) {
    // Create and destroy only between GLFW callbacks. Do not expose the new surface until its first frame.
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    auto* window = glfwCreateWindow(800, 600, "Viewport", nullptr, nullptr);
    glfwWindowHint(GLFW_VISIBLE, glfwGetWindowAttrib(studio.window, GLFW_VISIBLE));
    if (!window) throw std::runtime_error(message("Could not create the floating editor window"));
    glfwSetWindowSizeLimits(window, 220, 140, GLFW_DONT_CARE, GLFW_DONT_CARE);
    return window;
}

void focus_main(StudioHost& studio) {
    if (!glfwGetWindowAttrib(studio.window, GLFW_VISIBLE)) return;
    if (glfwGetWindowAttrib(studio.window, GLFW_ICONIFIED)) glfwRestoreWindow(studio.window);
    glfwFocusWindow(studio.window);
}

}

struct StudioWindow::Impl final : Rml::EventListener {
    struct Panel {
        std::string id;
        Rml::ObserverPtr<Rml::Element> pane, next;
        Rml::Element* tab = nullptr;
        Rml::Element* close = nullptr;
        bool shown = false;
    };
    StudioWindow& owner;
    StudioHost& studio;
    EditorGroups<std::string> editors;
    std::vector<Panel> panels;
    std::string caption, sheet, closing;
    // The document is released before its target and the target before the native window.
    std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window;
    using Cursor = std::unique_ptr<GLFWcursor, decltype(&glfwDestroyCursor)>;
    Cursor hand{nullptr, glfwDestroyCursor}, cross{nullptr, glfwDestroyCursor};
    GLFWcursor* cursor = nullptr;
    GpuSurface surface;
    std::unique_ptr<Rml::Context, RemoveContext> context;
    Rml::ElementDocument* body;
    Rml::Element* strip;
    bool compact = false, focus_pending = true;
    std::uint64_t last_revision = 0, language = 0;
    int mods = 0;
    bool left_down = false, dirty = true, initial = true, retry = false, suspended = false;

    Impl(StudioWindow& owner, StudioHost& studio, const std::string& name)
        : owner(owner), studio(studio), window(create_window(studio), glfwDestroyWindow),
          surface(studio.gpu, {studio.window_content_scale ? window.get() : nullptr}),
          context(Rml::CreateContext(name, {1, 1}), RemoveContext{name}) {
        if (!context) throw std::runtime_error(message("Could not create the floating editor context"));
        // The shared RmlUi system interface controls the main window's cursor only.
        context->EnableMouseCursor(false);
        body = context->LoadDocumentFromMemory("<rml><head></head><body style=\"font-family: Studio Sans\">"
            "<div id=\"strip\"><button id=\"dock\"/><div id=\"pages\" role=\"tablist\"></div>"
            "<button id=\"split\" class=\"optional\"/><button id=\"down\" class=\"optional\"/>"
            "<button id=\"join\" class=\"optional\"/><button id=\"compact\"/><button id=\"top\"/></div></body></rml>");
        if (!body) throw std::runtime_error(message("Could not load the floating editor document"));
        write_labels();
        theme();
        strip = body->GetElementById("strip");
        strip->AddEventListener(Rml::EventId::Click, this);
        body->AddEventListener(Rml::EventId::Focus, this, true);
        if (!floating_supported()) body->GetElementById("top")->SetProperty("display", "none");
        body->Show();
        install_callbacks();
    }

    ~Impl() override {
        body->RemoveEventListener(Rml::EventId::Focus, this, true);
        strip->RemoveEventListener(Rml::EventId::Click, this);
    }

    void write_labels() {
        const auto write = [this](const char* id, std::string_view text, std::string name) {
            auto* button = body->GetElementById(id);
            button->SetInnerRML(Rml::StringUtilities::EncodeRml(Rml::String(text)));
            button->SetAttribute("aria-label", name);
        };
        write("dock", localize("window|Dock"), std::string(localize("Move Back to Main Window")) + " (Ctrl+W)");
        write("split", localize("split|Right"), std::string(localize("Split Right")));
        write("down", localize("split|Down"), std::string(localize("Split Down")));
        write("join", localize("window|Join"), std::string(localize("Join Editor Groups")));
        write("compact", localize("window|Compact"), std::string(localize("Toggle Compact Mode")));
        write("top", localize("window|Top"), std::string(localize("Toggle Always on Top")));
        for (auto& panel : panels) if (panel.tab) label_tab(panel);
        language = language_revision();
        dirty = true;
    }

    std::string tab_label(const std::string& id) const {
        return std::string(localize(studio.controller.editor_title(id))) + " · " + id;
    }

    void label_tab(Panel& panel) {
        const auto label = tab_label(panel.id);
        panel.tab->SetAttribute("aria-label", label);
        // The label follows the modified marker and the indicator.
        rmlui_static_cast<Rml::ElementText*>(panel.tab->GetLastChild())->SetText(label);
        panel.close->SetAttribute("aria-label", localize("Close {name}", {{"name", label}}));
    }

    bool valid() const {
        return std::all_of(panels.begin(), panels.end(), [&](const auto& panel) {
            return panel.pane && studio.controller.editor_detached(panel.id);
        });
    }

    void add(const std::string& id, bool primary) {
        auto* pane = pane_for(studio, id);
        auto& panel = panels.emplace_back();
        panel.id = id;
        panel.pane = pane->GetObserverPtr();
        if (auto* next = pane->GetNextSibling()) panel.next = next->GetObserverPtr();
        if (!primary) return;
        editors.open(id);
        if (studio.controller.editors().pinned(id)) editors.set_pinned(id, true);
        auto node = body->CreateElement("button");
        node->SetAttribute("role", Rml::String("tab"));
        node->SetInnerRML("<span class=\"tab-modified\" aria-hidden=\"true\">*</span>"
            "<span class=\"tab-indicator\" aria-hidden=\"true\" />");
        node->AppendChild(body->CreateTextNode(tab_label(id)));
        auto* pages = body->GetElementById("pages");
        panel.tab = pages->AppendChild(std::move(node));
        auto close = body->CreateElement("button");
        close->SetClass("close", true);
        close->SetInnerRML("<rv-symbol class=\"icon\" aria-hidden=\"true\" name=\"close\" />");
        panel.close = pages->AppendChild(std::move(close));
        label_tab(panel);
    }

    void changed() {
        focus_pending = dirty = true;
        ++studio.ui_revision;
        wake(window.get());
    }

    bool on_top() const { return floating_supported() && glfwGetWindowAttrib(window.get(), GLFW_FLOATING); }

    void toggle_top() {
        if (!floating_supported()) return;
        glfwSetWindowAttrib(window.get(), GLFW_FLOATING, !on_top());
        changed();
    }

    void toggle_compact() {
        compact = !compact;
        strip->SetClass("compact", compact);
        changed();
    }

    void split(bool join, SplitDirection direction = SplitDirection::Right) {
        const auto active = editors.active();
        if (join) {
            const auto from = editors.focused();
            for (const auto other : editors.active_groups()) {
                if (other == from) continue;
                const auto tabs = editors.group(from).tabs;
                for (const auto& tab : tabs) editors.move_tab(tab, other);
                editors.open(active);
                break;
            }
        } else editors.split_with_tab(active, editors.focused(), direction);
        changed();
    }

    void cycle(int step) {
        const auto at = std::find_if(panels.begin(), panels.end(),
            [&](const auto& panel) { return panel.id == editors.active(); });
        auto index = static_cast<std::size_t>(at - panels.begin());
        do {
            index = step < 0 ? (index ? index : panels.size()) - 1 : (index + 1) % panels.size();
        } while (!panels[index].tab);
        editors.open(panels[index].id);
        changed();
    }

    void theme() {
        const auto& next = studio.workbench.theme_stylesheet();
        auto styles = Rml::Factory::InstanceStyleSheetString(next + studio_stylesheet + workbench_views_stylesheet + floating_sheet);
        if (!styles) throw std::runtime_error(message("Could not load the floating editor styles"));
        body->SetStyleSheetContainer(std::move(styles));
        const auto type = studio.workbench.theme_type();
        body->SetClass("vs", type == ColorThemeType::Light);
        body->SetClass("vs-dark", type == ColorThemeType::Dark);
        body->SetClass("hc-black", type == ColorThemeType::HighContrastDark);
        body->SetClass("hc-light", type == ColorThemeType::HighContrastLight);
        body->SetClass("contrast", studio.frame.contrast.has_value());
        set_reduced_motion(*context, studio.frame.appearance.reduced_motion);
        sheet = next;
        dirty = true;
    }

    void close_tab(const std::string& id) {
        if (std::count_if(panels.begin(), panels.end(), [](const auto& panel) { return panel.tab; }) == 1) {
            request_dock();
            return;
        }
        closing = id;
        wake(window.get());
    }

    void dock_tab() {
        const auto id = std::exchange(closing, {});
        const auto* other = editors.companion(id);
        for (std::size_t i = panels.size(); i-- > 0;) {
            auto& panel = panels[i];
            if (panel.id != id && (!other || panel.id != *other)) continue;
            hide(panel);
            RmlPanes::reparent_editor(*panel.pane.get(), *studio.context.content, panel.next.get());
            if (panel.tab) {
                auto* pages = body->GetElementById("pages");
                pages->RemoveChild(panel.close);
                pages->RemoveChild(panel.tab);
            }
            panels.erase(panels.begin() + i);
        }
        editors.close(id);
        studio.controller.dock_editor(id);
        changed();
    }

    void request_dock() {
        glfwSetWindowShouldClose(window.get(), GLFW_TRUE);
        wake(window.get());
    }

    void ProcessEvent(Rml::Event& event) override {
        auto* target = event.GetTargetElement();
        if (event.GetId() == Rml::EventId::Focus) {
            while (target && !target->HasAttribute("data-editor")) target = target->GetParentNode();
            if (!target) return;
            const auto id = target->GetAttribute<Rml::String>("data-editor", "");
            for (const auto& group : editors.active_groups()) {
                const auto& selected = editors.group(group).selected;
                const auto* second = editors.companion(selected);
                if (selected == id || (second && *second == id)) {
                    editors.focus(group);
                    dirty = true;
                    break;
                }
            }
            return;
        }
        while (target && target != strip && target->GetTagName() != "button") target = target->GetParentNode();
        if (!target || target == strip) return;
        const auto& action = target->GetId();
        if (action == "dock") request_dock();
        else if (action == "compact") toggle_compact();
        else if (action == "top") toggle_top();
        else if (action == "split" || action == "join" || action == "down")
            split(action == "join", action == "down" ? SplitDirection::Down : SplitDirection::Right);
        else for (const auto& panel : panels) {
            if (panel.close == target) {
                close_tab(panel.id);
                break;
            }
            if (panel.tab == target) {
                editors.open(panel.id);
                changed();
                break;
            }
        }
    }

    static Impl& input(GLFWwindow* window) {
        auto& self = *static_cast<Impl*>(glfwGetWindowUserPointer(window));
        self.dirty = true;
        self.studio.woken = true;
        return self;
    }

    static void wake(GLFWwindow* window) {
        input(window);
        glfwPostEmptyEvent();
    }

    void key(int key, int action, int held) {
        mods = held;
        const int chord = mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SHIFT | GLFW_MOD_SUPER);
        if (key == GLFW_KEY_W && chord == GLFW_MOD_CONTROL && !studio.settings_pane.is_open()) {
            if (action == GLFW_PRESS) close_tab(editors.active());
            return;
        }
        if (studio.workbench.modal_open()) {
            if (action == GLFW_PRESS) focus_main(studio);
            return;
        }
        if ((chord & ~GLFW_MOD_SHIFT) == GLFW_MOD_CONTROL) {
            const bool reverse = (chord & GLFW_MOD_SHIFT) != 0;
            if (key == GLFW_KEY_TAB || key == GLFW_KEY_BACKSLASH) {
                if (action == GLFW_PRESS) {
                    if (key == GLFW_KEY_TAB) cycle(reverse ? -1 : 1);
                    else split(reverse);
                }
                return;
            }
            if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9 && !reverse) {
                const auto groups = editors.active_groups();
                const auto index = static_cast<std::size_t>(key - GLFW_KEY_1);
                if (action == GLFW_PRESS && index < groups.size()) {
                    editors.focus(groups[index]);
                    changed();
                }
                return;
            }
        }
        if (((chord & GLFW_MOD_CONTROL) || key == GLFW_KEY_I) && studio.shortcut(key, action, mods)) {
            // A handled shortcut can also be disabled. Only an actual focus request moves keyboard input out.
            const auto target = studio.controller.pending_focus();
            if (studio.workbench.modal_open() || (!target.empty() && target == studio.controller.editors().active()))
                focus_main(studio);
            return;
        }
        RmlGLFW::ProcessKeyCallback(context.get(), key, action, mods);
    }

    void focus(bool focused) {
        if (focused) {
            owner.current_ = this;
            if (!context->GetFocusElement() || context->GetFocusElement() == body) focus_pending = true;
            return;
        }
        mods = 0;
        // Blur cancels an in-flight object drag before GLFW synthesizes its button release.
        body->Focus();
        context->ProcessMouseLeave();
        if (std::exchange(left_down, false)) context->ProcessMouseButtonUp(0, 0);
    }

    void install_callbacks() {
        auto* target = window.get();
        glfwSetWindowUserPointer(target, this);
        glfwSetWindowCloseCallback(target, wake);
        glfwSetWindowRefreshCallback(target, wake);
        glfwSetFramebufferSizeCallback(target, [](GLFWwindow* w, int, int) { wake(w); });
        glfwSetWindowContentScaleCallback(target, [](GLFWwindow* w, float, float) { wake(w); });
        glfwSetWindowFocusCallback(target, [](GLFWwindow* w, int focused) { input(w).focus(focused != 0); });
        glfwSetKeyCallback(target, [](GLFWwindow* w, int key, int, int action, int mods) {
            input(w).key(key, action, mods);
        });
        glfwSetCharCallback(target, [](GLFWwindow* w, unsigned int codepoint) {
            auto& self = input(w);
            if (!self.studio.workbench.modal_open()) RmlGLFW::ProcessCharCallback(self.context.get(), codepoint);
        });
        glfwSetCursorEnterCallback(target, [](GLFWwindow* w, int entered) {
            RmlGLFW::ProcessCursorEnterCallback(input(w).context.get(), entered);
        });
        glfwSetCursorPosCallback(target, [](GLFWwindow* w, double x, double y) {
            auto& self = input(w);
            if (!glfwGetWindowAttrib(w, GLFW_ICONIFIED))
                RmlGLFW::ProcessCursorPosCallback(self.context.get(), w, x, y, self.mods);
        });
        glfwSetMouseButtonCallback(target, [](GLFWwindow* w, int button, int action, int mods) {
            auto& self = input(w);
            if (action == GLFW_PRESS && self.studio.workbench.modal_open()) return focus_main(self.studio);
            self.mods = mods;
            if (button == GLFW_MOUSE_BUTTON_LEFT) {
                if (action == GLFW_RELEASE && !self.left_down) return;
                self.left_down = action == GLFW_PRESS;
            }
            RmlGLFW::ProcessMouseButtonCallback(self.context.get(), button, action, mods);
        });
        glfwSetScrollCallback(target, [](GLFWwindow* w, double, double y) {
            auto& self = input(w);
            if (!self.studio.workbench.modal_open()) RmlGLFW::ProcessScrollCallback(self.context.get(), y, self.mods);
        });
    }

    void update_cursor() {
        GLFWcursor* next = nullptr;
        if (strip->IsPseudoClassSet("hover")) {
            if (!hand) hand.reset(glfwCreateStandardCursor(GLFW_HAND_CURSOR));
            next = hand.get();
        } else if (auto* view = studio.viewport.find_view(editors.active()); view &&
                view->element()->IsPseudoClassSet("hover") && view->element()->IsClassSet("box-select")) {
            if (!cross) cross.reset(glfwCreateStandardCursor(GLFW_CROSSHAIR_CURSOR));
            next = cross.get();
        }
        if (std::exchange(cursor, next) != next) glfwSetCursor(window.get(), next);
    }

    void hide(Panel& panel) {
        if (auto* view = studio.viewport.find_view(panel.id)) view->hide();
        else if (auto* grid = table(studio, panel.id)) grid->hide();
        panel.shown = false;
    }

    void draw() {
        int width = 0, height = 0;
        glfwGetFramebufferSize(window.get(), &width, &height);
        if (width <= 0 || height <= 0 || glfwGetWindowAttrib(window.get(), GLFW_ICONIFIED)) {
            if (!suspended) for (auto& panel : panels) if (panel.shown) hide(panel);
            suspended = true;
            return;
        }
        if (language != language_revision()) write_labels();
        const auto title = std::string(localize(studio.controller.editor_title(editors.active()))) + " — " + studio.caption;
        if (caption != title) {
            caption = title;
            glfwSetWindowTitle(window.get(), caption.c_str());
            dirty = true;
        }
        if (sheet != studio.workbench.theme_stylesheet()) {
            theme();
            // The pane must use the same header metrics as the strip on the frame a profile changes.
            body->UpdateDocument();
        }
        float scale = 1, scale_y = 1;
        glfwGetWindowContentScale(window.get(), &scale, &scale_y);
        const float density = scale * studio.preferences.zoom();
        if (context->GetDensityIndependentPixelRatio() != density) {
            context->SetDensityIndependentPixelRatio(density);
            refresh_design_metrics(*body);
            dirty = true;
        }
        if (!dirty && !retry && !suspended && !focus_pending && studio.ui_revision == last_revision &&
                std::isinf(context->GetNextUpdateDelay()) && std::none_of(panels.begin(), panels.end(), [&](const auto& panel) {
                    if (!panel.shown) return false;
                    auto* view = studio.viewport.find_view(panel.id);
                    return !view || !view->shown() || view->needs_render();
                })) return;
        last_revision = studio.ui_revision;
        dirty = false;
        context->SetDimensions({width, height});
        const auto show = [&](const char* id, bool value) {
            body->GetElementById(id)->SetProperty("display", value ? "block" : "none");
        };
        const bool siblings = editors.group(editors.focused()).tabs.size() > 1;
        const bool groups_split = editors.grid().leaf_count() > 1;
        // All groups in a floating window share one strip, even in compact mode.
        strip->SetClass("multiple", siblings || groups_split);
        show("split", !compact && siblings);
        show("down", !compact && siblings);
        show("join", !compact && groups_split);
        for (const auto* option : {"compact", "top"}) {
            auto* button = body->GetElementById(option);
            const bool selected = button->GetId() == "compact" ? compact : on_top();
            button->SetClass("selected", selected);
            button->SetAttribute("aria-pressed", selected);
        }
        // The context and the viewport textures both use physical pixels, including on a second monitor.
        const auto top = std::round(design_metric(*body, compact ? "--size-control" : "--size-view-header") * density);
        const auto groups = editors.layout_groups({0, top, float(width), std::max(1.f, height - top)}, density);
        for (auto& panel : panels) {
            const bool active = panel.id == editors.active();
            if (panel.tab) {
                panel.tab->SetClass("selected", active);
                panel.tab->SetClass("inactive", !active);
                panel.tab->SetClass("dirty", studio.undo.modified());
                panel.close->SetClass("inactive", !active);
                panel.tab->SetAttribute("aria-selected", active);
            }
            Rect bounds{};
            for (const auto& [index, box] : groups) {
                const auto& selected = editors.group(index).selected;
                const auto* second = editors.companion(selected);
                if (selected != panel.id && (!second || *second != panel.id)) continue;
                bounds = second ? workbench_editor_columns(box, true, true, density)[selected == panel.id ? 0 : 1] : box;
                break;
            }
            if (bounds.width <= 0 || bounds.height <= 0) {
                if (initial || panel.shown) hide(panel);
                continue;
            }
            const bool take_focus = active && (initial || suspended || focus_pending);
            panel.shown = true;
            if (auto* view = studio.viewport.find_view(panel.id)) {
                view->place(bounds, 1.f);
                if (take_focus) view->focus();
            } else if (auto* grid = table(studio, panel.id)) grid->place(bounds, 1.f, take_focus);
        }
        focus_pending = suspended = false;
        context->Update();
        for (const auto& panel : panels) if (panel.shown)
            if (auto* grid = table(studio, panel.id)) grid->update();
        context->Update();
        update_cursor();
        retry = !surface.begin_frame(width, height);
        if (retry) return;
        studio.backend->begin_surface(surface);
        context->Render();
        studio.backend->end_frame();
        surface.end_frame();
        if (std::exchange(initial, false) && studio.window_content_scale) {
            glfwShowWindow(window.get());
            glfwFocusWindow(window.get());
        }
    }
};

StudioWindow::StudioWindow() = default;
StudioWindow::~StudioWindow() = default;

void StudioWindow::request(StudioHost& studio, std::string_view view, EditorWindowRequest operation) {
    if (!requested_.empty() || !pane_for(studio, view)) return;
    requested_ = view;
    operation_ = operation;
    ++studio.ui_revision;
}

void StudioWindow::register_actions(StudioHost& studio) {
    studio.controller.set_editor_window_handler(
        [&studio](std::string_view view) { return pane_for(studio, view) != nullptr; },
        [this, &studio](std::string_view view, EditorWindowRequest operation) { request(studio, view, operation); });
    const auto add = [this, &studio](const char* id, const char* title, bool group, bool copy) {
        studio.add_ui_action(id, title, [this, &studio, group, copy] {
            request(studio, studio.controller.editors().active(), {group, copy, {}});
        }, [this, &studio, group, copy] {
            const auto& editors = studio.controller.editors();
            const auto& tabs = editors.group(editors.focused()).tabs;
            const auto allowed = [&](const auto& id) {
                return pane_for(studio, id) && (!copy || studio.controller.can_duplicate_editor(id));
            };
            const bool enabled = requested_.empty() && !tabs.empty() && (group ?
                std::all_of(tabs.begin(), tabs.end(), allowed) : allowed(editors.active()));
            return ActionStatus{enabled, enabled, false, {}};
        }, {}, 4);
    };
    add(float_action, message("Move Editor into Floating Window"), false, false);
    add("studio.ui.float-copy", message("Copy Editor into Floating Window"), false, true);
    add("studio.ui.float-group", message("Move Editor Group into Floating Window"), true, false);
    add("studio.ui.float-copy-group", message("Copy Editor Group into Floating Window"), true, true);
    const auto control = [this, &studio](const char* id, const char* title, auto invoke, auto checked) {
        studio.add_ui_action(id, title, [this, invoke] { if (current_) invoke(*current_); },
            [this, checked] { return ActionStatus{current_ != nullptr, current_ != nullptr, current_ && checked(*current_), {}}; },
            {}, 4);
    };
    control(dock_action, message("Move Editor Back to Main Window"), [](auto& child) { child.request_dock(); },
        [](const auto&) { return false; });
    control("studio.ui.float-compact", message("Toggle Floating Window Compact Mode"),
        [](auto& child) { child.toggle_compact(); },
        [](const auto& child) { return child.compact; });
    if (floating_supported())
        control("studio.ui.float-top", message("Toggle Floating Window Always on Top"),
            [](auto& child) { child.toggle_top(); },
            [](const auto& child) { return child.on_top(); });
}

void StudioWindow::update(StudioHost& studio) {
    for (std::size_t i = windows_.size(); i-- > 0;) {
        auto& child = *windows_[i];
        if (!child.valid()) dock(studio, i, false);
        else if (glfwWindowShouldClose(child.window.get())) dock(studio, i, true);
        else if (!child.closing.empty()) child.dock_tab();
    }
    if (requested_.empty()) return;
    auto id = std::exchange(requested_, {});
    auto& controller = studio.controller;
    const auto& editors = controller.editors();
    const auto group = editors.location(id);
    if (!group) return;
    const auto source = operation_.group ? editors.group(*group).tabs : editors.targets(id);
    const auto active = editors.active();
    if (operation_.group) id = editors.group(*group).selected;
    std::vector<std::string> copies;
    std::unique_ptr<Impl> child;
    try {
        // Prepare the entire selection before moving a single live pane.
        child = std::make_unique<Impl>(*this, studio, "studio-floating-editor-" + std::to_string(++serial_));
        if (operation_.outside && floating_supported()) {
            int x = 0, y = 0;
            glfwGetWindowPos(studio.window, &x, &y);
            glfwSetWindowPos(child->window.get(), x + int(operation_.outside->first) - 80,
                y + int(operation_.outside->second));
        }
        for (const auto& original : source) {
            std::string tab = original;
            if (operation_.copy) {
                const auto copy = controller.duplicate_editor_here(original);
                if (!copy) throw std::runtime_error(message("Could not copy the editor"));
                tab = *copy;
                copies.push_back(tab);
                if (editors.companion(original) && !controller.split_editor_in_group(tab))
                    throw std::runtime_error(message("Could not copy the split editor"));
                if (original == id) id = tab;
            }
            const auto* second = editors.companion(tab);
            if (!pane_for(studio, tab) || (second && !pane_for(studio, *second)))
                throw std::runtime_error(message("The editor cannot be moved to a window"));
            child->add(tab, true);
            if (second) {
                child->add(*second, false);
                child->editors.split_in_group(tab, *second);
            }
        }
        child->editors.open(id);
    } catch (const std::runtime_error& error) {
        for (const auto& copy : copies) controller.discard_editor_copy(copy);
        if (!copies.empty()) controller.open_editor(active);
        studio.alert = error.what();
        studio.alert_state = studio.undo.state();
        ++studio.reports;
        studio.notify_message(studio.alert, true);
        return;
    }
    studio.content_return.reset();
    studio.content_parked.reset();
    for (auto& panel : child->panels) {
        if (panel.tab) controller.detach_editor(panel.id);
        RmlPanes::reparent_editor(*panel.pane.get(), *child->body);
    }
    if (operation_.copy) controller.open_editor(active);
    current_ = child.get();
    windows_.push_back(std::move(child));
    ++studio.ui_revision;
}

void StudioWindow::dock_containing(std::string_view editor) {
    for (auto& child : windows_) for (const auto& panel : child->panels) {
        if (panel.id != editor) continue;
        child->editors.open(panel.id);
        child->request_dock();
        return;
    }
}

void StudioWindow::dock(StudioHost& studio, std::size_t index, bool focus) {
    auto& child = *windows_[index];
    child.focus(false);
    // Positions were recorded after each previous removal. Restore them in reverse, even for a mixed selection.
    for (auto it = child.panels.rbegin(); it != child.panels.rend(); ++it) {
        if (!it->pane) continue;
        child.hide(*it);
        RmlPanes::reparent_editor(*it->pane.get(), *studio.context.content, it->next.get());
        if (it->tab) studio.controller.dock_editor(it->id);
    }
    const auto& active = child.editors.active();
    if (focus && studio.controller.open_editor(active)) studio.controller.request_focus(active);
    if (current_ == &child) current_ = nullptr;
    windows_.erase(windows_.begin() + index);
    if (!current_ && !windows_.empty()) current_ = windows_.back().get();
    ++studio.ui_revision;
    if (focus) focus_main(studio);
}

void StudioWindow::render(StudioHost& studio) {
    // A module can unregister its views during its tick, between update and render.
    for (std::size_t i = windows_.size(); i-- > 0;) {
        if (!windows_[i]->valid()) dock(studio, i, false);
        else windows_[i]->draw();
    }
}

void StudioWindow::draw_without_main(StudioHost& studio) {
    update(studio);
    if (windows_.empty()) return;
    studio.viewport.tick(studio.context);
    render(studio);
}

void StudioWindow::shutdown(StudioHost& studio) {
    while (!windows_.empty()) dock(studio, windows_.size() - 1, false);
    studio.controller.set_editor_window_handler({}, {});
}

double StudioWindow::next_update_delay() const {
    double delay = std::numeric_limits<double>::infinity();
    for (const auto& child : windows_) if (!child->suspended)
        delay = std::min(delay, child->retry ? .05 : child->context->GetNextUpdateDelay());
    return delay;
}

std::string_view StudioWindow::editor() const { return current_ ? std::string_view(current_->editors.active()) : std::string_view{}; }
GLFWwindow* StudioWindow::window() const { return current_ ? current_->window.get() : nullptr; }
const GpuFrame* StudioWindow::frame() const { return current_ ? &current_->surface.frame() : nullptr; }

}
