#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/workbench_layout.hpp>

#include "collection_view.hpp"
#include "contrast_stylesheet.hpp"
#include "default_stylesheet.hpp"
#include "icon_markup.hpp"
#include "opengl_backend.hpp"
#include "quick_pick_view.hpp"
#include "rml_document.hpp"
#include "status_bar_view.hpp"
#include "title_bar_frame.hpp"
#include "title_bar_stylesheet.hpp"
#include "window_accessibility.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi_Platform_GLFW.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr float tab_close_room_dp = 42;     // dp: room kept for a tab's close button
constexpr float toolbar_title_max_dp = 180; // dp: the toolbar title cap
constexpr float command_center_share = .38f;     // of the window width, as VS Code's 38vw
constexpr float command_center_max_dp = 600;     // dp: the command center pill cap
constexpr float command_center_compact_dp = 272; // dp: narrower pills show the compact search label

std::atomic_bool runtime_in_use{false};

template <typename Draw>
void render_frame(RenderBackend& backend, int width, int height, Draw draw) {
    backend.begin_frame(width, height);
    try { draw(); }
    catch (...) {
        try { backend.end_frame(); }
        catch (...) {}
        throw;
    }
    backend.end_frame();
}

bool valid_id(std::string_view id) {
    return !id.empty() && id.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == std::string_view::npos;
}

bool point_in(const Rect& box, float x, float y) {
    return x >= box.x && y >= box.y && x < box.x + box.width && y < box.y + box.height;
}

constexpr auto quick_open = "quick-open";
constexpr auto command_palette = "command-palette";

void validate_options(const Options& options) {
    std::unordered_set<std::string> ids{"activity", "activity-views", "toolbar", "tooltip", "workspace", "rmlui-view-header",
        CollectionView::root_id, toolbar_title_id, toolbar_overflow_id, title_bar_id, window_minimize_id,
        window_maximize_id, window_close_id, application_menu_id};
    for (const auto& control : options.controls) {
        if (!valid_id(control.id) || !ids.insert(control.id).second)
            throw std::invalid_argument("Invalid or duplicate workbench control ID: " + control.id);
        if (control.required_since == 0 ||
            (options.document && control.required_since > options.document->latest_schema))
            throw std::invalid_argument("Invalid schema version for workbench control: " + control.id);
    }
    for (const auto& control : options.controls) glyph_markup(control.glyph);
    if (options.build_icon &&
        (!valid_id(options.icon_element) || options.icon_element.find('-') == std::string::npos))
        throw std::invalid_argument("A workbench icon element needs a hyphenated tag name");
}

std::string read_resource(const std::filesystem::path& path) {
    constexpr std::size_t limit = 1024 * 1024;
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open UI resource: " + path.u8string());
    std::string content(limit + 1, '\0');
    input.read(content.data(), content.size());
    content.resize(static_cast<std::size_t>(input.gcount()));
    if (input.bad() || content.empty() || content.size() > limit || content.find('\0') != std::string::npos)
        throw std::runtime_error("UI resource must be nonempty UTF-8 text, at most 1 MiB");
    return content;
}

std::string default_markup(const Options& options) {
    std::string markup = "<rml><head><title>Workbench</title></head><body id=\"workspace\" schema=\"1\"";
    if (!options.fonts.empty())
        markup += " style=\"font-family: " + escaped(options.fonts.front().family) + "\"";
    markup += "><div id=\"activity\" class=\"activity\"><div id=\"activity-views\" class=\"activity-views\">";
    auto button = [&](const Control& control) {
        markup += "<button id=\"" + control.id + "\"" + (glyph_is_icon(control.glyph) ? " class=\"has-icon\"" : "") + ">";
        if (control.section == Section::Activity || control.section == Section::Utility)
            markup += "<span class=\"active-indicator\" aria-hidden=\"true\" />";
        if (options.build_icon && control.glyph.empty())
            markup += "<" + options.icon_element + " class=\"control-icon\" name=\"" +
                control.id + "\" />";
        else
            markup += glyph_markup(control.glyph);
        markup += "</button>";
    };
    for (const auto& control : options.controls)
        if (control.section == Section::Activity) button(control);
    markup += "</div><div class=\"activity-utilities\">";
    for (const auto& control : options.controls)
        if (control.section == Section::Utility) button(control);
    markup += "</div></div><div id=\"toolbar\" class=\"toolbar\">";
    std::vector<const Control*> toolbar;
    for (const auto& control : options.controls)
        if (control.section == Section::Toolbar) toolbar.push_back(&control);
    std::stable_sort(toolbar.begin(), toolbar.end(),
        [](const auto* left, const auto* right) { return left->group < right->group; });
    std::optional<unsigned> group;
    for (const auto* control : toolbar) {
        if (group != control->group) {
            if (group) markup += "</div><div id=\"toolbar-divider-" + std::to_string(*group) +
                "\" class=\"toolbar-divider\" aria-hidden=\"true\" />";
            markup += "<div class=\"toolbar-group\" role=\"group\">";
            group = control->group;
        }
        button(*control);
    }
    if (group) markup += "</div>";
    markup += "</div><div id=\"tooltip\" /></body></rml>";
    return markup;
}

// The workbench's style element. The theme sheet goes first, so a host stylesheet can redefine any of its variables.
std::string workbench_style(const std::string& theme_sheet, const std::string& css) {
    return "<style>" + theme_sheet + icon_stylesheet + title_bar_stylesheet + view_header_stylesheet +
        collection_stylesheet + status_bar_stylesheet + css + contrast_stylesheet + "</style>";
}

// The WCAG relative luminance of an opaque 0xRRGGBB color.
double relative_luminance(std::uint32_t rgb) {
    const auto linear = [](std::uint32_t channel) {
        const double value = channel / 255.0;
        return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear((rgb >> 16) & 0xff) + 0.7152 * linear((rgb >> 8) & 0xff) + 0.0722 * linear(rgb & 0xff);
}

struct SystemColor {
    std::uint32_t ContrastColors::*role;
    const char* id;
};

// The theme colors that take each system color under a contrast palette.
constexpr SystemColor system_colors[] = {
    {&ContrastColors::window, "editor.background"}, {&ContrastColors::window, "sideBar.background"},
    {&ContrastColors::window, "activityBar.background"}, {&ContrastColors::window, "panel.background"},
    {&ContrastColors::window, "titleBar.activeBackground"}, {&ContrastColors::window, "statusBar.background"},
    {&ContrastColors::window, "quickInput.background"}, {&ContrastColors::window, "menu.background"},
    {&ContrastColors::window, "input.background"},
    {&ContrastColors::text, "foreground"}, {&ContrastColors::text, "editor.foreground"},
    {&ContrastColors::text, "sideBar.foreground"}, {&ContrastColors::text, "activityBar.foreground"},
    {&ContrastColors::text, "statusBar.foreground"}, {&ContrastColors::text, "titleBar.activeForeground"},
    {&ContrastColors::text, "input.foreground"}, {&ContrastColors::text, "contrastBorder"},
    {&ContrastColors::highlight, "focusBorder"}, {&ContrastColors::highlight, "contrastActiveBorder"},
    {&ContrastColors::highlight, "list.activeSelectionBackground"}, {&ContrastColors::highlight, "button.background"},
    {&ContrastColors::highlight, "quickInputList.focusBackground"},
    {&ContrastColors::highlight_text, "list.activeSelectionForeground"},
    {&ContrastColors::highlight_text, "button.foreground"},
    {&ContrastColors::highlight_text, "quickInputList.focusHighlightForeground"},
    {&ContrastColors::disabled_text, "disabledForeground"}, {&ContrastColors::disabled_text, "descriptionForeground"},
};

struct ActiveTheme {
    ResolvedColors colors;
    ColorThemeType type = ColorThemeType::Dark;
};

// A contrast palette wins over a host theme, as VS Code's window.autoDetectHighContrast does: it picks the built-in
// high-contrast theme for the window color's luminance and customizes it after the host's customizations. Without
// either, Frame::light picks Light 2026 or Dark 2026.
ActiveTheme active_theme(const ColorTheme* host, const ColorCustomizations& customizations, const Frame& frame) {
    if (!frame.contrast) {
        const auto& theme = host ? *host :
            builtin_color_theme(frame.light ? BuiltinTheme::Light2026 : BuiltinTheme::Dark2026);
        return {resolve_colors(vscode_color_registry(), theme, customizations), theme.type};
    }
    const auto& palette = *frame.contrast;
    const auto& theme = builtin_color_theme(relative_luminance(palette.window) < 0.5 ?
        BuiltinTheme::HighContrastDark : BuiltinTheme::HighContrastLight);
    auto colors = customizations;
    for (const auto& [role, id] : system_colors) {
        const auto rgb = palette.*role;
        colors[id] = ThemeColor{double((rgb >> 16) & 0xff), double((rgb >> 8) & 0xff), double(rgb & 0xff), 1};
    }
    return {resolve_colors(vscode_color_registry(), theme, colors), theme.type};
}

class WorkbenchSystem final : public SystemInterface_GLFW {
    GLFWwindow* window_;
    GLFWcursor* horizontal_resize_;
    std::function<void(std::string_view)> log_;

public:
    WorkbenchSystem(GLFWwindow* window, std::function<void(std::string_view)> log)
        : SystemInterface_GLFW(window), window_(window),
          horizontal_resize_(window ? glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR) : nullptr),
          log_(std::move(log)) {}

    ~WorkbenchSystem() override {
        if (horizontal_resize_) glfwDestroyCursor(horizontal_resize_);
    }

    bool loading = false;
    std::string diagnostic;
    std::optional<Rect> caret;

    void ActivateKeyboard(Rml::Vector2f position, float line_height) override {
        caret = Rect{position.x, position.y, 0, line_height};
    }

    void DeactivateKeyboard() override { caret.reset(); }

    void SetMouseCursor(const Rml::String& name) override {
        if (name == "ew-resize" && horizontal_resize_) glfwSetCursor(window_, horizontal_resize_);
        else SystemInterface_GLFW::SetMouseCursor(name);
    }

    // Errors and warnings logged while a document loads fail the load. Later ones go to Options::log, or to
    // RmlUi's default log without it. An assert goes there as an error, because on Windows the default log shows
    // an assert in a modal dialog that blocks the host.
    bool LogMessage(Rml::Log::Type type, const Rml::String& text) override {
        if (loading) {
            if (type <= Rml::Log::LT_WARNING && diagnostic.size() < 8192) diagnostic += text + "\n";
            return true;
        }
        if (type > Rml::Log::LT_WARNING) return true;
        if (log_) log_(text);
        else Rml::SystemInterface::LogMessage(type == Rml::Log::LT_ASSERT ? Rml::Log::LT_ERROR : type, text);
        return true;
    }
};

class IconElement final : public Rml::Element {
    const IconBuilder& build_;
    const std::uint64_t& revision_;
    Rml::Geometry geometry_;
    Rml::CallbackTexture texture_;
    Rml::Vector2f size_{};
    Rml::Colourb color_{};
    std::string name_;
    std::uint64_t cached_revision_ = 0;
    bool cached_ = false;

    void build_geometry(Rml::Vector2f size, Rml::Colourb color, const std::string& name) {
        auto icon = build_(name, size.x, size.y, {color.red, color.green, color.blue, color.alpha});
        geometry_ = {};
        texture_ = {};
        if (icon.vertices.empty() || icon.triangles.empty()) return;

        if (!icon.premultiplied_rgba.empty()) {
            const auto bytes = icon.premultiplied_rgba.size();
            if (icon.texture_width <= 0 || icon.texture_height <= 0 ||
                bytes % 4 != 0 || bytes / 4 % static_cast<std::size_t>(icon.texture_width) != 0 ||
                bytes / 4 / static_cast<std::size_t>(icon.texture_width) !=
                    static_cast<std::size_t>(icon.texture_height))
                throw std::runtime_error("Invalid icon texture dimensions: " + name);
        }

        Rml::Mesh mesh;
        mesh.vertices.reserve(icon.vertices.size());
        for (const auto& v : icon.vertices) {
            const auto& c = v.premultiplied;
            mesh.vertices.push_back({{v.x, v.y}, {c[0], c[1], c[2], c[3]}, {v.u, v.v}});
        }
        mesh.indices = std::move(icon.triangles);
        geometry_ = GetRenderManager()->MakeGeometry(std::move(mesh));

        if (!icon.premultiplied_rgba.empty()) {
            const Rml::Vector2i dimensions{icon.texture_width, icon.texture_height};
            texture_ = GetRenderManager()->MakeCallbackTexture(
                [pixels = std::move(icon.premultiplied_rgba), dimensions](
                    const Rml::CallbackTextureInterface& target) {
                    return target.GenerateTexture({pixels.data(), pixels.size()}, dimensions);
                });
        }
    }

public:
    IconElement(const std::string& tag, const IconBuilder& build, const std::uint64_t& revision)
        : Element(tag), build_(build), revision_(revision) {}

    void OnRender() override {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        const auto color = GetProperty<Rml::Colourb>("color");
        const auto name = GetAttribute<Rml::String>("name", "");
        if (!cached_ || size != size_ || color != color_ || name != name_ || revision_ != cached_revision_) {
            build_geometry(size, color, name);
            size_ = size;
            color_ = color;
            name_ = name;
            cached_revision_ = revision_;
            cached_ = true;
        }
        if (geometry_) geometry_.Render(GetAbsoluteOffset(), texture_);
    }
};

class IconInstancer final : public Rml::ElementInstancer {
    const IconBuilder& build_;
    const std::uint64_t& revision_;
public:
    IconInstancer(const IconBuilder& build, const std::uint64_t& revision)
        : build_(build), revision_(revision) {}

    Rml::ElementPtr InstanceElement(Rml::Element*, const Rml::String& tag, const Rml::XMLAttributes&) override {
        return Rml::ElementPtr(new IconElement(tag, build_, revision_));
    }
    void ReleaseElement(Rml::Element* element) override { delete element; }
};

struct State {
    std::string label;
    bool enabled = false, selected = false, visible = true;
};

void apply_state(Rml::Element* button, const State& old, const ControlState& state, bool force = false) {
    if (!button) return;
    if (force || old.selected != state.selected) button->SetClass("selected", state.selected);
    if (force || old.enabled != state.enabled) {
        button->SetPseudoClass("disabled", !state.enabled);
        if (state.enabled) {
            button->RemoveAttribute("disabled");
            button->RemoveProperty("tab-index");
        } else {
            button->SetAttribute("disabled", true);
            button->SetProperty("tab-index", "none");
        }
    }
    if (force || old.visible != state.visible) {
        if (state.visible) button->RemoveProperty("display");
        else button->SetProperty("display", "none");
    }
    if (force || old.label != state.label) {
        const std::string label(state.label);
        button->SetAttribute("aria-label", label);
        button->SetAttribute("title", label);
    }
}

