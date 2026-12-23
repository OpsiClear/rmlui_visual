#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/inspector_stylesheet.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

// The Properties pane under a content element in a hidden window, placed by the controller at the start of each frame
// and ticked after the frame's input, as a host does.
struct PaneFixture {
    CanvasHarness h{1, 1000, 700};
    Document document;
    UndoStack undo{document};
    EvaluatedView view{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;
    InspectorModule inspector;
    // Whether the inspector's last tick asked for another frame.
    bool requested = false;

    PaneFixture() {
        auto element = h.body().GetOwnerDocument()->CreateElement("div");
        auto* content = h.body().AppendChild(std::move(element));
        for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"},
                {"left", "0px"}, {"top", "0px"}, {"width", "100%"}, {"height", "100%"}})
            content->SetProperty(name, value);
        context.content = content;
        context.frame = &h.workbench_frame();
        context.evaluated = &view;
        scene.attach(context);
        inspector.attach(context);
    }
    ~PaneFixture() {
        inspector.detach(context);
        scene.detach(context);
    }

    // Adds cube-1 with object.add and leaves no undo step, as for a document just opened.
    void add_cube() {
        check(bool(operators.run(add_object_operator)), "object.add failed");
        undo.clear();
    }

    // One frame: the controller places the pane, then between() runs as the frame's input and the ticks of earlier
    // modules would, then the modules tick.
    void draw(const std::function<void()>& between = {}) {
        h.frame([this, &between] {
            views.present(h.workbench(), h.workbench_frame(), {});
            views.dispatch(h.workbench());
            if (between) between();
            scene.tick(context);
            requested = inspector.tick(context);
        });
    }
    void settle() {
        for (int i = 0; i < 8; ++i) {
            draw();
            if (!requested) return;
        }
        check(false, "the inspector kept asking for frames");
    }
    Rml::ElementFormControlInput* input(const char* id) {
        return dynamic_cast<Rml::ElementFormControlInput*>(h.body().GetOwnerDocument()->GetElementById(id));
    }
    bool focused(Rml::Element* element) { return element && h.context().GetFocusElement() == element; }
    bool caret(Rml::ElementFormControlInput& input, int at) {
        int start = -1, end = -1;
        input.GetSelection(&start, &end, nullptr);
        return start == at && end == at;
    }
};

// Drives cube-1's location x to the view's time in flicks.
EvaluationProvider x_at_the_time() {
    EvaluationProvider provider;
    provider.id = "time";
    provider.evaluate = [](const Document& document, Time time, OverrideSink& sink) {
        auto transform = std::get<Transform>(*document.get("cube-1", object_transform_property));
        transform.translation.x = double(time.flicks);
        sink.set("cube-1", object_transform_property, transform);
    };
    return provider;
}

// A view that moves after the pane was placed and before the inspector's tick, as a time that the frame's input or an
// earlier module's tick sets, shows in that frame: the tick shows the new values in place, building nothing, and asks
// for no frame. A focused field with an edit keeps the user's text and caret; a focused field without one follows the
// values and keeps its caret.
void the_pane_follows_the_view_in_its_tick() {
    PaneFixture p;
    p.add_cube();
    p.view.add_provider(x_at_the_time());
    p.selection.select("cube-1");
    p.settle();
    auto* x = p.input("inspector-location-x");
    auto* y = p.input("inspector-location-y");
    check(x && y && x->GetValue() == "0" && y->GetValue() == "0", "the pane does not show cube-1 at time 0");
    check(y->Focus(), "Location Y took no focus");
    y->SetValue("5");
    y->SetSelectionRange(1, 1);
    p.draw([&] { p.view.set_time(Time{3}); });
    check(p.input("inspector-location-x") == x && x->GetValue() == "3",
        "the tick did not show Location X at the time set after the pane was placed");
    check(!p.requested, "the tick that showed the moved view asked for another frame");
    check(p.input("inspector-location-y") == y && y->GetValue() == "5" && p.caret(*y, 1) && p.focused(y) &&
        !p.undo.can_undo(), "the focused field's edit, caret or focus did not stay, or it committed");
    // The same text as shown is no edit: a focused field without one follows the values with its caret.
    y->SetValue("0");
    check(x->Focus() && !p.undo.can_undo(), "Location X took no focus, or leaving Location Y committed");
    x->SetSelectionRange(1, 1);
    p.draw([&] { p.view.set_time(Time{12}); });
    check(p.input("inspector-location-x") == x && x->GetValue() == "12" && p.caret(*x, 1) && p.focused(x) &&
        !p.requested, "a focused field without an edit did not follow the view in the tick with its caret");
    p.settle();
    check(x->GetValue() == "12" && !p.undo.can_undo(), "the next frame changed the shown values");
}


