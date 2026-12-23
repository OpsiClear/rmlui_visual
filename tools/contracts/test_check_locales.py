import contextlib
import io
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_locales
from check_locales import Page, Table, Texts


def scanned(source: str, kind: str) -> Texts:
    texts = Texts()
    check_locales.scan_source(source, kind, "file", texts)
    return texts


def keys(source: str, kind: str) -> set[str]:
    return set(scanned(source, kind).required)


def problems(used: list[str], messages: dict, languages: tuple[str, ...] = ("de", "fr"), known: tuple[str, ...] = ()):
    texts = Texts()
    for text in used:
        texts.add(text, "file:1")
    return check_locales.check(texts, Table(list(languages), messages), known)


class NativeSourceTests(unittest.TestCase):
    def test_finds_every_marker_and_joins_split_literals(self):
        self.assertEqual(keys(r'''
            auto a = localize("Move "
                "the file");
            constexpr auto b = message("One")  ;
            auto c = translated(translate, "Two {name}", {{"name", other}});
            auto d = localize(R"(Raw "text")");
            auto e = localize("caf\303\251 \"x\"");
        ''', "native"), {"Move the file", "One", "Two {name}", 'Raw "text"', 'café "x"'})

    def test_takes_both_results_of_a_choice_but_no_compared_text(self):
        self.assertEqual(keys('''
            localize(source == "builtin" ? "Built-in" : "python" == source ? message("Python") : ("Other"));
            localize(names.at("key"));
        ''', "native"), {"Built-in", "Python", "Other"})

    def test_follows_a_local_function_that_only_translates(self):
        self.assertEqual(keys('''
            const auto text = [translate](std::string_view english) { return translated(translate, english); };
            std::string View::label(int row, std::string_view source) const { return std::string(localize(source)); }
            void log(std::string_view line) { write(line); }
            use(text("Wrapped"), label(2, "Second"));
            log("Not shown");
        ''', "native"), {"Wrapped", "Second"})

    def test_ignores_comments_and_digit_separators(self):
        self.assertEqual(keys('''
            // localize("Old")
            /* message("Older") */
            int limit = 1'000'000; auto a = localize("New"); char quote = '"'; auto b = localize("Next");
            error.message("A member of another type");
        ''', "native"), {"New", "Next"})


class ScriptSourceTests(unittest.TestCase):
    def test_reads_markup_templates_and_every_quote(self):
        self.assertEqual(keys(r'''
            const a = t('It\'s "here"'), b = t(`Plain`), c = `${on ? t("Nested {n}", { n: `${t("Deep")}` }) : ""} tail`;
            const quote = /["'`]/.test(text); const d = message("After a pattern");
            return <p title={t("Tip")}>{t(kind === "x" ? "Yes" : other ?? "No")}</p>;
        ''', "script"),
            {'It\'s "here"', "Plain", "Nested {n}", "Deep", "After a pattern", "Tip", "Yes", "No"})

    def test_joins_constant_parts(self):
        self.assertEqual(keys('t("First. " +\n  "Second.")', "script"), {"First. Second."})

    def test_rejects_text_assembled_at_run_time(self):
        for source in ('t("Delete " + name)', "t(`Delete ${name}`)", 't(on ? `Hide ${name}` : "Show")'):
            with self.subTest(source):
                self.assertRegex(scanned("\n" + source, "script").errors[0], r"^file:2: t\(\) assembles")