bool same_rect(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

// A tab outside an editor's strip: a panel-style text tab, or a container's icon in a primary side bar's title row.
bool part_tab(const ViewHeaderItem& item) {
    return (!item.view_tab().empty() && !item.stack_section()) || !item.container_tab().empty();
}

// The text RmlUi draws for an uppercase label. Its text-transform maps ASCII letters only.
std::string uppercase(std::string text) {
    for (auto& c : text) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return text;
}

struct HeaderMount {
    Rml::Element* root = nullptr;
    std::vector<ViewHeaderItem> items;
    // The view menu's entries, which show in the Quick Pick's menu presentation instead of the row.
    std::vector<ViewHeaderItem> menu;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> commands;
    // The box that holds an editor strip's actions at its end, or null.
    Rml::Element* actions_box = nullptr;
    Rect box;
    float maximum_height = 0;
    float measured_scale = 0;
    float placed_scale = 0, cached_height = 0;
    bool visible = false, compact = false;
    bool command_center = false;
    bool menu_refused = false;
    bool panel = false;

    void rebuild(std::string_view mount, bool blocked) {
        placed_scale = 0;
        std::string markup;
        std::optional<unsigned> row;
        bool spacer = false, actions = false;
        const bool editor_strip = std::any_of(items.begin(), items.end(), [](const auto& item) {
            return !item.editor_tab().empty();
        });
        for (std::size_t idx = 0; idx < items.size(); ++idx) {
            const auto& item = items[idx];
            if (row != item.row) {
                if (std::exchange(actions, false)) markup += "</div>";
                if (row) markup += "</div>";
                markup += "<div class=\"view-header-row\" role=\"group\">";
                row = item.row;
                spacer = false;
            }
            if (!spacer && !command_center && (item.is_menu() || item.is_command() || item.is_order_action())) {
                markup += "<span class=\"view-header-spacer\" aria-hidden=\"true\" />";
                spacer = true;
            }
            // An editor strip's actions share one box at its end, which carries the strip's line under them.
            if (editor_strip && item.is_command() && !actions) {
                markup += "<div class=\"editor-actions\">";
                actions = true;
            }
            const auto id = escaped(view_mount_control_id(mount, item.id));
            if (item.is_title()) {
                markup += "<span id=\"" + id + "\" class=\"view-title\">" + escaped(item.title) + "</span>";
                continue;
            }
            const bool icon = glyph_is_icon(item.glyph);
            std::string classes;
            if (item.is_menu()) classes += "view-menu ";
            if (!item.view_tab().empty() || !item.editor_tab().empty() || !item.container_tab().empty()) classes += "view-tab ";
            if (!item.editor_tab().empty()) classes += "editor-tab ";
            else if (part_tab(item)) classes += icon ? "icon-tab " : "panel-tab ";
            if (item.is_command()) classes += "view-command ";
            if (item.is_order_action()) classes += "view-order ";
            if (item.stack_section()) classes += "stack-section ";
            if (!item.editor_close().empty()) {
                classes += "view-close ";
                if (idx > 0 && items[idx - 1].editor_tab() == item.editor_close() && items[idx - 1].selected)
                    classes += "active-tab ";
            }
            if (icon && !item.stack_section()) classes += "has-icon ";
            if (item.pinned) classes += "pinned ";
            if (item.dirty) classes += "dirty ";
            if (!classes.empty()) classes.pop_back();
            std::string label;
            // A section's icon glyph is its twisty, which precedes the title. A close slot holds both its pin and its
            // close icon, so pinning a tab only changes its class.
            if (item.stack_section() && icon)
                label = glyph_markup(item.glyph) + "<span class=\"section-title\">" + escaped(item.title) + "</span>";
            else if (!item.editor_close().empty() && icon)
                label = "<span class=\"pin-slot\">" + glyph_markup("$(push_pin)") +
                    "</span><span class=\"close-slot\">" + glyph_markup(item.glyph) + "</span>";
            else label = item.glyph.empty() ? escaped(item.title) : glyph_markup(item.glyph);
            if (part_tab(item) && item.editor_tab().empty()) label += "<span class=\"tab-indicator\" />";
            markup += "<button id=\"" + id + "\"" + (classes.empty() ? std::string{} : " class=\"" + classes + "\"") +
                ">" + label + "</button>";
        }
        if (actions) markup += "</div>";
        if (row) markup += "</div>";
        root->SetClass("editor-tabs", editor_strip);
        root->SetClass("stack-header", std::any_of(items.begin(), items.end(), [](const auto& item) {
            return item.stack_section();
        }));
        // A row that carries a view menu is a part's title row: one 35 px line, as VS Code's part titles are.
        root->SetClass("part-title", std::any_of(items.begin(), items.end(), [](const auto& item) {
            return item.is_menu() && !item.is_overflow();
        }));
        root->SetInnerRML(markup);
        Rml::ElementList boxes;
        root->GetElementsByClassName(boxes, "editor-actions");
        actions_box = boxes.empty() ? nullptr : boxes.front();
        buttons.clear();
        buttons.reserve(items.size());
        for (const auto& item : items) buttons.push_back(root->GetElementById(view_mount_control_id(mount, item.id)));
        sync(blocked);
    }

    void sync(bool blocked) {
        root->SetClass("first-section", std::any_of(items.begin(), items.end(), [](const auto& item) {
            return item.stack_section() && item.first_section;
        }));
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            auto* button = buttons[i];
            if (item.is_title()) {
                button->SetAttribute("aria-label", item.title);
                continue;
            }
            apply_state(button, {}, {item.title, item.enabled && !blocked, item.selected, true}, true);
            button->SetClass("pinned", item.pinned);
            button->SetClass("dirty", item.dirty);
            if (!item.editor_close().empty()) {
                const bool active_pair = i > 0 && items[i - 1].editor_tab() == item.editor_close() && items[i - 1].selected;
                button->SetClass("active-tab", active_pair);
            }
            if (item.stack_section()) button->SetAttribute("aria-expanded", item.expanded);
            if (!item.enabled && !item.disabled_reason.empty())
                button->SetAttribute("data-help", item.title + " · " + item.disabled_reason);
            else if (!item.glyph.empty() && item.glyph != item.title)
                button->SetAttribute("data-help", item.title);
            else button->RemoveAttribute("data-help");
        }
    }

    void position(float ratio) {
        place(root, box, ratio);
        if (maximum_height > 0) set_px(root, "max-height", maximum_height * ratio);
        else root->RemoveProperty("max-height");
    }

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
        auto element = document.CreateElement("div");
        const auto id = mount.empty() ? std::string("rmlui-view-header") : "rmlui-view-header-" + std::string(mount);
        if (document.GetElementById(id)) throw std::runtime_error("Reserved workbench mount ID: " + id);
        element->SetId(id);
        element->SetClass("workbench-view-header", true);
        if (!mount.empty()) element->SetClass("mounted", true);
        command_center = mount == command_center_mount;
        element->SetClass("command-center", command_center);
        element->SetClass("compact", compact);
        element->SetClass("panel", panel);
        root = document.AppendChild(std::move(element));
        rebuild(mount, frame.blocked);
        position(frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        commands.clear();
        // RmlUi orders a new element among its positioned siblings in the next context update's hover pass, before
        // its styles apply, and a later change of position never reorders it. Styling the header now keeps it above
        // the parts placed before it, such as the title bar.
        document.UpdateDocument();
    }

    bool fit_labels(float scale) {
        if (!visible) return false;
        const float tab_min = design_metric(*root, "--size-tab-min") * scale;
        const float editor_tab_label = (design_metric(*root, "--size-editor-tab") - design_metric(*root, "--size-tab-close")) * scale;
        const float close_slot = design_metric(*root, "--size-tab-close") * scale;
        const float control = design_metric(*root, "--size-control") * scale;
        // A row's own padding, such as a title row's, narrows the room its items share.
        auto* first_row = root->GetFirstChild();
        float available = (first_row ? first_row : root)->GetBox().GetSize(Rml::BoxArea::Content).x;
        // So does the padding of the box that holds an editor strip's actions.
        if (actions_box) {
            const auto& actions = actions_box->GetBox();
            available -= actions.GetSize(Rml::BoxArea::Border).x - actions.GetSize(Rml::BoxArea::Content).x;
        }
        const auto width = [&](std::size_t i) {
            auto* button = buttons[i];
            const auto& box = button->GetBox();
            const float decorations = box.GetSize(Rml::BoxArea::Border).x - box.GetSize(Rml::BoxArea::Content).x;
            const float margin = box.GetSize(Rml::BoxArea::Margin).x - box.GetSize(Rml::BoxArea::Border).x;
            const auto& item = items[i];
            const auto& label = item.glyph.empty() ? item.title : item.glyph;
            // Only a glyph that is exactly one token is an icon. A title and other glyphs show literally. A section
            // shows its twisty icon before its title.
            const auto parts = parse_icon_label(item.glyph);
            const bool icon = parts.size() == 1 && !parts.front().icon.empty();
            const bool upper = item.is_title() || item.stack_section() || (part_tab(item) && item.editor_tab().empty());
            std::string text = icon ? (item.stack_section() ? item.title : std::string{}) : label;
            if (upper) text = uppercase(std::move(text));
            const float icon_width = icon ? design_metric(*root, "--size-icon-s") * scale : 0.f;
            const float ink = static_cast<float>(Rml::ElementUtilities::GetStringWidth(button, text)) + icon_width;
            const float label_width = ink + decorations + 1;
            // An action's icon button is a control-size square.
            const bool action = item.is_menu() || item.is_command() || item.is_order_action();
            const float least = !items[i].editor_tab().empty() ? editor_tab_label :
                !items[i].editor_close().empty() ? close_slot : icon && action ? control : 0.f;
            return std::pair{std::max(label_width, least), margin};
        };
        bool changed = false;
        if (command_center && items.size() == 2) {
            const auto [ideal, margin] = width(1);
            const float right = std::clamp(ideal, control, std::max(control, available * .52f));
            changed |= set_px(buttons[0], "width", std::max(1.f, available - right - width(0).second - margin));
            changed |= set_px(buttons[1], "width", right);
            return changed;
        }
        // A part's title row always fits on one line, omitting the tabs its view menu then lists.
        if (!compact && !root->IsClassSet("part-title")) {
            for (std::size_t i = 0; i < buttons.size(); ++i) {
                const auto [ideal, margin] = width(i);
                changed |= set_px(buttons[i], "width", std::max(1.f, std::min(available - margin, ideal)));
            }
            return changed;
        }
        for (std::size_t first = 0; first < items.size();) {
            std::size_t end = first + 1;
            while (end < items.size() && items[end].row == items[first].row) ++end;
            struct Choice { std::size_t index; float width, margin; };
            std::vector<Choice> row;
            for (auto i = first; i < end; ++i) {
                if (!items[i].editor_close().empty()) {
                    buttons[i]->SetClass("overflowed", true);
                    continue;
                }
                const auto [ideal, margin] = width(i);
                row.push_back({i, ideal, margin});
            }
            std::stable_sort(row.begin(), row.end(), [&](const auto& a, const auto& b) {
                // The menu keeps its place first, then the selected view's tab, then the container's tab or title. An
                // editor strip's actions stay with its overflow, so tabs move into the overflow first.
                const auto rank = [&](auto i) {
                    const auto& item = items[i];
                    if (item.is_menu() || (item.is_order_action() && !item.glyph.empty())) return 0;
                    if (item.is_command() && actions_box) return 0;
                    if (item.selected && item.container_tab().empty()) return 1;
                    return item.selected || item.is_title() ? 2 : 3;
                };
                return rank(a.index) < rank(b.index);
            });
            const auto fit_row = [&](bool show_overflow) {
                float remaining = available;
                bool omitted = false, first_visible = true;
                for (const auto& item : row) {
                    const auto& control = items[item.index];
                    auto* button = buttons[item.index];
                    if (control.is_overflow() && !show_overflow) {
                        button->SetClass("overflowed", true);
                        continue;
                    }
                    const auto next = item.index + 1;
                    const bool pair = next < end && !control.editor_tab().empty() &&
                        items[next].editor_close() == control.editor_tab();
                    const auto [close_width, close_margin] = pair ? width(next) : std::pair{0.f, 0.f};
                    const bool room_for_close = pair && remaining - item.margin - close_width - close_margin >=
                        std::min(item.width, tab_close_room_dp * scale);
                    const auto close_space = room_for_close ? close_width + close_margin : 0.f;
                    const float fitted = std::min(item.width, remaining - item.margin - close_space);
                    const bool fits = fitted >= std::min(item.width, tab_min) || first_visible;
                    button->SetClass("overflowed", !fits);
                    if (pair) buttons[next]->SetClass("overflowed", !(fits && room_for_close));
                    if (fits) {
                        const float display_width = std::max(1.f, fitted);
                        set_px(button, "width", display_width);
                        if (room_for_close) set_px(buttons[next], "width", close_width);
                        remaining -= display_width + item.margin + close_space;
                        first_visible = false;
                    } else if (!control.is_overflow()) omitted = true;
                }
                return omitted;
            };
            const bool omitted = fit_row(false);
            if (omitted && std::any_of(row.begin(), row.end(), [&](const auto& item) { return items[item.index].is_overflow(); }))
                fit_row(true);
            changed = true;
            first = end;
        }
        return changed;
    }
};

// The choices a header's overflow omits: its tabs that do not fit, the selected one checked, then its actions that do
// not fit, each under its own ID so a choice dispatches like the button. A menu shows the change of group as a
// separator.
std::vector<CommandContribution> overflow_entries(const HeaderMount& header) {
    std::vector<CommandContribution> entries;
    for (const bool tabs : {true, false})
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            const bool tab = !item.editor_tab().empty() || !item.container_tab().empty() ||
                (!item.view_tab().empty() && !item.stack_section());
            if ((tabs ? !tab : !item.is_command()) || !header.buttons[i]->IsClassSet("overflowed")) continue;
            CommandContribution entry{item.id, item.title, tabs ? "tabs" : "actions", {}, item.enabled};
            entry.disabled_reason = item.disabled_reason;
            entry.checked = tabs && item.selected;
            entries.push_back(entry);
        }
    return entries;
}

struct BreadcrumbsMount {
    float placed_scale = 0, cached_height = 0;
    bool last_blocked = false;
    Rml::Element* root = nullptr;
    std::vector<BreadcrumbItem> items;
    std::vector<Rml::Element*> buttons;
    std::optional<std::string> activated;
    Rect box;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
        auto element = document.CreateElement("div");
        const auto id = "rmlui-breadcrumbs-" + std::string(mount);
        element->SetId(id);
        element->SetClass("workbench-breadcrumbs", true);
        root = document.AppendChild(std::move(element));
        rebuild(mount, frame.blocked);
        place(root, box, frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        activated.reset();
        // Styled before the next hover pass orders it, as HeaderMount::attach explains.
        document.UpdateDocument();
    }

    void rebuild(std::string_view mount, bool blocked) {
        placed_scale = 0;
        std::string markup;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i > 0)
                markup += "<span class=\"breadcrumb-sep\" aria-hidden=\"true\">" + glyph_markup("$(chevron_right)") +
                    "</span>";
            const auto& item = items[i];
            const auto id = breadcrumb_control_id(mount, item.id);
            markup += "<button id=\"" + escaped(id) + "\" class=\"breadcrumb-item\">" + escaped(item.label) + "</button>";
        }
        root->SetInnerRML(markup);
        buttons.clear();
        buttons.reserve(items.size());
        for (const auto& item : items)
            buttons.push_back(root->GetElementById(breadcrumb_control_id(mount, item.id)));
        sync(blocked);
    }

    void sync(bool blocked) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            apply_state(buttons[i], {}, {item.detail.empty() ? item.label : item.label + " · " + item.detail,
                item.enabled && !blocked, false, true}, true);
        }
    }
};

struct OverlayMount {
    float placed_scale = 0;
    bool last_blocked = false;
    Rect cached_bounds;
    Rml::Element* root = nullptr;
    OverlayWidgetSpec spec;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> button_actions;
    Rect viewport;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view id, const Frame& frame) {
        auto element = document.CreateElement("div");
        element->SetId("rmlui-overlay-" + std::string(id));
        element->SetClass("workbench-overlay", true);
        root = document.AppendChild(std::move(element));
        rebuild(frame.blocked);
        position(frame.scale, frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        // Styled before the next hover pass orders it, as HeaderMount::attach explains.
        document.UpdateDocument();
    }

    void rebuild(bool blocked) {
        placed_scale = 0;
        root->SetClass("warning", spec.severity == OverlaySeverity::Warning);
        root->SetClass("error", spec.severity == OverlaySeverity::Error);
        const char* severity = spec.severity == OverlaySeverity::Error ? "$(error)" :
            spec.severity == OverlaySeverity::Warning ? "$(warning)" : "$(info)";
        std::string markup = "<div class=\"overlay-head\">" + glyph_markup(severity) +
            "<span class=\"overlay-title\">" + escaped(spec.title) + "</span>";
        if (spec.dismissible) {
            markup += "<button id=\"" + escaped(overlay_control_id(spec.id)) +
                "\" class=\"overlay-close has-icon\">" + glyph_markup("$(close)") + "</button>";
        }
        markup += "</div>";
        if (!spec.message.empty()) markup += "<div class=\"overlay-message\">" + escaped(spec.message) + "</div>";
        if (!spec.actions.empty()) {
            markup += "<div class=\"overlay-actions\">";
            for (const auto& action : spec.actions) {
                markup += "<button id=\"" + escaped(overlay_control_id(spec.id, action.id)) + "\"" +
                    (action.primary ? " class=\"primary\"" : "") + ">" + escaped(action.label) + "</button>";
            }
            markup += "</div>";
        }
        root->SetInnerRML(markup);
        buttons.clear();
        button_actions.clear();
        if (spec.dismissible) {
            buttons.push_back(root->GetElementById(overlay_control_id(spec.id)));
            button_actions.emplace_back();
        }
        for (const auto& action : spec.actions) {
            buttons.push_back(root->GetElementById(overlay_control_id(spec.id, action.id)));
            button_actions.push_back(action.id);
        }
        sync(blocked);
    }

    void sync(bool blocked) {
        std::size_t idx = 0;
        if (spec.dismissible) apply_state(buttons[idx++], {}, {"Close", !blocked, false, true}, true);
        for (const auto& action : spec.actions)
            apply_state(buttons[idx++], {}, {action.label, action.enabled && !blocked, action.primary, true}, true);
    }

    void position(float scale, float ratio) {
        if (!root || !visible) return;
        const float pad = 12.f * scale;
        if (spec.anchor == OverlayAnchor::Explicit) {
            place(root, spec.explicit_rect, ratio);
            return;
        }
        root->RemoveProperty("left");
        root->RemoveProperty("top");
        root->RemoveProperty("width");
        root->RemoveProperty("height");
        root->GetOwnerDocument()->UpdateDocument();
        const auto box = root->GetBox().GetSize(Rml::BoxArea::Border);
        const float w = box.x > 0 ? box.x / ratio : 280.f * scale;
        const float h = box.y > 0 ? box.y / ratio : 80.f * scale;
        float x = viewport.x + pad;
        float y = viewport.y + pad;
        switch (spec.anchor) {
        case OverlayAnchor::TopRight:
            x = std::max(viewport.x + pad, viewport.x + viewport.width - w - pad);
            break;
        case OverlayAnchor::BottomRight:
            x = std::max(viewport.x + pad, viewport.x + viewport.width - w - pad);
            y = std::max(viewport.y + pad, viewport.y + viewport.height - h - pad);
            break;
        case OverlayAnchor::BottomLeft:
            y = std::max(viewport.y + pad, viewport.y + viewport.height - h - pad);
            break;
        case OverlayAnchor::Center:
            x = viewport.x + std::max(0.f, (viewport.width - w) * 0.5f);
            y = viewport.y + std::max(0.f, (viewport.height - h) * 0.5f);
            break;
        case OverlayAnchor::TopLeft:
        case OverlayAnchor::Explicit:
            break;
        }
        set_px(root, "left", x * ratio);
        set_px(root, "top", y * ratio);
    }
};

struct ActionBarMount {
    float placed_scale = 0, cached_height = 0;
    bool last_blocked = false;
    Rml::Element* root = nullptr;
    std::vector<ActionBarItem> items;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> commands;
    Rect box;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
        auto element = document.CreateElement("div");
        element->SetId("rmlui-action-bar-" + std::string(mount));
        element->SetClass("workbench-action-bar", true);
        root = document.AppendChild(std::move(element));
        rebuild(mount, frame.blocked);
        place(root, box, frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        commands.clear();
        // Styled before the next hover pass orders it, as HeaderMount::attach explains.
        document.UpdateDocument();
    }

    void rebuild(std::string_view mount, bool blocked) {
        placed_scale = 0;
        std::string markup;
        for (const auto& item : items) {
            const auto id = "action-bar:" + std::string(mount) + ":" + item.id;
            markup += "<button id=\"" + escaped(id) + "\"" + (glyph_is_icon(item.glyph) ? " class=\"has-icon\"" : "") + ">" +
                (item.glyph.empty() ? escaped(item.label) : glyph_markup(item.glyph)) + "</button>";
        }
        root->SetInnerRML(markup);
        buttons.clear();
        buttons.reserve(items.size());
        for (const auto& item : items)
            buttons.push_back(root->GetElementById("action-bar:" + std::string(mount) + ":" + item.id));
        sync(blocked);
    }

    void sync(bool blocked) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            apply_state(buttons[i], {}, {item.label, item.enabled && !blocked, item.selected, true}, true);
            if (!item.enabled && !item.disabled_reason.empty())
                buttons[i]->SetAttribute("data-help", item.label + " · " + item.disabled_reason);
            else if (!item.glyph.empty() && item.glyph != item.label)
                buttons[i]->SetAttribute("data-help", item.label);
            else buttons[i]->RemoveAttribute("data-help");
        }
    }
};

std::vector<Rml::Element*> render_activity(Rml::Element* root, const std::vector<ActivityItem>& items, const Options& options) {
    std::string markup;
    for (const auto& item : items) {
        auto* existing = root->GetOwnerDocument()->GetElementById(item.id);
        if (existing == root || (existing && !belongs_to(existing, root)))
            throw std::invalid_argument("Activity ID conflicts with a workspace element: " + item.id);
        markup += "<button id=\"" + item.id + "\"" + (glyph_is_icon(item.glyph) ? " class=\"has-icon\"" : "") +
            "><span class=\"active-indicator\" /><span class=\"focus-ring\" />";
        if (options.build_icon && item.glyph.empty())
            markup += "<" + options.icon_element + " class=\"control-icon\" name=\"" + item.id + "\" />";
        else markup += glyph_markup(item.glyph);
        if (!item.badge.empty()) {
            markup += "<span class=\"activity-badge";
            if (item.badge_alert) markup += " alert";
            markup += "\" aria-hidden=\"true\">" + escaped(item.badge) + "</span>";
        }
        markup += "</button>";
    }
    root->SetInnerRML(markup);
    std::vector<Rml::Element*> buttons;
    buttons.reserve(items.size());
    for (const auto& item : items) buttons.push_back(root->GetElementById(item.id));
    return buttons;
}

Rml::Element* child_with_class(Rml::Element* root, const char* name) {
    Rml::ElementList found;
    root->GetElementsByClassName(found, name);
    return found.empty() ? nullptr : found.front();
}

// The title bar's retained elements. It keeps its content, so a reloaded document gets the same bar.
struct TitleBarMount {
    Rml::Element *root = nullptr, *app_icon = nullptr, *layout = nullptr, *window_group = nullptr;
    Rml::Element *minimize = nullptr, *maximize = nullptr, *close = nullptr;
    std::vector<Rml::Element*> layout_buttons;
    std::vector<State> layout_states;
    std::vector<std::string> layout_ids;
    std::string app_glyph;
    std::array<std::string, 3> labels;  // minimize, maximize or restore, close
    float width = 0;
    bool visible = false, window_controls = false, maximized = false;
    // The menu bar: one title per menu and the application menu, which stands in for all of them when collapsed.
    Rml::Element *menubar = nullptr, *application_menu = nullptr;
    std::vector<Rml::Element*> menu_titles;
    std::vector<MenuBarMenu> menus;
    std::string application_label;
    std::optional<std::size_t> open_menu;  // a menu index, or menus.size() for the application menu
    float expanded_width = 0, expanded_scale = 0;  // the titles' width when last shown, at that dp ratio
    bool collapsed = false;

    static std::string window_button(const char* id, const char* part, const char* icon) {
        return std::string("<button id=\"") + id + "\" class=\"title-bar-button window-control " + part +
            " has-icon\">" + glyph_markup(icon) + "</button>";
    }

    static const Control& control(const Options& options, std::string_view id) {
        return *std::find_if(options.controls.begin(), options.controls.end(),
            [&](const auto& candidate) { return candidate.id == id; });
    }

    void attach(Rml::ElementDocument& document, const Options& options, const std::vector<State>& states,
            float ratio) {
        for (const char* id : {title_bar_id, window_minimize_id, window_maximize_id, window_close_id})
            if (document.GetElementById(id))
                throw std::runtime_error(std::string("Reserved workbench element ID: ") + id);
        auto element = document.CreateElement("div");
        element->SetId(title_bar_id);
        element->SetClass("workbench-title-bar", true);
        // RmlUi stacks positioned siblings in document order, so the bar goes first and every other part, the command
        // center and the header mounts a reload attaches before it among them, stays above it.
        auto* first = document.GetFirstChild();
        root = first ? document.InsertBefore(std::move(element), first) : document.AppendChild(std::move(element));
        root->SetInnerRML("<span class=\"title-bar-app-icon\" aria-hidden=\"true\" />"
            "<div class=\"title-bar-menubar\" role=\"menubar\" />"
            "<span class=\"title-bar-spacer\" /><div class=\"title-bar-layout\" role=\"group\" />"
            "<div class=\"title-bar-window\">" + window_button(window_minimize_id, "window-minimize", "$(minimize)") +
            window_button(window_maximize_id, "window-maximize", "$(crop_square)") +
            window_button(window_close_id, "window-close", "$(close)") + "</div>");
        app_icon = child_with_class(root, "title-bar-app-icon");
        menubar = child_with_class(root, "title-bar-menubar");
        layout = child_with_class(root, "title-bar-layout");
        window_group = child_with_class(root, "title-bar-window");
        minimize = document.GetElementById(window_minimize_id);
        maximize = document.GetElementById(window_maximize_id);
        close = document.GetElementById(window_close_id);
        show_app_icon();
        rebuild_menus();
        rebuild_layout(options, states);
        window_group->SetClass("hidden", !window_controls);
        const bool restore = std::exchange(maximized, false);
        set_maximized(restore);
        set_labels(std::exchange(labels, {}));
        if (width > 0) set_px(root, "width", width * ratio);
        if (!visible) root->SetProperty("display", "none");
    }

    void show_app_icon() {
        app_icon->SetInnerRML(glyph_markup(app_glyph));
        if (app_glyph.empty()) app_icon->SetProperty("display", "none");
        else app_icon->RemoveProperty("display");
    }

