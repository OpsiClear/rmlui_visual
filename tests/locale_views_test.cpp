// Shows the native views in the pseudo language, which marks every localized text, and reports what a screen reader or
// a tooltip would still say in plain English.
#include <rmlui_visual/agent_pane.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/node_graph.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/timeline_stylesheet.hpp>
#include <rmlui_visual/workbench_manifest.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include <RmlUi/Core/ElementText.h>
#include <nlohmann/json.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace rmlui_visual;

using Texts = std::vector<std::pair<std::string, std::string>>;  // Where a text is, and the text.
using Words = std::vector<std::string_view>;

bool word_character(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }

// The part of a text that neither came from localize() nor is one of the fixture's own words.
std::string unlocalized(std::string_view text, const Words& data) {
    std::string rest;
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto two = text.substr(i, 2);
        if (two == "\302\253") {
            ++depth;
            ++i;
        } else if (two == "\302\273") {
            --depth;
            ++i;
        } else if (depth == 0) {
            rest += text[i];
        }
    }
    for (const auto word : data) {
        for (std::size_t at = 0; (at = rest.find(word, at)) != std::string::npos;) {
            const auto end = at + word.size();
            if ((at > 0 && word_character(rest[at - 1])) || (end < rest.size() && word_character(rest[end]))) {
                at = end;
                continue;
            }
            rest.erase(at, word.size());
        }
    }
    const bool words = std::any_of(rest.begin(), rest.end(),
        [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; });
    return words ? rest : std::string();
}

void add_controls(Texts& texts, const AccessibilityFrame& frame) {
    for (const auto& control : frame.controls) {
        texts.emplace_back(control.id + " name", control.name);
        texts.emplace_back(control.id + " help", control.help);
    }
}

// The visible text of a content document and the names and tooltips of its elements, which includes panes that do not
// publish accessibility controls. Field values are data and are not read.
void add_elements(Texts& texts, Rml::Element& element) {
    if (auto* text = dynamic_cast<Rml::ElementText*>(&element)) {
        auto* parent = element.GetParentNode();
        texts.emplace_back("text in " + (parent ? parent->GetAddress() : std::string()), text->GetText());
        return;
    }
    if (!element.IsVisible()) return;
    for (const char* name : {"aria-label", "aria-description", "placeholder", "title", "data-help"})
        texts.emplace_back(element.GetAddress() + " " + name, element.GetAttribute<Rml::String>(name, ""));
    for (int i = 0; i < element.GetNumChildren(); ++i) add_elements(texts, *element.GetChild(i));
}

void check_localized(const Texts& texts, const Words& data) {
    std::string problems;
    bool any = false;
    for (const auto& [where, text] : texts) {
        any |= text.find("\302\253") != std::string::npos;
        if (const auto rest = unlocalized(text, data); !rest.empty())
            problems += "\n  " + where + ": \"" + text + "\" keeps \"" + rest + "\"";
    }
    check(any, "nothing on the screen is localized");
    if (!problems.empty()) throw std::runtime_error("text that bypassed localize():" + problems);
}

void check_equal(const Texts& before, const Texts& after) {
    for (std::size_t i = 0; i < std::min(before.size(), after.size()); ++i) {
        if (before[i] != after[i])
            throw std::runtime_error(before[i].first + " was \"" + before[i].second + "\" in English and is \"" +
                after[i].second + "\" at " + after[i].first + " after returning to it");
    }
    check(before.size() == after.size(), "returning to English did not restore the same texts");
}

// Every case starts and ends in English, also when it throws.
struct English {
    English() { select_language("en"); }
    ~English() { select_language("en"); }
};

// Reads the same mounted views in English, in the pseudo language and in English again.
void check_live_switch(const std::function<Texts()>& read, const Words& data) {
    const auto english = read();
    check(select_language(pseudo_language), "there is no pseudo language");
    check_localized(read(), data);
    select_language("en");
    check_equal(english, read());
}

struct ModulesFixture {
    English language;
    CanvasHarness h{1, 1280, 900};
    Document document;
    UndoStack undo{document};
    EvaluatedView view{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ObjectTypes types;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;
    InspectorModule inspector;
    TimelineModule timeline;

    ModulesFixture() {
        h.add_content_sheet(timeline_stylesheet);
        auto element = h.body().GetOwnerDocument()->CreateElement("div");
        auto* content = h.body().AppendChild(std::move(element));
        for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"},
                {"left", "0px"}, {"top", "0px"}, {"width", "100%"}, {"height", "100%"}})
            content->SetProperty(name, value);
        context.content = content;
        context.frame = &h.workbench_frame();
        context.types = &types;
        context.evaluated = &view;
        context.actions = &actions;
        context.keys = &keys;
        actions.use_context_keys(&keys);
        scene.attach(context);
        inspector.attach(context);
        timeline.attach(context);
    }
    ~ModulesFixture() {
        timeline.detach(context);
        inspector.detach(context);
        scene.detach(context);
    }

    Texts read() {
        for (int i = 0; i < 4; ++i) {
            h.frame([this] {
                views.present(h.workbench(), h.workbench_frame(), {});
                views.dispatch(h.workbench());
                scene.tick(context);
                inspector.tick(context);
                timeline.tick(context);
            });
        }
        AccessibilityFrame frame;
        timeline.describe_accessibility(frame, h.workbench_frame().framebuffer_scale);
        h.workbench().describe_accessibility(frame);
        Texts texts;
        add_controls(texts, frame);
        add_elements(texts, h.body());
        return texts;
    }
};

