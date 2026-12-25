import importlib.util
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

VERIFIER = Path(__file__).resolve().with_name("verify_host.py")
SPEC = importlib.util.spec_from_file_location("verify_host", VERIFIER)
assert SPEC and SPEC.loader
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


def put(root: Path, rel: str, text: str) -> Path:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


class VerifyHostTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.host = Path(self.tmp.name) / "app"
        self.contract = MODULE._load_contract(MODULE.default_contract_path())

    def test_clean_native_host_passes_with_subset_features(self) -> None:
        put(self.host, "src/main.cpp", '''
            #include <rmlui_visual/workbench.hpp>
            #include <rmlui_visual/settings.hpp>
            void run() {
                auto a = appearance_settings();
                auto s = ui_text_scale(settings);
                auto m = icon_mesh("folder", 16, 16, {});
            }
        ''')
        put(self.host, "manifest.json", json.dumps({
            "ui": {
                "schemaVersion": 1,
                "title": "Demo",
                "workbench": {"titleBar": {"appIcon": "$(layers)"}},
                "contributions": {
                    "containers": [{"id": "c", "defaultArea": "PrimarySideBar", "activityIcon": "folder", "views": ["v"]}],
                    "views": [{"id": "v", "defaultArea": "PrimarySideBar", "container": "c"}],
                    "actions": [{"id": "a", "title": "Run"}],
                    "settings": [{"id": "app.flag", "title": "Flag", "section": "App", "default": True}],
                },
            },
            "layout": {"primaryFraction": 0.25},
        }))
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            manifests=[self.host / "manifest.json"],
            features=["appearance"],
            strict_features=True,
        )
        self.assertEqual(errors, [])

    def test_features_default_vs_strict_mode(self) -> None:
        put(self.host, "src/main.cpp", '''
            #include <rmlui_visual/settings.hpp>
            void run() { auto a = appearance_settings(); }
        ''')
        self.assertEqual(
            MODULE.verify_host(self.host, self.contract, sources=["src"], features=["appearance"]),
            [],
        )
        strict_errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            features=["appearance"],
            strict_features=True,
        )
        self.assertIn("missing required SDK symbol ui_text_scale()", "\n".join(strict_errors))

    def test_rejects_private_headers_and_raw_rcss_literals(self) -> None:
        put(self.host, "src/main.cpp", '''
            #include <rmlui_visual/workbench.hpp>
            #include <rmlui_visual/detail/text_layout.hpp>
            const char rcss[] = R"rcss(
                .card { color: #ff0000; padding: 12px; }
            )rcss";
        ''')
        errors = MODULE.verify_host(self.host, self.contract, sources=["src"])
        joined = "\n".join(errors)
        self.assertIn("private SDK include", joined)
        self.assertIn("hardcoded hex color", joined)
        self.assertIn("hardcoded px length", joined)

    def test_allows_normal_host_web_files_and_package_dependency(self) -> None:
        put(self.host, "web/index.html", "<!doctype html><div id='app'></div>")
        put(self.host, "web/helper.ts", "export const answer = 42;\n")
        put(self.host, "web/workbench.tsx", '''
            import { mountWorkbench } from "@rmlui/visual";
            import { answer } from "./helper.ts";
            export { mountWorkbench, answer };
        ''')
        put(self.host, "web/package.json", '{"dependencies":{"@rmlui/visual":"file:../sdk/web"}}')
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            web_adapter=self.host / "web/workbench.tsx",
        )
        self.assertEqual(errors, [])

    def test_rejects_tsconfig_shim_and_unregistered_web_export(self) -> None:
        put(self.host, "web/tsconfig.json", '{"compilerOptions":{"paths":{"@rmlui/visual":["./shim.ts"]}}}')
        put(self.host, "web/workbench.tsx", 'import { notPublic } from "@rmlui/visual"; export { notPublic };')
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            web_adapter=self.host / "web/workbench.tsx",
        )
        joined = "\n".join(errors)
        self.assertIn("alias/shim", joined)
        self.assertIn("unregistered @rmlui/visual export", joined)

    def test_manifest_validation_catches_common_mistakes(self) -> None:
        put(self.host, "manifest.json", json.dumps({
            "ui": {
                "schemaVersion": 1,
                "bogus": True,
                "contributions": {
                    "containers": [{"id": "c", "defaultArea": "PrimarySideBar", "activityIcon": "$(folder)", "views": ["e"]}],
                    "views": [{"id": "e", "defaultArea": "Editor", "container": "c"}],
                    "settings": [{"id": "appearance.custom", "title": "Bad", "section": "App", "default": True}],
                },
            },
            "layout": {"primarySideBarFraction": 0.2},
        }))
        errors = MODULE.verify_host(self.host, self.contract, manifests=[self.host / "manifest.json"])
        joined = "\n".join(errors)
        self.assertIn("bogus: unknown key", joined)
        self.assertIn("use bare icon name", joined)
        self.assertIn("Editor views must not belong to a container", joined)
        self.assertIn("reserved framework setting", joined)
        self.assertIn("primarySideBarFraction: unknown key", joined)

    def test_messages_and_stories_validation(self) -> None:
        put(self.host, "messages.json", json.dumps({
            "languages": ["de"],
            "messages": {
                "b|Hello {name}": ["Hallo"],
                "a|Save": ["a|Speichern"],
            },
        }))
        put(self.host, "stories.json", json.dumps({
            "stories": [{
                "id": "s1",
                "role": "user",
                "want": "save",
                "benefit": "safety",
                "when": "ready",
                "steps": [{"actions": ["missing.cmd"], "result": "saved"}],
            }],
        }))
        put(self.host, "manifest.json", json.dumps({
            "ui": {"schemaVersion": 1, "contributions": {"actions": [{"id": "app.save", "title": "Save"}]}},
        }))
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            manifests=[self.host / "manifest.json"],
            stories=self.host / "stories.json",
            messages=self.host / "messages.json",
        )
        joined = "\n".join(errors)
        self.assertIn("keys must be sorted", joined)
        self.assertIn("placeholder mismatch", joined)
        self.assertIn("must not repeat context prefix", joined)
        self.assertIn("when requires given", joined)
        self.assertIn("requires expect or changes", joined)
        self.assertIn("unknown action 'missing.cmd'", joined)

    def test_stories_resolve_builtin_and_code_registered_actions_per_host(self) -> None:
        put(self.host, "manifest.json", json.dumps({
            "ui": {"schemaVersion": 1, "contributions": {"actions": [{"id": "app.shared", "title": "Shared"}]}},
            "policy": [{"id": "app.policy", "label": "Policy", "operation": "toggle", "area": "Panel"}],
        }))
        put(self.host, "src/main.cpp", '''
            #include <rmlui_visual/workbench.hpp>
            void setup() {
                actions.add({"desktop.only", "Desktop"});
                cmd("desktop.helper");
                cmd("both.registered");
                // "commented.cmd"
            }
        ''')
        put(self.host, "web/workbench.tsx", '''
            import { mountWorkbench } from "@rmlui/visual";
            const extra = [{ id: "web.only" }, { id: "both.registered" }];
            export { mountWorkbench, extra };
        ''')
        put(self.host, "stories.json", json.dumps({
            "stories": [
                {
                    "id": "good-story",
                    "role": "user",
                    "want": "work",
                    "benefit": "clarity",
                    "steps": [
                        {"actions": ["app.shared"], "result": "ok", "expect": "a"},
                        {"actions": ["app.policy"], "result": "ok", "expect": "a"},
                        {"actions": ["workbench.action.showCommands"], "result": "ok", "expect": "a"},
                        {"actions": ["both.registered"], "result": "ok", "expect": "a"},
                    ],
                },
                {
                    "id": "desktop-story",
                    "role": "user",
                    "want": "use desktop",
                    "benefit": "speed",
                    "hosts": ["desktop"],
                    "steps": [
                        {"actions": ["desktop.only"], "result": "ok", "expect": "a"},
                        {"actions": ["desktop.helper"], "result": "ok", "expect": "a"},
                    ],
                },
                {
                    "id": "web-story",
                    "role": "user",
                    "want": "use web",
                    "benefit": "access",
                    "hosts": ["web"],
                    "steps": [{"actions": ["web.only"], "result": "ok", "expect": "a"}],
                },
            ],
        }))
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            manifests=[self.host / "manifest.json"],
            stories=self.host / "stories.json",
            web_adapter=self.host / "web/workbench.tsx",
        )
        self.assertEqual(errors, [])

        put(self.host, "stories.json", json.dumps({
            "interactions": [
                {"id": "app.shared", "title": "Dup"},
            ],
            "stories": [
                {
                    "id": "bad-story",
                    "role": "user",
                    "want": "fail",
                    "benefit": "safety",
                    "hosts": ["web", "bogus"],
                    "steps": [
                        {"actions": ["commented.cmd"], "triggers": ["invalid"], "result": "ok", "expect": "a", "optional": True},
                        {"actions": ["desktop.only"], "result": "ok", "expect": "a", "optional": True},
                        {"actions": ["typo.action"], "result": "ok", "expect": "a", "optional": True},
                    ],
                },
            ],
        }))
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            manifests=[self.host / "manifest.json"],
            stories=self.host / "stories.json",
            web_adapter=self.host / "web/workbench.tsx",
        )
        joined = "\n".join(errors)
        self.assertIn("reuses a manifest/builtin command ID", joined)
        self.assertIn("unknown host 'bogus'", joined)
        self.assertIn("unknown trigger 'invalid'", joined)
        self.assertIn("needs at least one non-optional step", joined)
        self.assertIn("unknown action 'commented.cmd'", joined)
        self.assertIn("unknown action 'desktop.only'", joined)
        self.assertIn("unknown action 'typo.action'", joined)

        put(self.host, "stories.json", json.dumps({
            "stories": [
                {
                    "id": "cross-host-miss",
                    "role": "user",
                    "want": "run everywhere",
                    "benefit": "parity",
                    "steps": [{"actions": ["desktop.only"], "result": "ok", "expect": "a"}],
                },
            ],
        }))
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            manifests=[self.host / "manifest.json"],
            stories=self.host / "stories.json",
            web_adapter=self.host / "web/workbench.tsx",
        )
        self.assertIn("unknown action 'desktop.only' on web", "\n".join(errors))

    def test_web_adapter_checked_when_sources_specified(self) -> None:
        put(self.host, "src/main.cpp", "#include <rmlui_visual/workbench.hpp>\nint main() { return 0; }")
        put(self.host, "web/workbench.tsx", 'import { notPublic } from "@rmlui/visual"; export { notPublic };')
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            web_adapter=self.host / "web/workbench.tsx",
        )
        self.assertIn("unregistered @rmlui/visual export", "\n".join(errors))

        missing_errors = MODULE.verify_host(
            self.host,
            self.contract,
            sources=["src"],
            web_adapter=self.host / "web/missing.tsx",
        )
        self.assertIn("missing web adapter", "\n".join(missing_errors))

    def test_web_bundle_outputs_handled_without_false_css_overrides(self) -> None:
        put(self.host, "web/workbench.tsx", 'import { mountWorkbench } from "@rmlui/visual"; export { mountWorkbench };')
        header = '/*! @rmlui/visual {"name":"Demo"} */\n'
        put(self.host, "assets/workbench.js", header + "const cls = '.workbench-panel-tabs';")
        put(self.host, "assets/workbench.css", header + ".workbench-panel-tabs { color: red; }")

        undeclared = MODULE.verify_host(
            self.host,
            self.contract,
            web_adapter=self.host / "web/workbench.tsx",
        )
        joined = "\n".join(undeclared)
        self.assertIn("undeclared @rmlui/visual bundle output", joined)
        self.assertNotIn("framework-owned tab selector override", joined)

        declared = MODULE.verify_host(
            self.host,
            self.contract,
            web_adapter=self.host / "web/workbench.tsx",
            web_bundle=self.host / "assets",
            sdk_builder=None,
        )
        self.assertEqual(declared, [])

    def test_excludes_generated_allows_third_party_headers_and_web_builder(self) -> None:
        put(self.host, "src/main.cpp", '''
            #include <rmlui_visual/workbench.hpp>
            #include <other_library/workbench_impl.hpp>
            int main() { return 0; }
        ''')
        put(self.host, "generated/style.rcss", ".bad { color: #ff0000; }")
        put(self.host, "web/workbench.tsx", 'import { mountWorkbench } from "@rmlui/visual"; export { mountWorkbench };')
        put(self.host, "web/build.mjs", 'import { buildWorkbench } from "../sdk/web/sdk.mjs"; export { buildWorkbench };')
        errors = MODULE.verify_host(
            self.host,
            self.contract,
            web_adapter=self.host / "web/workbench.tsx",
        )
        self.assertEqual(errors, [])

        put(self.host, "src/bad.cpp", '#include "workbench_impl.hpp"\n')
        put(self.host, "web/other.mjs", 'import { buildWorkbench } from "../sdk/web/sdk.mjs"; export { buildWorkbench };')
        bad_errors = MODULE.verify_host(
            self.host,
            self.contract,
            web_adapter=self.host / "web/workbench.tsx",
        )
        joined = "\n".join(bad_errors)
        self.assertIn('suspicious private SDK include "workbench_impl.hpp"', joined)
        self.assertIn("forbidden private web SDK import", joined)


if __name__ == "__main__":
    unittest.main()