    void rebuild_menus() {
        std::string markup;
        const auto title = [&](const std::string& id, const char* kind) {
            return "<button id=\"" + escaped(id) + "\" class=\"title-bar-button menubar-title" + kind +
                "\" role=\"menuitem\" aria-haspopup=\"true\"";
        };
        for (const auto& menu : menus)
            markup += title(menu_bar_title(menu.id), "") + " aria-label=\"" + escaped(menu.title) + "\">" +
                escaped(menu.title) + "</button>";
        if (!menus.empty())
            markup += title(application_menu_id, " menubar-more has-icon") + " aria-label=\"" +
                escaped(application_label) + "\">" + glyph_markup("$(menu)") + "</button>";
        menubar->SetInnerRML(markup);
        menu_titles.clear();
        for (const auto& menu : menus) menu_titles.push_back(menubar->GetElementById(menu_bar_title(menu.id)));
        application_menu = menus.empty() ? nullptr : menubar->GetElementById(application_menu_id);
        expanded_width = expanded_scale = 0;
        show_collapsed(collapsed, true);
    }

    void show_collapsed(bool value, bool force = false) {
        if (collapsed == value && !force) return;
        collapsed = value;
        for (auto* title : menu_titles) {
            if (value) title->SetProperty("display", "none");
            else title->RemoveProperty("display");
        }
        if (!application_menu) return;
        if (value) application_menu->RemoveProperty("display");
        else application_menu->SetProperty("display", "none");
        set_open(open_menu);
    }

    Rml::Element* menu_title(std::size_t index) const {
        return index < menu_titles.size() ? menu_titles[index] : application_menu;
    }

    // The title that stands for a menu: its own, or the application menu while collapsed.
    Rml::Element* shown_title(std::size_t index) const { return collapsed ? application_menu : menu_title(index); }

    // The index of a shown title the element belongs to: a menu, or menus.size() for the application menu.
    std::optional<std::size_t> menu_at(const Rml::Element* element) const {
        if (!menubar || !belongs_to(element, menubar)) return {};
        if (application_menu && collapsed && belongs_to(element, application_menu)) return menus.size();
        for (std::size_t i = 0; i < menu_titles.size() && !collapsed; ++i)
            if (belongs_to(element, menu_titles[i])) return i;
        return {};
    }

    void set_open(std::optional<std::size_t> index) {
        open_menu = index;
        auto* open = index ? shown_title(*index) : nullptr;
        for (std::size_t i = 0; i <= menu_titles.size(); ++i)
            if (auto* title = menu_title(i)) title->SetClass("open", title == open);
    }

    void rebuild_layout(const Options& options, const std::vector<State>& states) {
        std::string markup;
        for (const auto& id : layout_ids) {
            const auto& glyph = control(options, id).glyph;
            markup += "<button id=\"" + escaped(title_bar_control(id)) +
                "\" class=\"title-bar-button title-bar-layout-control" + (glyph_is_icon(glyph) ? " has-icon" : "") +
                "\">" + glyph_markup(glyph) + "</button>";
        }
        layout->SetInnerRML(markup);
        layout_buttons.clear();
        for (const auto& id : layout_ids) layout_buttons.push_back(layout->GetElementById(title_bar_control(id)));
        layout_states.assign(layout_ids.size(), {});
        sync_layout(options, states, true);
    }

    // Each layout control shows its registered control's label and enabled and selected states.
    void sync_layout(const Options& options, const std::vector<State>& states, bool force = false) {
        for (std::size_t i = 0; i < layout_ids.size(); ++i) {
            const auto index = static_cast<std::size_t>(&control(options, layout_ids[i]) - options.controls.data());
            const auto& state = states[index];
            apply_state(layout_buttons[i], layout_states[i], {state.label, state.enabled, state.selected, true}, force);
            layout_states[i] = {state.label, state.enabled, state.selected, true};
        }
    }

    void set_maximized(bool value) {
        if (maximized == value) return;
        maximized = value;
        maximize->SetInnerRML(glyph_markup(value ? "$(filter_none)" : "$(crop_square)"));
    }

    void set_labels(std::array<std::string, 3> next) {
        Rml::Element* const buttons[] = {minimize, maximize, close};
        for (std::size_t i = 0; i < next.size(); ++i) {
            if (labels[i] == next[i]) continue;
            buttons[i]->SetAttribute("aria-label", next[i]);
            buttons[i]->SetAttribute("title", next[i]);
        }
        labels = std::move(next);
    }

    bool owns(const Rml::Element* element) const { return root && belongs_to(element, root); }
};

}

struct Workbench::Impl final : Rml::EventListener {
    Options options;
    GLFWwindow* window;
    std::unique_ptr<TitleBarFrame> title_frame;
    TitleBarMount title_bar;
    Frame frame;
    WorkbenchSystem system;
    WindowAccessibility accessibility;
    IconInstancer icon_instancer;
    std::unique_ptr<RenderBackend> backend;
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    Rml::Element *rail_element = nullptr, *toolbar_element = nullptr, *tooltip = nullptr, *activity_element = nullptr;
    Rml::Element *toolbar_title = nullptr, *toolbar_more = nullptr;
    std::string toolbar_caption, toolbar_more_label;
    bool toolbar_extra_actions = false;
    std::vector<std::string> overflowed_tools;
    bool toolbar_fit_dirty = true;
    std::vector<Rml::Element*> buttons;
    std::vector<State> states;
    std::vector<std::string> commands;
    std::map<std::string, HeaderMount, std::less<>> headers;
    StatusBarView status;
    std::map<std::string, std::vector<Rml::Element*>, std::less<>> sashes;
    SashController sash_controller;
    struct SashMount {
        std::vector<Rml::Element*> elements;
        float scale = 0;
    };
    std::map<std::string, SashMount, std::less<>> interactive_sashes;
    std::string last_sash_active_id, last_sash_hovered_id;
    std::pair<float, float> sash_pointer{};
    float rail_placed_scale = 0;
    ActivityBarPosition activity_position = ActivityBarPosition::Side;
    SideBarPosition sidebar_position = SideBarPosition::Left;
    struct ContainerDrag {
        std::string container;
        float x = 0.f, y = 0.f;
        bool moved = false, cancelled = false;
    };
    struct ContainerDrop { ContainerPlacement placement; Rect marker; };
    std::optional<ContainerDrag> container_drag;
    std::optional<ContainerPlacement> pending_container_placement;
    std::vector<ContainerDropZone> container_drop_zones;
    std::vector<EditorDropZone> editor_drop_zones;
    std::map<std::string, BreadcrumbsMount, std::less<>> breadcrumbs;
    std::map<std::string, OverlayMount, std::less<>> overlays;
    std::optional<OverlayEvent> pending_overlay_event;
    std::map<std::string, ActionBarMount, std::less<>> action_bars;
    struct ViewDrag {
        std::string view, container;
        float x, y;
        bool moved = false, cancelled = false;
        bool editor = false;
        bool pinned = false;
    };
    struct ViewDrop { ViewPlacement placement; Rect marker; };
    std::optional<ViewDrag> view_drag;
    std::optional<ViewPlacement> pending_placement;
    std::vector<EditorTabGesture> editor_gestures;
    std::optional<std::pair<std::string, std::string>> middle_tab_press;
    std::vector<ViewDropZone> view_drop_zones;
    Rect drop_indicator;
    Rml::Element* drop_marker = nullptr;
    std::vector<ActivityItem> activities;
    std::vector<Rml::Element*> activity_buttons;
    bool activity_supplied = false;
    std::map<std::string, CollectionView, std::less<>> collections;
    std::unique_ptr<QuickPickView> quick_pick;
    std::uint64_t picker_session = 0;
    // A Menu Quick Pick opened in the frame its menu bar request was taken belongs to the menu bar.
    struct MenuSession {
        std::size_t menu = 0;
        std::uint64_t session = 0;
        std::string id, surface;
        bool escape = false;
        std::optional<std::pair<float, float>> pointer;
    };
    std::optional<std::pair<std::size_t, MenuBarRequest>> menu_request;
    std::optional<MenuSession> menu_session;
    // The focus focus_menu_bar() found, restored when the bar is left: a workbench control, or the host's focus.
    struct MenuReturn {
        std::string control;
        bool keyboard = false;
    };
    std::optional<MenuReturn> menu_return;
    bool menu_bar_return = false;
    // The frame in which a menu bar menu gave way to another, by a switch or a choice in the collapsed menu. Until
    // the next menu opens the session goes on: closing the old menu keeps the bar and the focus to return.
    std::optional<std::uint64_t> menu_handoff;
    std::uint64_t frames = 0;
    std::vector<AccessibilityRequest> picker_requests, collection_requests;
    // The live document's head up to its style element, and the host stylesheet in that element.
    std::string document_head, stylesheet;
    std::shared_ptr<const ColorTheme> color_theme;
    ColorCustomizations color_customizations;
    ResolvedColors theme_colors;
    ColorThemeType theme_type = ColorThemeType::Dark;
    // The design tokens, and what hosts put first in their content documents: the tokens and the icon rule.
    std::string theme_sheet, content_sheet;
    unsigned picker_generation = 0;
    Rml::Element* hover = nullptr;
    Rect rail, toolbar;
    float top_bar_bottom = 0;
    std::string error;
    unsigned generation = 0;
    bool claimed = false, initialized = false;
    bool focused = false, keyboard_navigation = false, toolbar_visible = true, rail_visible = true;

    Rect place_choices(const std::vector<CommandContribution>& items, const Rect& limits,
            std::optional<Rect> anchor = {}) {
        if (!quick_pick || !quick_pick->is_open()) return {};
        const auto box = quick_pick->present(frame, theme_sheet, theme_type, items, limits, anchor,
            active_menu() != nullptr);
        for (const auto& request : std::exchange(picker_requests, {})) quick_pick->accessibility_request(request);
        return box;
    }

    // The header whose view menu holds the Quick Pick, and the picker session it opened.
    struct ViewMenu {
        std::string mount;
        std::uint64_t session = 0;
        // The menu lists what the header's overflow omits, and its host keeps no state for it.
        bool overflow = false;
    };
    std::optional<ViewMenu> view_menu;

    bool view_menu_live() const {
        return view_menu && quick_pick && quick_pick->is_open() && picker_session == view_menu->session;
    }

    // Forgets a menu that lost the Quick Pick, so a header the host no longer places does not keep other menus closed.
    // Its header asks its host once to close the menu, as its own next placement would.
    void release_stale_view_menu() {
        if (!view_menu || view_menu_live()) return;
        const auto at = headers.find(view_menu->mount);
        if (at != headers.end() && !view_menu->overflow) {
            auto& header = at->second;
            const auto anchor = std::find_if(header.items.begin(), header.items.end(),
                [](const auto& item) { return item.is_menu() && !item.is_overflow() && item.selected; });
            if (anchor != header.items.end() && header.commands.size() < 32) header.commands.push_back(anchor->id);
            header.menu_refused = true;
        }
        view_menu.reset();
    }

