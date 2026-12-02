#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <functional>
#include <utility>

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


// A draft refused by the frame's input asks for one frame through the tick, so a host that waits for events shows the
// refusal, and asks for none once the frame was drawn, taken or not.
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

}

int main() {
    return run_cases("inspector_pane_test.cpp", {
        {"the_pane_follows_the_view_in_its_tick", the_pane_follows_the_view_in_its_tick},
        {"a_refused_draft_asks_for_a_frame", a_refused_draft_asks_for_a_frame},
    });
}
