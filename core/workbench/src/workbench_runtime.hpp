#pragma once

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_layout.hpp>

#include "icon_markup.hpp"

#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi_Platform_GLFW.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

constexpr float tab_close_room_dp = 42;     // dp: room kept for a tab's close button
constexpr float toolbar_title_max_dp = 180; // dp: the toolbar title cap
constexpr float command_center_share = .38f;     // of the window width, as VS Code's 38vw
constexpr float command_center_max_dp = 600;     // dp: the command center pill cap
constexpr float command_center_compact_dp = 272; // dp: narrower pills show the compact search label


extern std::atomic_bool runtime_in_use;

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

constexpr auto quick_open = "quick-open";
constexpr auto command_palette = "command-palette";

bool valid_id(std::string_view id);
bool point_in(const Rect& box, float x, float y);
void validate_options(const Options& options);
std::string read_resource(const std::filesystem::path& path);
std::string default_markup(const Options& options);
std::string workbench_style(const std::string& theme_sheet, const std::string& css);
double relative_luminance(std::uint32_t rgb);

struct ActiveTheme {
    ResolvedColors colors;
    ColorThemeType type = ColorThemeType::Dark;
};

ActiveTheme active_theme(const ColorTheme* host, const ColorCustomizations& customizations, const Frame& frame);

class WorkbenchSystem final : public SystemInterface_GLFW {
    GLFWwindow* window_;
    GLFWcursor* horizontal_resize_;
    std::function<void(std::string_view)> log_;

public:
    WorkbenchSystem(GLFWwindow* window, std::function<void(std::string_view)> log);
    ~WorkbenchSystem() override;

    bool loading = false;
    std::string diagnostic;
    std::optional<Rect> caret;

    void ActivateKeyboard(Rml::Vector2f position, float line_height) override;
    void DeactivateKeyboard() override;
    void SetMouseCursor(const Rml::String& name) override;
    bool LogMessage(Rml::Log::Type type, const Rml::String& text) override;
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

    void build_geometry(Rml::Vector2f size, Rml::Colourb color, const std::string& name);

public:
    IconElement(const std::string& tag, const IconBuilder& build, const std::uint64_t& revision);
    void OnRender() override;
};

class IconInstancer final : public Rml::ElementInstancer {
    const IconBuilder& build_;
    const std::uint64_t& revision_;
public:
    IconInstancer(const IconBuilder& build, const std::uint64_t& revision);
    Rml::ElementPtr InstanceElement(Rml::Element*, const Rml::String& tag, const Rml::XMLAttributes&) override;
    void ReleaseElement(Rml::Element* element) override;
};

struct State {
    std::string label;
    bool enabled = false, selected = false, visible = true;
};

void apply_state(Rml::Element* button, const State& old, const ControlState& state, bool force = false);
bool same_rect(const Rect& a, const Rect& b);
bool part_tab(const ViewHeaderItem& item);
std::string uppercase(std::string text);
std::vector<Rml::Element*> render_activity(Rml::Element* root, const std::vector<ActivityItem>& items,
    const Options& options);
Rml::Element* child_with_class(Rml::Element* root, const char* name);

} // namespace rmlui_visual