    // Shows a header's menu entries in the Quick Pick's menu presentation, anchored under its selected Menu item. When
    // another menu or picker holds the Quick Pick, or the anchor is hidden, the header asks its host once to close the
    // menu, so one menu is open at a time. Closing the popup elsewhere does the same.
    void sync_view_menu(Workbench& self, std::string_view mount) {
        auto& header = headers.find(mount)->second;
        const bool owner = view_menu && view_menu->mount == mount;
        const bool live = owner && view_menu_live();
        if (owner && view_menu->overflow) {
            const auto more = std::find_if(header.items.begin(), header.items.end(),
                [](const auto& item) { return item.is_overflow(); });
            const auto box = more == header.items.end() ? Rect{} :
                button_bounds(header.buttons[static_cast<std::size_t>(more - header.items.begin())]);
            const auto entries = overflow_entries(header);
            if (live && box.width > 0 && box.height > 0 && !entries.empty()) {
                place_choices(entries, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, box);
                return;
            }
            if (live) self.close_quick_pick();
            view_menu.reset();
            return;
        }
        if (header.menu.empty()) {
            if (live) self.close_quick_pick();
            if (owner) view_menu.reset();
            header.menu_refused = false;
            return;
        }
        const auto anchor = std::find_if(header.items.begin(), header.items.end(),
            [](const auto& item) { return item.is_menu() && !item.is_overflow() && item.selected; });
        const auto box = anchor == header.items.end() ? Rect{} :
            button_bounds(header.buttons[static_cast<std::size_t>(anchor - header.items.begin())]);
        if (!live) {
            if (owner) view_menu.reset();
            else release_stale_view_menu();
            // A blocked frame defers the popup until input returns.
            if (header.menu_refused || (!owner && frame.blocked)) return;
            const bool available = !owner && !self.quick_pick_open() && !view_menu && box.width > 0 && box.height > 0;
            if (!available) {
                if (anchor != header.items.end() && header.commands.size() < 32)
                    header.commands.push_back(anchor->id);
                header.menu_refused = true;
                return;
            }
            self.open_quick_pick({anchor->title, {}, QuickPickPresentation::Menu});
            view_menu = ViewMenu{std::string(mount), picker_session};
        }
        // The tabs the row omits come first, containers before views, so every one stays reachable. A menu shows a
        // category change as a separator, never as text.
        std::vector<CommandContribution> entries;
        entries.reserve(header.items.size() + header.menu.size());
        for (const bool containers : {true, false})
            for (std::size_t i = 0; i < header.items.size(); ++i) {
                const auto& item = header.items[i];
                const bool tab = containers ? !item.container_tab().empty() :
                    !item.view_tab().empty() && !item.stack_section();
                if (!tab || !header.buttons[i]->IsClassSet("overflowed")) continue;
                CommandContribution entry{item.id, item.title, "tabs", {}, item.enabled};
                entry.checked = item.selected;
                entries.push_back(entry);
            }
        const std::string_view group = entries.empty() ? std::string_view{} : "actions";
        for (const auto& item : header.menu) {
            CommandContribution entry{item.id, item.title, group, {}, item.enabled};
            entry.disabled_reason = item.disabled_reason;
            entry.checked = item.selected;
            entries.push_back(entry);
        }
        if (box.width > 0 && box.height > 0)
            place_choices(entries, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)}, box);
    }

    // Resolves the theme that next selects. A changed sheet replaces the one at the front of the live document's
    // style sheets in place, and the Quick Pick takes it when next presented. Returns whether the sheet changed.
    bool use_theme(const Frame& next) {
        auto active = active_theme(color_theme.get(), color_customizations, next);
        auto sheet = design_tokens_stylesheet(active.colors, active.type, !backend || backend->supports_layers());
        const bool changed = sheet != theme_sheet || active.type != theme_type;
        if (changed && document)
            replace_style_sheets(*document, document_head + workbench_style(sheet, stylesheet) + "</head>");
        theme_colors = std::move(active.colors);
        if (!changed) return false;
        theme_sheet = std::move(sheet);
        content_sheet = theme_sheet + icon_stylesheet;
        theme_type = active.type;
        if (!document) return true;
        apply_theme_type(*document, theme_type);
        // The contrast classes can change borders, so placed regions measure again.
        toolbar_fit_dirty = true;
        for (auto& [mount, header] : headers) header.placed_scale = header.measured_scale = 0;
        for (auto& [mount, bc] : breadcrumbs) bc.placed_scale = 0;
        for (auto& [id, ov] : overlays) ov.placed_scale = 0;
        for (auto& [mount, bar] : action_bars) bar.placed_scale = 0;
        return true;
    }

    Impl(GLFWwindow* window, Options configuration)
        : options(std::move(configuration)), window(window), system(window, options.log), accessibility(window),
          icon_instancer(options.build_icon, frame.icon_revision), states(options.controls.size()) {
        use_theme(frame);
    }

    static std::unique_ptr<Impl> create(GLFWwindow* window, Options options) {
        if (!window) throw std::invalid_argument("A GLFW window is required");
        return std::make_unique<Impl>(window, std::move(options));
    }

    ~Impl() {
        // Restoring the native frame resizes the window, and GLFW's size callbacks must not reach a half-destroyed
        // workbench.
        title_frame.reset();
        quick_pick.reset();
        if (initialized) Rml::Shutdown();
        backend.reset();
        if (claimed) {
            Rml::SetRenderInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            runtime_in_use = false;
        }
    }

    bool visible(std::size_t index) const {
        return buttons[index] && states[index].visible && buttons[index]->IsVisible(true) &&
            (options.controls[index].section != Section::Toolbar || toolbar_visible);
    }

    std::optional<std::size_t> find_control(std::string_view id) const {
        const auto& controls = options.controls;
        const auto found = std::find_if(controls.begin(), controls.end(), [&](const auto& control) { return control.id == id; });
        if (found == controls.end()) return {};
        return static_cast<std::size_t>(found - controls.begin());
    }

    Rml::Element* find_button(std::string_view id) const {
        if (const auto index = find_control(id)) return visible(*index) ? buttons[*index] : nullptr;
        if (auto* item = status.element(id, true)) return item;
        if (id == toolbar_overflow_id && toolbar_more && toolbar_more->IsVisible(true)) return toolbar_more;
        for (auto* button : activity_buttons) if (button && button->GetId() == id) return button;
        if (title_bar.visible) {
            for (auto* button : {title_bar.minimize, title_bar.maximize, title_bar.close})
                if (button->GetId() == id) return button->IsVisible(true) ? button : nullptr;
            for (auto* button : title_bar.layout_buttons) if (button->GetId() == id) return button;
            for (std::size_t i = 0; i <= title_bar.menu_titles.size(); ++i) {
                auto* title = title_bar.menu_title(i);
                if (title && title->GetId() == id) return title->IsVisible(true) ? title : nullptr;
            }
        }
        for (const auto& [mount, header] : headers) {
            if (!header.visible) continue;
            for (auto* button : header.buttons) if (button && button->GetId() == id) return button;
        }
        for (const auto& [mount, bc] : breadcrumbs) {
            if (!bc.visible) continue;
            for (auto* button : bc.buttons) if (button && button->GetId() == id) return button;
        }
        for (const auto& [oid, ov] : overlays) {
            if (!ov.visible) continue;
            for (auto* button : ov.buttons) if (button && button->GetId() == id) return button;
        }
        for (const auto& [mount, bar] : action_bars) {
            if (!bar.visible) continue;
            for (auto* button : bar.buttons) if (button && button->GetId() == id) return button;
        }
        return nullptr;
    }

    // A list draws its focused state only while the workbench has keyboard focus, so an open Quick Pick, a blocking
    // host dialog or the host's own focus shows it inactive, as VS Code's lists are when focus leaves them.
    void sync_list_focus() {
        const bool active = focused && !frame.blocked && !(quick_pick && quick_pick->is_open());
        bool changed = false;
        for (auto& [mount, collection] : collections) changed |= collection.sync_focus(active);
        if (changed) context->Update();
    }

    void show_keyboard_navigation(bool visible) {
        if (keyboard_navigation == visible) return;
        keyboard_navigation = visible;
        document->SetClass("keyboard-navigation", visible);
    }

    bool focus_button(Rml::Element* button, bool keyboard = true) {
        if (!button || frame.blocked || button->HasAttribute("disabled") ||
            !button->IsVisible(true) || !button->Focus(keyboard)) return false;
        if (keyboard) button->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
        focused = true;
        show_keyboard_navigation(keyboard);
        hover = button;
        return true;
    }

    MenuSession* active_menu() {
        const bool open = menu_session && quick_pick && quick_pick->is_open() &&
            menu_session->session == picker_session;
        return open ? &*menu_session : nullptr;
    }

    void request_menu(std::size_t index, bool keyboard) {
        const auto anchor = button_bounds(title_bar.shown_title(index));
        if (frame.blocked || anchor.width <= 0 || anchor.height <= 0) return;
        const bool all = index >= title_bar.menus.size();
        menu_request.emplace(index, MenuBarRequest{all ? std::string() : title_bar.menus[index].id,
            all ? std::string(menu_bar_surface) : title_bar.menus[index].surface, anchor, keyboard});
    }

    std::optional<std::size_t> focused_menu() const {
        return focused && title_bar.visible ? title_bar.menu_at(context->GetFocusElement()) : std::nullopt;
    }

    // Keys on a focused menu title: Left and Right move between titles, Down, Enter and Space request the menu, and
    // Escape leaves the bar. Returns whether the title took the input.
    bool menu_bar_key(const Input& input) {
        const auto index = focused_menu();
        if (!index) return false;
        const auto navigation = input.collection_navigation;
        const auto count = title_bar.menus.size();
        if (navigation == CollectionNavigation::Left || navigation == CollectionNavigation::Right) {
            const auto step = navigation == CollectionNavigation::Right ? 1 : count - 1;
            if (!title_bar.collapsed) focus_button(title_bar.menu_title((*index + step) % count));
            return true;
        }
        if (navigation == CollectionNavigation::Next || input.enter || input.space) {
            request_menu(*index, true);
            return true;
        }
        if (input.escape) {
            leave_menu_bar();
            return true;
        }
        return navigation != CollectionNavigation::None;
    }

    // Leaves the bar for the focus focus_menu_bar() found: a workbench control, or the host, which
    // take_menu_bar_return() tells.
    void leave_menu_bar() {
        if (focused_menu()) {
            context->GetFocusElement()->Blur();
            focused = false;
            show_keyboard_navigation(false);
        }
        const auto saved = std::exchange(menu_return, std::nullopt);
        if (!saved || (!saved->control.empty() && restore_button(saved->control, saved->keyboard))) return;
        menu_bar_return = true;
    }

    void open_picker(QuickPickPrompt prompt, bool keyboard) {
        if (view_drag || container_drag) {
            if (view_drag) view_drag->cancelled = true;
            if (container_drag) container_drag->cancelled = true;
            context->ProcessMouseButtonUp(0, 0);
            view_drag.reset();
            container_drag.reset();
            indicate_drop({});
        }
        if (sash_controller.active() || !sash_controller.hovered_id().empty()) {
            sash_controller.clear_active();
            sync_sash_classes(true);
        }
        if (!quick_pick || picker_generation != generation) {
            quick_pick.reset();
            const auto family =
                options.fonts.empty() ? std::string_view{} : std::string_view(options.fonts.front().family);
            system.diagnostic.clear();
            system.loading = true;
            try {
                auto picker = std::make_unique<QuickPickView>(family, stylesheet, theme_sheet, theme_type);
                if (!system.diagnostic.empty())
                    throw std::runtime_error("Invalid Quick Pick resources: " + system.diagnostic);
                quick_pick = std::move(picker);
                picker_generation = generation;
            } catch (...) {
                system.loading = false;
                throw;
            }
            system.loading = false;
        }
        quick_pick->open(prompt, ++picker_session, keyboard);
        menu_session.reset();
        title_bar.set_open({});
        hover = nullptr;
        tooltip->SetProperty("display", "none");
        document->SetClass("keyboard-navigation", false);
        sync_list_focus();
    }

    void fit_toolbar() {
        if (!toolbar_fit_dirty || !toolbar_visible) return;
        toolbar_fit_dirty = false;
        const bool compact = !toolbar_more_label.empty();
        auto* focus = context->GetFocusElement();
        toolbar_element->SetClass("compact-toolbar", compact);
        overflowed_tools.clear();
        toolbar_title->SetProperty("display", "none");
        toolbar_more->SetProperty("display", "none");
        for (std::size_t i = 0; i < buttons.size(); ++i)
            if (buttons[i] && options.controls[i].section == Section::Toolbar) buttons[i]->SetClass("overflowed", false);
        if (!compact) { context->Update(); return; }

        if (!toolbar_caption.empty()) {
            toolbar_title->SetInnerRML(escaped(toolbar_caption));
            toolbar_title->SetAttribute("aria-label", toolbar_caption);
            toolbar_title->RemoveProperty("display");
        }
        apply_state(toolbar_more, {}, {toolbar_more_label, !frame.blocked}, true);
        toolbar_more->RemoveProperty("width");
        context->Update();
        const float available = toolbar_element->GetBox().GetSize(Rml::BoxArea::Content).x;
        const float title_room = std::min(available * .32f, toolbar_title_max_dp * frame.scale * frame.framebuffer_scale);
        const float title_width = toolbar_caption.empty() ? 0.f : std::min(title_room,
            static_cast<float>(Rml::ElementUtilities::GetStringWidth(toolbar_title, toolbar_caption)) +
                design_metric(*toolbar_title, "--space-3") * frame.scale * frame.framebuffer_scale);
        set_px(toolbar_title, "width", std::max(1.f, title_width));
        const float more_width = toolbar_more->GetBox().GetSize(Rml::BoxArea::Margin).x;

        std::vector<std::size_t> candidates;
        float required = title_width;
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            if (options.controls[i].section != Section::Toolbar || !visible(i)) continue;
            candidates.push_back(i);
            required += buttons[i]->GetBox().GetSize(Rml::BoxArea::Margin).x;
        }
        if (required > available || toolbar_extra_actions) {
            // The active tool gets first claim on space. The visible controls
            // still follow the application's original order in the document.
            std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b) {
                const auto rank = [&](auto i) { return std::pair{!states[i].selected, options.controls[i].overflow_priority}; };
                return rank(a) < rank(b);
            });
            float remaining = available - title_width - more_width;
            for (const auto i : candidates) {
                const float width = buttons[i]->GetBox().GetSize(Rml::BoxArea::Margin).x;
                if (width <= remaining) remaining -= width;
                else {
                    buttons[i]->SetClass("overflowed", true);
                    overflowed_tools.push_back(options.controls[i].id);
                }
            }
            if (available < title_width + more_width) toolbar_title->SetProperty("display", "none");
            if (more_width > available) set_px(toolbar_more, "width", std::max(1.f, available));
        } else toolbar_more->SetProperty("display", "none");
        context->Update();
        if (focused && belongs_to(focus, toolbar_element) && !focus->IsVisible(true)) {
            if (!focus_button(toolbar_more, keyboard_navigation))
                for (auto* button : buttons)
                    if (belongs_to(button, toolbar_element) && focus_button(button, keyboard_navigation)) break;
        }
    }

    void sync_activity(bool blocked) {
        for (std::size_t i = 0; i < activities.size(); ++i)
            apply_state(activity_buttons[i], {}, {activities[i].title, !blocked, activities[i].selected, true}, true);
    }

    CollectionView& collection_mount(std::string_view mount) {
        if (!mount.empty() && !valid_id(mount)) throw std::invalid_argument("Invalid collection mount ID");
        auto [at, inserted] = collections.try_emplace(std::string(mount));
        if (inserted) {
            try { at->second.attach(*document, mount, frame); }
            catch (...) { collections.erase(at); throw; }
        }
        return at->second;
    }

    void sync_collection_rows() {
        bool changed = false;
        for (auto& [mount, collection] : collections) changed |= collection.sync_rows();
        if (changed) context->Update();
    }

    bool restore_button(std::string_view id, bool keyboard, bool reveal_collection = true) {
        if (id.empty()) return false;
        if (focus_button(find_button(id), keyboard)) return true;
        for (auto& [mount, collection] : collections) {
            if (!collection.focus(id, keyboard, reveal_collection)) continue;
            focused = true;
            show_keyboard_navigation(keyboard);
            return true;
        }
        return false;
    }

    Rect element_bounds(Rml::Element* element) const {
        return element_rect(element, frame.framebuffer_scale);
    }

    Rect bounds(std::size_t index) const { return visible(index) ? element_bounds(buttons[index]) : Rect{}; }

    Rect button_bounds(Rml::Element* button) const {
        if (!button || !button->IsVisible(true)) return {};
        const auto rect = element_bounds(button);
        if (belongs_to(button, toolbar_element)) return intersect(rect, element_bounds(toolbar_element));
        if (activity_element && belongs_to(button, activity_element))
            return intersect(rect, element_bounds(activity_element));
        for (const auto& [mount, header] : headers)
            if (header.visible && belongs_to(button, header.root)) return intersect(rect, element_bounds(header.root));
        return rect;
    }

    void submit_collection_accessibility(CollectionView& view) {
        for (auto& request : collection_requests) {
            if (!request.id.empty() && view.accessibility_request(request)) {
                context->Update();
                focused = true;
                show_keyboard_navigation(true);
                request.id.clear();
                // Collection interactions are delivered one at a time.
                if (request.action != AccessibleAction::Focus) break;
            }
        }
    }

    struct HeaderHit { const ViewHeaderItem* item = nullptr; Rect bounds; std::string_view mount; };

    HeaderHit header_at(const Rml::Element* target) const {
        for (const auto& [mount, header] : headers) {
            if (!header.visible || !belongs_to(target, header.root)) continue;
            for (std::size_t i = 0; i < header.items.size(); ++i) {
                if (!header.items[i].enabled || !belongs_to(target, header.buttons[i])) continue;
                const auto rect = button_bounds(header.buttons[i]);
                if (rect.width > 0 && rect.height > 0) return {&header.items[i], rect, mount};
            }
        }
        return {};
    }

    HeaderHit header_at(float x, float y) const {
        const auto hit = header_at(context->GetHoverElement());
        return point_in(hit.bounds, x, y) ? hit : HeaderHit{};
    }

    bool editor_drag_valid(const ViewDrag& drag) const {
        const auto at = headers.find(drag.container);
        return at != headers.end() && at->second.visible &&
            std::any_of(at->second.items.begin(), at->second.items.end(), [&](const auto& item) {
                return item.enabled && item.draggable && item.editor_tab() == drag.view && item.pinned == drag.pinned;
            });
    }

    std::optional<ContainerDrop> container_drop_at(const ViewLayout& layout, float x, float y) const {
        const auto& drag = *container_drag;
        for (std::size_t i = 0; i < activity_buttons.size() && i < activities.size(); ++i) {
            const auto b = button_bounds(activity_buttons[i]);
            if (b.width <= 0.f || b.height <= 0.f || !point_in(b, x, y)) continue;
            const auto& target_id = activities[i].id;
            if (target_id == drag.container) return {};
            const auto target_area = layout.container_area(target_id);
            if (!target_area) continue;
            const bool horizontal = activity_position == ActivityBarPosition::Top;
            const bool after = horizontal ? x >= b.x + b.width * 0.5f : y >= b.y + b.height * 0.5f;
            ContainerPlacement placement{drag.container, *target_area, target_id, after};
            if (layout.can_place_container(placement)) {
                auto marker = b;
                if (horizontal) {
                    if (after) marker.x += marker.width;
                    marker.width = std::max(2.f, 2.f * frame.scale);
                } else {
                    if (after) marker.y += marker.height;
                    marker.height = std::max(2.f, 2.f * frame.scale);
                }
                return ContainerDrop{std::move(placement), marker};
            }
        }
        for (const auto& zone : container_drop_zones) {
            if (!point_in(zone.bounds, x, y)) continue;
            ContainerPlacement placement{drag.container, zone.area, {}, false};
            if (layout.can_place_container(placement))
                return ContainerDrop{std::move(placement), zone.bounds};
        }
        return {};
    }

    std::string_view activity_at(float x, float y) const {
        for (std::size_t i = 0; i < activity_buttons.size() && i < activities.size(); ++i) {
            if (point_in(button_bounds(activity_buttons[i]), x, y)) return activities[i].id;
        }
        return {};
    }

    bool sync_sash_classes(bool force = false) {
        const auto active_id = sash_controller.active_id();
        const auto hovered_id = sash_controller.hovered_id();
        if (!force && active_id == last_sash_active_id && hovered_id == last_sash_hovered_id)
            return false;
        last_sash_active_id = active_id;
        last_sash_hovered_id = hovered_id;
        for (const auto& [mount, list] : sash_controller.mounts()) {
            const auto it = interactive_sashes.find(mount);
            if (it == interactive_sashes.end()) continue;
            auto& elements = it->second.elements;
            for (std::size_t i = 0; i < list.size() && i < elements.size(); ++i) {
                elements[i]->SetClass("active", list[i].id == active_id);
                elements[i]->SetClass("hovered", list[i].id == hovered_id);
            }
        }
        return true;
    }

    std::optional<ViewDrop> drop_at(const ViewLayout& layout, float x, float y) const {
        const auto& drag = *view_drag;
        if (const auto hit = header_at(x, y); hit.item) {
            const auto anchor = hit.item->view_tab();
            const auto container = anchor.empty() ? hit.item->container_tab() : layout.container(anchor);
            if (!container.empty()) {
                const bool vertical = hit.item->stack_section();
                const bool after = vertical ? y >= hit.bounds.y + hit.bounds.height / 2 : x >= hit.bounds.x + hit.bounds.width / 2;
                ViewPlacement placement{drag.view, std::string(container), std::string(anchor), after};
                if (layout.can_place_view(placement)) {
                    auto marker = hit.bounds;
                    if (vertical) {
                        if (after) marker.y += marker.height;
                        marker.height = std::max(2.f, 2 * frame.scale);
                    } else if (!anchor.empty()) {
                        if (after) marker.x += marker.width;
                        marker.width = std::max(2.f, 2 * frame.scale);
                    }
                    return ViewDrop{std::move(placement), marker};
                }
                if (container == drag.container) return {};
            }
        }
        for (const auto& zone : view_drop_zones) {
            if (!point_in(zone.bounds, x, y)) continue;
            ViewPlacement placement{drag.view, zone.container, {}};
            if (layout.can_place_view(placement)) return ViewDrop{std::move(placement), zone.bounds};
            if (zone.home_area) {
                placement.container = layout.home_in(drag.view, *zone.home_area);
                if (layout.can_place_view(placement)) return ViewDrop{std::move(placement), zone.bounds};
            }
        }
        return {};
    }

    void indicate_drop(Rect box) {
        drop_indicator = box;
        if (!options.render_drop_indicator) return;
        if (box.width <= 0 || box.height <= 0) {
            if (drop_marker) drop_marker->SetProperty("display", "none");
            return;
        }
        if (!drop_marker) {
            auto marker = document->CreateElement("div");
            marker->SetClass("workbench-view-drop", true);
            drop_marker = document->AppendChild(std::move(marker));
        }
        drop_marker->RemoveProperty("display");
        place(drop_marker, box, frame.framebuffer_scale);
    }

    void observe_button(const Rml::Event& event, Rml::Element* button, std::vector<std::string>& pending,
            std::string_view command) {
        const auto& type = event.GetType();
        if (type == "click" && !frame.blocked && !button->HasAttribute("disabled") &&
            button->IsVisible(true) && pending.size() < 32 &&
            !(view_drag && (view_drag->moved || view_drag->cancelled)) &&
            !(container_drag && (container_drag->moved || container_drag->cancelled))) pending.emplace_back(command);
        if (type == "mouseover" || type == "focus") hover = button;
        if ((type == "mouseout" || type == "blur") && hover == button) hover = nullptr;
    }

    void act_on_window(Rml::Element* button) {
        if (button == title_bar.minimize) glfwIconifyWindow(window);
        else if (button == title_bar.maximize && glfwGetWindowAttrib(window, GLFW_MAXIMIZED)) glfwRestoreWindow(window);
        else if (button == title_bar.maximize) glfwMaximizeWindow(window);
        else if (button == title_bar.close) glfwSetWindowShouldClose(window, GLFW_TRUE);
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetCurrentElement() != document) return;
        if (auto* item = status.handle(event)) {
            const auto& type = event.GetType();
            if (type == "mouseover" || type == "focus") hover = item;
            if ((type == "mouseout" || type == "blur") && hover == item) hover = nullptr;
            return;
        }
        for (auto& [mount, collection] : collections)
            if (collection.handle(event)) {
                hover = nullptr;
                return;
            }
        for (auto* target = event.GetTargetElement(); target && target != document;
             target = target->GetParentNode()) {
            if (target == toolbar_title && (event.GetType() == "mouseover" || event.GetType() == "mouseout")) {
                hover = event.GetType() == "mouseover" ? target : nullptr;
                return;
            }
            if (target->GetTagName() != "button") continue;
            if (title_bar.owns(target)) {
                const auto& type = event.GetType();
                if (const auto menu = title_bar.menu_at(target)) {
                    if (type == "click" && !frame.blocked) request_menu(*menu, false);
                    if (type == "mouseover" || type == "focus") hover = target;
                    if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                    return;
                }
                const auto at = std::find(title_bar.layout_buttons.begin(), title_bar.layout_buttons.end(), target);
                if (at != title_bar.layout_buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - title_bar.layout_buttons.begin());
                    observe_button(event, target, commands, title_bar.layout_ids[index]);
                    return;
                }
                if (type == "click" && target->IsVisible(true)) act_on_window(target);
                if (type == "mouseover" || type == "focus") hover = target;
                if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                return;
            }
            if (target == toolbar_more || std::find(buttons.begin(), buttons.end(), target) != buttons.end() ||
                std::find(activity_buttons.begin(), activity_buttons.end(), target) != activity_buttons.end()) {
                observe_button(event, target, commands, target->GetId());
                return;
            }
            for (auto& [mount, header] : headers) {
                if (!header.visible || !belongs_to(target, header.root)) continue;
                const auto at = std::find(header.buttons.begin(), header.buttons.end(), target);
                if (at != header.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - header.buttons.begin());
                    observe_button(event, target, header.commands, header.items[index].id);
                    return;
                }
            }
            for (auto& [mount, bc] : breadcrumbs) {
                if (!bc.visible || !belongs_to(target, bc.root)) continue;
                const auto at = std::find(bc.buttons.begin(), bc.buttons.end(), target);
                if (at != bc.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - bc.buttons.begin());
                    const auto& type = event.GetType();
                    if (type == "click" && !frame.blocked && !target->HasAttribute("disabled"))
                        bc.activated = bc.items[index].id;
                    if (type == "mouseover" || type == "focus") hover = target;
                    if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                    return;
                }
            }
            for (auto& [oid, ov] : overlays) {
                if (!ov.visible || !belongs_to(target, ov.root)) continue;
                const auto at = std::find(ov.buttons.begin(), ov.buttons.end(), target);
                if (at != ov.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - ov.buttons.begin());
                    const auto& type = event.GetType();
                    if (type == "click" && !frame.blocked && !target->HasAttribute("disabled")) {
                        const auto& act = ov.button_actions[index];
                        pending_overlay_event = OverlayEvent{ov.spec.id, act, act.empty()};
                    }
                    if (type == "mouseover" || type == "focus") hover = target;
                    if ((type == "mouseout" || type == "blur") && hover == target) hover = nullptr;
                    return;
                }
            }
            for (auto& [mount, bar] : action_bars) {
                if (!bar.visible || !belongs_to(target, bar.root)) continue;
                const auto at = std::find(bar.buttons.begin(), bar.buttons.end(), target);
                if (at != bar.buttons.end()) {
                    const auto index = static_cast<std::size_t>(at - bar.buttons.begin());
                    observe_button(event, target, bar.commands, bar.items[index].id);
                    return;
                }
            }
        }
    }

    void update_tooltip() {
        auto* focus = focused && keyboard_navigation ? context->GetFocusElement() : nullptr;
        auto* target = focus && focus->GetTagName() == "button" && focus->HasAttribute("aria-label") ? focus : hover;
        const auto anchor = button_bounds(target);
        if (frame.blocked || anchor.width <= 0 || anchor.height <= 0 || title_bar.menu_at(target)) {
            tooltip->SetProperty("display", "none");
            return;
        }
        const bool activity = belongs_to(target, rail_element);
        const bool view_header = !activity && !belongs_to(target, toolbar_element);
        const auto caption = target->GetAttribute<Rml::String>("aria-label", "");
        const auto help = target->GetAttribute<Rml::String>("data-help", "");
        if (caption.empty() || (view_header && help.empty() &&
                Rml::ElementUtilities::GetStringWidth(target, caption) <= target->GetBox().GetSize(Rml::BoxArea::Content).x)) {
            tooltip->SetProperty("display", "none");
            return;
        }
        tooltip->SetProperty("display", "block");
        const auto& shown = help.empty() ? caption : help;
        const auto text = target->HasAttribute("data-icons") ? label_markup(shown) : escaped(shown);
        if (tooltip->GetInnerRML() != text) tooltip->SetInnerRML(text);
        context->Update();
        const auto size = tooltip->GetBox().GetSize(Rml::BoxArea::Border);
        const auto ratio = frame.framebuffer_scale;
        const auto scale = frame.scale * ratio;
        const float top = top_bar_bottom * ratio, bottom = frame.height * ratio - size.y;
        if (bottom < top) { tooltip->SetProperty("display", "none"); return; }
        const float gap = options.toolbar_tooltip_gap * scale;
        const float above = anchor.y * ratio - size.y - gap;
        const float below = (anchor.y + anchor.height) * ratio + gap;
        const auto fits = [=](float y) { return y >= top && y <= bottom; };
        const float preferred = view_header ? above : below;
        const float alternate = view_header ? below : above;
        float y = preferred;
        if (activity) y = std::clamp((anchor.y + anchor.height / 2) * ratio - size.y / 2, top, bottom);
        else if (!fits(preferred)) {
            if (!fits(alternate)) { tooltip->SetProperty("display", "none"); return; }
            y = alternate;
        }
        const float x = activity ? (anchor.x + anchor.width) * ratio + options.activity_tooltip_gap * scale
                                 : anchor.x * ratio;
        set_px(tooltip, "left", std::max(0.f, std::min(x, frame.width * ratio - size.x)));
        set_px(tooltip, "top", y);
    }
};

Workbench::Workbench(GLFWwindow* window, Options options)
    : impl_(Impl::create(window, std::move(options))) {
    auto& p = *impl_;
    validate_options(p.options);
    start(nullptr);
}

Workbench::Workbench(GLFWwindow* window, Options options, std::unique_ptr<RenderBackend> backend)
    : impl_(Impl::create(window, std::move(options))) {
    validate_options(impl_->options);
    if (!backend) throw std::invalid_argument("A render backend is required");
    start(std::move(backend));
}

