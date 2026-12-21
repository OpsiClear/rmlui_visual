#include "workbench_runtime.hpp"

#include "collection_view.hpp"
#include "contrast_stylesheet.hpp"
#include "default_stylesheet.hpp"
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include "rml_document.hpp"
#include "status_bar_view.hpp"
#include "title_bar_stylesheet.hpp"

#include <RmlUi/Core.h>
#include <RmlUi/Core/RenderManager.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

std::atomic_bool runtime_in_use{false};

bool valid_id(std::string_view id) {
    return !id.empty() && id.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == std::string_view::npos;
}

bool point_in(const Rect& box, float x, float y) {
    return x >= box.x && y >= box.y && x < box.x + box.width && y < box.y + box.height;
}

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
        const bool utility_toggle = control.section == Section::Utility && control.toolbar.role == ToolbarRole::Toggle &&
            control.toolbar.unchecked_icon.empty();
        if (control.section != Section::Toolbar && control.toolbar.role != ToolbarRole::Legacy && !utility_toggle)
            throw std::invalid_argument("Toolbar role outside the toolbar: " + control.id);
        control.toolbar.validate();
    }
    for (const auto& control : options.controls) glyph_markup(control.glyph);
    if (options.build_icon &&
        (!valid_id(options.icon_element) || options.icon_element.find('-') == std::string::npos))
        throw std::invalid_argument("A workbench icon element needs a hyphenated tag name");
    if (options.build_icon && options.icon_element == "rv-symbol")
        throw std::invalid_argument("The workbench reserves the rv-symbol element");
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
        collection_stylesheet + status_bar_stylesheet + workbench_views_stylesheet + css + activity_stylesheet +
        contrast_stylesheet + "</style>";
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
    {&ContrastColors::text, "activityBar.inactiveForeground"},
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


// A contrast palette wins over a host theme, as VS Code's window.autoDetectHighContrast does: it picks the built-in
// high-contrast theme for the window color's luminance and customizes it after the host's customizations. Without
// either, Frame::light picks Light 2026 or Dark 2026.
ActiveTheme active_theme(const ColorTheme* host, const ColorCustomizations& customizations, const Frame& frame) {
    if (!frame.contrast) {
        const auto& theme = host ? *host :
            builtin_color_theme(frame.light ? BuiltinTheme::Light2026 : BuiltinTheme::Dark2026);
        return {resolve_colors(vscode_color_registry(), theme, customizations), theme.type, theme.label};
    }
    const auto& palette = *frame.contrast;
    const auto& theme = builtin_color_theme(relative_luminance(palette.window) < 0.5 ?
        BuiltinTheme::HighContrastDark : BuiltinTheme::HighContrastLight);
    auto colors = customizations;
    for (const auto& [role, id] : system_colors) {
        const auto rgb = palette.*role;
        colors[id] = ThemeColor{double((rgb >> 16) & 0xff), double((rgb >> 8) & 0xff), double(rgb & 0xff), 1};
    }
    return {resolve_colors(vscode_color_registry(), theme, colors), theme.type, theme.label};
}


WorkbenchSystem::WorkbenchSystem(GLFWwindow* window, std::function<void(std::string_view)> log)
    : SystemInterface_GLFW(window), window_(window),
      horizontal_resize_(window ? glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR) : nullptr),
      vertical_resize_(window ? glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR) : nullptr),
      log_(std::move(log)) {}

WorkbenchSystem::~WorkbenchSystem() {
    if (horizontal_resize_) glfwDestroyCursor(horizontal_resize_);
    if (vertical_resize_) glfwDestroyCursor(vertical_resize_);
}

void WorkbenchSystem::ActivateKeyboard(Rml::Vector2f position, float line_height) {
    caret = Rect{position.x, position.y, 0, line_height};
}

void WorkbenchSystem::DeactivateKeyboard() { caret.reset(); }

