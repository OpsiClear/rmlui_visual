#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/property_panel.hpp>

#include "check.hpp"

#include <string>
#include <type_traits>
#include <vector>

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
        {"default_tick_requests_nothing", [] {
            Document document;
            UndoStack undo(document);
            ActionRegistry actions;
            OperatorRegistry operators(document, undo, actions);
            ContextKeyService keys;
            ViewLayout layout({});
            WorkbenchController views(layout, actions, keys);
            Selection selection;
            ModuleContext context{operators, document, selection, views, layout};
            check(!context.actions && !context.keys && !context.translate, "the new services are not null by default");
            ProbeModule probe;
            probe.attach(context);
            check(!probe.tick(context), "the default tick asked for another frame");
            probe.detach(context);
        }},
        {"prune_passes_the_primary_on", [] {
            Document document;
            Change change;
            change.create("a", "cube").create("b", "cube").create("c", "cube");
            document.apply(change);
            Selection selection;
            selection.select("a");
            selection.add("b");
            selection.add("c");
            Change remove;
            remove.remove("c");
            document.apply(remove);
            check(selection.prune(document) && selection.primary == "b" &&
                selection.objects == std::vector<std::string>{"a", "b"}, "primary not passed on");
            check(!selection.prune(document), "a second prune changed the selection");
        }},
        {"prune_repairs_a_missing_primary", [] {
            Document document;
            Change change;
            change.create("a", "cube").create("b", "cube");
            document.apply(change);
            Selection selection;
            selection.objects = {"a", "b"};
            check(selection.prune(document) && selection.primary == "b" &&
                selection.objects == std::vector<std::string>{"a", "b"}, "prune did not make b the primary");
            check(!selection.prune(document), "a second prune changed the selection");
        }},
        {"toggle_and_select", [] {
            Selection selection;
            selection.select("a");
            selection.toggle("b");
            check(selection.objects == std::vector<std::string>{"a", "b"} && selection.primary == "b" &&
                selection.contains("a") && selection.contains("b"), "toggle did not add b as the primary");
            selection.toggle("b");
            check(selection.objects == std::vector<std::string>{"a"} && selection.primary == "a" &&
                !selection.contains("b"), "toggle did not remove b and pass the primary to a");
            selection.select("");
            check(selection.empty() && selection.primary.empty(), "select of an empty ID did not clear");
            Selection other;
            other.add("a");
            other.select("b");
            check(other.objects == std::vector<std::string>{"b"} && other.primary == "b" && other != selection,
                "select did not replace the selection");
            other.clear();
            check(other == selection, "clear did not empty the selection");
        }},
    });
}