void Workbench::start(std::unique_ptr<RenderBackend> backend) {
    auto& p = *impl_;
    if (runtime_in_use.exchange(true)) throw std::logic_error("A workbench already owns the RmlUi runtime");
    p.claimed = true;
    if (p.options.title_bar == TitleBar::Custom) p.title_frame = std::make_unique<TitleBarFrame>(p.window);
    p.backend = backend ? std::move(backend) : std::make_unique<OpenGlBackend>();
    // The constructor resolved the theme before the backend existed, and the backend decides the shadow tokens.
    p.use_theme(p.frame);
    Rml::SetSystemInterface(&p.system);
    Rml::SetRenderInterface(&p.backend->render_interface());
    if (!Rml::Initialise()) throw std::runtime_error("RmlUi initialization failed");
    p.initialized = true;
    if (p.options.build_icon)
        Rml::Factory::RegisterElementInstancer(p.options.icon_element, &p.icon_instancer);
    for (const auto& font : p.options.fonts) {
        const auto weight = font.bold ? Rml::Style::FontWeight::Bold : Rml::Style::FontWeight::Normal;
        if (!font.data || !Rml::LoadFontFace({font.data, font.size}, font.family,
                Rml::Style::FontStyle::Normal, weight, font.fallback))
            throw std::runtime_error("Cannot load workbench font: " + font.family);
    }
    const auto symbols = icon_font();
    if (!Rml::LoadFontFace({symbols.data, symbols.size}, symbols.family, Rml::Style::FontStyle::Normal,
            Rml::Style::FontWeight::Normal, false))
        throw std::runtime_error("Cannot load workbench icon font");
    p.context = Rml::CreateContext("rmlui-visual-workbench", {1, 1});
    if (!p.context) throw std::runtime_error("Cannot create RmlUi workbench context");
    if (!reload()) throw std::runtime_error(p.error);
}

Workbench::~Workbench() = default;

bool Workbench::reload() {
    auto& p = *impl_;
    const std::string previous_focus(focused_control());
    const bool keyboard = p.keyboard_navigation;
    Rml::ElementDocument* candidate = nullptr;
    try {
        const auto& files = p.options.document;
        auto markup = files ? read_resource(files->markup) : default_markup(p.options);
        std::string css = files ? read_resource(files->stylesheet) : default_stylesheet;
        if (files && files->resolve_stylesheet) css = files->resolve_stylesheet(std::move(css));
        const auto head = markup.find("</head>");
        if (head == std::string::npos) throw std::runtime_error("Workspace RML requires a head");
        auto document_head = markup.substr(0, head);
        markup.insert(head, workbench_style(p.theme_sheet, css));
        p.system.diagnostic.clear();
        p.system.loading = true;
        // Both files are read natively. A virtual URL avoids drive letters
        // being treated as protocol names by RmlUi.
        candidate = p.context->LoadDocumentFromMemory(markup, "rmlui_visual/workspace.rml");
        p.system.loading = false;
        if (!candidate || !p.system.diagnostic.empty())
            throw std::runtime_error("Invalid UI resources: " + p.system.diagnostic);
        const auto schema_text = candidate->GetAttribute<Rml::String>("schema", "");
        unsigned schema = 0;
        const auto parsed = std::from_chars(schema_text.data(), schema_text.data() + schema_text.size(), schema);
        if (candidate->GetId() != "workspace" || schema == 0 ||
            schema > (files ? files->latest_schema : 1) || parsed.ec != std::errc{} ||
            schema_text != std::to_string(schema))
            throw std::runtime_error("Unsupported workspace resource schema");

        auto element = [&](const char* id) {
            auto* found = candidate->GetElementById(id);
            if (!found) throw std::runtime_error(std::string("Workspace element missing: ") + id);
            return found;
        };
        auto* rail = element("activity");
        auto* toolbar = element("toolbar");
        auto* tooltip = element("tooltip");
        if (candidate->GetElementById("rmlui-view-header"))
            throw std::runtime_error("The workbench reserves the rmlui-view-header element");
        if (candidate->GetElementById(CollectionView::root_id))
            throw std::runtime_error("The workbench reserves the rmlui-collection element");
        auto headers = p.headers;
        for (auto& [mount, header] : headers) header.attach(*candidate, mount, p.frame);
        auto title_bar = p.title_bar;
        title_bar.attach(*candidate, p.options, p.states, p.frame.framebuffer_scale);
        auto* activity_slot = rail->GetElementById("activity-views");
        if (!activity_slot) {
            Rml::ElementList slots;
            rail->GetElementsByClassName(slots, "activity-views");
            if (!slots.empty()) activity_slot = slots.front();
        }
        std::vector<Rml::Element*> activity_buttons;
        if (p.activity_supplied) {
            if (!activity_slot) throw std::runtime_error("Workspace activity slot is missing");
            activity_buttons = render_activity(activity_slot, p.activities, p.options);
            for (std::size_t i = 0; i < p.activities.size(); ++i)
                apply_state(activity_buttons[i], {}, {p.activities[i].title, !p.frame.blocked, p.activities[i].selected, true}, true);
        }
        std::vector<Rml::Element*> buttons;
        buttons.reserve(p.options.controls.size());
        for (const auto& control : p.options.controls) {
            auto* button = candidate->GetElementById(control.id);
            if (!button && schema < control.required_since) {
                buttons.push_back(nullptr);
                continue;
            }
            const auto* parent = control.section == Section::Toolbar ? toolbar : rail;
            if (!button || button->GetTagName() != "button" || !belongs_to(button, parent))
                throw std::runtime_error("Workspace button missing or misplaced: " + control.id);
            if (!button->HasChildNodes() && !control.glyph.empty()) {
                button->SetInnerRML(glyph_markup(control.glyph));
                if (glyph_is_icon(control.glyph)) button->SetClass("has-icon", true);
            }
            const auto& state = p.states[buttons.size()];
            apply_state(button, state, {state.label, state.enabled, state.selected, state.visible}, true);
            buttons.push_back(button);
        }
        apply_theme_type(*candidate, p.theme_type);
        if (p.frame.contrast) apply_contrast(*candidate, p.frame.contrast);
        if (candidate->GetElementById(toolbar_title_id) || candidate->GetElementById(toolbar_overflow_id))
            throw std::runtime_error("Workspace uses a reserved toolbar ID");
        auto title = candidate->CreateElement("span");
        title->SetId(toolbar_title_id);
        title->SetClass("toolbar-title", true);
        title->SetProperty("display", "none");
        auto* toolbar_title = toolbar->InsertBefore(std::move(title), toolbar->GetFirstChild());
        auto more = candidate->CreateElement("button");
        more->SetId(toolbar_overflow_id);
        more->SetClass("toolbar-more", true);
        more->SetClass("has-icon", true);
        more->SetInnerRML("<span class=\"focus-ring\" />" + glyph_markup("$(more_horiz)"));
        more->SetProperty("display", "none");
        auto* toolbar_more = toolbar->AppendChild(std::move(more));
        auto collections = p.collections;
        for (auto& [mount, collection] : collections) collection.attach(*candidate, mount, p.frame);
        auto status = p.status;
        auto breadcrumbs = p.breadcrumbs;
        for (auto& [mount, bc] : breadcrumbs) bc.attach(*candidate, mount, p.frame);
        auto overlays = p.overlays;
        for (auto& [oid, ov] : overlays) ov.attach(*candidate, oid, p.frame);
        auto action_bars = p.action_bars;
        for (auto& [mount, bar] : action_bars) bar.attach(*candidate, mount, p.frame);
        rail->SetClass("top", p.activity_position == ActivityBarPosition::Top);
        rail->SetClass("right", p.activity_position == ActivityBarPosition::Side && p.sidebar_position == SideBarPosition::Right);
        rail->SetClass("hidden", p.activity_position == ActivityBarPosition::Hidden);
        place(rail, p.rail, p.frame.framebuffer_scale);
        if (!p.rail_visible) rail->SetProperty("display", "none");
        place(toolbar, p.toolbar, p.frame.framebuffer_scale);
        if (!p.toolbar_visible) toolbar->SetProperty("display", "none");
        for (const char* event : {"click", "mousedown", "mouseover", "mouseout", "focus", "blur"})
            candidate->AddEventListener(event, &p);
        candidate->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        status.attach(*candidate, p.frame);
        p.context->Update();

        auto* old = std::exchange(p.document, candidate);
        candidate = nullptr;
        p.rail_element = rail;
        p.toolbar_element = toolbar;
        p.toolbar_title = toolbar_title;
        p.toolbar_more = toolbar_more;
        p.toolbar_fit_dirty = true;
        p.tooltip = tooltip;
        p.activity_element = activity_slot;
        p.buttons = std::move(buttons);
        p.activity_buttons = std::move(activity_buttons);
        p.headers = std::move(headers);
        p.title_bar = std::move(title_bar);
        p.sashes.clear();
        p.interactive_sashes.clear();
        p.last_sash_active_id.clear();
        p.last_sash_hovered_id.clear();
        p.sash_pointer = {};
        p.rail_placed_scale = 0;
        p.collections = std::move(collections);
        p.status = std::move(status);
        p.breadcrumbs = std::move(breadcrumbs);
        p.overlays = std::move(overlays);
        p.action_bars = std::move(action_bars);
        p.drop_marker = nullptr;
        p.drop_indicator = {};
        if (p.view_drag) p.view_drag->cancelled = true;
        if (p.container_drag) p.container_drag->cancelled = true;
        p.sash_controller.clear_active();
        p.hover = nullptr;
        p.focused = p.keyboard_navigation = false;
        p.commands.clear();
        if (old) old->Close();
        p.context->Update();
        bool labels_fitted = false;
        for (auto& [mount, header] : p.headers) labels_fitted |= header.fit_labels(p.frame.scale * p.frame.framebuffer_scale);
        if (labels_fitted) p.context->Update();
        p.fit_toolbar();
        p.sync_collection_rows();
        p.restore_button(previous_focus, keyboard, false);
        if (quick_pick_open()) p.document->SetClass("keyboard-navigation", false);
        p.document_head = std::move(document_head);
        p.stylesheet = std::move(css);
        p.error.clear();
        ++p.generation;
        return true;
    } catch (const std::exception& e) {
        p.system.loading = false;
        if (candidate) candidate->Close();
        p.context->Update();
        p.error = e.what();
        return false;
    }
}

void Workbench::update(const Frame& frame, const std::vector<ControlState>& states) {
    auto& p = *impl_;
    if (states.size() != p.states.size()) throw std::invalid_argument("Expected one state per workbench control");
    // A handoff whose menu did not open by the next frame ends the session.
    ++p.frames;
    if (p.menu_handoff && p.frames > *p.menu_handoff + 1 && !p.active_menu()) {
        p.menu_handoff.reset();
        p.leave_menu_bar();
    }
    const double width = double(frame.width) * frame.framebuffer_scale;
    const double height = double(frame.height) * frame.framebuffer_scale;
    const auto scale = frame.scale * frame.framebuffer_scale;
    if (frame.width < 0 || frame.height < 0 || frame.framebuffer_scale <= 0 || scale <= 0 ||
        !std::isfinite(scale) || std::max(width, height) > std::numeric_limits<int>::max())
        throw std::invalid_argument("Invalid workbench frame dimensions or scale");

    if (p.frame.light != frame.light || p.frame.contrast != frame.contrast) p.use_theme(frame);
    if (p.frame.contrast != frame.contrast) apply_contrast(*p.document, frame.contrast);
    if (p.frame.scale != frame.scale || p.frame.framebuffer_scale != frame.framebuffer_scale ||
        p.frame.blocked != frame.blocked || p.frame.light != frame.light ||
        p.frame.contrast != frame.contrast) p.toolbar_fit_dirty = true;
    if (p.frame.light != frame.light || p.frame.contrast != frame.contrast)
        for (auto& [mount, header] : p.headers) header.measured_scale = 0;
    if (p.frame.width != frame.width || p.frame.height != frame.height ||
        p.frame.scale != frame.scale || p.frame.framebuffer_scale != frame.framebuffer_scale ||
        p.frame.light != frame.light || p.frame.contrast != frame.contrast) {
        for (auto& [mount, header] : p.headers) header.placed_scale = 0;
        for (auto& [mount, bc] : p.breadcrumbs) bc.placed_scale = 0;
        for (auto& [id, ov] : p.overlays) ov.placed_scale = 0;
        for (auto& [mount, bar] : p.action_bars) bar.placed_scale = 0;
    }
    if (p.frame.framebuffer_scale != frame.framebuffer_scale) {
        place(p.rail_element, p.rail, frame.framebuffer_scale);
        place(p.toolbar_element, p.toolbar, frame.framebuffer_scale);
        for (auto& [mount, header] : p.headers) header.position(frame.framebuffer_scale);
    }
    if (p.frame.blocked != frame.blocked) {
        for (auto& [mount, collection] : p.collections) collection.set_blocked(frame.blocked);
        p.status.set_blocked(frame.blocked);
        p.sync_activity(frame.blocked);
        for (auto& [mount, header] : p.headers) header.sync(frame.blocked);
        for (auto& [mount, bc] : p.breadcrumbs) bc.sync(frame.blocked);
        for (auto& [oid, ov] : p.overlays) ov.sync(frame.blocked);
        for (auto& [mount, bar] : p.action_bars) bar.sync(frame.blocked);
    }
    p.frame = frame;
    p.context->SetDimensions({std::max(1, static_cast<int>(width)), std::max(1, static_cast<int>(height))});
    if (p.context->GetDensityIndependentPixelRatio() != scale) {
        p.context->SetDensityIndependentPixelRatio(scale);
        refresh_design_metrics(*p.document);
    }
    for (auto& [mount, collection] : p.collections) {
        collection.submitted = false;
        collection.position(frame.framebuffer_scale);
    }
    for (std::size_t i = 0; i < states.size(); ++i) {
        auto next = states[i];
        next.enabled = next.enabled && !frame.blocked;
        auto& last = p.states[i];
        auto* button = p.buttons[i];
        if (p.options.controls[i].section == Section::Toolbar &&
            (last.visible != next.visible || last.selected != next.selected)) p.toolbar_fit_dirty = true;
        apply_state(button, last, next);
        if (last.visible && !next.visible && button && p.context->GetFocusElement() == button) clear_focus();
        last.label = next.label;
        last.enabled = next.enabled;
        last.selected = next.selected;
        last.visible = next.visible;
    }
    p.context->Update();
    p.sync_collection_rows();
}

float Workbench::rail_width() const {
    if (impl_->activity_position != ActivityBarPosition::Side) return 0.f;
    return impl_->rail_element->GetBox().GetSize(Rml::BoxArea::Border).x / impl_->frame.framebuffer_scale;
}

void Workbench::set_activity_position(ActivityBarPosition position, SideBarPosition sidebar) {
    auto& p = *impl_;
    if (p.activity_position == position && p.sidebar_position == sidebar) return;
    p.activity_position = position;
    p.sidebar_position = sidebar;
    p.rail_element->SetClass("top", position == ActivityBarPosition::Top);
    p.rail_element->SetClass("right", position == ActivityBarPosition::Side && sidebar == SideBarPosition::Right);
    p.rail_element->SetClass("hidden", position == ActivityBarPosition::Hidden);
    p.rail_element->RemoveProperty("width");
    p.rail_element->RemoveProperty("height");
    p.rail_element->RemoveProperty("display");
    p.rail_visible = true;
    p.rail = {};
    p.rail_placed_scale = 0;
    p.context->Update();
}

void Workbench::set_activity(const std::vector<ActivityItem>& items) {
    auto& p = *impl_;
    if (!p.activity_element) throw std::runtime_error("Workspace activity slot is missing");
    const auto same_content = p.activity_supplied && p.activities.size() == items.size() &&
        std::equal(p.activities.begin(), p.activities.end(), items.begin(), [](const auto& old, const auto& next) {
            return old.id == next.id && old.glyph == next.glyph && old.badge == next.badge &&
                old.badge_alert == next.badge_alert;
        });
    const auto same_state = same_content &&
        std::equal(p.activities.begin(), p.activities.end(), items.begin(), [](const auto& old, const auto& next) {
            return old.title == next.title && old.selected == next.selected;
        });
    if (same_state) return;
    if (!same_content) {
        if (std::any_of(p.options.controls.begin(), p.options.controls.end(), [](const auto& control) {
                return control.section == Section::Activity;
            })) throw std::invalid_argument("Activity destinations share a slot with registered controls");
        std::unordered_set<std::string_view> ids;
        for (const auto& item : items)
            if (!valid_id(item.id) || !ids.insert(item.id).second || p.find_control(item.id))
                throw std::invalid_argument("Invalid or duplicate activity ID: " + item.id);
    }
    const bool restore = !same_content && p.focused && belongs_to(p.context->GetFocusElement(), p.activity_element);
    const auto previous = restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same_content) {
        if (restore) clear_focus();
        if (belongs_to(p.hover, p.activity_element)) p.hover = nullptr;
        p.activity_buttons = render_activity(p.activity_element, items, p.options);
    }
    p.activities = items;
    p.activity_supplied = true;
    p.sync_activity(p.frame.blocked);
    p.context->Update();
    if (restore && !p.restore_button(previous, keyboard)) focus_section(Section::Activity);
}

void Workbench::place_rail(float x, float y, float height) {
    place_rail({x, y, 0, height});
}

void Workbench::place_rail(const Rect& bounds) {
    auto& p = *impl_;
    const auto scale = p.frame.framebuffer_scale;
    if (same_rect(p.rail, bounds) && p.rail_placed_scale == scale) return;
    p.rail = bounds;
    if (bounds.width <= 0.f && bounds.height <= 0.f) {
        p.rail_visible = false;
        p.rail_element->SetProperty("display", "none");
        p.rail_element->RemoveProperty("width");
        p.rail_element->RemoveProperty("height");
        p.rail_placed_scale = scale;
        p.context->Update();
        return;
    }
    p.rail_visible = true;
    p.rail_element->RemoveProperty("display");
    if (p.activity_position == ActivityBarPosition::Side) {
        place(p.rail_element, {bounds.x, bounds.y, 0.f, bounds.height}, scale);
        p.rail_element->RemoveProperty("width");
    } else {
        place(p.rail_element, p.rail, scale);
    }
    p.context->Update();
    p.rail_placed_scale = scale;
}

float Workbench::place_toolbar(float x, float y, float width, std::string_view title, std::string_view overflow_label,
        bool overflow_actions) {
    set_toolbar_visible(true);
    auto& p = *impl_;
    if (p.toolbar.width != width || p.toolbar_caption != title || p.toolbar_more_label != overflow_label ||
            p.toolbar_extra_actions != overflow_actions) {
        p.toolbar_caption = title;
        p.toolbar_more_label = overflow_label;
        p.toolbar_extra_actions = overflow_actions;
        p.toolbar_fit_dirty = true;
    }
    p.toolbar = {x, y, width, 0};
    place(p.toolbar_element, p.toolbar, p.frame.framebuffer_scale);
    p.context->Update();
    p.fit_toolbar();
    return p.toolbar_element->GetBox().GetSize(Rml::BoxArea::Border).y / p.frame.framebuffer_scale;
}

const std::vector<std::string>& Workbench::toolbar_overflow() const { return impl_->overflowed_tools; }

void Workbench::set_toolbar_visible(bool visible) {
    auto& p = *impl_;
    if (p.toolbar_visible == visible) return;
    p.toolbar_visible = visible;
    if (visible) {
        p.toolbar_element->RemoveProperty("display");
    } else {
        p.toolbar_element->SetProperty("display", "none");
        auto* focus = p.context->GetFocusElement();
        if (belongs_to(focus, p.toolbar_element)) clear_focus();
        if (belongs_to(p.hover, p.toolbar_element)) p.hover = nullptr;
        p.tooltip->SetProperty("display", "none");
    }
    p.context->Update();
}

Rect Workbench::bounds(std::string_view id) const {
    const auto& p = *impl_;
    if (id == "tooltip") return p.button_bounds(p.tooltip);
    if (id == toolbar_title_id) return p.button_bounds(p.toolbar_title);
    if (id.rfind("toolbar-divider-", 0) == 0 && p.toolbar_element)
        return p.button_bounds(p.toolbar_element->GetOwnerDocument()->GetElementById(std::string(id)));
    if (auto* button = p.find_button(id)) return p.button_bounds(button);
    if (auto* item = p.status.element(id)) return p.button_bounds(item);
    for (const auto& [mount, collection] : p.collections) {
        const auto rect = collection.bounds(id, p.frame.framebuffer_scale);
        if (rect.width > 0 && rect.height > 0) return rect;
    }
    return {};
}

std::string command_center_control(CommandCenterAction action) {
    return view_mount_control_id(command_center_mount,
        view_header_id(ViewHeaderAction::Command, action == CommandCenterAction::QuickOpen ? quick_open : command_palette));
}