// Object names and types, and the axis letters of vectors and colors.
const Words scene_words{"Cube 1", "cube-1", "cube", "Sequence 1", "sequence", "Track 1", "Clip 1", "X", "Y", "Z"};

void empty_panes_follow_the_language() {
    ModulesFixture f;
    check_live_switch([&] { return f.read(); }, scene_words);
}

void scene_panes_follow_the_language() {
    ModulesFixture f;
    check(bool(f.operators.run(add_object_operator)), "object.add failed");
    f.selection.select("cube-1");
    check(bool(f.operators.run(key_property_operator, {{"object", std::string("cube-1")},
        {"property", std::string(object_transform_property)}, {"component", std::string("translation.x")},
        {"time", Time{}}})), "the cube was not keyed");
    check_live_switch([&] { return f.read(); }, scene_words);

    f.layout.reveal(controls_view);
    check_live_switch([&] { return f.read(); }, scene_words);
}

void retained_views_follow_the_language() {
    English language;
    CanvasHarness h{1, 900, 700};
    h.add_content_sheet(workbench_views_stylesheet);
    h.body().SetProperty("width", "100%");
    h.body().SetProperty("height", "100%");
    const auto slot = [&](const char* height) {
        auto* element = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
        element->SetProperty("display", "block");
        element->SetProperty("width", "100%");
        element->SetProperty("height", height);
        return element;
    };
    TableView table(*slot("40%"), [](auto&&...) {});
    JobsViewPane jobs(*slot("50%"), [](auto&&...) {});

    TableModel model("records");
    model.set_columns({{"sample", "Sample"}, {"count", "Count", true, false}});
    model.set_rows({{"a", {{"Alder", {}}, {"4", 4.0}}}, {"b", {{"Birch", {}}, {"9", 9.0}}}});
    TableQuery query;
    query.sort_column = "sample";
    query.filter_text = "Alder";
    model.set_query(query);
    model.select("a");

    JobsSnapshot work;
    work.view_id = "jobs";
    work.revision = 1;
    const auto job = [&](const char* id) -> JobEntry& {
        auto& entry = work.entries.emplace_back();
        entry.id = entry.label = id;
        return entry;
    };
    job("scan");
    job("export").running = true;
    job("import").finished = true;
    job("upload").cancelled = true;
    job("merge").error = "disk full";

    // Column titles are the application's interface text, so only cells, job names and job errors are data.
    check_live_switch([&] {
        table.update(model.snapshot());
        jobs.update(work);
        h.frame();
        table.layout();
        h.frame();
        AccessibilityFrame frame;
        table.describe_accessibility(frame, 1);
        jobs.describe_accessibility(frame, 1);
        Texts texts;
        add_controls(texts, frame);
        add_elements(texts, h.body());
        return texts;
    }, {"Alder", "Birch", "scan", "export", "import", "upload", "merge", "disk full", "Escape", "Home", "End", "Ctrl",
        "Left", "Right"});
}

void overlays_follow_the_language() {
    English language;
    CanvasHarness h{1, 900, 700};
    h.add_content_sheet(workbench_views_stylesheet);
    h.body().SetProperty("width", "100%");
    h.body().SetProperty("height", "100%");
    const auto read = [&](const auto& view) {
        h.frame();
        AccessibilityFrame frame;
        view.describe_accessibility(frame, 1);
        Texts texts;
        add_controls(texts, frame);
        return texts;
    };
    {
        // The host writes a dialog's title, message and labels. One without actions gets the SDK's own.
        DialogOverlay dialog(h.body(), [](const DialogResponse&) {});
        DialogState state;
        state.id = "name";
        state.kind = DialogKind::Prompt;
        state.title = "Rename sample";
        state.message = "Type a name";
        state.open = true;
        check_live_switch([&] {
            dialog.update(state);
            return read(dialog);
        }, {"Rename sample", "Type a name"});
        state.open = false;
        dialog.update(state);
    }
    ActionRegistry actions;
    actions.add({"sample.open", message("Open sample")}, [] {},
        [] { return ActionStatus{true, false, false, message("Choose a sample first.")}; });
    ContextMenu menu(h.body(), actions);
    // The menu takes its titles when it opens.
    select_language(pseudo_language);
    menu.open(20, 20, {0, 0, 900, 700}, {{"sample.open", ""}});
    check_localized(read(menu), {});
}