void WorkbenchSystem::SetMouseCursor(const Rml::String& name) {
    if ((name == "ew-resize" || name == "col-resize") && horizontal_resize_)
        glfwSetCursor(window_, horizontal_resize_);
    else if ((name == "ns-resize" || name == "row-resize") && vertical_resize_)
        glfwSetCursor(window_, vertical_resize_);
    else SystemInterface_GLFW::SetMouseCursor(name);
}

bool WorkbenchSystem::LogMessage(Rml::Log::Type type, const Rml::String& text) {
    if (loading) {
        if (type <= Rml::Log::LT_WARNING && diagnostic.size() < 8192) diagnostic += text + "\n";
        return true;
    }
    if (type > Rml::Log::LT_WARNING) return true;
    if (log_) log_(text);
    else Rml::SystemInterface::LogMessage(type == Rml::Log::LT_ASSERT ? Rml::Log::LT_ERROR : type, text);
    return true;
}

void IconElement::build_geometry(Rml::Vector2f size, Rml::Colourb color, const std::string& name) {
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

IconElement::IconElement(const std::string& tag, const IconBuilder& build, const std::uint64_t& revision)
    : Element(tag), build_(build), revision_(revision) {}

void IconElement::OnRender() {
    const auto size = GetBox().GetSize(Rml::BoxArea::Content);
    const auto& computed = GetComputedValues();
    auto color = computed.color();
    const bool symbol = GetTagName() == "rv-symbol";
    // Resolve a translucent surface against its actual RCSS backing before
    // applying mask coverage. Rounding premultiplied ink first loses a bit.
    if (symbol && color.alpha < 255 && HasAttribute("data-opaque-fill")) {
        for (auto* parent = GetParentNode(); parent; parent = parent->GetParentNode()) {
            const auto paper = parent->GetComputedValues().background_color();
            if (!paper.alpha) continue;
            if (paper.alpha == 255) {
                const auto blend = [a = color.alpha](int ink, int base) {
                    return static_cast<Rml::byte>((ink * a + base * (255 - a) + 127) / 255);
                };
                color = {blend(color.red, paper.red), blend(color.green, paper.green), blend(color.blue, paper.blue)};
            }
            break;
        }
    }
    color.alpha = static_cast<Rml::byte>(std::lround(color.alpha * computed.opacity()));
    if (symbol && !color.alpha) return;
    const auto name = GetAttribute<Rml::String>("name", "");
    if (!cached_ || size != size_ || name != name_ || revision_ != cached_revision_ || color != color_) {
        build_geometry(size, color, name);
        size_ = size;
        name_ = name;
        color_ = color;
        cached_revision_ = revision_;
        cached_ = true;
    }
    if (geometry_) {
        auto offset = GetAbsoluteOffset();
        if (symbol) offset = offset.Round();
        geometry_.Render(offset, texture_);
    }
}

IconInstancer::IconInstancer(const IconBuilder& build, const std::uint64_t& revision)
    : build_(build), revision_(revision) {}

Rml::ElementPtr IconInstancer::InstanceElement(Rml::Element*, const Rml::String& tag, const Rml::XMLAttributes&) {
    return Rml::ElementPtr(new IconElement(tag, build_, revision_));
}

void IconInstancer::ReleaseElement(Rml::Element* element) { delete element; }

void prepare_toolbar_button(Rml::Element& button, const ToolbarPresentation& toolbar) {
    auto* group = button.GetParentNode();
    if (group->IsClassSet("toolbar-group") && !child_with_class(group, "toolbar-section-mark")) {
        auto mark = button.GetOwnerDocument()->CreateElement("span");
        mark->SetClass("toolbar-section-mark", true);
        mark->SetAttribute("aria-hidden", true);
        group->InsertBefore(std::move(mark), group->GetFirstChild());
    }
    if (toolbar.role == ToolbarRole::Choice || toolbar.role == ToolbarRole::Legacy) {
        auto tile = button.GetOwnerDocument()->CreateElement("rv-symbol");
        tile->SetClass("toolbar-selection", true);
        tile->SetAttribute("name", "toolbar_selection");
        tile->SetAttribute("aria-hidden", true);
        tile->SetAttribute("data-opaque-fill", true);
        button.AppendChild(std::move(tile));
    }
    if (toolbar.role == ToolbarRole::Choice) {
        button.SetClass("toolbar-choice", true);
        button.SetAttribute("data-choice-group", toolbar.group);
    }
    if (toolbar.role != ToolbarRole::Toggle) return;
    button.SetClass("toolbar-toggle", true);
    auto mark = button.GetOwnerDocument()->CreateElement("span");
    mark->SetAttribute("aria-hidden", true);
    if (toolbar.unchecked_icon.empty()) {
        mark->SetClass("toolbar-toggle-check", true);
        mark->SetInnerRML(glyph_markup("$(check)"));
    } else {
        auto* icon = child_with_class(&button, "icon");
        if (!icon) throw std::runtime_error("Toggle with uncheckedIcon needs an icon: " + button.GetId());
        icon->SetClass("toolbar-checked-icon", true);
        mark->SetClass("toolbar-unchecked-icon", true);
        mark->SetInnerRML(glyph_markup("$(" + toolbar.unchecked_icon + ")"));
    }
    button.AppendChild(std::move(mark));
}

void apply_state(Rml::Element* button, const State& old, const ControlState& state, bool force, ToolbarRole role) {
    if (!button) return;
    if (force || old.selected != state.selected) {
        button->SetClass("selected", state.selected && role != ToolbarRole::Toggle);
        if (role == ToolbarRole::Toggle) button->SetClass("checked", state.selected);
        if (role == ToolbarRole::Choice || role == ToolbarRole::Toggle)
            button->SetAttribute("aria-pressed", state.selected);
    }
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
    if (old.help != state.help || (force && !state.help.empty())) {
        if (state.help.empty()) button->RemoveAttribute("data-help");
        else button->SetAttribute("data-help", std::string(state.help));
    }
    if (force || old.label != state.label) {
        const std::string label(state.label);
        button->SetAttribute("aria-label", label);
        button->SetAttribute("title", label);
    }
}

void apply_activity_role(Rml::Element& button, bool selected, std::optional<bool> expanded) {
    if (expanded) {
        button.SetAttribute("role", "button");
        button.RemoveAttribute("aria-selected");
        button.SetAttribute("aria-expanded", *expanded ? "true" : "false");
    } else {
        button.SetAttribute("role", "tab");
        button.RemoveAttribute("aria-expanded");
        button.SetAttribute("aria-selected", selected ? "true" : "false");
    }
}

void apply_activity_item(Rml::Element* button, const ActivityItem& item, bool blocked) {
    apply_state(button, {}, {item.title, !blocked, item.selected, true}, true);
    apply_activity_role(*button, item.selected, item.expanded);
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

std::vector<Rml::Element*> render_activity(Rml::Element* root, const std::vector<ActivityItem>& items, const Options& options) {
    std::string markup;
    for (const auto& item : items) {
        auto* existing = root->GetOwnerDocument()->GetElementById(item.id);
        if (existing == root || (existing && !belongs_to(existing, root)))
            throw std::invalid_argument("Activity ID conflicts with a workspace element: " + item.id);
        if (item.separator_before && !markup.empty())
            markup += "<div class=\"activity-separator\" aria-hidden=\"true\" />";
        markup += "<button id=\"" + item.id + "\"" + (glyph_is_icon(item.glyph) ? " class=\"has-icon\"" : "") +
            "><span class=\"active-indicator\" aria-hidden=\"true\" />";
        if (options.build_icon && item.glyph.empty())
            markup += "<" + options.icon_element + " class=\"control-icon\" name=\"" + item.id + "\" />";
        else markup += glyph_markup(item.glyph);
        if (!item.badge.empty()) {
            markup += "<span class=\"activity-badge";
            if (item.badge_alert) markup += " alert";
            markup += "\" aria-hidden=\"true\">" + escaped(item.badge) + "</span>";
        }
        if (options.activity_bar_labels)
            markup += "<span class=\"activity-label\" aria-hidden=\"true\">" + escaped(item.title) + "</span>";
        markup += "<span class=\"focus-ring\" aria-hidden=\"true\" /></button>";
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

} // namespace rmlui_visual