Rect Workbench::place_command_center(const Rect& slot, const CommandCenterLabels& labels,
        bool quick_open_enabled, bool palette_enabled) {
    auto& p = *impl_;
    if (!std::isfinite(slot.x) || !std::isfinite(slot.y) || !std::isfinite(slot.width) ||
            !std::isfinite(slot.height) || slot.width < 0 || slot.height < 0)
        throw std::invalid_argument("Invalid command center slot");
    p.top_bar_bottom = std::clamp(slot.y + slot.height, 0.f, static_cast<float>(p.frame.height));
    const auto scale = p.frame.scale;
    const float height = design_metric(*p.document, "--size-control") * scale;
    if (slot.width < command_center_min_width * scale || slot.height < height) {
        hide_view_header(command_center_mount);
        return {};
    }
    const float width = std::min(slot.width, std::max(command_center_min_width * scale,
        std::min(p.frame.width * command_center_share, command_center_max_dp * scale)));
    const bool compact = width < command_center_compact_dp * scale;
    const float x = std::clamp((p.frame.width - width) / 2, slot.x, slot.x + (slot.width - width));
    const float y = slot.y + (slot.height - height) / 2;
    std::vector<ViewHeaderItem> items;
    items.reserve(2);
    items.emplace_back(ViewHeaderAction::Command, quick_open, std::string(labels.quick_open), 0, false, quick_open_enabled);
    items.emplace_back(ViewHeaderAction::Command, command_palette, std::string(labels.command_palette), 0, false, palette_enabled);
    if (compact) items.front().glyph = labels.compact_search;
    items.back().glyph = "$(chevron_right)";
    place_view_header(items, x, y, width, slot.y + slot.height - y, command_center_mount);
    // The search part shows a search icon before its label. A rebuilt header writes the label alone, so the icon goes
    // back in whenever it is missing.
    auto* search = p.headers.find(command_center_mount)->second.buttons.front();
    if (!search->GetNumChildren() || !search->GetChild(0)->IsClassSet("icon")) {
        search->SetClass("command-center-search", true);
        const auto label = compact && !labels.compact_search.empty() ? labels.compact_search : labels.quick_open;
        search->SetInnerRML(label_markup("$(search)") + escaped(label));
        p.context->Update();
    }
    return view_header_bounds(command_center_mount);
}

std::string title_bar_control(std::string_view control) {
    return std::string(title_bar_id) + "-" + std::string(control);
}

std::string menu_bar_title(std::string_view menu) {
    return "workbench-menu-bar-" + std::string(menu);
}

float Workbench::place_title_bar(const TitleBarContent& content,
        const std::function<std::string(std::string_view)>& translate) {
    auto& p = *impl_;
    auto& bar = p.title_bar;
    // Unknown icons and controls throw before any state changes.
    glyph_markup(content.app_icon);
    std::unordered_set<std::string_view> layout_ids;
    for (const auto& id : content.layout_controls) {
        if (!p.find_control(id)) throw std::invalid_argument("Unknown title bar layout control: " + id);
        if (!layout_ids.insert(id).second) throw std::invalid_argument("Duplicate title bar control: " + id);
    }
    std::unordered_set<std::string_view> menu_ids;
    for (const auto& menu : content.menus) {
        if (!valid_id(menu.id) || menu.title.empty() || menu.surface.empty())
            throw std::invalid_argument("Invalid menu bar menu: " + menu.id);
        if (!menu_ids.insert(menu.id).second) throw std::invalid_argument("Duplicate menu bar menu: " + menu.id);
    }
    const auto text = [&](const char* source) { return translate ? translate(source) : std::string(source); };
    const bool custom = p.title_frame && p.title_frame->active();
    const bool maximized = custom && p.title_frame->maximized();
    if (bar.app_glyph != content.app_icon) {
        bar.app_glyph = content.app_icon;
        bar.show_app_icon();
    }
    const auto same_menu = [](const MenuBarMenu& a, const MenuBarMenu& b) {
        return a.id == b.id && a.title == b.title && a.surface == b.surface;
    };
    auto application_label = text("Application Menu");
    if (bar.application_label != application_label || bar.menus.size() != content.menus.size() ||
            !std::equal(bar.menus.begin(), bar.menus.end(), content.menus.begin(), same_menu)) {
        if (p.focused && belongs_to(p.context->GetFocusElement(), bar.menubar)) clear_focus();
        if (belongs_to(p.hover, bar.menubar)) p.hover = nullptr;
        p.menu_request.reset();
        bar.menus = content.menus;
        bar.application_label = std::move(application_label);
        bar.rebuild_menus();
        if (auto* session = p.active_menu()) {
            const auto found = std::find_if(bar.menus.begin(), bar.menus.end(), [&](const auto& menu) {
                return menu.id == session->id && menu.surface == session->surface;
            });
            if (!session->id.empty() && found == bar.menus.end()) close_quick_pick();
            else {
                session->menu = static_cast<std::size_t>(found - bar.menus.begin());
                bar.set_open(session->menu);
            }
        }
        // Styled now, the new titles stack in document order under a pointer that rests on them.
        p.document->UpdateDocument();
    }
    if (!p.active_menu()) bar.set_open({});
    if (bar.layout_ids != content.layout_controls) {
        if (p.focused && bar.layout && belongs_to(p.context->GetFocusElement(), bar.layout)) clear_focus();
        if (belongs_to(p.hover, bar.layout)) p.hover = nullptr;
        bar.layout_ids = content.layout_controls;
        bar.rebuild_layout(p.options, p.states);
    } else bar.sync_layout(p.options, p.states);
    if (bar.window_controls != custom) {
        bar.window_controls = custom;
        bar.window_group->SetClass("hidden", !custom);
    }
    bar.set_maximized(maximized);
    bar.set_labels({text("Minimize"), text(maximized ? "Restore" : "Maximize"), text("Close")});
    bar.maximize->SetClass("hover", custom && p.title_frame->maximize_hovered());
    if (!bar.visible) {
        bar.root->RemoveProperty("display");
        bar.visible = true;
    }
    bar.width = static_cast<float>(p.frame.width);
    set_px(bar.root, "width", bar.width * p.frame.framebuffer_scale);
    p.context->Update();

    const float height = p.element_bounds(bar.root).height;
    // The parts at the right keep their width. The menu titles collapse when they would leave the command center
    // less than its minimum width.
    float right = static_cast<float>(p.frame.width);
    for (auto* group : {bar.layout, bar.window_group}) right -= p.element_bounds(group).width;
    if (!bar.menus.empty()) {
        const float ratio = p.frame.scale * p.frame.framebuffer_scale;
        if (bar.collapsed && bar.expanded_scale != ratio) {
            bar.show_collapsed(false);
            p.context->Update();
        }
        const auto titles = p.element_bounds(bar.menubar);
        // The titles keep their width in a narrow bar, so the last one's edge measures them all.
        if (!bar.collapsed) {
            const auto last = p.element_bounds(bar.menu_titles.back());
            bar.expanded_width = last.x + last.width - titles.x;
            bar.expanded_scale = ratio;
        }
        const bool collapse = right - (titles.x + bar.expanded_width) < command_center_min_width * p.frame.scale;
        if (collapse != bar.collapsed) {
            const auto focused_menu = p.focused_menu();
            bar.show_collapsed(collapse);
            p.context->Update();
            if (focused_menu) p.focus_button(bar.shown_title(*focused_menu < bar.menus.size() ? *focused_menu : 0));
        }
    }
    const auto app = p.element_bounds(bar.app_icon);
    const auto titles = p.element_bounds(bar.menubar);
    const float left = titles.width > 0 ? titles.x + titles.width : app.width > 0 ? app.x + app.width : 0.f;
    const auto center = place_command_center({left, 0, std::max(0.f, right - left), height}, content.labels,
        content.quick_open_enabled, content.palette_enabled);
    if (custom) {
        // On Windows a GLFW window's coordinates are client pixels, so the bounds serve the frame unchanged.
        TitleBarGeometry geometry;
        geometry.bar_height = height;
        geometry.minimize = p.element_bounds(bar.minimize);
        geometry.maximize = p.element_bounds(bar.maximize);
        geometry.close = p.element_bounds(bar.close);
        if (center.width > 0) geometry.interactive.push_back(center);
        for (auto* button : bar.layout_buttons) geometry.interactive.push_back(p.element_bounds(button));
        for (std::size_t i = 0; i <= bar.menu_titles.size(); ++i) {
            const auto title = p.button_bounds(bar.menu_title(i));
            if (title.width > 0) geometry.interactive.push_back(title);
        }
        p.title_frame->set_geometry(std::move(geometry));
        p.title_frame->set_dark(
            p.theme_type == ColorThemeType::Dark || p.theme_type == ColorThemeType::HighContrastDark);
    }
    return height;
}

std::optional<MenuBarRequest> Workbench::take_menu_bar_request() {
    auto& p = *impl_;
    auto pending = std::exchange(p.menu_request, std::nullopt);
    if (!pending) return {};
    return std::move(pending->second);
}

bool Workbench::open_menu_bar_menu(const MenuBarRequest& request, QuickPickPrompt prompt) {
    auto& p = *impl_;
    const auto& bar = p.title_bar;
    const auto index = [&]() -> std::optional<std::size_t> {
        if (!bar.visible || bar.menus.empty() || p.frame.blocked) return {};
        if (request.menu.empty()) {
            if (request.surface != menu_bar_surface) return {};
            return bar.menus.size();
        }
        const auto found = std::find_if(bar.menus.begin(), bar.menus.end(),
            [&](const auto& menu) { return menu.id == request.menu; });
        if (found == bar.menus.end() || found->surface != request.surface) return {};
        return static_cast<std::size_t>(found - bar.menus.begin());
    }();
    if (!index || p.button_bounds(bar.shown_title(*index)).width <= 0) {
        // A menu that cannot open ends the session it was handed.
        if (std::exchange(p.menu_handoff, std::nullopt) && !p.active_menu()) p.leave_menu_bar();
        return false;
    }
    p.menu_handoff.reset();
    prompt.presentation = QuickPickPresentation::Menu;
    p.open_picker(prompt, request.keyboard);
    p.menu_session = Impl::MenuSession{*index, p.picker_session, request.menu, request.surface};
    p.title_bar.set_open(index);
    return true;
}

bool Workbench::focus_menu_bar() {
    auto& p = *impl_;
    if (quick_pick_open() || !p.title_bar.visible || p.title_bar.menus.empty()) return false;
    const bool entering = !p.focused_menu();
    Impl::MenuReturn saved{p.focused ? std::string(focused_control()) : std::string(), p.keyboard_navigation};
    if (!p.focus_button(p.title_bar.shown_title(0))) return false;
    if (entering) {
        p.menu_return = std::move(saved);
        p.menu_bar_return = false;
    }
    return true;
}

bool Workbench::menu_bar_focused() const { return impl_->focused_menu().has_value(); }

bool Workbench::take_menu_bar_return() { return std::exchange(impl_->menu_bar_return, false); }

std::vector<CommandCenterAction> Workbench::take_command_center_actions() {
    std::vector<CommandCenterAction> result;
    for (const auto& command : take_view_commands(command_center_mount)) {
        if (command == view_header_id(ViewHeaderAction::Command, quick_open)) result.push_back(CommandCenterAction::QuickOpen);
        else if (command == view_header_id(ViewHeaderAction::Command, command_palette)) result.push_back(CommandCenterAction::CommandPalette);
    }
    return result;
}

void Workbench::place_status_bar(const Rect& slot, const StatusBarSnapshot& snapshot) {
    auto& p = *impl_;
    p.status.validate(snapshot, slot);
    const bool changing = !p.status.same_structure(snapshot) || slot.width <= 0 || slot.height <= 0;
    const auto previous = changing && status_bar_focused() ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!previous.empty()) clear_focus();
    if (changing && p.status.owns(p.hover)) p.hover = nullptr;
    p.status.present(snapshot, slot, p.frame);
    if (!previous.empty()) p.restore_button(previous, keyboard);
}

std::vector<StatusInvocation> Workbench::take_status_actions() { return impl_->status.take_actions(); }

bool Workbench::focus_status_bar() { return impl_->focus_button(impl_->status.first_action()); }

bool Workbench::status_bar_focused() const {
    const auto& p = *impl_;
    return p.focused && p.status.owns(p.context->GetFocusElement());
}

bool Workbench::contains(float x, float y) const {
    const auto& p = *impl_;
    const auto hit = [=](const Rect& box) { return point_in(box, x, y); };
    for (std::size_t i = 0; i < p.buttons.size(); ++i) {
        if (p.visible(i) && hit(p.button_bounds(p.buttons[i]))) return true;
    }
    if (p.activity_supplied && hit(p.element_bounds(p.activity_element))) return true;
    if (hit(p.button_bounds(p.toolbar_title)) || hit(p.button_bounds(p.toolbar_more))) return true;
    if (p.title_bar.visible && hit(p.element_bounds(p.title_bar.root))) return true;
    if (hit(p.status.bounds(p.frame.framebuffer_scale))) return true;
    for (const auto& [mount, header] : p.headers)
        if (header.visible && hit(p.element_bounds(header.root))) return true;
    for (const auto& [mount, bc] : p.breadcrumbs)
        if (bc.visible && hit(p.element_bounds(bc.root))) return true;
    for (const auto& [oid, ov] : p.overlays)
        if (ov.visible && hit(p.element_bounds(ov.root))) return true;
    for (const auto& [mount, bar] : p.action_bars)
        if (bar.visible && hit(p.element_bounds(bar.root))) return true;
    for (const auto& [mount, list] : p.sash_controller.mounts())
        for (const auto& sash : list)
            if (sash.enabled && hit(sash.hit_rect)) return true;
    return std::any_of(p.collections.begin(), p.collections.end(), [&](const auto& entry) {
        return hit(entry.second.bounds(p.frame.framebuffer_scale));
    });
}

float Workbench::place_view_header(const std::vector<ViewHeaderItem>& all_items, float x, float y, float width,
        float maximum_height, std::string_view mount, bool compact, std::optional<ViewArea> area) {
    auto& p = *impl_;
    if (all_items.empty()) { hide_view_header(mount); return 0; }
    // An unknown icon throws before any state changes, so the mount never pairs new items with old buttons.
    for (const auto& item : all_items) glyph_markup(item.glyph);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || width <= 0 ||
        !std::isfinite(maximum_height) || maximum_height < 0 || (!mount.empty() && !valid_id(mount)))
        throw std::invalid_argument("Invalid view header placement");
    std::vector<ViewHeaderItem> items, menu;
    for (const auto& item : all_items) (item.menu_entry ? menu : items).push_back(item);
    if (items.empty()) { hide_view_header(mount); return 0; }
    auto at = p.headers.find(mount);
    const bool inserted = at == p.headers.end();
    if (inserted) at = p.headers.try_emplace(std::string(mount)).first;
    auto& header = at->second;
    if (inserted) {
        try { header.attach(*p.document, mount, p.frame); }
        catch (...) { p.headers.erase(at); throw; }
    }
    const bool panel = area == ViewArea::Panel;
    if (header.panel != panel) {
        header.panel = panel;
        header.root->SetClass("panel", panel);
    }
    header.menu = std::move(menu);
    const auto same_content = header.items.size() == items.size() &&
        std::equal(header.items.begin(), header.items.end(), items.begin(), [](const auto& previous, const auto& next) {
            return previous.id == next.id && previous.title == next.title && previous.row == next.row &&
                previous.glyph == next.glyph;
        });
    const auto same_state = same_content &&
        std::equal(header.items.begin(), header.items.end(), items.begin(), [](const auto& previous, const auto& next) {
            return previous.enabled == next.enabled && previous.selected == next.selected &&
                previous.draggable == next.draggable && previous.expanded == next.expanded &&
                previous.editor == next.editor && previous.pinned == next.pinned &&
                previous.dirty == next.dirty && previous.disabled_reason == next.disabled_reason &&
                previous.first_section == next.first_section && previous.single_view() == next.single_view();
        });
    const float scale = p.frame.scale * p.frame.framebuffer_scale;
    const bool fit = !same_state || header.compact != compact || header.box.width != width ||
        header.maximum_height != maximum_height || header.measured_scale != scale || !header.visible;
    if (same_state && !fit && header.visible && header.box.x == x && header.box.y == y &&
            header.placed_scale == p.frame.framebuffer_scale) {
        p.sync_view_menu(*this, mount);
        return header.cached_height;
    }
    const bool restore_focus = fit && view_header_focused(mount);
    const std::string previous_focus = restore_focus ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same_content) {
        if (restore_focus) clear_focus();
        if (belongs_to(p.hover, header.root)) p.hover = nullptr;
        header.items = std::move(items);
        header.rebuild(mount, p.frame.blocked);
    } else if (!same_state) {
        header.items = std::move(items);
        header.sync(p.frame.blocked);
    }
    if (!header.visible) {
        header.root->RemoveProperty("display");
        header.visible = true;
    }
    if (header.compact != compact) header.root->SetClass("compact", compact);
    header.compact = compact;
    if (fit)
        for (auto* button : header.buttons) button->SetClass("overflowed", false);
    header.box = {x, y, width, 0};
    header.maximum_height = maximum_height;
    header.position(p.frame.framebuffer_scale);
    p.context->Update();
    if (fit) {
        header.measured_scale = scale;
        if (header.fit_labels(scale)) p.context->Update();
    }
    if (restore_focus && (p.context->GetFocusElement() == nullptr ||
            p.context->GetFocusElement()->GetId() != previous_focus ||
            !p.context->GetFocusElement()->IsVisible(true)) &&
            !p.restore_button(previous_focus, keyboard)) {
        const auto overflow = view_mount_control_id(mount, view_header_id(ViewHeaderAction::Overflow, {}));
        if (!p.restore_button(overflow, keyboard)) focus_view_header(mount);
    }
    header.placed_scale = p.frame.framebuffer_scale;
    header.cached_height = p.element_bounds(header.root).height;
    p.sync_view_menu(*this, mount);
    return header.cached_height;
}

void Workbench::place_view_sashes(std::string_view mount, const std::vector<Rect>& boxes) {
    auto& p = *impl_;
    auto at = p.sashes.find(mount);
    if (boxes.empty() && at == p.sashes.end()) return;
    if (at == p.sashes.end()) at = p.sashes.try_emplace(std::string(mount)).first;
    auto& elements = at->second;
    while (elements.size() > boxes.size()) {
        p.document->RemoveChild(elements.back());
        elements.pop_back();
    }
    while (elements.size() < boxes.size()) {
        auto sash = p.document->CreateElement("div");
        sash->SetClass("workbench-view-sash", true);
        elements.push_back(p.document->AppendChild(std::move(sash)));
    }
    for (std::size_t i = 0; i < boxes.size(); ++i) place(elements[i], boxes[i], p.frame.framebuffer_scale);
    if (elements.empty()) p.sashes.erase(at);
    p.context->Update();
}

void Workbench::set_view_sash_state(std::string_view mount, std::optional<std::size_t> hovered,
        std::optional<std::size_t> active) {
    const auto at = impl_->sashes.find(mount);
    if (at == impl_->sashes.end()) return;
    bool changed = false;
    for (std::size_t i = 0; i < at->second.size(); ++i) {
        auto* element = at->second[i];
        if (element->IsClassSet("hovered") == (hovered == i) && element->IsClassSet("active") == (active == i)) continue;
        element->SetClass("hovered", hovered == i);
        element->SetClass("active", active == i);
        changed = true;
    }
    if (changed) impl_->context->Update();
}

void Workbench::set_view_drop_zones(std::vector<ViewDropZone> zones) {
    impl_->view_drop_zones = std::move(zones);
}

void Workbench::set_container_drop_zones(std::vector<ContainerDropZone> zones) {
    impl_->container_drop_zones = std::move(zones);
}

void Workbench::set_editor_drop_zones(std::vector<EditorDropZone> zones) {
    impl_->editor_drop_zones = std::move(zones);
}

bool Workbench::view_drag_active() const {
    return impl_->view_drag.has_value() || impl_->container_drag.has_value();
}
Rect Workbench::view_drop_indicator() const { return impl_->drop_indicator; }

std::optional<ViewPlacement> Workbench::take_view_placement() {
    return std::exchange(impl_->pending_placement, {});
}

std::optional<ContainerPlacement> Workbench::take_container_placement() {
    return std::exchange(impl_->pending_container_placement, {});
}

void Workbench::place_sashes(std::string_view mount, const std::vector<SashDescriptor>& sashes) {
    auto& p = *impl_;
    const auto& mounts = p.sash_controller.mounts();
    const auto previous = mounts.find(mount);
    const bool same = previous == mounts.end() ? sashes.empty() :
        std::equal(previous->second.begin(), previous->second.end(), sashes.begin(), sashes.end(),
            [](const auto& a, const auto& b) {
                return a.id == b.id && a.orientation == b.orientation && a.enabled == b.enabled &&
                    same_rect(a.hit_rect, b.hit_rect) && same_rect(a.line_rect, b.line_rect);
            });
    auto at = p.interactive_sashes.find(mount);
    const float scale = p.frame.framebuffer_scale;
    if (same && at != p.interactive_sashes.end() &&
        at->second.scale == scale && at->second.elements.size() == sashes.size()) return;
    const bool same_ids = previous != mounts.end() &&
        std::equal(previous->second.begin(), previous->second.end(), sashes.begin(), sashes.end(),
            [](const auto& a, const auto& b) { return a.id == b.id; });
    if (!same) p.sash_controller.set_sashes(mount, sashes);
    if (sashes.empty() && at == p.interactive_sashes.end()) return;
    if (at == p.interactive_sashes.end()) at = p.interactive_sashes.try_emplace(std::string(mount)).first;
    const bool resized = at->second.elements.size() != sashes.size();
    auto& elements = at->second.elements;
    while (elements.size() > sashes.size()) {
        p.document->RemoveChild(elements.back());
        elements.pop_back();
    }
    while (elements.size() < sashes.size()) {
        auto sash = p.document->CreateElement("div");
        sash->SetClass("workbench-sash", true);
        elements.push_back(p.document->AppendChild(std::move(sash)));
    }
    for (std::size_t i = 0; i < sashes.size(); ++i) {
        elements[i]->SetClass("horizontal", sashes[i].orientation == Orientation::Horizontal);
        elements[i]->SetClass("vertical", sashes[i].orientation == Orientation::Vertical);
        place(elements[i], sashes[i].line_rect, scale);
    }
    at->second.scale = scale;
    if (elements.empty()) p.interactive_sashes.erase(at);
    p.sync_sash_classes(resized || !same_ids);
    p.context->Update();
}