class DataSourceTests(unittest.TestCase):
    def test_page_text_is_the_browser_node(self):
        texts = Texts()
        page = Page("page.html", texts)
        page.feed('''<html><head><title>Head</title></head><body>
            <button aria-label="Close &amp; save" data-command="x">Search &amp; Scope</button>
            <div translate="no" title="Raw"><p>src<br>x <b aria-label="Deep">y</b></p></div>
            <select><option>First</option></select><img title="Picture"><i>100%</i>One<!-- x -->Two <input
            placeholder="Find">
        </body></html>''')
        page.close()
        self.assertEqual({text.strip() for text in texts.required},
                         {"Close & save", "Search & Scope", "First", "Picture", "One", "Two", "Find"})
        self.assertIn("Two ", texts.required)

    def test_language_names_are_search_words_but_need_no_row_of_their_own(self):
        texts = Texts()
        check_locales.scan_settings({"settings": {
            "a.language": {"title": "Language", "workbenchTitle": "Shown", "category": "General", "keywords": "locale",
                           "choices": [{"value": "auto", "label": "Automatic"},
                                       {"value": "fr", "label": "Français", "english": "French"}]},
            "a.scale": {"title": "Scale", "category": "General", "choices": [1, 1.5]},
        }}, "spec", texts)
        self.assertEqual(set(texts.required), {"Language", "Shown", "General", "Automatic", "Scale", "locale French"})

    def test_manifest_and_stories(self):
        texts = Texts()
        check_locales.scan_manifest({
            "ui": {"title": "App", "contributions": {"actions": [
                {"id": "Open.File", "title": "Open", "category": "File", "disabledReason": "Busy", "keywords": "load"}]}},
            "layout": {"toolHelp": {"id": "Explains"}}, "policy": [{"label": "tr:move_top"}],
            "groups": [{"categories": ["Shapes"], "openLabel": "Open shapes…"}],
        }, "manifest", texts)
        check_locales.scan_stories({"interactions": [{"id": "graph.select", "title": "Select"}], "stories": [
            {"id": "s", "group": "Basics", "role": "reader", "want": "read", "benefit": "I learn",
             "given": "Open a page", "when": "page", "keywords": "book", "steps": [
                 {"actions": ["Open.File"], "title": "Open a file", "result": "It opens", "expect": "x == 'open'"}]},
        ]}, "stories", texts)
        self.assertEqual(set(texts.required), {
            "App", "Open", "File", "Busy", "load", "Explains", "Shapes", "Open shapes…",
            "Select", "Basics", "reader", "read", "I learn", "Open a page", "book", "Open a file", "It opens"})


class TableTests(unittest.TestCase):
    def assertProblem(self, pattern: str, used: list[str], messages: dict, **options):
        errors, _ = problems(used, messages, **options)
        self.assertEqual(len(errors), 1, errors)
        self.assertRegex(errors[0], pattern)

    def test_accepts_a_complete_table(self):
        self.assertEqual(problems(["Open {file}", "verb|Close", "A | {b}"], {
            "A | {b}": ["{b} | A", "A | {b}"], "Open {file}": ["{file} öffnen", "Ouvrir {file}"],
            "verb|Close": ["Schließen", "Fermer"]}), ([], {}))

    def test_reports_missing_unused_and_empty_rows(self):
        self.assertProblem("no row for 'Open'", ["Open"], {})
        self.assertProblem("unused row 'Old'", [], {"Old": ["Alt", "Vieux"]})
        self.assertProblem("no translation of 'Open' for de, fr", ["Open"], {"Open": [None, " "]})
        self.assertEqual(problems(["New", "Open"], {"Open": ["Öffnen", None]})[1], {"de": ["New"], "fr": ["New", "Open"]})

    def test_requires_each_field_exactly_as_often(self):
        for text in ("Datei", "{name} {name}", "{Name}"):
            with self.subTest(text):
                self.assertProblem("^de: ", ["File {name}"], {"File {name}": [text, "Fichier {name}"]})
        self.assertProblem("^fr: ", ["$(warning) Bad"], {"$(warning) Bad": ["$(warning) Schlecht", "Mauvais"]})

    def test_context_rules(self):
        self.assertProblem("malformed context", ["Verb|Open"], {"Verb|Open": ["Öffnen", "Ouvrir"]})
        self.assertProblem("malformed context", ["verb| Open"], {"verb| Open": ["Öffnen", "Ouvrir"]})
        self.assertProblem("shows the context", ["verb|Open"], {"verb|Open": ["verb|Öffnen", "Ouvrir"]})

    def test_requires_sorted_rows(self):
        self.assertProblem("not sorted: 'A'", ["A", "B"], {"B": ["b", "b"], "A": ["a", "a"]})

    def test_a_host_needs_no_row_that_the_sdk_has(self):
        self.assertEqual(problems(["Close"], {}, known=("Close",)), ([], {}))


def write_files(root: Path, sources: dict[str, str]) -> None:
    for name, source in sources.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(source, encoding="utf-8")


