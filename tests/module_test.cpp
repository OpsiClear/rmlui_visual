#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/property_panel.hpp>

#include "check.hpp"

#include <type_traits>

using namespace rmlui_visual;

namespace {

class ProbeModule : public Module {
public:
    std::string_view id() const override { return "probe"; }

    void attach(ModuleContext& context) override {
        context.operators.add({"probe.touch", "Touch Probe", "Probe"},
            [](const Document&, const OperatorParams&, const ActionContext&) {
                Change change;
                change.create("probe", "probe", {});
                return change;
            });
        context.views.register_view({"probe.view", "", "Probe", "", ViewArea::PrimarySideBar});
    }

    void detach(ModuleContext& context) override {
        context.operators.remove("probe.touch");
        context.views.unregister_view("probe.view");
        context.layout.remove_container("probe.view");
    }
};

void attach_detach_and_attach_again() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    ContextKeyService keys;
    ViewLayout layout({});
    WorkbenchController views(layout, actions, keys);
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    ProbeModule probe;

    probe.attach(context);
    check(actions.describe("probe.touch") && layout.has_view("probe.view"), "attach registered nothing");
    check(operators.run("probe.touch") && document.contains("probe"), "probe operator did not run");
    probe.detach(context);
    check(!actions.describe("probe.touch") && !layout.has_view("probe.view"), "detach left contributions");
    probe.attach(context);
    check(actions.describe("probe.touch") && layout.has_view("probe.view"), "second attach registered nothing");
    probe.detach(context);
}

}

int main() {
    return run_cases("module_test.cpp", {
        {"document_and_property_panel_headers_coexist", [] {
            static_assert(!std::is_same_v<DocumentValue, PropertyValue>);
        }},
        {"modules_attach_detach_and_attach_again", attach_detach_and_attach_again},
    });
}