// A refused draft asks for one frame so the host displays the alert.
void a_refused_draft_asks_for_a_frame() {
    PaneFixture p;
    p.add_cube();
    p.selection.select("cube-1");
    p.settle();
    auto* x = p.input("inspector-location-x");
    auto* y = p.input("inspector-location-y");
    check(x && y && x->Focus(), "Location X took no focus");
    p.draw([&] {
        x->SetValue("abc");
        y->Focus();
    });
    check(p.requested, "a refused draft asked for no frame");
    const auto refusal = p.inspector.take_refusal();
    check(refusal && !refusal->reason.empty() && !p.undo.can_undo(), "the draft was not refused");
    p.draw();
    check(!p.requested, "the frame after the refusal asked for another");
}

void controls_pane_renders_and_commits_all_12_gui_types() {
    PaneFixture p;
    p.h.add_content_sheet(inspector_stylesheet);
    register_scene_type_operators(p.operators);

    const std::vector<float> px{0.f, 1.f, 2.f};
    const std::vector<float> py{1.f, 2.f, 3.f, 4.f, 5.f, 6.f};
    const auto bx = Blob::from_bytes(
        std::vector<std::uint8_t>(reinterpret_cast<const std::uint8_t*>(px.data()),
            reinterpret_cast<const std::uint8_t*>(px.data() + px.size())),
        BlobDType::Float32, {3});
    const auto by = Blob::from_bytes(
        std::vector<std::uint8_t>(reinterpret_cast<const std::uint8_t*>(py.data()),
            reinterpret_cast<const std::uint8_t*>(py.data() + py.size())),
        BlobDType::Float32, {2, 3});
    const auto img_blob = Blob::from_bytes({255, 0, 0, 128, 0, 255, 0, 255}, BlobDType::UInt8, {1, 2, 4});

    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-folder")},
        {"type", std::string(gui_folder_type)}, {"label", std::string("Settings")}, {"order", 1.0}})), "add folder");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-btn")},
        {"type", std::string(gui_button_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Run")}, {"order", 1.0}})), "add btn");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-chk")},
        {"type", std::string(gui_checkbox_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Enable")}, {"order", 2.0}})), "add chk");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-num")},
        {"type", std::string(gui_number_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Count")}, {"min", 0.0}, {"max", 10.0}, {"order", 3.0}})), "add num");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-sld")},
        {"type", std::string(gui_slider_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Gain")}, {"min", 0.0}, {"max", 2.0}, {"step", 0.1}, {"order", 4.0}})), "add sld");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-vec")},
        {"type", std::string(gui_vector3_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Pos")}, {"order", 5.0}})), "add vec");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-txt")},
        {"type", std::string(gui_text_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Tag")}, {"order", 6.0}})), "add txt");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-dd")},
        {"type", std::string(gui_dropdown_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Mode")}, {"options", std::string("A, B, C")}, {"order", 7.0}})), "add dd");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-col")},
        {"type", std::string(gui_color_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Tint")}, {"order", 8.0}})), "add col");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-md")},
        {"type", std::string(gui_markdown_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Doc")}, {"content", std::string("# Title\n### Sub\n- Item\n\nBody")},
        {"order", 9.0}})), "add md");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-plot")},
        {"type", std::string(gui_plot_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Loss")}, {"x", bx}, {"y", by}, {"series_labels", std::string("train, val")},
        {"order", 10.0}})), "add plot");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-img")},
        {"type", std::string(gui_image_type)}, {"parent", std::string("g-folder")},
        {"label", std::string("Preview")}, {"data", img_blob}, {"order", 11.0}})), "add img");
    p.undo.clear();

    p.layout.reveal(controls_view);
    p.settle();

    auto& doc = *p.h.body().GetOwnerDocument();
    auto* folder_toggle = doc.GetElementById("gui-folder-toggle-g-folder");
    auto* folder_body = doc.GetElementById("gui-folder-body-g-folder");
    auto* btn = doc.GetElementById("gui-ctrl-g-btn");
    auto* chk = p.input("gui-ctrl-g-chk");
    auto* num = p.input("gui-ctrl-g-num");
    auto* sld = p.input("gui-ctrl-g-sld");
    auto* vec_y = p.input("gui-ctrl-g-vec-y");
    auto* txt = p.input("gui-ctrl-g-txt");
    auto* dd = dynamic_cast<Rml::ElementFormControlSelect*>(doc.GetElementById("gui-ctrl-g-dd"));
    auto* col = p.input("gui-ctrl-g-col");
    auto* md = doc.GetElementById("gui-ctrl-g-md");
    auto* plot_canvas = doc.GetElementById("gui-plot-canvas-g-plot");
    auto* img_canvas = doc.GetElementById("gui-image-canvas-g-img");

    check(folder_toggle && folder_body && btn && chk && num && sld && vec_y && txt && dd && col && md &&
        plot_canvas && img_canvas, "all 12 gui_* elements should be mounted");
    check(plot_canvas->GetBox().GetSize().y > 10.f && img_canvas->GetBox().GetSize().y > 10.f,
        "plot and image custom elements must lay out with non-zero height");

    folder_toggle->Click();
    p.settle();
    check(folder_body->IsClassSet("collapsed"), "folder toggle should collapse body");
    folder_toggle->Click();
    p.settle();
    check(!folder_body->IsClassSet("collapsed"), "folder toggle should expand body");

    btn->Click();
    p.settle();
    check(std::get<std::int64_t>(*p.document.get("g-btn", "clicks")) == 1, "button click should increment clicks");

    chk->Click();
    p.settle();
    check(std::get<bool>(*p.document.get("g-chk", "value")), "checkbox click should set value true");
    chk->GetParentNode()->GetLastChild()->Click();
    p.settle();
    check(!std::get<bool>(*p.document.get("g-chk", "value")), "checkbox label should clear the value");
    chk->GetParentNode()->GetLastChild()->Click();
    p.settle();
    check(std::get<bool>(*p.document.get("g-chk", "value")), "checkbox label should restore the value");

    check(num->Focus(), "number input failed to focus");
    num->SetValue("25");
    num->Blur();
    p.settle();
    check(std::get<double>(*p.document.get("g-num", "value")) == 10.0 && num->GetValue() == "10",
        "number commit should clamp to max and refresh UI");

    check(num->Focus(), "number input failed to re-focus");
    num->SetValue("nope");
    num->Blur();
    p.draw();
    const auto num_refusal = p.inspector.take_refusal();
    check(num_refusal && !num_refusal->reason.empty(), "invalid number draft must refuse");
    p.settle();

    sld->DispatchEvent(Rml::EventId::Change, {{"value", Rml::Variant(Rml::String("0.8"))}});
    p.settle();
    check(std::abs(std::get<double>(*p.document.get("g-sld", "value")) - 0.8) < 1e-6,
        "slider change should commit value");
    auto* gain = p.input("gui-slider-val-g-sld");
    check(gain && gain->GetValue() == "0.8" && sld->Focus(), "slider value or focus missing");
    p.h.context().ProcessKeyDown(Rml::Input::KI_RIGHT, 0);
    p.h.context().ProcessKeyUp(Rml::Input::KI_RIGHT, 0);
    p.settle();
    check(std::abs(std::stod(gain->GetValue()) - 0.9) < 1e-6 && gain->Focus(),
        "the keyboard step did not reach the editable slider value");
    gain->SetValue("1.3");
    gain->Blur();
    p.settle();
    check(std::abs(std::get<double>(*p.document.get("g-sld", "value")) - 1.3) < 1e-6 && gain->GetValue() == "1.3",
        "editing the slider number did not change the document");
    check(gain->Focus(), "slider value failed to re-focus");
    gain->SetValue("1.5x");
    gain->Blur();
    p.settle();
    check(p.inspector.take_refusal().has_value() && gain->GetValue() == "1.3",
        "invalid slider draft should refuse and restore the committed value");

    check(vec_y->Focus(), "vec3 y failed to focus");
    vec_y->SetValue("3.5");
    vec_y->SetSelectionRange(1, 1);
    const auto resize = [&](float fraction) {
        p.layout.extent(ViewArea::SecondarySideBar).fraction = fraction;
        p.settle();
    };
    const float saved = p.layout.extent(ViewArea::SecondarySideBar).fraction;
    const auto axis = [&](const char* id) {
        auto* edit = p.input(id);
        check(edit != nullptr, "missing vector edit");
        return edit->GetAbsoluteOffset(Rml::BoxArea::Border);
    };
    resize(.12f);
    const auto narrow_x = axis("gui-ctrl-g-vec-x"), narrow_y = axis("gui-ctrl-g-vec-y"), narrow_z = axis("gui-ctrl-g-vec-z");
    check(narrow_x.y < narrow_y.y && narrow_y.y < narrow_z.y && narrow_x.x == narrow_z.x,
        "narrow vector edits should stack together");
    resize(.4f);
    const auto wide_x = axis("gui-ctrl-g-vec-x"), wide_y = axis("gui-ctrl-g-vec-y"), wide_z = axis("gui-ctrl-g-vec-z");
    check(wide_x.x < wide_y.x && wide_y.x < wide_z.x && wide_x.y == wide_z.y,
        "wide vector edits should share one row");
    check(p.input("gui-ctrl-g-vec-y") == vec_y && p.focused(vec_y) && p.caret(*vec_y, 1) && vec_y->GetValue() == "3.5",
        "vector reflow lost the focused edit");
    resize(saved);
    vec_y->Blur();
    p.settle();
    check(std::get<Vec3>(*p.document.get("g-vec", "value")).y == 3.5, "vec3 y commit failed");

    check(txt->Focus(), "text failed to focus");
    txt->SetValue("hello");
    txt->Blur();
    p.settle();
    check(std::get<std::string>(*p.document.get("g-txt", "value")) == "hello", "text commit failed");

    dd->SetSelection(2);
    p.settle();
    check(std::get<std::string>(*p.document.get("g-dd", "value")) == "C", "dropdown selection commit failed");

    check(col->Focus(), "color failed to focus");
    col->SetValue("#112233");
    col->Blur();
    p.settle();
    check(format_color(std::get<DocumentColor>(*p.document.get("g-col", "value"))) == "#112233FF",
        "color commit failed");

    GuiStreamOverrides streams;
    streams["g-sld"]["value"] = 1.75;
    p.inspector.set_stream_overrides(&streams, 1);
    p.settle();
    gain = p.input("gui-slider-val-g-sld");
    check(gain && gain->GetValue() == "1.75", "stream override should update slider readout");
    check(std::abs(std::get<double>(*p.document.get("g-sld", "value")) - 1.3) < 1e-6,
        "stream override must not mutate document value");
    p.inspector.set_stream_overrides(nullptr, 2);
    p.settle();

    check(p.undo.undo() && format_color(std::get<DocumentColor>(*p.document.get("g-col", "value"))) != "#112233FF",
        "undo should revert color commit");
    p.settle();

    // Regression checks: scrolling overflow, slider clamping, and rebuild_keeping_focus on non-text controls.
    Rml::ElementList controls_panes;
    doc.GetElementsByClassName(controls_panes, "controls-pane");
    auto* controls_pane_el = controls_panes.empty() ? nullptr : controls_panes.front();
    check(controls_pane_el && controls_pane_el->GetProperty<Rml::Style::Overflow>("overflow-y") == Rml::Style::Overflow::Auto,
        "ControlsPane must allow vertical scrolling via overflow-y: auto");

    const auto clamped_slider = commit_gui_slider(p.operators, p.document, "g-sld", 99.0);
    check(bool(clamped_slider) && std::abs(std::get<double>(*p.document.get("g-sld", "value")) - 2.0) < 1e-6,
        "commit_gui_slider should clamp to max");

    chk = p.input("gui-ctrl-g-chk");
    check(chk && chk->Focus(), "checkbox failed to focus for rebuild_keeping_focus");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-extra-text")},
        {"type", std::string(gui_text_type)}, {"label", std::string("Extra")}, {"value", std::string("hi")},
        {"order", 12.0}})), "add extra control to trigger rebuild_keeping_focus");
    p.settle();
    auto* chk_after = p.input("gui-ctrl-g-chk");
    check(chk_after && chk_after->HasAttribute("checked"),
        "rebuild_keeping_focus must preserve checked attribute on focused checkbox");

    dd = dynamic_cast<Rml::ElementFormControlSelect*>(doc.GetElementById("gui-ctrl-g-dd"));
    check(dd && dd->Focus(), "dropdown failed to focus for rebuild_keeping_focus");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-extra-dd")},
        {"type", std::string(gui_dropdown_type)}, {"label", std::string("EmptyDd")},
        {"options", std::string("One,Two")}, {"value", std::string("")}, {"order", 13.0}})),
        "add dropdown with empty initial value");
    p.settle();
    auto* empty_dd = dynamic_cast<Rml::ElementFormControlSelect*>(doc.GetElementById("gui-ctrl-g-extra-dd"));
    check(empty_dd && empty_dd->GetValue() == "One", "empty dropdown auto-selects option 0");
    check(empty_dd->Focus(), "empty dropdown failed to focus");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-extra-chk")},
        {"type", std::string(gui_checkbox_type)}, {"label", std::string("ExtraChk")}, {"order", 14.0}})),
        "trigger rebuild while unedited dropdown focused");
    p.settle();
    empty_dd = dynamic_cast<Rml::ElementFormControlSelect*>(doc.GetElementById("gui-ctrl-g-extra-dd"));
    check(empty_dd && empty_dd->GetValue() == "One",
        "unedited dropdown selection must survive rebuild_keeping_focus");

    auto* sld_after = p.input("gui-ctrl-g-sld");
    check(sld_after && sld_after->Focus(), "slider failed to focus");
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("g-extra-chk2")},
        {"type", std::string(gui_checkbox_type)}, {"label", std::string("ExtraChk2")}, {"order", 15.0}})),
        "trigger rebuild while slider focused");
    p.settle();
    check(p.input("gui-ctrl-g-sld") && doc.GetContext()->GetFocusElement() == p.input("gui-ctrl-g-sld"),
        "rebuild_keeping_focus must preserve slider focus cleanly");

    check(p.h.log.empty(), "ControlsPane should produce zero RmlUi log warnings or errors");
}