void assistant_follows_the_language() {
    English language;
    CanvasHarness h{1, 700, 900};
    auto& workbench = h.workbench();
    AgentPane pane(workbench, [](const AgentCommand&) {});
    pane.set_visible(true);
    pane.place({20, 20, 420, 840});
    AgentSnapshot snapshot;
    snapshot.revision = 1;
    snapshot.providers = {{"codex", "Codex"}};
    snapshot.models = {"small-1"};
    snapshot.conversations = {{"one", "Leaf counts"}};
    snapshot.conversation = "one";
    snapshot.connected = snapshot.can_undo = true;
    snapshot.messages = {{"user", "Count the leaves", 1}, {"assistant", "There are nine"}};
    snapshot.tools = {{"cmd", "run_command", "Runs one command", "builtin", "default", "ask", true}};
    snapshot.approval = AgentApproval{"call-1", "run_command", "{}"};
    check_live_switch([&] {
        pane.update(snapshot);
        for (int i = 0; i < 2; ++i) h.frame();
        AccessibilityFrame frame;
        workbench.describe_accessibility(frame);
        Texts texts;
        add_controls(texts, frame);
        return texts;
    }, {"Codex", "codex", "small-1", "Leaf counts", "Count the leaves", "There are nine", "run_command",
        "Runs one command"});
}

void graph_names_follow_the_language() {
    English language;
    CanvasHarness h{1, 900, 700};
    NodeGraphView view(h.body(), "graph");
    h.body().SetProperty("display", "block");
    for (auto* element : {&h.body(), view.canvas().element()}) {
        element->SetProperty("width", "100%");
        element->SetProperty("height", "100%");
    }
    GraphScene scene;
    GraphNode node;
    node.id = "a";
    node.title = "Reader";
    node.x = node.y = 40;
    node.width = 220;
    node.height = 120;
    node.collapsible = true;
    GraphRow row;
    row.key = "size";
    row.value = "12";
    node.rows.push_back(row);
    scene.nodes.push_back(node);
    view.set_scene(scene);
    view.set_theme(h.workbench(), false);
    check_live_switch([&] {
        for (int i = 0; i < 2; ++i) {
            h.frame();
            view.update();
            view.take_events();
        }
        h.frame();
        AccessibilityFrame frame;
        view.canvas().describe_accessibility(frame, "graph", 1);
        Texts texts;
        add_controls(texts, frame);
        return texts;
    }, {"Reader", "size"});
}

// A manifest is interface text from end to end: its views, containers, menus and commands name no data.
void manifest_chrome_follows_the_language(const std::string& path) {
    English language;
    std::ifstream input(path);
    auto manifest = nlohmann::json::parse(input).at("manifest");
    // The harness updates the workbench without control states.
    manifest.at("ui").at("workbench").at("titleBar")["layoutControls"] = false;
    // The registration tests draw nothing, so their manifest can name an icon that the font lacks.
    for (auto& container : manifest.at("ui").at("contributions").at("containers"))
        container["activityIcon"] = "folder";
    const auto loaded = load_workbench_manifest_json(manifest.dump());
    check(loaded.manifest.has_value(), loaded.error.c_str());

    CanvasHarness h{1, 1200, 800};
    ViewLayout layout{{}};
    ContextKeyService keys;
    ActionRegistry actions;
    WorkbenchController controller(layout, actions, keys);
    WorkbenchRegistration registration{*loaded.manifest};
    registration.register_workbench(controller, actions);
    registration.register_views(controller);
    actions.add({"sample.open", message("Open sample"), message("Samples"), {}, {}, {{"palette", 0, 0}}}, [] {},
        [] { return ActionStatus{true, false, false, message("Choose a sample first.")}; });

    auto& workbench = h.workbench();
    const auto read = [&] {
        for (int i = 0; i < 2; ++i) {
            h.frame([&] {
                const auto top = registration.place_title(workbench);
                WorkbenchInsets insets;
                insets.command_height = top;
                controller.present(workbench, h.workbench_frame(), insets);
                registration.present_popups(workbench, actions, h.workbench_frame(), top);
            });
        }
        AccessibilityFrame frame;
        workbench.describe_accessibility(frame);
        Texts texts;
        add_controls(texts, frame);
        return texts;
    };
    check_live_switch(read, {});

    select_language(pseudo_language);
    registration.open_palette(workbench, actions);
    check_localized(read(), {});
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    return run_cases("locale_views_test", {
        {"empty_panes_follow_the_language", empty_panes_follow_the_language},
        {"scene_panes_follow_the_language", scene_panes_follow_the_language},
        {"retained_views_follow_the_language", retained_views_follow_the_language},
        {"overlays_follow_the_language", overlays_follow_the_language},
        {"assistant_follows_the_language", assistant_follows_the_language},
        {"graph_names_follow_the_language", graph_names_follow_the_language},
        {"manifest_chrome_follows_the_language", [&] { manifest_chrome_follows_the_language(argv[1]); }},
    });
}