std::vector<SashDelta> Workbench::take_sash_deltas() {
    return impl_->sash_controller.take_deltas();
}

bool Workbench::sash_active() const {
    return impl_->sash_controller.active();
}

SashCursor Workbench::sash_cursor() const {
    return impl_->sash_controller.cursor();
}

float Workbench::place_breadcrumbs(std::string_view mount, const Rect& slot, const std::vector<BreadcrumbItem>& items) {
    auto& p = *impl_;
    if (items.empty() || slot.width <= 0.f || slot.height <= 0.f) {
        hide_breadcrumbs(mount);
        return 0.f;
    }
    auto at = p.breadcrumbs.find(mount);
    const bool inserted = at == p.breadcrumbs.end();
    if (inserted) at = p.breadcrumbs.try_emplace(std::string(mount)).first;
    auto& bc = at->second;
    if (inserted) {
        try { bc.attach(*p.document, mount, p.frame); }
        catch (...) { p.breadcrumbs.erase(at); throw; }
    }
    const bool same = bc.items.size() == items.size() &&
        std::equal(bc.items.begin(), bc.items.end(), items.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.label == b.label && a.detail == b.detail && a.enabled == b.enabled;
        });
    if (same && bc.visible && same_rect(bc.box, slot) &&
        bc.placed_scale == p.frame.framebuffer_scale && bc.last_blocked == p.frame.blocked)
        return bc.cached_height;
    if (!same) {
        if (belongs_to(p.hover, bc.root)) p.hover = nullptr;
        bc.items = items;
        bc.rebuild(mount, p.frame.blocked);
    }
    if (!bc.visible) {
        bc.root->RemoveProperty("display");
        bc.visible = true;
    }
    bc.box = slot;
    place(bc.root, slot, p.frame.framebuffer_scale);
    p.context->Update();
    bc.placed_scale = p.frame.framebuffer_scale;
    bc.last_blocked = p.frame.blocked;
    bc.cached_height = p.element_bounds(bc.root).height;
    return bc.cached_height;
}

void Workbench::hide_breadcrumbs(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.breadcrumbs.find(mount);
    if (at == p.breadcrumbs.end() || !at->second.visible) return;
    if (belongs_to(p.context->GetFocusElement(), at->second.root)) clear_focus();
    if (belongs_to(p.hover, at->second.root)) p.hover = nullptr;
    at->second.visible = false;
    at->second.placed_scale = 0;
    at->second.activated.reset();
    at->second.root->SetProperty("display", "none");
    p.context->Update();
}

std::optional<std::string> Workbench::take_breadcrumb_activation(std::string_view mount) {
    const auto at = impl_->breadcrumbs.find(mount);
    if (at == impl_->breadcrumbs.end()) return {};
    return std::exchange(at->second.activated, {});
}

Rect Workbench::place_overlay(const OverlayWidgetSpec& spec, const Rect& viewport) {
    auto& p = *impl_;
    if (spec.id.empty() || viewport.width <= 0.f || viewport.height <= 0.f) {
        hide_overlay(spec.id);
        return {};
    }
    auto [at, inserted] = p.overlays.try_emplace(spec.id);
    auto& ov = at->second;
    if (inserted) {
        try { ov.attach(*p.document, spec.id, p.frame); }
        catch (...) { p.overlays.erase(at); throw; }
    }
    const bool same_actions = ov.spec.actions.size() == spec.actions.size() &&
        std::equal(ov.spec.actions.begin(), ov.spec.actions.end(), spec.actions.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.label == b.label && a.primary == b.primary && a.enabled == b.enabled;
        });
    const bool same = ov.spec.title == spec.title && ov.spec.message == spec.message &&
        ov.spec.severity == spec.severity && ov.spec.dismissible == spec.dismissible && same_actions;
    if (same && ov.visible && same_rect(ov.viewport, viewport) && ov.spec.anchor == spec.anchor &&
        same_rect(ov.spec.explicit_rect, spec.explicit_rect) &&
        ov.placed_scale == p.frame.framebuffer_scale && ov.last_blocked == p.frame.blocked)
        return ov.cached_bounds;
    if (!same) {
        if (belongs_to(p.hover, ov.root)) p.hover = nullptr;
        ov.spec = spec;
        ov.rebuild(p.frame.blocked);
    } else {
        ov.spec.anchor = spec.anchor;
        ov.spec.explicit_rect = spec.explicit_rect;
    }
    if (!ov.visible) {
        ov.root->RemoveProperty("display");
        ov.visible = true;
    }
    ov.viewport = viewport;
    p.context->Update();
    ov.position(p.frame.scale, p.frame.framebuffer_scale);
    p.context->Update();
    ov.placed_scale = p.frame.framebuffer_scale;
    ov.last_blocked = p.frame.blocked;
    ov.cached_bounds = p.element_bounds(ov.root);
    return ov.cached_bounds;
}

void Workbench::hide_overlay(std::string_view id) {
    auto& p = *impl_;
    const auto at = p.overlays.find(id);
    if (at == p.overlays.end() || !at->second.visible) return;
    if (belongs_to(p.context->GetFocusElement(), at->second.root)) clear_focus();
    if (belongs_to(p.hover, at->second.root)) p.hover = nullptr;
    at->second.visible = false;
    at->second.placed_scale = 0;
    at->second.root->SetProperty("display", "none");
    p.context->Update();
}

std::optional<OverlayEvent> Workbench::take_overlay_event() {
    return std::exchange(impl_->pending_overlay_event, {});
}

bool Workbench::overlay_contains(float x, float y) const {
    const auto& p = *impl_;
    for (const auto& [oid, ov] : p.overlays)
        if (ov.visible && point_in(p.element_bounds(ov.root), x, y)) return true;
    return false;
}

float Workbench::place_action_bar(std::string_view mount, const Rect& slot, const std::vector<ActionBarItem>& items) {
    auto& p = *impl_;
    if (items.empty() || slot.width <= 0.f || slot.height <= 0.f) {
        hide_action_bar(mount);
        return 0.f;
    }
    for (const auto& item : items) glyph_markup(item.glyph);
    auto at = p.action_bars.find(mount);
    const bool inserted = at == p.action_bars.end();
    if (inserted) at = p.action_bars.try_emplace(std::string(mount)).first;
    auto& bar = at->second;
    if (inserted) {
        try { bar.attach(*p.document, mount, p.frame); }
        catch (...) { p.action_bars.erase(at); throw; }
    }
    const bool same = bar.items.size() == items.size() &&
        std::equal(bar.items.begin(), bar.items.end(), items.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.label == b.label && a.glyph == b.glyph &&
                a.disabled_reason == b.disabled_reason && a.enabled == b.enabled && a.selected == b.selected;
        });
    if (same && bar.visible && same_rect(bar.box, slot) &&
        bar.placed_scale == p.frame.framebuffer_scale && bar.last_blocked == p.frame.blocked)
        return bar.cached_height;
    if (!same) {
        if (belongs_to(p.hover, bar.root)) p.hover = nullptr;
        bar.items = items;
        bar.rebuild(mount, p.frame.blocked);
    }
    if (!bar.visible) {
        bar.root->RemoveProperty("display");
        bar.visible = true;
    }
    bar.box = slot;
    place(bar.root, slot, p.frame.framebuffer_scale);
    p.context->Update();
    bar.placed_scale = p.frame.framebuffer_scale;
    bar.last_blocked = p.frame.blocked;
    bar.cached_height = p.element_bounds(bar.root).height;
    return bar.cached_height;
}

void Workbench::hide_action_bar(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.action_bars.find(mount);
    if (at == p.action_bars.end() || !at->second.visible) return;
    if (belongs_to(p.context->GetFocusElement(), at->second.root)) clear_focus();
    if (belongs_to(p.hover, at->second.root)) p.hover = nullptr;
    at->second.visible = false;
    at->second.placed_scale = 0;
    at->second.commands.clear();
    at->second.root->SetProperty("display", "none");
    p.context->Update();
}

std::vector<std::string> Workbench::take_action_bar_commands(std::string_view mount) {
    const auto at = impl_->action_bars.find(mount);
    if (at == impl_->action_bars.end()) return {};
    return std::exchange(at->second.commands, {});
}

bool Workbench::focus_view_tab(std::string_view view) {
    auto& p = *impl_;
    for (const bool section : {true, false}) for (const auto& [mount, header] : p.headers) if (header.visible) {
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            if (item.view_tab() == view && item.stack_section() == section && (section || item.selected) &&
                    p.focus_button(header.buttons[i])) return true;
        }
    }
    // A view without a tab of its own focuses the selected container tab that stands for it.
    for (const auto& [mount, header] : p.headers) if (header.visible)
        for (std::size_t i = 0; i < header.items.size(); ++i)
            if (header.items[i].selected && header.items[i].single_view() == view && p.focus_button(header.buttons[i]))
                return true;
    return false;
}

void Workbench::hide_view_header(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible) return;
    auto& header = at->second;
    if (view_header_focused(mount)) clear_focus();
    if (belongs_to(p.hover, header.root)) p.hover = nullptr;
    if (p.view_menu && p.view_menu->mount == mount) {
        if (p.view_menu_live()) close_quick_pick();
        p.view_menu.reset();
    }
    header.menu.clear();
    header.menu_refused = false;
    header.visible = false;
    header.placed_scale = 0;
    header.commands.clear();
    header.root->SetProperty("display", "none");
    p.context->Update();
}

Rect Workbench::view_header_bounds(std::string_view mount) const {
    const auto at = impl_->headers.find(mount);
    return at != impl_->headers.end() && at->second.visible ? impl_->element_bounds(at->second.root) : Rect{};
}

std::vector<std::string> Workbench::take_view_commands(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end()) return {};
    auto& header = at->second;
    // The view menu's choice arrives as its entry's ID, and a dismissal as its Menu item's ID, which closes the menu.
    if (p.view_menu && p.view_menu->mount == mount && p.view_menu_live())
        if (auto result = p.quick_pick->take_result()) {
            close_quick_pick();
            const bool overflow = std::exchange(p.view_menu, std::nullopt)->overflow;
            const auto anchor = std::find_if(header.items.begin(), header.items.end(),
                [](const auto& item) { return item.is_menu() && !item.is_overflow() && item.selected; });
            if (!result->dismissed()) header.commands.push_back(result->id);
            else if (!overflow && anchor != header.items.end()) header.commands.push_back(anchor->id);
            if (!overflow) header.menu_refused = true;
        }
    return std::exchange(header.commands, {});
}

bool Workbench::open_view_header_overflow(std::string_view mount) {
    auto& p = *impl_;
    p.release_stale_view_menu();
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible || p.frame.blocked || quick_pick_open() || p.view_menu)
        return false;
    const auto& header = at->second;
    const auto more = std::find_if(header.items.begin(), header.items.end(),
        [](const auto& item) { return item.is_overflow(); });
    if (more == header.items.end()) return false;
    const auto box = p.button_bounds(header.buttons[static_cast<std::size_t>(more - header.items.begin())]);
    const auto entries = overflow_entries(header);
    if (box.width <= 0 || box.height <= 0 || entries.empty()) return false;
    open_quick_pick({more->title, {}, QuickPickPresentation::Menu});
    if (!quick_pick_open()) return false;
    p.view_menu = Impl::ViewMenu{std::string(mount), p.picker_session, true};
    p.place_choices(entries, {0, 0, static_cast<float>(p.frame.width), static_cast<float>(p.frame.height)}, box);
    return true;
}

std::vector<EditorTabGesture> Workbench::take_editor_tab_gestures() {
    return std::exchange(impl_->editor_gestures, {});
}

bool Workbench::focus_view_header(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible) return false;
    const auto& header = at->second;
    // The selected view tab comes first, then the selected container tab, then any control.
    for (const int pass : {0, 1, 2}) {
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            const bool view = !item.view_tab().empty() || !item.editor_tab().empty();
            const bool wanted = pass == 2 || (item.selected && (pass == 0 ? view : !item.container_tab().empty()));
            if (!item.is_title() && wanted && p.focus_button(header.buttons[i])) return true;
        }
    }
    return false;
}

bool Workbench::view_header_focused(std::string_view mount) const {
    const auto& p = *impl_;
    const auto at = p.headers.find(mount);
    return p.focused && at != p.headers.end() && at->second.visible &&
        belongs_to(p.context->GetFocusElement(), at->second.root);
}

void Workbench::place_collection(const CollectionSnapshot& snapshot, const Rect& box, std::string_view mount,
        std::optional<ViewArea> area) {
    auto& p = *impl_;
    auto& view = p.collection_mount(mount);
    const bool restyled = view.use_area(area);
    view.present(snapshot, box, p.frame, p.keyboard_navigation);
    if (restyled) p.context->Update();
    p.submit_collection_accessibility(view);
}

void Workbench::place_collection(std::shared_ptr<const CollectionSnapshot> snapshot, const Rect& box,
        std::string_view mount, std::optional<ViewArea> area) {
    auto& p = *impl_;
    auto& view = p.collection_mount(mount);
    const bool restyled = view.use_area(area);
    view.present(std::move(snapshot), box, p.frame, p.keyboard_navigation);
    if (restyled) p.context->Update();
    p.submit_collection_accessibility(view);
}

void Workbench::hide_collection(std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    if (at == impl_->collections.end()) return;
    if (collection_focused(mount)) clear_focus();
    at->second.hide();
}

void Workbench::finish_collections() {
    impl_->collection_requests.clear();
    for (const auto& [mount, collection] : impl_->collections)
        if (!collection.submitted) hide_collection(mount);
}

Rect Workbench::collection_bounds(std::string_view mount) const {
    const auto& p = *impl_;
    const auto at = p.collections.find(mount);
    return at == p.collections.end() ? Rect{} : at->second.bounds(p.frame.framebuffer_scale);
}

CollectionViewport Workbench::collection_viewport(std::string_view mount) const {
    const auto at = impl_->collections.find(mount);
    return at == impl_->collections.end() ? CollectionViewport{} : at->second.viewport();
}

std::string_view Workbench::collection_selection(std::string_view mount) const {
    const auto at = impl_->collections.find(mount);
    return at == impl_->collections.end() ? std::string_view{} : at->second.selection();
}

bool Workbench::select_collection_row(std::string_view row, std::string_view mount, bool reveal) {
    const auto at = impl_->collections.find(mount);
    return at != impl_->collections.end() && at->second.select(row, reveal);
}

std::optional<std::string> Workbench::take_collection_activation(std::string_view mount) {
    auto interaction = take_collection_interaction(mount);
    if (!interaction || interaction->action != CollectionAction::Select) return {};
    return std::move(interaction->row);
}

std::optional<CollectionInteraction> Workbench::take_collection_interaction(std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    return at == impl_->collections.end() ? std::nullopt : at->second.take_interaction();
}

void Workbench::select_collection_rows(std::string_view primary, const std::function<bool(std::string_view)>& selected,
        std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    if (at != impl_->collections.end()) at->second.select_rows(primary, selected);
}

bool Workbench::focus_collection(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.collections.find(mount);
    if (at == p.collections.end() || !at->second.focus_current(true)) return false;
    p.focused = true;
    p.show_keyboard_navigation(true);
    return true;
}

bool Workbench::collection_focused() const {
    const auto& p = *impl_;
    return p.focused && std::any_of(p.collections.begin(), p.collections.end(), [&](const auto& entry) {
        return entry.second.owns(p.context->GetFocusElement());
    });
}

bool Workbench::collection_focused(std::string_view mount) const {
    const auto& p = *impl_;
    const auto at = p.collections.find(mount);
    return p.focused && at != p.collections.end() && at->second.owns(p.context->GetFocusElement());
}

void Workbench::open_quick_pick(QuickPickPrompt prompt) {
    auto& p = *impl_;
    if (std::exchange(p.menu_handoff, std::nullopt) && !p.active_menu()) p.leave_menu_bar();
    p.open_picker(prompt, false);
}

bool Workbench::quick_pick_open() const { return impl_->quick_pick && impl_->quick_pick->is_open(); }

std::uint64_t Workbench::quick_pick_session() const { return impl_->picker_session; }

void Workbench::update_quick_pick(QuickPickPrompt prompt, const QuickPickHeader& header,
        std::optional<std::string_view> query) {
    if (quick_pick_open()) impl_->quick_pick->update(prompt, header, query);
}

std::string_view Workbench::quick_pick_query() const {
    return quick_pick_open() ? impl_->quick_pick->query() : std::string_view{};
}

void Workbench::close_quick_pick() {
    auto& p = *impl_;
    if (!quick_pick_open()) return;
    const auto* menu = p.active_menu();
    const auto session = menu ? std::optional{*menu} : std::nullopt;
    p.quick_pick->close();
    p.picker_requests.clear();
    p.document->SetClass("keyboard-navigation", p.keyboard_navigation);
    p.sync_list_focus();
    if (!session) return;
    // Escape returns to the menu's title, as VS Code's menu bar does. Anything else leaves the bar.
    p.menu_session.reset();
    p.title_bar.set_open({});
    if (session->escape) p.focus_button(p.title_bar.shown_title(session->menu));
    else if (!p.menu_handoff) p.leave_menu_bar();
}

// A view header's menu holds the Quick Pick until it closes, so a host's placement does not replace its entries.
float Workbench::place_quick_pick(const std::vector<CommandContribution>& items, const Rect& limits) {
    if (impl_->view_menu_live()) return 0;
    return impl_->place_choices(items, limits).height;
}

Rect Workbench::place_view_menu(const std::vector<CommandContribution>& items, const Rect& anchor, const Rect& limits) {
    if (impl_->view_menu_live()) return {};
    return impl_->place_choices(items, limits, anchor);
}

void Workbench::input_quick_pick(const QuickPickInput& input) {
    if (!quick_pick_open()) return;
    auto& p = *impl_;
    if (auto* menu = p.active_menu()) {
        // A menu bar menu gives way to the menu whose title the pointer moves onto or Left and Right reach.
        const auto& bar = p.title_bar;
        const std::pair point{input.pointer.x, input.pointer.y};
        const bool moved = menu->pointer && *menu->pointer != point;
        menu->pointer = point;
        std::optional<std::pair<std::size_t, bool>> next;
        for (std::size_t i = 0; moved && !bar.collapsed && i < bar.menu_titles.size(); ++i)
            if (i != menu->menu && point_in(p.button_bounds(bar.menu_titles[i]), point.first, point.second))
                next.emplace(i, false);
        const auto count = bar.menus.size();
        for (const auto key : input.keys) {
            if (key == QuickPickKey::Dismiss) {
                menu->escape = true;
                break;
            }
            if ((key == QuickPickKey::Left || key == QuickPickKey::Right) && menu->menu < count)
                next.emplace((menu->menu + (key == QuickPickKey::Right ? 1 : count - 1)) % count, true);
        }
        if (next && next->first != menu->menu) {
            p.request_menu(next->first, next->second);
            p.menu_handoff = p.frames;
            QuickPickInput dismiss;
            dismiss.pointer = Input{input.pointer.x, input.pointer.y};
            dismiss.keys = {QuickPickKey::Dismiss};
            p.quick_pick->input(dismiss);
            return;
        }
    }
    p.quick_pick->input(input);
}

std::optional<QuickPickResult> Workbench::take_quick_pick_result(bool keep_open) {
    auto& p = *impl_;
    if (!quick_pick_open() || p.view_menu_live()) return {};
    auto result = p.quick_pick->take_result();
    // A menu chosen in the collapsed menu goes on with the session.
    const auto* menu = p.active_menu();
    const auto& menus = p.title_bar.menus;
    if (result && menu && menu->menu == menus.size() && std::any_of(menus.begin(), menus.end(),
            [&](const auto& item) { return item.id == result->id; }))
        p.menu_handoff = p.frames;
    if (result && (!keep_open || result->dismissed())) close_quick_pick();
    return result;
}

Rect Workbench::quick_pick_bounds(std::string_view id, QuickPickPart part) const {
    return quick_pick_open() ? impl_->quick_pick->bounds(id, part) : Rect{};
}

std::optional<Rect> Workbench::quick_pick_caret() const {
    const auto& p = *impl_;
    if (!quick_pick_open() || !p.system.caret) return {};
    const auto caret = *p.system.caret;
    const auto ratio = p.frame.framebuffer_scale;
    return Rect{caret.x / ratio, caret.y / ratio, 0, caret.height / ratio};
}

void Workbench::render_quick_pick(int width, int height) {
    if (!quick_pick_open()) return;
    auto& p = *impl_;
    p.quick_pick->update_context();
    render_frame(*p.backend, width, height, [&] { p.quick_pick->render(); });
}

bool Workbench::keyboard_active() const {
    return impl_->focused && !impl_->frame.blocked && !quick_pick_open();
}