// The pane sets the text size that its controls inherit.
void controls_follow_the_interface_scale() {
    PaneFixture p;
    p.h.add_content_sheet(inspector_stylesheet);
    register_scene_type_operators(p.operators);
    check(bool(p.operators.run(scene_add_object_operator, {{"id", std::string("count")},
        {"type", std::string(gui_number_type)}, {"label", std::string("Count")}})), "add number");
    p.layout.reveal(controls_view);
    p.settle();
    const auto text_size = [&](const char* selector) {
        auto* element = p.h.body().QuerySelector(selector);
        check(element, "the Controls pane is incomplete");
        return element->GetComputedValues().font_size();
    };
    const auto pane = text_size(".controls-pane"), field = text_size("#gui-ctrl-count");
    p.h.set_dp_ratio(2);
    p.settle();
    check(pane > 0 && text_size(".controls-pane") == 2 * pane && text_size("#gui-ctrl-count") == 2 * field,
        "the controls keep their text size at twice the interface scale");
}

void data_controls_follow_streams_and_commit_through_the_inspector() {
    PaneFixture p;
    p.h.add_content_sheet(inspector_stylesheet);
    register_scene_type_operators(p.operators);
    const auto bytes = [](std::initializer_list<std::uint8_t> data) {
        return Blob::from_bytes(std::vector<std::uint8_t>(data), BlobDType::UInt8, {data.size()});
    };
    const auto add = [&](std::string id, std::string type, Properties props) {
        props.emplace("id", std::move(id));
        props.emplace("type", std::move(type));
        check(bool(p.operators.run(scene_add_object_operator, props)), "add GUI control");
    };
    add("range", gui_range_slider_type, {{"histogram", bytes({0, 2, 4})}});
    add("scatter", gui_scatter_type, {{"x", bytes({0, 10, 20})}, {"y", bytes({0, 10})},
        {"color_values", bytes({4})}, {"point_ids", std::string("left")}});
    const std::string channels = R"json([{"id":"a","name":"Line \u03b1","visible":true,"gamma":1,"opacity":2}])json";
    add("channels", gui_channel_list_type, {{"channels_json", channels}});
    add("file", gui_file_picker_type,
        {{"mode", std::string("open_folder")}, {"filters", std::string("Any")}, {"placeholder", std::string("Folder")}});
    const auto tree = project_gui_tree(p.view);
    const auto find = [&](std::string_view id) -> const GuiControlNode& {
        for (const auto& node : tree) if (node.id == id) return node;
        throw std::runtime_error("Missing GUI control");
    };
    check(find("range").histogram == std::vector<double>{0.0, 0.5, 1.0}, "histogram is normalized");
    const auto& points = find("scatter").points;
    check(points.size() == 2 && points[0].id == "left" && points[1].id == "1" &&
        points[0].color == 4.0 && !points[1].color, "scatter pairs finite coordinates and preserves original indices");
    check(find("channels").channels[0].opacity == 1.0 && find("channels").channels[0].name == u8"Line \u03b1",
        "channel JSON decodes escapes and clamps opacity");
    check(!parse_gui_channels("[{\"id\":\"a\",\"min\":1e309}]"), "nonfinite channel fields are rejected");
    check(!parse_gui_channels("[{\"id\":\"a\"},]"), "trailing commas are rejected");
    check(!commit_gui_range_slider(p.operators, p.document, "range", 0.0, 1.0,
        std::numeric_limits<double>::quiet_NaN()), "nonfinite ranges are rejected");

    p.undo.clear();
    p.layout.reveal(controls_view);
    p.settle();
    auto& doc = *p.h.body().GetOwnerDocument();
    auto* range = p.input("gui-ctrl-range-x");
    auto* gamma = p.input("gui-ctrl-range-z");
    auto* scatter = doc.GetElementById("gui-ctrl-scatter");
    auto* histogram = doc.GetElementById("gui-histogram-range");
    auto* channel = p.input("gui-ctrl-channels-channel-0-visible");
    auto* opacity = p.input("gui-ctrl-channels-channel-0-3");
    auto* file = p.input("gui-ctrl-file");
    auto* browse = doc.GetElementById("gui-ctrl-file-browse");
    check(range && gamma && scatter && histogram && channel && opacity && file && browse,
        "all four controls and their inputs are mounted");
    check(histogram->GetBox().GetSize().y > 0 && scatter->GetBox().GetSize().y > 0,
        "histogram and scatter surfaces have height");

    range->DispatchEvent("mousedown", {{"button", Rml::Variant(0)}});
    range->SetValue("0.25");
    range->DispatchEvent("change", {{"value", Rml::Variant(Rml::String("0.25"))}});
    GuiStreamOverrides streams;
    streams["range"]["histogram"] = bytes({5, 1});
    p.inspector.set_stream_overrides(&streams, 1);
    p.settle();
    check(p.input("gui-ctrl-range-x") == range && p.input("gui-ctrl-range-z") == gamma &&
        doc.GetElementById("gui-histogram-range") == histogram && !p.undo.can_undo(),
        "a histogram update keeps the drag mounted and produces no commit");
    range->DispatchEvent("mouseup", {{"button", Rml::Variant(0)}});
    p.settle();
    const auto stored = std::get<Vec3>(*p.document.get("range", "range"));
    check(std::abs(stored.x - 0.25) < 1e-6 && stored.y == 1.0 && stored.z == 1.0,
        "releasing the range commits the single vector");
    check(p.undo.undo() && !p.undo.can_undo() && std::get<Vec3>(*p.document.get("range", "range")).x == 0.0,
        "range uses one undo step");
    p.inspector.set_stream_overrides(nullptr, 2);
    p.settle();

    scatter = doc.GetElementById("gui-ctrl-scatter");
    channel = p.input("gui-ctrl-channels-channel-0-visible");
    opacity = p.input("gui-ctrl-channels-channel-0-3");
    file = p.input("gui-ctrl-file");
    browse = doc.GetElementById("gui-ctrl-file-browse");
    check(scatter && channel && opacity && file && browse, "controls remain available after Undo");

    const auto origin = scatter->GetAbsoluteOffset(Rml::BoxArea::Content);
    const auto size = scatter->GetBox().GetSize(Rml::BoxArea::Content);
    scatter->DispatchEvent("click", {{"mouse_x", Rml::Variant(origin.x + 8.f)},
        {"mouse_y", Rml::Variant(origin.y + size.y - 8.f)}});
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "left",
        "scatter click selects a point");
    scatter->DispatchEvent("click", {{"mouse_x", Rml::Variant(origin.x + size.x - 8.f)},
        {"mouse_y", Rml::Variant(origin.y + 8.f)}, {"shift_key", Rml::Variant(true)}});
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "left,1",
        "Shift adds a scatter point");
    const auto pointer = [&](float x, float y, bool shift) {
        return Rml::Dictionary{{"mouse_x", Rml::Variant(origin.x + x)}, {"mouse_y", Rml::Variant(origin.y + y)},
            {"button", Rml::Variant(0)}, {"shift_key", Rml::Variant(shift)}};
    };
    scatter->DispatchEvent("click", pointer(size.x / 2.f, size.y / 2.f, false));
    scatter->DispatchEvent("mousedown", pointer(1.f, 1.f, true));
    scatter->DispatchEvent("drag", pointer(size.x - 1.f, size.y - 1.f, true));
    scatter->DispatchEvent("dragend", pointer(size.x - 1.f, size.y - 1.f, true));
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "left,1",
        "Shift-drag selects both points in the marquee");

    const auto key = [&](Rml::Input::KeyIdentifier value) {
        scatter->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(value))}});
    };
    check(scatter->Focus(), "scatter takes keyboard focus");
    key(Rml::Input::KI_LEFT);
    key(Rml::Input::KI_RETURN);
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "left",
        "Left and Enter select the focused scatter point");
    key(Rml::Input::KI_RIGHT);
    key(Rml::Input::KI_SPACE);
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "1",
        "Right and Space select the other scatter point");

    scatter->DispatchEvent("mousedown", pointer(1.f, 1.f, true));
    scatter->DispatchEvent("drag", pointer(20.f, 20.f, true));
    streams["scatter"]["point_ids"] = std::string("old,1");
    p.inspector.set_stream_overrides(&streams, 3);
    p.settle();
    streams["scatter"]["point_ids"] = std::string("latest,1");
    p.inspector.set_stream_overrides(&streams, 4);
    p.settle();
    scatter->DispatchEvent("dragend", pointer(20.f, 20.f, true));
    scatter->DispatchEvent("click", pointer(8.f, size.y - 8.f, false));
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "latest",
        "releasing on empty space applies the newest deferred samples");
    scatter->DispatchEvent("mousedown", pointer(1.f, 1.f, true));
    scatter->DispatchEvent("drag", pointer(20.f, 20.f, true));
    streams["scatter"]["point_ids"] = std::string("cancelled,1");
    p.inspector.set_stream_overrides(&streams, 5);
    p.settle();
    key(Rml::Input::KI_ESCAPE);
    scatter->DispatchEvent("click", pointer(8.f, size.y - 8.f, false));
    check(std::get<std::string>(*p.document.get("scatter", "selected_ids")) == "cancelled",
        "cancelling the marquee applies deferred samples");

    channel->Click();
    check(opacity->Focus(), "channel opacity takes focus");
    opacity->SetValue("0.4");
    opacity->Blur();
    p.settle();
    const auto settings = parse_gui_channels(std::get<std::string>(*p.document.get("channels", "channels_json")));
    check(settings && !settings->front().visible && settings->front().opacity == 0.4,
        "channel toggle and numeric edits commit the updated list");

    check(file->Focus(), "path takes focus");
    file->SetValue("typed");
    file->Blur();
    p.settle();
    check(std::get<std::string>(*p.document.get("file", "path")) == "typed", "editable path commits");
    check(!browse->HasAttribute("disabled"), "Browse is available without a host handler");
    browse->Click();
    int selection_start = 0, selection_end = 0;
    file->GetSelection(&selection_start, &selection_end, nullptr);
    check(p.h.context().GetFocusElement() == file && selection_start == 0 && selection_end == 5,
        "Browse focuses and selects the inline path");
    file->Blur();
    int calls = 0;
    p.inspector.set_file_picker_handler([&](const InspectorModule::FilePickerRequest& request) {
        check(request.id == "file" && request.path == "typed" && request.mode == "open_folder" &&
            request.filters == "Any", "Browse forwards current path and picker settings");
        ++calls;
        return std::optional<std::string>("chosen");
    });
    p.settle();
    browse->Click();
    check(calls == 1 && std::get<std::string>(*p.document.get("file", "path")) == "chosen",
        "Browse applies the host result");

    const auto preserve = [&](const char* field, const char* replacement, std::string draft, const auto& change) {
        auto* input = p.input(field);
        check(input && input->Focus(), "draft input takes focus");
        input->SetValue(draft);
        input->SetSelectionRange(1, 3);
        change();
        p.settle();
        auto* next = p.input(replacement);
        check(next && p.h.context().GetFocusElement() == next && next->GetValue() == draft,
            "structural rebuild restores the draft on its stable field");
        int start = 0, end = 0;
        next->GetSelection(&start, &end, nullptr);
        check(start == 1 && end == 3, "structural rebuild restores the caret selection");
        next->Blur();
    };
    preserve("gui-ctrl-range-z", "gui-ctrl-range-z", "1.25", [&] {
        add("extra-gamma", gui_number_type, {});
    });
    preserve("gui-ctrl-channels-channel-0-3", "gui-ctrl-channels-channel-1-3", "0.75", [&] {
        auto reversed = *settings;
        auto other = reversed[0];
        other.id = "other";
        reversed.insert(reversed.begin(), other);
        const auto raw = serialize_gui_channels(reversed);
        check(bool(commit_gui_channel_list(p.operators, p.document, "channels", raw)), "insert another channel");
    });
    preserve("gui-ctrl-file", "gui-ctrl-file", "draft-path", [&] {
        add("extra-path", gui_number_type, {});
    });
}

}

int main() {
    return run_cases("inspector_pane_test.cpp", {
        {"the_pane_follows_the_view_in_its_tick", the_pane_follows_the_view_in_its_tick},
        {"a_refused_draft_asks_for_a_frame", a_refused_draft_asks_for_a_frame},
        {"controls_pane_renders_and_commits_all_12_gui_types", controls_pane_renders_and_commits_all_12_gui_types},
        {"data_controls_follow_streams_and_commit", data_controls_follow_streams_and_commit_through_the_inspector},
        {"controls_follow_the_interface_scale", controls_follow_the_interface_scale},
    });
}
