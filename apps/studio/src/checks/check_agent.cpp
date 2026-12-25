#include "check_harness.hpp"

#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
#include <lodepng.h>
#endif

namespace rmlui_visual::studio_check {
namespace {

Rml::Element& control(Studio& studio, const char* id) {
    auto* element = content_element(studio, id);
    check(element && element->IsVisible(true) && element->GetBox().GetSize(Rml::BoxArea::Border).y > 0,
        "Assistant: a control is missing or clipped");
    return *element;
}

}

void check_agent(Studio& studio) {
    constexpr auto area = ViewArea::SecondarySideBar;
    const std::string previous(studio.layout.selected(area));
    const auto before = studio.undo.state();
    check(!studio.layout.open(agent_view), "Assistant: the pane opened without a request");
    run_from_palette(studio, U"Assistant");
    draw_once(studio);
    check(studio.layout.selected(area) == agent_view && focused(studio, field(studio, "agent-composer")),
        "Assistant: the palette did not reveal and focus the composer");

    // Exercise Enter only on an empty draft. No check should start a provider or require sign-in.
    press_key(studio.window, GLFW_KEY_ENTER);
    draw_once(studio);
    auto& agent = *studio.session.agent();
    const auto image_export = studio.actions.describe(save_image_action);
    check(image_export && !agent.allows_command(*image_export), "Assistant: native PNG export escaped Studio's policy");
    for (const auto id : {"studio.ui.close-editor", "studio.ui.close-others", "studio.ui.close-right",
            "studio.ui.close-saved", "studio.ui.close-all"}) {
        const auto action = studio.actions.describe(id);
        check(action && !agent.allows_command(*action), "Assistant: an editor close command escaped Studio's policy");
    }
    check(agent.snapshot().messages.empty() && agent.snapshot().phase == "idle" &&
        visible_field(studio, "agent-composer", ""), "Assistant: empty Enter changed the conversation or draft");
    const auto original = agent.snapshot().conversation;
    content_click(studio, control(studio, "agent-new"));
    draw_once(studio);
    const auto next = agent.snapshot().conversation;
    content_click(studio, control(studio, "agent-branch"));
    draw_once(studio);
    check(next != original && agent.snapshot().conversation != next && agent.snapshot().conversation != original &&
        agent.snapshot().messages.empty(), "Assistant: New or Branch did not switch to a separate conversation");

    auto& selection = control(studio, "agent-selection");
    const auto origin = selection.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = selection.GetBox().GetSize(Rml::BoxArea::Border);
    const Rect box{origin.x, origin.y, size.x, size.y};
    const auto inactive = frame_pixels(studio, box);
    content_click(studio, selection);
    draw_once(studio);
    const auto selection_checked = [&studio](bool expected) {
        const auto& controls = studio.accessibility.controls;
        return std::any_of(controls.begin(), controls.end(), [expected](const AccessibleControl& item) {
            return item.id.rfind("host/agent/", 0) == 0 && item.role == AccessibleRole::CheckBox &&
                item.checked == expected;
        });
    };
    check(selection_checked(true) && inactive != frame_pixels(studio, box),
        "Assistant: selecting context gave no visible or accessible feedback");
    content_click(studio, control(studio, "agent-attach"));
    draw_once(studio);
    check(studio.workbench.quick_pick_open(), "Assistant: Attach did not open the image picker");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    content_click(studio, control(studio, "agent-composer"));
    press_key(studio.window, GLFW_KEY_ENTER, GLFW_MOD_SHIFT);
    studio.content->ProcessTextInput("Describe the selection");
    draw_once(studio);
    const auto draft = field(studio, "agent-composer")->GetValue();
    check(draft.find('\n') != std::string::npos && draft.find("Describe the selection") != std::string::npos &&
        agent.snapshot().messages.empty(), "Assistant: Shift+Enter did not keep a multiline draft");
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
    if (const auto* flag = std::getenv("RMLUI_VISUAL_SCREENSHOTS"); flag && std::string_view(flag) == "1") {
        const TemporaryDirectory output(studio);
        const auto file = output.path / "assistant.native.png";
        const auto& frame = studio.gpu.frame();
        std::vector<unsigned char> encoded;
        const auto error = lodepng::encode(encoded, frame_image(studio), frame.width, frame.height);
        if (error) throw std::runtime_error(std::string("Assistant screenshot: ") + lodepng_error_text(error));
        std::ofstream out(file, std::ios::binary);
        out.write(reinterpret_cast<const char*>(encoded.data()), static_cast<std::streamsize>(encoded.size()));
        if (!out) throw std::runtime_error("Assistant screenshot: failed to write PNG");
    }
#endif

    press_key(studio.window, GLFW_KEY_I, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    check(!studio.layout.open(agent_view) && studio.layout.selected(area) == previous &&
        !visible_field(studio, "agent-composer", draft), "Assistant: shortcut did not restore the previous pane");
    click(studio, studio.workbench.bounds(menu_bar_title("view")));
    choose(studio, agent_toggle_action);
    draw_once(studio);
    check(visible_field(studio, "agent-composer", draft), "Assistant: reopening from View lost the draft");
    // A shared client switches chats before the next frame presents it. A click on the old draft must not
    // start a picker for the new chat or carry the old context into the new composer.
    agent.dispatch({"new"});
    content_click(studio, control(studio, "agent-attach"));
    draw_once(studio);
    check(!studio.workbench.quick_pick_open() && visible_field(studio, "agent-composer", "") && selection_checked(false),
        "Assistant: switching conversations leaked the old draft, selection or image picker");
    press_key(studio.window, GLFW_KEY_I, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    check(studio.layout.selected(area) == previous && studio.undo.state() == before,
        "Assistant: local conversation actions changed the document or displaced the previous pane");
}

} // namespace rmlui_visual::studio_check