bool Workbench::focus_section(Section section) {
    auto& p = *impl_;
    for (const bool prefer_selected : {true, false}) {
        if (section == Section::Activity) for (std::size_t i = 0; i < p.activities.size(); ++i) {
            if ((!prefer_selected || p.activities[i].selected) && p.focus_button(p.activity_buttons[i])) return true;
        }
        for (std::size_t i = 0; i != p.options.controls.size(); ++i) {
            if (p.options.controls[i].section == section && (!prefer_selected || p.states[i].selected) && p.focus_button(p.buttons[i]))
                return true;
        }
    }
    return section == Section::Toolbar && p.focus_button(p.toolbar_more);
}

bool Workbench::focus_control(std::string_view id) {
    return impl_->restore_button(id, true);
}

bool Workbench::toolbar_focused() const {
    const auto& p = *impl_;
    return p.focused && belongs_to(p.context->GetFocusElement(), p.toolbar_element);
}

std::string_view Workbench::focused_control() const {
    const auto& p = *impl_;
    if (!p.focused) return {};
    const auto element = p.context->GetFocusElement();
    if (!element) return {};
    if (!element->GetId().empty() && p.find_button(element->GetId()) == element) return element->GetId();
    for (const auto& [mount, collection] : p.collections) {
        const auto id = collection.focused_id(element);
        if (!id.empty()) return id;
    }
    return {};
}

void Workbench::clear_focus() {
    auto& p = *impl_;
    p.menu_return.reset();
    for (auto& [mount, collection] : p.collections) collection.release_pointer();
    auto* element = p.context->GetFocusElement();
    if (p.focused && belongs_to(element, p.document)) element->Blur();
    p.focused = false;
    p.show_keyboard_navigation(false);
}

bool Workbench::accessibility_observed() const { return impl_->accessibility.observed(); }

void Workbench::publish_accessibility(AccessibilityFrame host) {
    auto& p = *impl_;
    if (!p.accessibility.observed()) return;
    if (host.modal) {
        p.accessibility.publish(std::move(host), p.frame.width, p.frame.height);
        return;
    }
    if (quick_pick_open()) {
        AccessibilityFrame picker;
        p.quick_pick->describe_accessibility(picker);
        p.accessibility.publish(std::move(picker), p.frame.width, p.frame.height);
        return;
    }
    const auto* focus = p.focused && !p.frame.blocked ? p.context->GetFocusElement() : nullptr;
    const auto describe = [&](Rml::Element* element, const std::string& parent, std::optional<bool> selected = {},
            std::optional<bool> expanded = {}, std::optional<AccessibleRole> as = {}) {
        const auto bounds = p.button_bounds(element);
        if (bounds.width <= 0 || bounds.height <= 0) return;
        const auto role = as ? *as : selected.has_value() ? AccessibleRole::Tab : AccessibleRole::Button;
        auto& node = host.controls.emplace_back("control/" + element->GetId(), parent,
            element->GetAttribute<Rml::String>("aria-label", ""), role, bounds);
        node.enabled = node.focusable = !p.frame.blocked && !element->HasAttribute("disabled");
        node.invokable = true;
        node.selected = selected;
        node.expanded = expanded;
        if (focus == element) host.focused = node.id;
    };
    if (p.rail.width > 0 && p.rail.height > 0) {
        host.controls.emplace_back("activity", "", "Activity Bar", AccessibleRole::TabList, p.rail);
        for (std::size_t i = 0; i < p.activities.size(); ++i)
            describe(p.activity_buttons[i], "activity", p.activities[i].selected);
    }
    if (p.toolbar_visible && p.toolbar.height > 0) {
        host.controls.emplace_back("toolbar", "", p.toolbar_caption, AccessibleRole::Toolbar, p.toolbar);
        describe(p.toolbar_more, "toolbar");
    }
    if (p.title_bar.visible) {
        host.controls.emplace_back("titlebar", "", "", AccessibleRole::Group, p.element_bounds(p.title_bar.root));
        if (!p.title_bar.menus.empty()) {
            host.controls.emplace_back("titlebar/menubar", "titlebar", "", AccessibleRole::MenuBar,
                p.element_bounds(p.title_bar.menubar));
            for (std::size_t i = 0; i <= p.title_bar.menu_titles.size(); ++i)
                describe(p.title_bar.menu_title(i), "titlebar/menubar", {}, false, AccessibleRole::MenuItem);
        }
        for (auto* button : p.title_bar.layout_buttons) describe(button, "titlebar");
        for (auto* button : {p.title_bar.minimize, p.title_bar.maximize, p.title_bar.close})
            describe(button, "titlebar");
    }
    for (std::size_t i = 0; i < p.options.controls.size(); ++i) {
        if (!p.visible(i)) continue;
        const auto section = p.options.controls[i].section;
        describe(p.buttons[i], section == Section::Toolbar ? "toolbar" : "activity");
    }
    for (const auto& [mount, header] : p.headers) {
        if (!header.visible) continue;
        const auto group = "header/" + mount;
        const auto bounds = p.element_bounds(header.root);
        host.controls.emplace_back(group, "", "", AccessibleRole::Group, bounds);
        std::optional<unsigned> row;
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            if (item.is_title()) {
                const auto box = p.button_bounds(header.buttons[i]);
                if (box.width > 0 && box.height > 0)
                    host.controls.emplace_back("control/" + header.buttons[i]->GetId(), group, item.title,
                        AccessibleRole::Text, box);
                continue;
            }
            if (item.stack_section()) {
                describe(header.buttons[i], group, {}, item.expanded);
                continue;
            }
            if (item.view_tab().empty() && item.container_tab().empty()) {
                describe(header.buttons[i], group);
                continue;
            }
            const auto tablist = group + "/tabs/" + std::to_string(item.row);
            if (row != item.row) {
                host.controls.emplace_back(tablist, group, "", AccessibleRole::TabList, bounds);
                row = item.row;
            }
            describe(header.buttons[i], tablist, item.selected);
        }
    }
    for (const auto& [mount, collection] : p.collections)
        collection.describe_accessibility(host, p.frame.framebuffer_scale, focus);
    for (const auto& [mount, bc] : p.breadcrumbs) {
        if (!bc.visible) continue;
        const auto group = "breadcrumbs/" + mount;
        host.controls.emplace_back(group, "", "Breadcrumbs", AccessibleRole::Group, p.element_bounds(bc.root));
        for (auto* button : bc.buttons) describe(button, group);
    }
    for (const auto& [oid, ov] : p.overlays) {
        if (!ov.visible) continue;
        const auto group = "overlay/" + oid;
        host.controls.emplace_back(group, "", ov.spec.title, AccessibleRole::Group, p.element_bounds(ov.root));
        for (auto* button : ov.buttons) describe(button, group);
    }
    for (const auto& [mount, bar] : p.action_bars) {
        if (!bar.visible) continue;
        const auto group = "actionbar/" + mount;
        host.controls.emplace_back(group, "", "", AccessibleRole::Toolbar, p.element_bounds(bar.root));
        for (std::size_t i = 0; i < bar.buttons.size() && i < bar.items.size(); ++i)
            describe(bar.buttons[i], group, bar.items[i].selected);
    }
    p.status.describe(host, p.frame.framebuffer_scale, focus);
    p.accessibility.publish(std::move(host), p.frame.width, p.frame.height);
}

std::vector<AccessibilityRequest> Workbench::take_accessibility_requests() {
    auto& p = *impl_;
    if (!p.accessibility.observed()) return {};
    std::vector<AccessibilityRequest> host;
    for (auto& request : p.accessibility.take_requests()) {
        const std::string_view id = request.id;
        if (auto* button = p.status.accessible_button(id)) {
            if (!quick_pick_open() && !p.frame.blocked && !button->HasAttribute("disabled")) {
                if (request.action == AccessibleAction::Focus) p.focus_button(button);
                if (request.action == AccessibleAction::Invoke) button->DispatchEvent("click", {});
            }
            continue;
        }
        if (id.substr(0, 5) == "host/") {
            host.push_back(std::move(request));
            continue;
        }
        if (quick_pick_open()) {
            if (id.substr(0, 7) == "picker/") p.picker_requests.push_back(std::move(request));
            continue;
        }
        if (p.frame.blocked) continue;
        if (id.substr(0, 11) == "collection/") p.collection_requests.push_back(std::move(request));
        else if (id.substr(0, 8) == "control/") {
            auto* button = p.find_button(id.substr(8));
            if (!button || p.button_bounds(button).width <= 0 || button->HasAttribute("disabled")) continue;
            if (request.action == AccessibleAction::Focus) p.focus_button(button);
            else if (request.action == AccessibleAction::Invoke || request.action == AccessibleAction::Select)
                button->DispatchEvent("click", {});
            else if ((request.action == AccessibleAction::Expand || request.action == AccessibleAction::Collapse) &&
                    button->HasAttribute("aria-expanded") && button->GetAttribute<bool>("aria-expanded", false) !=
                    (request.action == AccessibleAction::Expand))
                button->DispatchEvent("click", {});
        }
    }
    return host;
}

void Workbench::input(const Input& input, const ViewLayout* views) {
    if (quick_pick_open()) return;
    auto& p = *impl_;
    const int mods = (input.ctrl ? Rml::Input::KM_CTRL : 0) | (input.shift ? Rml::Input::KM_SHIFT : 0);
    // An outside pointer can arrive as a nonfinite value or a float sentinel.
    const bool inside = std::isfinite(input.x) && std::isfinite(input.y) &&
        input.x >= 0 && input.y >= 0 && input.x <= p.frame.width && input.y <= p.frame.height;
    const auto ratio = p.frame.framebuffer_scale;
    const auto pointer = inside ? std::pair{input.x, input.y} : std::pair{-10000.f, -10000.f};
    const bool moved = pointer != std::exchange(p.sash_pointer, pointer);
    const bool sash_pointer_visible = inside && (p.sash_controller.active() || !overlay_contains(input.x, input.y));
    const float sash_x = sash_pointer_visible ? input.x : std::numeric_limits<float>::quiet_NaN();
    const float sash_y = sash_pointer_visible ? input.y : std::numeric_limits<float>::quiet_NaN();
    const bool sash_consumed = p.sash_controller.handle_pointer(
        sash_x, sash_y, input.down, input.up, input.cancel_view_drag, p.frame.blocked);
    const bool sash_changed = p.sync_sash_classes();
    if (sash_consumed) {
        const bool clear_drag = p.view_drag || p.container_drag;
        if (clear_drag) {
            p.indicate_drop({});
            p.view_drag.reset();
            p.container_drag.reset();
        }
        if (moved || sash_changed || clear_drag) p.context->Update();
        return;
    }
    const bool hit = inside && contains(input.x, input.y);
    p.context->ProcessMouseMove(inside ? int(input.x * ratio) : -10000,
        inside ? int(input.y * ratio) : -10000, mods);
    if (input.down && !p.frame.blocked) {
        if (p.view_drag || p.container_drag) p.indicate_drop({});
        p.view_drag.reset();
        p.container_drag.reset();
        if (hit) {
            const auto header = p.header_at(input.x, input.y);
            if (header.item && header.item->draggable && !header.item->editor_tab().empty()) {
                p.view_drag = Impl::ViewDrag{std::string(header.item->editor_tab()), std::string(header.mount),
                    input.x, input.y, false, false, true, header.item->pinned};
            } else if (const auto single = header.item ? header.item->single_view() : std::string_view{};
                    views && !single.empty() && header.item->draggable && views->visible(single) &&
                    views->container(single) == header.item->container_tab()) {
                // A single-view container's tab stands for its view, so dragging it moves the view.
                p.view_drag = Impl::ViewDrag{std::string(single), std::string(views->container(single)), input.x, input.y};
            } else if (views && header.item && header.item->draggable && !header.item->container_tab().empty()) {
                p.container_drag = Impl::ContainerDrag{std::string(header.item->container_tab()), input.x, input.y};
            } else if (views && header.item && header.item->draggable && views->visible(header.item->view_tab())) {
                const auto view = header.item->view_tab();
                p.view_drag = Impl::ViewDrag{std::string(view), std::string(views->container(view)), input.x, input.y};
            } else if (views) {
                if (const auto activity_id = p.activity_at(input.x, input.y); !activity_id.empty())
                    p.container_drag = Impl::ContainerDrag{std::string(activity_id), input.x, input.y};
            }
            p.focused = true;
            p.show_keyboard_navigation(false);
            p.context->ProcessMouseButtonDown(0, mods);
        } else clear_focus();
    }
    std::optional<Impl::ViewDrop> drop;
    std::optional<Impl::ContainerDrop> container_drop;
    std::optional<EditorTabGesture> tab_drop;
    Rect marker;
    if (p.container_drag) {
        auto& drag = *p.container_drag;
        drag.cancelled |= p.frame.blocked || input.cancel_view_drag || !views || !views->container_area(drag.container);
        const float dx = input.x - drag.x, dy = input.y - drag.y, threshold = 6 * p.frame.scale;
        if (!drag.cancelled && inside) {
            drag.moved |= dx * dx + dy * dy >= threshold * threshold;
            if (drag.moved) container_drop = p.container_drop_at(*views, input.x, input.y);
        }
        p.indicate_drop(input.up ? Rect{} : container_drop ? container_drop->marker : Rect{});
    }
    if (p.view_drag) {
        auto& drag = *p.view_drag;
        drag.cancelled |= p.frame.blocked || input.cancel_view_drag ||
            (drag.editor ? !p.editor_drag_valid(drag) :
                !views || !views->visible(drag.view) || views->container(drag.view) != drag.container);
        const float dx = input.x - drag.x, dy = input.y - drag.y, threshold = 6 * p.frame.scale;
        if (!drag.cancelled && inside) {
            drag.moved |= dx * dx + dy * dy >= threshold * threshold;
            if (drag.moved && drag.editor) {
                const auto hit_tab = p.header_at(input.x, input.y);
                const auto anchor = hit_tab.item ? hit_tab.item->editor_tab() : std::string_view{};
                if (!anchor.empty()) {
                    const bool same_mount = hit_tab.mount == drag.container;
                    if ((!same_mount || (anchor != drag.view && hit_tab.item->pinned == drag.pinned))) {
                        marker = hit_tab.bounds;
                        const bool after = input.x >= marker.x + marker.width / 2;
                        if (after) marker.x += marker.width;
                        marker.width = std::max(2.f, 2 * p.frame.scale);
                        tab_drop = EditorTabGesture{drag.container, drag.view, std::string(anchor), after,
                            std::string(hit_tab.mount), std::nullopt};
                    }
                } else {
                    bool dropped_on_header = false;
                    for (const auto& [mount, hdr] : p.headers) {
                        if (!hdr.visible || mount == drag.container) continue;
                        const bool is_editor_hdr = std::any_of(hdr.items.begin(), hdr.items.end(),
                            [](const auto& item) { return item.editor; });
                        if (!is_editor_hdr) continue;
                        const auto hbox = p.element_bounds(hdr.root);
                        if (point_in(hbox, input.x, input.y)) {
                            marker = hbox;
                            marker.x += marker.width - std::max(2.f, 2 * p.frame.scale);
                            marker.width = std::max(2.f, 2 * p.frame.scale);
                            tab_drop = EditorTabGesture{drag.container, drag.view, {}, false, mount, std::nullopt};
                            dropped_on_header = true;
                            break;
                        }
                    }
                    if (!dropped_on_header) {
                        for (const auto& zone : p.editor_drop_zones) {
                            if (!point_in(zone.bounds, input.x, input.y)) continue;
                            const auto target = workbench_editor_drop_target(zone.bounds, input.x, input.y, zone.allow_split);
                            if (target.center && zone.mount == drag.container) continue;
                            marker = target.preview;
                            tab_drop = EditorTabGesture{drag.container, drag.view, {}, false, zone.mount,
                                target.center ? std::nullopt : std::optional{target.direction}};
                            break;
                        }
                    }
                }
            } else if (drag.moved) drop = p.drop_at(*views, input.x, input.y);
        }
        if (!p.container_drag)
            p.indicate_drop(input.up ? Rect{} : drop ? drop->marker : marker);
    }
    if (input.up) {
        p.context->ProcessMouseButtonUp(0, mods);
        p.status.release_pointer();
        for (auto& [mount, collection] : p.collections) collection.release_pointer();
        if (drop) p.pending_placement = std::move(drop->placement);
        if (container_drop) p.pending_container_placement = std::move(container_drop->placement);
        if (tab_drop && p.editor_gestures.size() < 32) p.editor_gestures.push_back(std::move(*tab_drop));
        p.view_drag.reset();
        p.container_drag.reset();
    }
    if (input.middle_down) {
        p.middle_tab_press.reset();
        if (!p.frame.blocked && hit) {
            const auto header = p.header_at(input.x, input.y);
            if (header.item && !header.item->editor_tab().empty())
                p.middle_tab_press = std::pair{std::string(header.mount), std::string(header.item->editor_tab())};
        }
    }
    if (input.middle_up) {
        const auto pressed = std::exchange(p.middle_tab_press, std::nullopt);
        if (!p.frame.blocked && hit && pressed) {
            const auto header = p.header_at(input.x, input.y);
            if (header.item && header.mount == pressed->first && header.item->editor_tab() == pressed->second) {
                if (const auto hdr = p.headers.find(pressed->first);
                    hdr != p.headers.end() && hdr->second.commands.size() < 32)
                    hdr->second.commands.push_back(view_header_id(ViewHeaderAction::EditorClose, pressed->second));
            }
        }
    }
    if (hit && !p.frame.blocked && input.wheel != 0) p.context->ProcessMouseWheel(-input.wheel, mods);
    if (!p.frame.blocked && ((input.context_click && hit) || (input.context_key && keyboard_active()))) {
        const auto* target = input.context_key ? p.context->GetFocusElement() : p.context->GetHoverElement();
        const auto header = p.header_at(target);
        const auto tab = header.item ? header.item->editor_tab() : std::string_view{};
        if (!tab.empty() && p.editor_gestures.size() < 32)
            p.editor_gestures.push_back({std::string(header.mount), std::string(tab), {}});
        else for (auto& [mount, collection] : p.collections)
            if (collection.show_actions(target)) break;
    }
    if (keyboard_active() && !p.menu_bar_key(input)) {
        if (status_bar_focused())
            p.focus_button(p.status.adjacent_action(p.context->GetFocusElement(), input.collection_navigation));
        else if (input.collection_navigation != CollectionNavigation::None)
            for (auto& [mount, collection] : p.collections)
                if (collection.navigate(input.collection_navigation, p.context->GetFocusElement())) {
                    p.show_keyboard_navigation(true);
                    break;
                }
        if (input.tab || input.enter || input.space) p.show_keyboard_navigation(true);
        auto key = [&](bool pressed, Rml::Input::KeyIdentifier code) {
            if (pressed) {
                p.context->ProcessKeyDown(code, mods);
                p.context->ProcessKeyUp(code, mods);
            }
        };
        key(input.tab, Rml::Input::KI_TAB);
        key(input.enter, Rml::Input::KI_RETURN);
        key(input.space, Rml::Input::KI_SPACE);
    }
    // Focus that left the bar some other way, such as Tab, ends its return.
    if (p.menu_return && !p.focused_menu() && !p.active_menu()) p.menu_return.reset();
    p.update_tooltip();
    p.context->Update();
    p.sync_collection_rows();
}

std::vector<std::string> Workbench::take_commands() {
    std::vector<std::string> pending;
    pending.swap(impl_->commands);
    return pending;
}

void Workbench::set_color_theme(std::shared_ptr<const ColorTheme> theme) {
    auto& p = *impl_;
    p.color_theme = std::move(theme);
    if (p.use_theme(p.frame)) p.context->Update();
}

void Workbench::set_color_customizations(ColorCustomizations colors) {
    auto& p = *impl_;
    p.color_customizations = std::move(colors);
    if (p.use_theme(p.frame)) p.context->Update();
}

std::optional<ThemeColor> Workbench::theme_color(std::string_view id) const {
    const auto& colors = impl_->theme_colors;
    const auto found = colors.find(id);
    if (found == colors.end() || !vscode_color_registry().contains(id)) return {};
    return found->second;
}

const std::string& Workbench::theme_stylesheet() const { return impl_->content_sheet; }
ColorThemeType Workbench::theme_type() const { return impl_->theme_type; }

const std::string& Workbench::error() const { return impl_->error; }
unsigned Workbench::generation() const { return impl_->generation; }

double Workbench::next_update_delay() const {
    // The Quick Pick has its own context, which holds the search field's caret.
    const double delay = impl_->context->GetNextUpdateDelay();
    return quick_pick_open() ? std::min(delay, impl_->quick_pick->next_update_delay()) : delay;
}

void Workbench::render(int width, int height) {
    auto& p = *impl_;
    p.sync_list_focus();
    // A class or property set after the frame's last update, such as select_collection_rows() sets, is drawn now.
    p.context->Update();
    render_frame(*p.backend, width, height, [&] { p.context->Render(); });
}

void Workbench::render(int width, int height, Rml::Context& content) {
    auto& p = *impl_;
    p.sync_list_focus();
    p.context->Update();
    render_frame(*p.backend, width, height, [&] {
        p.backend->clear();
        if (!p.frame.blocked) content.Render();
        p.context->Render();
        if (p.frame.blocked) content.Render();
    });
}

}
