import contextlib
import importlib.util
import io
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest


CHECKER = Path(__file__).resolve().with_name("check_ui_ownership.py")
SPEC = importlib.util.spec_from_file_location("check_ui_ownership", CHECKER)
assert SPEC and SPEC.loader
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


REGISTRY = "specs/feature_ownership.json"
PROFILE = "tools/ci/ui_feature_adapters.json"
CAMERA_SDK = "modules/viewport2d/include/rmlui_visual/camera.hpp"
CAMERA_WEB = "web/src/modules/camera.ts"
CAMERA_API = """
    namespace rmlui_visual {
        struct ViewportTarget { double zoom_level; };
        double fit_camera(ViewportTarget target);
    }
"""
CAMERA_EXPORT = "export function fitCamera() {}"
NAVIGATION = """
    #include <rmlui_visual/camera.hpp>
    void open_slide() {
        if (selected_workflow() == "annotate") rmlui_visual::fit_camera(selected_target());
    }
"""


def put(root: Path, name: str, source: str) -> Path:
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(source, encoding="utf-8")
    return path


def put_features(root: Path, name: str, features: dict) -> Path:
    return put(root, name, json.dumps({"version": 1, "features": features}))


class UiOwnershipTests(unittest.TestCase):
    def setUp(self):
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.framework = Path(directory.name) / "framework"
        self.host = Path(directory.name) / "viewer"
        contract = json.loads((CHECKER.parents[2] / "specs/appearance.json").read_text(encoding="utf-8"))
        contract["settings"]["appearance.futureOption"] = {"default": True}
        put(self.framework, "specs/appearance.json", json.dumps(contract))
        put(self.framework, "specs/settings.json", (CHECKER.parents[2] / "specs/settings.json").read_text(encoding="utf-8"))
        put(self.framework, "core/workbench/include/rmlui_visual/workbench.hpp", "class Workbench {};")
        put(self.framework, "core/workbench/src/workbench_impl.hpp", "struct Workbench::Impl {};")
        put(self.framework, "core/workbench/src/workbench.cpp", '#include "workbench_impl.hpp"')
        put(self.framework, "core/extensions/include/rmlui_visual/ui_config.hpp", "struct UiConfig {};")
        put(self.framework, "core/extensions/include/rmlui_visual/detail/ui_config_json.hpp", "void write_config();")
        put(self.framework, "core/model/include/rmlui_visual/appearance_contract.hpp",
            'inline constexpr auto theme_setting = "appearance.theme";')
        put(self.framework, CAMERA_SDK, CAMERA_API)
        put(self.framework, "modules/viewport2d/src/toolbar.cpp", '''
            // QuPathXX chooses its own toolbar, not this renderer.
            #include <rmlui_visual/ui_config.hpp>
            auto tools = config.toolbar_tools.value_or(default_tools());
            const char* action = "viewport2d.drawHole";
            if (config.menu_controls) json["menuControls"] = true;
            config.menu_controls = json.value("menuControls", false);
            config.inset_sidebars = json.value("insetSidebars", false);
        ''')
        put(self.framework, "apps/studio/src/host.cpp", '''
            #include <rmlui_visual/workbench.hpp>
            auto items = appearance_settings();
            items.push_back({"studio.startPage", "Start page", "Studio", page});
            settings.set(scope, theme_setting, selected);
            auto ids = {theme_setting, density_setting, signals_setting};
            auto legacy = {"appearance.theme", "appearance.density"};
        ''')
        put(self.framework, "examples/notes/main.cpp", '''
            #include "rmlui_visual/ui_config.hpp"
            config.workbench.quick_open_collection = "notes.documents";
            view.toolbar_tools = std::vector<std::string>{"select", "rect"};
        ''')
        put(self.framework, "examples/ui_config/notes.json", '''{
            "theme": {"builtin": "Dark2026"}, "workbench": {"menuControls": true},
            "views": {"notes.view": {"toolbarTools": ["brush", "select"]}}
        }''')
        put(self.framework, "web/src/theme/generated/appearanceContract.ts",
            'export const appearanceSettings = { theme: { id: "appearance.theme" } };')
        put(self.framework, "web/src/index.tsx", 'import "./app/StudioApp.tsx";')
        put(self.framework, "web/src/app/StudioApp.tsx", 'if (id === "studio.controls") mountControls();')
        put(self.framework, "web/src/app/chrome/TopPanel.tsx", '''
            import { createSignal } from "solid-js";
            import "../../workbench/skin.css";
            /* Old label: Find project images. */
            const target = store.quickOpenCollection();
            export const showMenu = store.menuControls() && !compact();
            const [insetSidebars, setInsetSidebars] = signal(false);
            const [quickOpenCollection, setQuickOpenCollection] = createSignal("");
            const [toolbarTools, setToolbarTools] = signal<Record<string, string[]>>({});
        ''')
        put(self.framework, "web/src/workbench/skin.css", '/* .qpx */ .project { color: var(--vscode-foreground); }')
        put(self.framework, "web/src/modules/view.ts", '''
            const bindings = ["scene.tree", "inspector.properties", "viewport2d.drawHole"];
            const labels = ["Project", "Annotations", "Slide", "Workflow"];
            const lighting = "studio";
        ''')
        put(self.framework, CAMERA_WEB, CAMERA_EXPORT)
        put(self.framework, "web/src/protocol/layer1Handler.test.ts", 'publish("qupathxx.annotations");')
        put(self.framework, "web/src/app/chrome/ChromeDomChecks.tsx", '''
            import { strict as assert } from "node:assert";
            import type { Window } from "npm:happy-dom@20.8.9";
            assert.equal(button.label, "Fit Slide");
        ''')
        self.owners = {
            "workbench": {
                "framework": "Describe and render configurable views.",
                "host": "Choose destinations and layout.",
                "sdk": {"core/extensions/include/rmlui_visual/ui_config.hpp": ["UiConfig"]},
                "web": {"web/src/app/chrome/TopPanel.tsx": ["showMenu"]},
                "requires": ["UiConfig"],
            },
            "viewport": {
                "framework": "Fit the camera to a target.",
                "host": "Choose when and what to frame.",
                "sdk": {CAMERA_SDK: ["ViewportTarget", "zoom_level", "fit_camera()"]},
                "web": {CAMERA_WEB: ["fitCamera"]},
                "requires": ["ViewportTarget", "fit_camera()"],
            },
        }
        self.registry = put_features(self.framework, REGISTRY, self.owners)
        put(self.host, "cpp/gui.cpp", '''
            #include <rmlui_visual/ui_config.hpp>
            #include <rmlui_visual/camera.hpp>
            #include "../plugins/reader.h"
            namespace qpx::ui {
                rmlui_visual::UiConfig config;
                rmlui_visual::ViewportTarget target;
                target.zoom_level = saved_zoom;
                config.workbench.menu_controls = true;
                config.workbench.quick_open_collection = "qupathxx.project";
                auto old = values.value("appearance.theme");
                values.set(scope, rmlui_visual::text_size_setting, user_size);
                auto definitions = rmlui_visual::appearance_settings();
                definitions.push_back({"workbench.layoutPreset", "Layout", "Appearance", current});
                // definitions.push_back({"appearance.theme", "My theme", "Appearance"});
            }
        ''')
        put(self.host, "plugins/reader.h", '#include <other_library/workbench_impl.hpp>\nvoid read_image();')
        put(self.host, "assets/ui/workspace.rcss", ".qpx-toolbar { width: 100%; }")
        put(self.host, "assets/ui-extensions/reader.rvis.json", '''{
            "settings": [{"id": "label", "default": "appearance.theme"}],
            "views": [{"id": "qupathxx.project", "title": "Project"}]
        }''')
        put(self.host, "cpp/tests/settings_test.cpp", 'SettingDefinition rejected{"appearance.scale", "Scale"};')
        put(self.host, "cpp/navigation.cpp", NAVIGATION)
        self.adapters = {"workbench": ["cpp/gui.cpp"], "viewport": ["cpp/gui.cpp", "cpp/navigation.cpp"]}
        self.profile = put_features(self.host, PROFILE, self.adapters)

    def assert_problem(self, errors, *parts):
        self.assertTrue(any(all(part in error for part in parts) for error in errors), (parts, errors))

    def test_production_registry_covers_shared_capabilities(self):
        registry = json.loads((CHECKER.parents[2] / REGISTRY).read_text(encoding="utf-8"))
        self.assertLessEqual({
            "appearance", "workbench", "toolbar", "settings", "viewport",
            "annotations", "overlays", "agent", "agent_vision", "processing",
        }, registry["features"].keys())

    def test_host_can_choose_a_workflow_and_split_sdk_use_across_adapters(self):
        put(self.host, "plugins/slide.hpp", '''
            using rmlui_visual::ViewportTarget;
            // struct ViewportTarget {};
            const char* documentation = R"cpp(void fit_camera() {})cpp";
            void choose_tools(ViewportTarget& target, double zoom_level = 1.0) {
                view.toolbar_tools = {"select", "rect"};
                target.zoom_level = zoom_level;
            }
        ''')
        self.assertEqual(MODULE.check(self.framework, self.host, self.profile), [])

    def test_adapter_can_scale_the_result_of_an_sdk_call(self):
        put(self.host, "cpp/navigation.cpp", '''
            #include <rmlui_visual/camera.hpp>
            double slide_zoom(double scale) {
                return scale * rmlui_visual::fit_camera(selected_target());
            }
        ''')
        self.assertEqual(MODULE.check(self.framework, self.host, self.profile), [])

    def test_requested_contracts_must_be_present_and_well_formed(self):
        self.assert_problem(MODULE.check(self.framework, host_features=self.profile), "--host-features requires --host")
        for path, args in [(self.registry, (self.framework,)), (self.profile, (self.framework, self.host, self.profile))]:
            valid = path.read_text(encoding="utf-8")
            with self.subTest(path=path, issue="missing"):
                path.unlink()
                self.assert_problem(MODULE.check(*args), path.name)
            for source in [
                "{",
                '{"version":1,' + valid[1:],
                '{"extra":true,' + valid[1:],
                json.dumps(json.loads(valid) | {"version": 2}),
                '{"version":1,"features":{}}',
            ]:
                with self.subTest(path=path, source=source):
                    path.write_text(source, encoding="utf-8")
                    self.assert_problem(MODULE.check(*args), path.name)
            path.write_text(valid, encoding="utf-8")

    def test_registry_rejects_incomplete_or_ambiguous_ownership(self):
        viewport = self.owners["viewport"]
        for change in [
            {"framework": " "}, {"host": None}, {"optional": True},
            {"sdk": {}}, {"web": {CAMERA_WEB: []}}, {"web": {CAMERA_WEB: ["fitCamera()"]}},
            {"requires": []}, {"requires": ["fitCamera"]}, {"requires": ["fit_camera"]},
            {"requires": ["fit_camera()", "fit_camera()"]},
            {"sdk": {CAMERA_SDK: ["ViewportTarget", "ViewportTarget", "fit_camera()"]}},
            {"sdk": viewport["sdk"] | self.owners["workbench"]["sdk"]},
        ]:
            with self.subTest(change=change):
                put_features(self.framework, REGISTRY, self.owners | {"viewport": viewport | change})
                self.assert_problem(MODULE.check(self.framework), self.registry.name)

    def test_sdk_anchors_require_declarations_in_the_named_header(self):
        put(self.framework, "core/model/include/rmlui_visual/moved.hpp", CAMERA_API)
        for source in [
            "void fit_slide(ViewportTarget);",
            "// void fit_camera(ViewportTarget);",
            'auto doc = R"cpp(void fit_camera(ViewportTarget);)cpp";',
            "inline void on_open(ViewportTarget t) { fit_camera(t); }",
            "namespace rmlui_visual::detail { double fit_camera(ViewportTarget); }",
        ]:
            with self.subTest(source=source):
                put(self.framework, CAMERA_SDK, "struct ViewportTarget { double zoom_level; };\n" + source)
                self.assert_problem(MODULE.check(self.framework), "public SDK declaration", "fit_camera")
        put(self.framework, CAMERA_SDK, '''
            struct ViewportTarget {};
            double fit_camera(ViewportTarget, double zoom_level = 1.0);
        ''')
        self.assert_problem(MODULE.check(self.framework), "public SDK declaration", "zoom_level")

    def test_web_anchors_require_exports_in_the_named_module(self):
        put(self.framework, "web/src/modules/moved.ts", CAMERA_EXPORT)
        for source in [
            "export function fitSlide() {}",
            "function fitCamera() {}",
            "export default function fitCamera() {}",
            "/* export function fitCamera() {} */",
            "export const doc = `export function fitCamera() {}`;",
        ]:
            with self.subTest(source=source):
                put(self.framework, CAMERA_WEB, source)
                self.assert_problem(MODULE.check(self.framework), "web export", "fitCamera")
        put(self.framework, CAMERA_WEB, "export default function fitCamera() {}\nexport { fitCamera };")
        self.assertEqual(MODULE.check(self.framework), [])

    def test_owners_cannot_anchor_missing_private_test_or_composition_code(self):
        viewport = self.owners["viewport"]
        for kind, name, source in [
            ("sdk", "core/model/include/rmlui_visual/missing.hpp", None),
            ("sdk", "core/model/include/rmlui_visual/detail/camera.hpp", CAMERA_API),
            ("sdk", "modules/viewport2d/src/camera.hpp", CAMERA_API),
            ("sdk", "modules/viewport2d/include/rmlui_visual/tests/camera.hpp", CAMERA_API),
            ("web", "web/src/modules/missing.ts", None),
            ("web", "web/src/app/Camera.tsx", CAMERA_EXPORT),
            ("web", "web/src/modules/camera.test.ts", CAMERA_EXPORT),
            ("web", "web/src/modules/camera.d.ts", CAMERA_EXPORT),
            ("web", "web/src/modules/checks.ts",
             'import { strict as assert } from "node:assert";\nimport "happy-dom";\n' + CAMERA_EXPORT),
            ("web", "web/src/modules/cameraChecks.tsx",
             'import { strict as assert } from "node:assert";\n'
             'Deno.test("mount camera", () => assert.ok(document.body));\n' + CAMERA_EXPORT),
        ]:
            with self.subTest(name=name):
                if source is not None:
                    put(self.framework, name, source)
                anchors = {name: next(iter(viewport[kind].values()))}
                put_features(self.framework, REGISTRY, self.owners | {"viewport": viewport | {kind: anchors}})
                self.assert_problem(MODULE.check(self.framework), "viewport", name,
                                    "public SDK" if kind == "sdk" else "web export")

    def test_adapter_profile_requires_exact_coverage_and_participation(self):
        put(self.host, "cpp/unrelated.cpp", "void read_slide() {}")
        for adapters, issue in [
            ({"workbench": ["cpp/gui.cpp"]}, "missing feature"),
            (self.adapters | {"unowned": ["cpp/gui.cpp"]}, "unknown feature"),
            (self.adapters | {"viewport": []}, "viewport"),
            (self.adapters | {"viewport": [*self.adapters["viewport"], "cpp/gui.cpp"]}, "duplicate"),
            (self.adapters | {"viewport": [*self.adapters["viewport"], "cpp/unrelated.cpp"]}, "no required SDK usage"),
        ]:
            with self.subTest(adapters=adapters):
                put_features(self.host, PROFILE, adapters)
                self.assert_problem(MODULE.check(self.framework, self.host, self.profile), issue)

    def test_adapters_must_be_real_production_sources(self):
        excluded = ("cpp/tests/adapter.cpp", "cpp/fixtures/adapter.cpp", "cpp/camera_test.cpp",
                    "generated/camera.cpp", "tools/inspect.cpp", "cpp/adapter.txt")
        for name in excluded:
            put(self.host, name, NAVIGATION)
        for name in (*excluded, "cpp/missing.cpp", "cpp/../cpp/navigation.cpp"):
            with self.subTest(name=name):
                put_features(self.host, PROFILE, self.adapters | {"viewport": ["cpp/gui.cpp", name]})
                self.assert_problem(MODULE.check(self.framework, self.host, self.profile), "viewport", "adapter", name)

    def test_only_calls_in_listed_adapters_satisfy_required_sdk_functions(self):
        unlisted = put(self.host, "cpp/unlisted.cpp", NAVIGATION)
        for source in [
            "// rmlui_visual::fit_camera(target);",
            "/* fit_camera(target); */",
            'auto label = "fit_camera(target)";',
            'auto sample = R"cpp(fit_camera(target);)cpp";',
            "auto callback = &rmlui_visual::fit_camera;",
            "void move_target() { refit_camera(target); }",
        ]:
            with self.subTest(source=source):
                put(self.host, "cpp/navigation.cpp", "rmlui_visual::ViewportTarget target;\n" + source)
                self.assert_problem(MODULE.check(self.framework, self.host, self.profile),
                                    "viewport", "missing required SDK symbol", "fit_camera")
        unlisted.unlink()
        self.assertEqual(MODULE.check(self.framework, self.host), [])

    def test_adapter_type_use_must_match_an_identifier(self):
        put(self.host, "cpp/gui.cpp", '''
            #include <rmlui_visual/ui_config.hpp>
            rmlui_visual::UiConfig config;
            SlideViewportTarget target;
            const char* label = "ViewportTarget";
            void reset_view() { rmlui_visual::fit_camera(selected_target()); }
        ''')
        self.assert_problem(MODULE.check(self.framework, self.host, self.profile),
                            "viewport", "missing required SDK symbol", "ViewportTarget")

    def test_host_and_examples_cannot_shadow_feature_types_or_functions(self):
        for symbol, source in [
            ("ViewportTarget", "namespace viewer { struct ViewportTarget {}; }"),
            ("fit_camera", "static void fit_camera(int width) {}"),
        ]:
            reason = f"framework-owned viewport symbol {symbol}"
            self.rejected("examples/notes/navigation.cpp", source, reason)
            unlisted = put(self.host, "plugins/slide.hpp", source)
            self.assert_problem(MODULE.check(self.framework, self.host), "plugins/slide.hpp", reason)
            self.assert_problem(MODULE.check(self.framework, self.host, self.profile), "plugins/slide.hpp", reason)
            unlisted.unlink()
            put(self.host, "cpp/navigation.cpp", NAVIGATION + source)
            self.assert_problem(MODULE.check(self.framework, self.host, self.profile), "cpp/navigation.cpp", reason)
            put(self.host, "cpp/navigation.cpp", NAVIGATION)
        self.rejected("examples/notes/camera.ts", CAMERA_EXPORT, "framework-owned viewport symbol fitCamera")

    def test_hosts_can_reuse_a_common_word_that_the_sdk_exports(self):
        viewport = self.owners["viewport"]
        put(self.framework, "web/src/modules/text.ts", "export function message(source) { return source; }")
        put_features(self.framework, REGISTRY, self.owners | {
            "viewport": viewport | {"web": viewport["web"] | {"web/src/modules/text.ts": ["message"]}},
        })
        put(self.host, "cpp/status.cpp", 'void report() { std::string message = "Saved"; }')
        self.assertEqual(MODULE.check(self.framework, self.host, self.profile), [])
        put(self.framework, "web/src/modules/text.ts", "export function text(source) { return source; }")
        self.assert_problem(MODULE.check(self.framework), "missing web export message")

    def test_non_ui_engine_may_define_generic_domain_graph_types_while_ui_code_cannot(self):
        graph_header = "core/node_graph_model/include/rmlui_visual/node_graph_model.hpp"
        put(self.framework, graph_header, """
            namespace rmlui_visual {
                struct GraphScene {};
                struct GraphNode {};
                struct GraphEdge {};
            }
        """)
        viewport = self.owners["viewport"]
        put_features(self.framework, REGISTRY, self.owners | {
            "viewport": viewport | {
                "sdk": viewport["sdk"] | {graph_header: ["GraphScene", "GraphNode", "GraphEdge"]},
            },
        })
        put(self.host, "apps/desktop/src/main.cpp", "#include <rmlui_visual/ui_config.hpp>\nint main() { return 0; }")
        put(self.host, "engine/src/query/analogy.cpp", """
            namespace host {
            namespace {
                struct GraphNode { std::string id; };
                struct GraphEdge { std::size_t src, dst; };
            }
            }
        """)
        self.assertEqual(MODULE.check(self.framework, self.host, host_source="apps/desktop/src"), [])

        ui_node = put(self.host, "apps/desktop/src/my_graph.cpp", "struct GraphNode {};")
        self.assert_problem(
            MODULE.check(self.framework, self.host, host_source="apps/desktop/src"),
            "apps/desktop/src/my_graph.cpp", "framework-owned viewport symbol GraphNode",
        )
        ui_node.unlink()

        fake_ui = put(
            self.host,
            "engine/src/fake_ui.cpp",
            '#include "rmlui_visual/node_graph_model.hpp"\nstruct GraphNode {};',
        )
        self.assert_problem(
            MODULE.check(self.framework, self.host, host_source="apps/desktop/src"),
            "engine/src/fake_ui.cpp", "framework-owned viewport symbol GraphNode",
        )
        fake_ui.unlink()

        fake_scene = put(self.host, "engine/src/fake_scene.cpp", "struct GraphScene {};\nstruct GraphNode {};")
        errors = MODULE.check(self.framework, self.host, host_source="apps/desktop/src")
        self.assert_problem(errors, "engine/src/fake_scene.cpp", "framework-owned viewport symbol GraphScene")
        self.assert_problem(errors, "engine/src/fake_scene.cpp", "framework-owned viewport symbol GraphNode")
        fake_scene.unlink()

        self.rejected("examples/notes/graph.cpp", "struct GraphNode {};", "framework-owned viewport symbol GraphNode")

    def test_lockfile_checks_package_names_but_not_integrity_bytes(self):
        path = "core/session/agent/package-lock.json"
        digest = "sha512-QpX" + "A" * 83 + "=="
        put(self.framework, path, json.dumps({"integrity": digest}))
        self.assertEqual(MODULE.check(self.framework), [])
        self.rejected(path, json.dumps({"integrity": digest, "name": "qpx-tools"}), "product-specific UI")

    def rejected(self, name: str, source: str, reason: str, *, host=False):
        with self.subTest(name=name, source=source):
            path = put(self.host if host else self.framework, name, source)
            try:
                errors = MODULE.check(self.framework, self.host if host else None)
                self.assertTrue(any(name in error and reason in error for error in errors), errors)
            finally:
                path.unlink()

    def test_hosts_can_choose_layout_and_consume_public_settings(self):
        put(self.framework, "web/src/index.css", '@font-face { src: url("../../examples/notes/resources/face.ttf"); }')
        put(self.framework, "core/workbench/src/skin.rml", '<!-- <span>QuPathXX</span> --><div class="annotations"/>')
        put(self.framework, "core/workbench/src/skin.rcss", '@import "./palette.rcss";')
        put(self.host, "cpp/load.cpp", '''
            auto layout = load_ui_config_json(R"({"workbench":{"menuControls":true,"editorToolbar":true}})");
            layout.workbench.editor_toolbar = true;
        ''')
        put(self.host, "cmake/Host.cmake", '''
            if(EXISTS "${sdk}/core/workbench/include/rmlui_visual/workbench.hpp")
              target_link_libraries(viewer PRIVATE rmlui_visual::workbench)
            endif()
        ''')
        put(self.host, "tools/reader.patch", "--- a/reader/io.cpp\n+++ b/reader/io.cpp")
        put(self.host, "plugins/collection/ui_config_json.hpp", "struct LocalJson {};")
        put(self.host, "plugins/collection/reader.cpp", '#include "ui_config_json.hpp"')
        for folder in ("build", "generated", "third_party"):
            put(self.host, f"{folder}/core/workbench/src/workbench.cpp", "struct Workbench::Impl {};")
        self.assertEqual(MODULE.check(self.framework), [])
        self.assertEqual(MODULE.check(self.framework, self.host), [])

    def test_shared_controls_do_not_decide_the_slide_workflow(self):
        self.rejected("web/src/workbench/preset.ts", 'select("workbench.layout.preset.annotate")', "product-specific UI")
        self.rejected("core/workbench/src/empty.cpp", 'button("Open annotations");', "product-specific UI")
        self.rejected("web/src/workbench/fields.tsx", '<h3>Primary object measurements</h3>', "product-specific UI")

    def test_host_slide_tools_can_use_the_theme_without_restyling_tabs(self):
        put(self.host, "assets/ui/slide.rcss", '''
            /* .workbench-view-header button.view-close.dirty { display: none; } */
            .workbench-view-header.command-center .view-header-row { justify-content: center; }
            .workbench-view-header.command-center .view-header-row button.selected,
            .command-center .view-header-row > button { color: var(--vscode-foreground); }
            .workbench-view-header.command-center button:hover,
            .workbench-view-header button.view-command { color: var(--vscode-focusBorder); }
            .slide-tools { display: flex; height: var(--size-header); }
            .slide-tools button.selected { font-size: var(--font-body); }
        ''')
        put(self.host, "plugins/slides/local.css", '''
            .slide-tab.dirty, .slide-tab.pinned .slide-tab-close { color: var(--vscode-tab-activeForeground); }
            .slide-tab-indicator { width: var(--space-tab-inset); }
            .slide-tools [role="tab"] { --slide-tab-size: var(--size-tab-close); }
        ''')
        put(self.host, "cpp/tools.hpp", 'auto size = design_metric(root, "--size-tab-close");')
        put(self.host, "plugins/slides/tools.js", '''
            if (root.querySelector(".workbench-editor-tab")) { alignSlideTools(); }
            const color = selected ? "--vscode-foreground" : "--vscode-descriptionForeground";
        ''')
        for folder in ("third-party", "third_party/sources", "build-dawn", "cmake-build-debug", "node_modules"):
            put(self.host, f"{folder}/skin.css", ".workbench-editor-tab-close { display: none; }")
        self.assertEqual(MODULE.check(self.framework, self.host), [])

    def test_host_toolbar_layout_does_not_own_checked_or_selected_paint(self):
        for source in (
            ".workbench-editor-tools button[aria-pressed=true] { background: red; }",
            ".workbench-editor-tools .workbench-icon-button.checked { color: red; }",
            ".toolbar button.toolbar-choice.selected { color: red; }",
            ".toolbar-toggle.checked { background-color: red; }",
        ):
            self.rejected("assets/ui/toolbar.rcss", source, "framework-owned tool state", host=True)
        put(self.host, "assets/ui/toolbar.rcss", ".toolbar { flex-wrap: nowrap; } .slide-tool.selected { color: blue; }")
        self.assertEqual(MODULE.check(self.framework, self.host), [])

    def test_navigation_focus_and_current_destination_are_not_host_styles(self):
        for source in (
            ".activity button:focus .active-indicator { display: block; }",
            ".activity-views button .focus-ring { display: none; }",
            ".workbench-activity-item[aria-expanded=true]::before { border-left: 2px solid; }",
            ".workbench-activity-indicator { background-color: red; }",
        ):
            self.rejected("assets/ui/rail.rcss", source, "framework-owned navigation cue", host=True)
        put(self.host, "assets/ui/rail.rcss", """
            .activity.horizontal .activity-views { flex-direction: row; }
            .activity button.selected .activity-badge { color: var(--vscode-foreground); }
            .slide-toolbar .focus-ring { border-radius: 0; }
        """)
        self.assertEqual(MODULE.check(self.framework, self.host), [])

    def test_host_cannot_replace_framework_tabs_or_close_glyphs(self):
        for name, source in [
            ("assets/ui/skin.rcss", """
                .workbench-view-header button.view-close.dirty .close-slot { display: none; }
                .workbench-view-header button.view-close.dirty { background-color: blue; border-radius: 50%; }
            """),
            ("plugins/slides/skin.css", """
                .workbench-editor-tab-close.dirty .workbench-icon { display: none; }
                .workbench-editor-tab-close.dirty::before { content: ""; border-radius: 50%; background: blue; }
            """),
            ("assets/ui/skin.rcss", ".light .workbench-view-header button:hover { border-top-width: 2dp; }"),
            ("assets/ui/skin.rcss", ".workbench-view-header.mounted { height: 24dp; }"),
            ("assets/ui/skin.rcss", ".view-header-row button { height: 24dp; }"),
            ("assets/ui/skin.rcss", ".light .view-header-row > button.selected { background-color: blue; }"),
            ("assets/ui/skin.rcss", ".command-center .view-header-row button, .view-header-row button { border: 0; }"),
            ("assets/ui/skin.rcss", "button.editor-tab.pinned { padding: 0; }"),
            ("assets/ui/skin.rcss", "button.panel-tab.selected { border-top-color: blue; }"),
            ("assets/ui/skin.rcss", ".slide-tools, button.view-tab:focus { color: transparent; }"),
            ("assets/ui/skin.rcss", ".tab-indicator { display: none; }"),
            ("assets/ui/skin.rcss", ".tab-title { text-transform: uppercase; }"),
            ("assets/ui/skin.rcss", ".tab-pin { color: transparent; }"),
            ("assets/ui/skin.rcss", ".tab-modified { background-color: blue; }"),
            ("assets/ui/skin.rcss", ".workbench-view-header .dirty .icon { display: none; }"),
            ("assets/ui/skin.rcss", ".pinned:hover .pin-slot { display: none; }"),
            ("assets/ui/skin.rcss", ".close-slot { color: transparent; }"),
            ("cpp/skin.hpp", 'auto skin = R"css(.view-close.dirty { color: blue; })css";'),
            ("assets/ui/skin.rml", "<style>button.icon-tab { height: 18dp; }</style>"),
            ("plugins/slides/skin.css", ".workbench-editor-tab-label::after { display: none; }"),
            ("plugins/slides/skin.css", ".workbench-editor-modified { border-radius: 50%; }"),
            ("plugins/slides/skin.css", '[class~="workbench-panel-tab"]:focus { outline: none; }'),
            ("plugins/slides/skin.scss", ".workbench-sidebar-tabs { button { height: 12px; } }"),
        ]:
            self.rejected(name, source, "framework-owned tab selector", host=True)

    def test_host_cannot_redefine_tab_metrics_or_colors(self):
        for token in ("--size-header", "--font-body", "--line-editor-tab", "--size-tab-close", "--size-editor-tab",
                      "--space-tab-inset", "--border-indicator", "--vscode-tab-activeBorderTop",
                      "--vscode-panelTitle-activeBorder", "--vscode-editorGroupHeader-tabsBackground", "--vscode-focusBorder"):
            self.rejected("assets/ui/skin.rcss", f"body {{ {token}: inherit; }}", "framework-owned tab token", host=True)
        self.rejected("plugins/slides/skin.css", ":root { --tab-surface: blue; }", "framework-owned tab token", host=True)
        self.rejected("plugins/slides/skin.js", 'const styles = {"--vscode-foreground": "blue"};',
                      "framework-owned tab token", host=True)
        self.rejected("plugins/slides/skin.js", 'root.style.setProperty("--size-tab-min", "0px");',
                      "framework-owned tab token", host=True)

    def test_native_theme_publication_preserves_tab_roles(self):
        put(self.host, "cpp/palette.hpp", '''
            auto& colors = theme.colors;
            colors["commandCenter.foreground"] = colors["foreground"];
            if (colors["tab.activeBorderTop"] == other) use(colors.at("focusBorder"));
            auto label = theme.colors.find("descriptionForeground");
            palette.colors["foreground"] = local;
            slide_colors["tab.activeBorderTop"] = marker;
            auto data = R"json({"colors":{"toolbar.hoverBackground":"#00f"}})json";
        ''')
        self.assertEqual(MODULE.check(self.framework, self.host), [])
        for statement in [
            'colors["tab.activeBorderTop"] = blue;',
            'theme.colors["editorGroupHeader.noTabsBackground"] = fill;',
            'colors["sideBar.foreground"] = colors["foreground"] = text;',
            'colors[ "descriptionForeground" ] = dim;',
            'colors["toolbar.hoverBackground"] = hover;',
            'theme->colors.at("focusBorder") = accent;',
            'colors.insert_or_assign("panelTitle.activeBorder", border);',
        ]:
            self.rejected("cpp/gui_web_bridge.cpp", statement, "framework-owned tab theme role", host=True)

    def test_product_switches_and_styling_are_not_framework_policy(self):
        for name, source in [
            ("core/model/include/rmlui_visual/action.hpp", "namespace qpx::ui { struct Action; }"),
            ("modules/viewport2d/src/selection.cxx", "if (isQuPathXXHost()) reorder(tools);"),
            ("core/workbench/src/layout.inc", 'auto id = "qu" /* split */ "pathxx.slide";'),
            ("core/workbench/src/pane.cpp", 'auto rml = R"view(<div class="qpx-toolbar"/>)view";'),
            ("core/workbench/src/reader.rcss", '[data-product="QuPathXX"] { display: none; }'),
            ("core/workbench/src/top.rml", "<span>Find project images</span>"),
            ("web/src/app/chrome/Toolbar.tsx", 'return <button>Fit Slide</button>;'),
            ("web/src/app/boot.ts", 'const url = "https://localhost"; if (host === "QPX") setup();'),
            ("web/src/protocol/command.ts", r'if (id.startsWith("\u0071uPathXX.")) return;'),
            ("web/src/modules/actions.ts", 'if (action.id === "workflow.cells") hide();'),
            ("web/src/workbench/menu.css", ".qpx .quick-pick { display: none; }"),
            ("web/src/workbench/layout.json", '{"target":"collection.qupathxx.annotations.details"}'),
        ]:
            self.rejected(name, source, "product-specific")

    def test_editor_toolbar_opt_in_can_round_trip_through_shared_config(self):
        put(self.framework, "core/extensions/src/config.cpp", '''
            bool editor_toolbar = false;
            workbench.editor_toolbar = json.value("editorToolbar", false);
            if (workbench.editor_toolbar) json["editorToolbar"] = true;
        ''')
        put(self.framework, "web/src/workbench/state.ts", '''
            const [editorToolbar, setEditorToolbar] = signal(false);
            setEditorToolbar(config.workbench?.editorToolbar ?? false);
        ''')
        put(self.framework, "web/src/app/layout.ts", "const config = { workbench: { editorToolbar: true } };")
        self.assertEqual(MODULE.check(self.framework, self.host, self.profile), [])

    def test_only_composition_code_can_select_host_defaults(self):
        self.rejected("core/workbench/src/bar.cpp", 'if (view == "studio.controls") add_buttons();', "demo application")
        self.rejected("web/src/app/chrome/Menu.tsx", 'const order = ["notes.save", "notes.open"];', "demo application")
        self.rejected("web/src/protocol/boot.ts", 'const config = "./configs/studio_workbench.json";', "demo application")
        self.rejected("web/src/workbench/state.ts", 'store.setQuickOpenCollection("gallery");', "host layout choice")
        self.rejected("web/src/app/chrome/Status.tsx", 'const joined = ui.insetSidebars ?? true;', "host layout choice")
        self.rejected("modules/viewport2d/src/policy.cpp", 'view.toolbar_tools = {"select", "rect"};', "host layout choice")
        for code in [
            'workbench.menu_controls = json.value("menuControls", true);',
            'auto compact = cfg.value( "insetSidebars", /* default */ true );',
            "bool editor_toolbar = true;",
            "bool editor_toolbar{true};",
            'workbench.editor_toolbar = json.value<bool>("editorToolbar", true);',
            "auto enabled = workbench.editor_toolbar.value_or(true);",
            'auto collection = json.value("quickOpenCollection", "gallery");',
            'auto tools = v.toolbar_tools.value_or(std::vector<std::string>{"brush"});',
        ]:
            self.rejected("core/extensions/src/policy.cpp", code, "host layout choice")
        for code in [
            "const [insetSidebars, setInsetSidebars] = signal(true);",
            "const [menuControls, setMenuControls] = createSignal<boolean>(true);",
            "const [editorToolbar, setEditorToolbar] = signal(true);",
            "store.setEditorToolbar(true);",
            "const enabled = ui?.editorToolbar ?? true;",
            "const enabled = store.editorToolbar() || true;",
            'const defaults = { "editorToolbar": true };',
            'const [quickOpenCollection, setQuickOpenCollection] = signal("gallery");',
            'const [toolbarTools, setToolbarTools] = signal<Record<string, string[]>>({images: ["select"]});',
        ]:
            self.rejected("web/src/workbench/state.ts", code, "host layout choice")

    def test_production_cannot_depend_on_private_apps_or_escape_sources(self):
        for source in [
            '#include <apps/photo/src/policy.hpp>', '# include "../../../outside/preferences.hpp"',
            r'#include "..\..\..\examples\notes\menu.hpp"', '#include "tests/config.inc"',
        ]:
            self.rejected("core/workbench/src/override.cpp", source, "include outside")
        for source in [
            'export { style } from "../app/private.ts";', 'import "@/app/chrome/skin.css";',
            'import("../../../host/menu.js");', 'const theme = require("../app/palette.json");',
            'new URL("../app/commands.ts?worker", import.meta.url);', 'import "../protocol/layer1Handler.test.ts";',
        ]:
            self.rejected("web/src/workbench/use.ts", source, "import outside")
        self.rejected("web/src/workbench/controls.css", '@import url("../app/skin.css");', "import outside")
        self.rejected("core/workbench/src/style.cpp", 'auto s = R"css(@import "../../../apps/skin.rcss";)css";', "import outside")
        self.rejected("web/src/app/chrome/view.tsx", 'import { ui } from "../private.ts";', "import outside")
        self.rejected("web/src/app/chrome/live.tsx", 'import "./ChromeDomChecks.tsx";', "DOM test fixture")
        self.rejected("web/src/app/view.html", '<script src="../../../host.js"></script>', "import outside")

    def test_appearance_definitions_belong_to_the_contract(self):
        for source in [
            'SettingDefinition local{"appearance.theme", "Theme", "UI", "gray"};',
            'defs.push_back({rmlui_visual::text_size_setting, "My size", "Viewer", 1.2});',
            'd.id = rmlui_visual::reduced_motion_setting;',
            'constexpr auto id = "appearance." "density"; defs.push_back({id, "Density", "UI"});',
            'constexpr auto zoom_setting = "appearance.scale";',
            'auto fields = { Preference{&Values::signal, signals_setting, "Sounds", "Local"} };',
            'defs.emplace_back("appearance.futureOption", title, category);',
            'defs.push_back({rmlui_visual::preview_setting, "Preview", "Viewer", "on"});',
            'SettingDefinition local{rmlui_visual::pinned_row_setting, "Pinned", "Viewer", "off"};',
        ]:
            self.rejected("cpp/overrides.hpp", source, "framework-owned setting", host=True)
        self.rejected("apps/photo/src/catalog.cpp", 'auto local = SettingDefinition{theme_setting, title};', "framework-owned setting")
        self.rejected("examples/prefs.cpp", 'local.id = "accessibility.signals";', "framework-owned setting")
        self.rejected("web/src/app/prefs.ts", 'registerSetting({ id: "appearance.theme", default: "day" });', "framework-owned setting")
        self.rejected("web/src/app/prefs.ts", 'rows.push({ id: frameworkSettings.pinnedRow.id });', "framework-owned setting")
        self.rejected("examples/notes/extensions/override.rvis.json", '{"settings":{"appearance.scale":{}}}', "framework-owned setting")
        self.rejected("examples/notes/ui.json", '{"contributions":{"settings":[{"id":"editor.pinnedRow"}]}}',
                      "framework-owned setting")
        self.rejected("assets/ui-extensions/override.rvis.json", r'{"settings":[{"id":"accessibility.\u0073ignals"}]}',
                      "framework-owned setting", host=True)

    def test_only_public_sdk_headers_and_serializers_are_host_inputs(self):
        for header in ["rmlui_visual/detail/ui_config_json.hpp", "rmlui_visual/private.hpp", "workbench_impl.hpp",
                       "ui_config_json.hpp", "detail/ui_config_json.hpp",
                       "vendor/core/workbench/src/workbench_impl.hpp", "sdk/core/extensions/include/rmlui_visual/ui_config.hpp"]:
            self.rejected("cpp/overlay.hpp", f"# include <{header}>", "not a public SDK header", host=True)
        self.rejected("examples/private.cpp", '#include "workbench_impl.hpp"', "not a public SDK header")
        put(self.host, "cpp/plugin.cpp", '#include "../plugins/private.h"')
        self.rejected("plugins/private.h", "#include <ui_config_json.hpp>", "not a public SDK header", host=True)
        self.rejected("plugins/reader.cpp", 'SettingDefinition x{theme_setting, "Default", "UI"};', "framework-owned setting", host=True)
        for source in ["struct UiConfig { bool menuControls; };", "struct Workbench::Impl {};",
                       'wire["toolbarTools"] = buttons;', 'wire["editorToolbar"] = workbench.editor_toolbar;',
                       'auto wire = json{{"editorToolbar", enabled}};', 'wire["editor_toolbar"] = enabled;',
                       "auto value = rmlui_visual::detail::ui_config_json(config);"]:
            self.rejected("cpp/overlay.cpp", source, "public SDK types", host=True)
        self.rejected("cmake/Overlay.cmake", 'target_include_directories(host PRIVATE "${sdk}/core/workbench/src")',
                      "private build dependency", host=True)
        self.rejected("cmake/Overlay.cmake", 'target_include_directories(host PRIVATE "${sdk}/core/extensions/include/rmlui_visual/detail")',
                      "private build dependency", host=True)

    def test_host_cannot_ship_renderer_forks_or_patches(self):
        for name in ["vendor/core/workbench/src/window.cpp", "cpp/include/rmlui_visual/workbench.hpp",
                     "web/src/app/chrome/TopPanel.tsx", "assets/web/inject.js", "assets/web/style.css"]:
            self.rejected(name, "export function customChrome() {}", "local renderer source", host=True)
        self.rejected("patches/layout.diff", "--- a/web/src/workbench/layout/AppShell.tsx\n+++ b/custom.tsx",
                      "renderer patch", host=True)

    def web_host(self):
        self.owners["viewport"]["publicWeb"] = ["fitCamera"]
        put_features(self.framework, REGISTRY, self.owners)
        put(self.framework, "web/src/visual/visual.ts", 'export { fitCamera } from "../modules/camera.ts";')
        put(self.host, "apps/view.json", '{"target":"slide"}')
        put(self.host, "apps/web/build.mjs", '''
            import { join } from "node:path";
            import { pathToFileURL } from "node:url";
            const { buildWorkbench } = await import(pathToFileURL(join(sdk, "web/sdk.mjs")));
            await buildWorkbench({ entry, outDir, name });
        ''')
        entry = "apps/web/workbench.tsx"
        put(self.host, entry, '''
            import { fitCamera as fit } from "@rmlui/visual";
            import view from "../view.json";
            export function show() { return fit(view.target); }
        ''')
        return entry

    def paired_host(self):
        native = "apps/desktop/src"
        header = "core/workbench/include/rmlui_visual/workbench_manifest.hpp"
        put(self.framework, header, """
            namespace rmlui_visual {
                struct WorkbenchManifest {};
                WorkbenchManifest load_workbench_manifest_json(const char*);
                WorkbenchManifest load_workbench_manifest_file(const char*);
                class WorkbenchRegistration {
                public:
                    void register_workbench();
                    void register_views();
                };
            }
        """)
        owners = self.owners["workbench"]
        registration = {
            "loaders": ["load_workbench_manifest_json()", "load_workbench_manifest_file()"],
            "sdk": ["WorkbenchRegistration", "register_workbench()", "register_views()"],
            "web": ["createWorkbenchController", "mountWorkbench"],
        }
        owners["registration"] = registration
        owners["sdk"][header] = ["WorkbenchManifest", *registration["loaders"], *registration["sdk"]]
        owners["publicWeb"] = registration["web"]
        owners["web"]["web/src/visual/shell.ts"] = registration["web"]
        put(self.framework, "web/src/visual/shell.ts", """
            export function createWorkbenchController(manifest) { return manifest.ui; }
            export function mountWorkbench(manifest) { return createWorkbenchController(manifest); }
        """)
        entry = self.web_host()
        put(self.framework, "web/src/visual/visual.ts", '''
            export { fitCamera } from "../modules/camera.ts";
            export { createWorkbenchController, mountWorkbench } from "./shell.ts";
        ''')
        put(self.host, entry, '''
            import { mountWorkbench as mount } from "@rmlui/visual";
            import config from "../view.json";
            export function show(slots) { return mount(config, slots); }
        ''')
        put(self.host, f"{native}/embed.cmake", 'configure_file("${manifest}" "${output}" COPYONLY)')
        put(self.host, f"{native}/load.cpp", '''
            #include <rmlui_visual/workbench_manifest.hpp>
            auto config = rmlui_visual::load_workbench_manifest_json(text);
        ''')
        put(self.host, f"{native}/mount.cpp", '''
            void start(rmlui_visual::WorkbenchRegistration& binding) {
                binding.register_workbench();
                binding.register_views();
            }
        ''')
        return {"host_source": native, "web_adapter": entry}

    def test_paired_hosts_register_through_public_apis_without_changing_legacy_profiles(self):
        options = self.paired_host()
        self.assertEqual(MODULE.check(self.framework, self.host, self.profile, **options), [])
        put(self.host, options["web_adapter"], '''
            import { createWorkbenchController } from "@rmlui/visual";
            import config from "../view.json";
            export const controller = createWorkbenchController(config);
        ''')
        put(self.host, options["host_source"] + "/load.cpp", '''
            #include <rmlui_visual/workbench_manifest.hpp>
            auto config = rmlui_visual::load_workbench_manifest_file(path);
        ''')
        self.assertEqual(MODULE.check(self.framework, self.host, **options), [])
        put(self.host, options["host_source"] + "/embed.cmake", 'include("${sdk}/core/workbench/src/render.cmake")')
        self.assert_problem(MODULE.check(self.framework, self.host, **options), "private build dependency")

    def test_paired_registration_cannot_be_satisfied_by_names_or_unrelated_native_sources(self):
        options = self.paired_host()
        native = options["host_source"]
        put(self.host, "plugins/unlisted.cpp", """
            auto config = load_workbench_manifest_json(text);
            void start(WorkbenchRegistration& api) { api.register_workbench(); api.register_views(); }
        """)
        put(self.host, f"{native}/load.cpp", '''
            #include <rmlui_visual/workbench_manifest.hpp>
            auto load = &rmlui_visual::load_workbench_manifest_file;
        ''')
        put(self.host, f"{native}/mount.cpp", '''
            void start(WorkbenchRegistration& api) {
                // api.register_workbench();
                const char* example = "api.register_views()";
                register_workbench();
                #if 0
                api.register_views();
                #endif
            }
        ''')
        errors = MODULE.check(self.framework, self.host, **options)
        self.assert_problem(errors, "native manifest loader")
        self.assert_problem(errors, "native workbench registration", "register_workbench()")
        self.assert_problem(errors, "native workbench registration", "register_views()")

    def test_paired_registration_requires_a_web_call_not_an_export_or_reference(self):
        options = self.paired_host()
        for body in [
            "export { mount };", "const text = 'mount(config)'; export { mount };",
            "other.mount(config);", "mount();", "fitCamera(config);",
        ]:
            with self.subTest(body=body):
                put(self.host, options["web_adapter"], '''
                    import { mountWorkbench as mount, fitCamera } from "@rmlui/visual";
                    import config from "../view.json";
                ''' + body)
                self.assert_problem(MODULE.check(self.framework, self.host, **options), "web workbench registration")

    def test_registration_contract_cannot_require_a_private_web_api(self):
        self.paired_host()
        self.owners["workbench"]["registration"]["web"] = ["showMenu"]
        put_features(self.framework, REGISTRY, self.owners)
        self.assert_problem(MODULE.check(self.framework), "registration.web", "public APIs")

    def test_declared_native_root_is_not_a_checkout_wide_exemption(self):
        native = "apps/desktop/src"
        path = f"{native}/main.cpp"
        put(self.host, path, NAVIGATION)
        self.assert_problem(MODULE.check(self.framework, self.host), path, "local renderer")
        self.assertEqual(MODULE.check(self.framework, self.host, host_source=native), [])
        put(self.host, path, "void open_slide() {}")
        self.assert_problem(MODULE.check(self.framework, self.host, host_source=native), str(self.host / native), "no public")
        put(self.host, path, NAVIGATION + '\n#include "workbench_impl.hpp"')
        put(self.host, f"{native}/core/workbench/src/copy.cpp", "void render() {}")
        put(self.host, "apps/other/src/other.cpp", NAVIGATION)
        errors = MODULE.check(self.framework, self.host, host_source=native)
        self.assert_problem(errors, path, "not a public SDK header")
        self.assert_problem(errors, "core/workbench/src/copy.cpp", "local renderer")
        self.assert_problem(errors, "other.cpp", "local renderer")

    def test_declared_web_adapter_still_obeys_feature_and_style_ownership(self):
        entry = self.web_host()
        self.assert_problem(MODULE.check(self.framework, self.host), entry, "local renderer")
        self.assertEqual(MODULE.check(self.framework, self.host, self.profile, web_adapter=entry), [])
        put(self.host, "apps/web/extra.js", 'import { fitCamera } from "@rmlui/visual";')
        put(self.host, "apps/view.json", '{"settings":{"appearance.theme":"host"}}')
        put(self.host, "plugin/cards.css", ".workbench-editor-tab { color: white; }")
        put(self.host, "plugin/copy.js", CAMERA_EXPORT)
        errors = MODULE.check(self.framework, self.host, web_adapter=entry)
        self.assert_problem(errors, "extra.js", "local renderer")
        self.assert_problem(errors, "view.json", "framework-owned setting")
        self.assert_problem(errors, "cards.css", "framework-owned tab selector")
        self.assert_problem(errors, "copy.js", "framework-owned viewport symbol")

    def test_adapter_requires_an_actual_public_binding_and_production_inputs(self):
        entry = self.web_host()
        for source, issue in [
            ('const doc = `import { fitCamera } from "@rmlui/visual";`; fitCamera();', "named public SDK"),
            ('import { fitCamera } from "@rmlui/visual"; // fitCamera()', "named public SDK"),
            ('import type { fitCamera } from "@rmlui/visual";', "named public SDK"),
            ('import { secret } from "@rmlui/visual"; secret();', "not a public"),
            ('import { fitCamera } from "@rmlui/visual/workbench"; fitCamera();', "imports must use"),
            ('export { fitCamera } from "@rmlui/visual"; import "./private.js";', "imports must use"),
            ('export { fitCamera } from "@rmlui/visual"; import data from "../missing.json";', "web input"),
            ('export { fitCamera } from "@rmlui/visual"; import data from "../../../outside.json";', "imports must use"),
            ('export { fitCamera } from "@rmlui/visual"; import(moduleName);', "literal import"),
            ('export { fitCamera } from "@rmlui/visual"; import("@rmlui/visual" + path);', "literal import"),
        ]:
            with self.subTest(source=source):
                put(self.host, entry, source)
                self.assert_problem(MODULE.check(self.framework, self.host, web_adapter=entry), issue)
        self.assert_problem(MODULE.check(self.framework, self.host, web_adapter="../other.ts"), "--web-adapter")
        self.assert_problem(MODULE.check(self.framework, self.host, web_adapter="missing.ts"), "production web adapter")

    def test_public_web_exports_must_link_to_the_registered_implementation(self):
        self.web_host()
        for source, issue in [
            ('export type { fitCamera } from "../modules/camera.ts";', "missing public web export"),
            ('export { fitCamera } from "../modules/copy.ts";', "unregistered public web export"),
            ('export { fitCamera, internal } from "../modules/camera.ts";', "unregistered public web export"),
            ('export * from "../modules/camera.ts";', "explicit named"),
            ('import { x } from "../private.ts"; export { x };', "explicit named"),
        ]:
            with self.subTest(source=source):
                put(self.framework, "web/src/visual/visual.ts", source)
                self.assert_problem(MODULE.check(self.framework), "visual.ts", issue)
        self.owners["viewport"]["publicWeb"] = ["unowned"]
        put_features(self.framework, REGISTRY, self.owners)
        self.assert_problem(MODULE.check(self.framework), "publicWeb", "not in web")

    def test_host_cannot_route_around_the_public_browser_package(self):
        for name, source in [
            ("plugin/index.mjs", 'import { x } from "@rmlui/workbench/workbenchStore.ts";'),
            ("plugin/index.mjs", 'export * from "@rmlui/visual/../src/private.ts";'),
            ("plugin/index.mjs", 'const x = require("rmlui-visual-web/src/sdk");'),
            ("plugin/index.mjs", 'import("../../sdk/web/%73rc/visual/visual.ts");'),
            ("plugin/index.mjs", 'new URL("../../sdk/web/src/app/chrome/side.ts", import.meta.url);'),
            ("plugin/index.html", '<script type="module">import "@rmlui/visual/src";</script>'),
            ("plugin/index.html", '<script src="/sdk/web/src/index.tsx"></script>'),
            ("plugin/skin.css", '@import "@rmlui/workbench/skin.css";'),
            ("plugin/tsconfig.json", '{"paths":{"@rmlui/visual":["./shim.ts"]}}'),
            ("plugin/deno.json", '{"imports":{"renderer":"../vendor/web/src/visual/visual.ts"}}'),
            ("plugin/build.mjs", 'const alias = { "@rmlui": join(sdk, "web", "src") };'),
        ]:
            self.rejected(name, source, "private web SDK", host=True)
        self.rejected("plugin/local.js", 'import { secret } from "@rmlui/visual";', "not a public", host=True)
        self.rejected("plugin/skin.css", '/*! @rmlui/visual {} */\nbody {}', "undeclared SDK bundle", host=True)
        self.rejected("plugin/pane.tsx", 'const chrome = useShellLayoutState({ store });', "local renderer", host=True)
        self.rejected("plugin/view.js", 'const ctx = minimap.getContext("2d"); drawEdge(ctx);', "local renderer", host=True)
        self.rejected("web/src/visual/application.tsx", 'select("umlxx.explorer");', "product-specific UI")

    def test_bundle_names_and_self_reported_metadata_are_not_proof_of_origin(self):
        entry = self.web_host()
        directory = "package/static"
        args = {"web_adapter": entry, "web_bundle": directory}
        self.assert_problem(MODULE.check(self.framework, self.host, web_bundle=directory), "requires --web-adapter")
        put(self.host, f"{directory}/workbench.js", 'import "@rmlui/workbench";')
        self.assert_problem(MODULE.check(self.framework, self.host, **args), "bundle pair")
        put(self.host, f"{directory}/workbench.css", ".workbench-editor-tab {}")
        self.assert_problem(MODULE.check(self.framework, self.host, **args), "bundle headers")
        entry_name = "../../" + entry
        data = {"version": "1", "name": "Viewer", "entry": entry_name, "builder": "fake",
                "inputs": {entry_name: "fake", "../../apps/view.json": "fake"}, "js": "fake", "css": "fake"}
        for issue in ("declared web adapter", "missing or linked SDK builder"):
            with self.subTest(issue=issue):
                metadata = data | {"entry": "../../other.ts"} if issue == "declared web adapter" else data
                header = "/*! @rmlui/visual " + json.dumps(metadata) + " */\n"
                put(self.host, f"{directory}/workbench.js", header + "createWorkbenchStore()")
                put(self.host, f"{directory}/workbench.css", header + ".workbench-editor-tab {}")
                self.assert_problem(MODULE.check(self.framework, self.host, **args), issue)

    def test_missing_or_test_only_inputs_cannot_pass(self):
        empty = self.framework.parent / "incomplete"
        self.assertTrue(any("appearance.json" in error for error in MODULE.check(empty)))
        put(empty, "specs/appearance.json", '{"settings":{"appearance.theme":{}}}')
        self.assertTrue(any("settings.json" in error for error in MODULE.check(empty)))
        put(empty, "specs/settings.json", '{"settings":{"editor.pinnedRow":{}}}')
        put_features(empty, REGISTRY, self.owners)
        put(empty, "web/src/test.test.ts", "export const id = 1;")
        errors = MODULE.check(empty)
        for area in ("web/src", "core", "modules", "apps", "examples"):
            self.assertTrue(any(error.startswith(area + ": missing production") for error in errors), errors)
        self.assertTrue(any("missing production host" in error for error in MODULE.check(self.framework, empty)))
        put(empty, "cpp/gui.cpp", '// #include <rmlui_visual/workbench.hpp>')
        self.assertTrue(any("no public" in error for error in MODULE.check(self.framework, empty)))

    def test_host_cli_failure_prints_framework_guidance(self):
        empty = self.framework.parent / "empty_host"
        put(empty, "cpp/gui.cpp", "int main() { return 0; }")
        stderr = io.StringIO()
        with contextlib.redirect_stderr(stderr):
            rc = MODULE.main(["--host", str(empty)])
        self.assertEqual(rc, 1)
        self.assertIn("docs/USING_THE_UI_FRAMEWORK.md", stderr.getvalue())
        self.assertIn("specs/feature_ownership.json", stderr.getvalue())


if __name__ == "__main__":
    unittest.main()