SDK = {
    "specs/appearance.json": json.dumps({"settings": {"a": {"title": "Color theme", "keywords": "dark"}}}),
    "specs/settings.json": '{"settings": {}}',
    "core/view.cpp": 'localize("Native"); localize("Both");',
    "web/src/visual/visual.ts": 'export {\n  graph,\n} from "../modules/node_graph/index.ts";\nimport "./gone.ts";',
    "web/src/modules/node_graph/index.ts": 'const menu = () => import("./menu.ts"); t("Graph");',
    "web/src/modules/node_graph/menu.ts": 'import "./index.ts"; t("Menu"); t("Both");',
    "web/src/modules/timeline/index.ts": 't("Track"); t("Menu");',
    "web/src/app/main.ts": 'import "../visual/visual.ts"; import "../modules/timeline/index.ts"; t("Studio");',
}


class PartTests(unittest.TestCase):
    def test_each_side_gets_the_texts_it_shows(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            write_files(root, SDK)
            texts = check_locales.sdk_texts(root)
            native, web, app = check_locales.sdk_parts(root, texts)
        self.assertEqual(texts.uses["Both"], {"core/view.cpp", "web/src/modules/node_graph/menu.ts"})
        shared = {"Color theme", "dark"}
        self.assertEqual(native, {"Native", "Both", "Color Theme", *shared})
        self.assertEqual(web, {"Graph", "Menu", "Both", *shared})
        self.assertEqual(app, {"Native", "Track", "Studio", "Color Theme"})

    def test_a_host_text_needs_a_row_on_every_side_that_shows_it(self):
        parts = check_locales.Parts({"Native", "Both"}, {"Web", "Both"}, {"Native"})

        def provided(*uses: tuple[str, str]) -> set[str]:
            texts = Texts()
            for text, file in uses:
                texts.add(text, f"{file}:1")
            return check_locales.provided(texts, parts)

        both_sides = (("Both", "a.cpp"), ("Both", "a.js"))
        self.assertEqual(provided(*both_sides, ("Native", "a.cpp"), ("Web", "a.html")), {"Both", "Native", "Web"})
        self.assertEqual(provided(*both_sides, ("Native", "a.cpp"), ("Native", "a.js"), ("Web", "a.cpp")), {"Both"})
        self.assertEqual(provided(*both_sides, ("Native", "a.json"), ("Web", "a.json"), ("Both", "a.json")), {"Both"})
        self.assertEqual(provided(("Both", "a.js"), ("Web", "a.json"), ("Native", "a.json")), {"Both", "Web"})


class CommandTests(unittest.TestCase):
    def run_check(self, *args: object) -> tuple[int, str]:
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            try:
                code = check_locales.main([str(arg) for arg in args])
            except SystemExit as stop:
                code = int(stop.code or 0)
        return code, output.getvalue()

    def test_host_with_its_own_languages(self):
        with TemporaryDirectory() as directory:
            sdk, host = Path(directory, "sdk"), Path(directory, "host")
            write_files(sdk, SDK | {"specs/messages.json": json.dumps(
                {"languages": ["de", "fr"], "messages": {"Graph": ["Graph", "Graphe"], "Native": ["Nativ", "Natif"]}})})
            write_files(host, {
                "apps/messages.json": '{"languages": ["fr"], "messages": {"Zoom": [null]}}',
                "app.js": 't("Graph"); t("Zoom"); t("Native");',
                "bundle.js": '/*! @rmlui/visual {} */ t("Bundled");',
                "tests/app.js": 't("Tested");',
                "build-x/app.js": 't("Built");',
            })
            missing = host / "missing.json"
            with mock.patch.object(check_locales, "ROOT", sdk):
                code, output = self.run_check("--host", host, "--missing", missing)
                self.assertEqual((code, len(output.splitlines())), (1, 3), output)
                self.assertEqual(json.loads(missing.read_text(encoding="utf-8")), {"fr": ["Native", "Zoom"]})
                missing.unlink()
                other = host / "other.json"
                other.write_text('{"languages": ["fr"], "messages": {"Native": ["Natif"], "Zoom": ["Zoom"]}}',
                                 encoding="utf-8")
                self.assertEqual(self.run_check("--host", host, "--messages", other)[0], 0)
                other.write_text('{"languages": ["fr"], "messages": {"New": ["a"], "New": ["b"]}}', encoding="utf-8")
                self.assertRegex(self.run_check("--host", host, "--messages", other)[1], "repeated field 'New'")


if __name__ == "__main__":
    unittest.main()
