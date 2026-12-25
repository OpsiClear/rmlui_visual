# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Check shared native and web UI ownership, optionally including a downstream host."""

import argparse
import json
import os
from pathlib import Path
import posixpath
import re
import subprocess
import sys
from urllib.parse import unquote


ROOT = Path(__file__).resolve().parents[2]
UNITS = {".c", ".cc", ".cpp", ".cxx", ".ixx", ".mm"}
NATIVE = UNITS | {".h", ".hh", ".hpp", ".hxx", ".inc", ".ipp", ".inl", ".tpp"}
SCRIPT = {".ts", ".tsx", ".js", ".jsx", ".mjs", ".mts", ".cjs", ".cts"}
STYLE = {".css", ".rcss", ".scss", ".sass", ".less"}
MARKUP = {".rml", ".html", ".htm", ".svg", ".xml"}
WEB = SCRIPT | STYLE | MARKUP
SOURCES = NATIVE | WEB | {".json", ".jsonc", ".cmake", ".patch", ".diff"}
TEST = re.compile(r"(?:^|/)(?:tests?|__tests__|fixtures)/|[._](?:tests?|spec)\.[^/]+$")
DOM_FIXTURE = re.compile(r'''^[ \t]*import\b[^\n]*\bfrom\s+["']node:assert["']''', re.M)

# Match identities, not domain nouns (project, image, annotations, etc.) or
# module contracts such as viewport2d.drawHole and scene.tree.
PRODUCT = re.compile(
    r"qu[._ -]*path(?:[._ -]*xx)?|qpx|uml[._ -]*xx"
    r"|\b(?:workflow\.(?:measurements|region|tissue|cells|tables|tools|files)|analysis\.selection"
    r"|(?:collection\.)?annotations\.(?:selection|sections|details)"
    r"|web\.(?:toggleMeasurements|toggleObjects|showAllObjects|centerObject|deleteSelected|newClass)"
    r"|CommandId\s*::\s*(?:Header|Shell|Project|Viewer|Tool)_\w+|Header_(?:AnnotationsPanel|WorkflowPanel|AddImages)"
    r"|Shell_(?:Annotations|Hole|Spatial)|workflow_action_id|gui_(?:shell|workspace|web_bridge|workbench_actions)\.hpp"
    r"|find project images|(?:add images|open project|new project) on desktop|refresh project images"
    r"|fit slide|draw hole|classify selected|show or hide annotations and detections|center selection at 1:1"
    r"|workbench\.layout\.preset\.(?:review|annotate|analyze|compare)"
    r"|filter slides|open annotations|apply defaults to image|primary object measurements|edit image metadata"
    r"|threshold tissue mask|watershed cells|(?:raw )?(?:pixel|object) classifiers?)\b", re.I,
)
DEMO = re.compile(
    r"\b(?:studio|demo|notes)(?:\.|::|[ _-]?(?:app|workbench|toolbar|chrome|controls|preferences|host|standalone|layout|sidebar))"
    r"|\b(?:namespace\s+|is|use)(?:studio|demo|notes)\b"
    r'''|\b(?:host|app|product|application)(?:Id|Name)?\s*={2,3}\s*["'`](?:studio|demo|notes)["'`]''', re.I,
)
# A literal host choice in a shared setter, initializer or fallback also leaks
# policy when the host ID is absent. Reading, forwarding and serializing are OK.
LAYOUT_FIELD = r"(?:menu_?controls|inset_?sidebars|editor_?toolbar|quick_?open_?collection|toolbar_?tools)"
LAYOUT_KEY = rf'''["'`](?i:{LAYOUT_FIELD})["'`]'''
POLICY = re.compile(
    rf"(?:\b(?:set_?)?{LAYOUT_FIELD}\s*(?:\(|\{{|=(?!=)|:|\.\s*value_or\s*\()"
    rf"|\b{LAYOUT_FIELD}\s*(?:\(\s*\)\s*)?(?:\?\?|\|\|)=?"
    rf"|[\{{,]\s*{LAYOUT_KEY}\s*:"
    rf"|\bvalue\s*(?:<[^;()]+>)?\s*\(\s*{LAYOUT_KEY}\s*,"
    rf"|\[\s*{LAYOUT_FIELD}\s*,\s*\w+\s*\]\s*=\s*(?:\w+\.)?(?:create)?signal\s*(?:<[^;()=]+>)?\s*\()"
    r'''\s*(?:true\b|["'`][^"'`]|(?:std::vector\s*<[^>]+>\s*)?[\[{]\s*(?:["'`]|\w+\s*:))''', re.I,
)

# Keep quoted URLs, C++ raw markup, and template strings visible to the rules.
QUOTED = r'''"[^"\\\n]*(?:\\.[^"\\\n]*)*"|'[^'\\\n]*(?:\\.[^'\\\n]*)*'|`[^`\\]*(?:\\.[^`\\]*)*`'''
RAW = r'R"(?P<delimiter>[^\s()\\]{0,16})\((?P<body>.*?)\)(?P=delimiter)"'
COMMENTS = re.compile(RAW + "|" + QUOTED + r"|(?P<comment>//[^\n]*|/\*.*?\*/)", re.S)
MARKUP_COMMENTS = re.compile(QUOTED + r"|(?P<comment><!--.*?-->|/\*.*?\*/)", re.S)
CMAKE_COMMENTS = re.compile(QUOTED + r"|(?P<comment>#\[\[.*?\]\]|#[^\n]*)", re.S)
JOIN = re.compile(r'''["'`]\s*\+\s*["'`]|"\s+(?:u8|[uUL])?"''')
ESCAPE = re.compile(r"\\(?:u([\da-fA-F]{4})|x([\da-fA-F]{2}))")


def _uncomment(match: re.Match) -> str:
    if match.lastgroup == "comment":
        return " " + "\n" * match[0].count("\n")
    if match.lastgroup == "body":
        return '"' + MARKUP_COMMENTS.sub(_uncomment, match["body"]) + '"'
    return match[0]


def _code(text: str, kind: str) -> str:
    if kind == ".cmake":
        return CMAKE_COMMENTS.sub(_uncomment, text)
    if kind in STYLE or kind in MARKUP:
        return MARKUP_COMMENTS.sub(_uncomment, text)
    if kind in NATIVE:
        text = text.replace("\\\n", "")
    if "//" in text or "/*" in text or 'R"' in text:
        text = COMMENTS.sub(_uncomment, text)
    if "\\" in text:
        text = ESCAPE.sub(lambda m: chr(int(m[1] or m[2], 16)), text)
    return JOIN.sub("", text)


INCLUDE = re.compile(r'^[ \t]*#\s*(?:include(?:_next)?|import)\b\s*(?:[<"]([^>"\n]+)[>"]|(\S+))', re.M)
IMPORT = re.compile(
    r'''(?:\b(?:from|import)\s*|\b(?:require(?:\.resolve)?|import(?:\.meta\.glob)?|new\s+(?:URL|Worker))\s*\(\s*)'''
    r'''["'`]([^"'`\n]+)["'`]'''
)
DYNAMIC = re.compile(r'''(?<![\w$.])(?:import|require)\s*\(\s*(?![\s"'`])''')
ASSET = re.compile(
    r'''(?:@(?:import|use|forward)\s*(?:url\(\s*)?|<(?:script|link)\b[^>]*?\b(?:src|href)\s*=\s*|url\(\s*)'''
    r'''["']?([^\s"'()<>;]+)''', re.I,
)
ABSOLUTE = re.compile(r"^(?:/|[a-zA-Z]:|(?:file|https?):)", re.I)
PRIVATE = re.compile(r"(?:^|/)(?:(?:core|modules)/[^/]+/(?:src|include)|web/src|apps/[^/]+/src)(?:/|$)", re.I)
LOCAL_COPY = re.compile(
    r"\b(?:class|interface|struct)\s+(?:rmlui_visual\s*::\s*)?"
    r"(?:Workbench|WorkbenchStore|UiConfig|UiWorkbenchConfig|UiViewBinding|SettingDefinition)\s*(?:final\s*)?\{"
    r"|\bWorkbench\s*::\s*(?:Impl|Workbench)\b|\brmlui_visual\s*::\s*(?:detail|internal)\s*::"
    r"|#\s*define\s+(?:private|protected)\s+public\b"
    rf"|{LAYOUT_KEY}\s*\]\s*=(?!=)"
    rf"|\{{\s*{LAYOUT_KEY}\s*,"
)
PATCH = re.compile(
    r"rmlui[_-]visual|(?:core|modules)/[^/]+/(?:src|include)/|web/src/|src/(?:workbench|app/chrome)/"
    r"|workbench(?:Store|Chrome|Appearance)?\.(?:cpp|hpp|tsx?|css)", re.I,
)
BROWSER_SOURCE = re.compile(
    r"(?:^|/)(?:web|browser|frontend|cpp|assets|patches|overrides|renderer)/|workbench|studioApp|uiConfigLoader", re.I,
)
WEB_PACKAGE = "@rmlui/visual"
WEB_BARREL = "web/src/visual/visual.ts"
WEB_BANNER = f"/*! {WEB_PACKAGE} "
WEB_PRIVATE = re.compile(
    r"(?:^|[/:])(?:@rmlui|rmlui[_-]visual(?:-web)?|web/(?:src|sdk\.mjs)"
    r"|(?:src|@|~)/(?:app/chrome|workbench|visual|modules/node_graph))(?:/|$)", re.I,
)
WEB_ALIAS = re.compile(
    r'''["'`]@rmlui(?:/[^"'`]*)?["'`]\s*:|[/\\"'`]web(?:[/\\]src\b|["'`]\s*,\s*["'`]src["'`])''', re.I,
)
WEB_BUILD_IMPORT = re.compile(
    r'''\bimport\s*\(\s*pathToFileURL\s*\(\s*join\s*\(\s*[\w$]+\s*,\s*["']web/sdk\.mjs["']\s*\)\s*\)\s*\)'''
)
WEB_BUILD_STATIC = re.compile(r'''\bimport\s*\{\s*buildWorkbench\s*,?\s*\}\s*from\s*["'][^"']*/web/sdk\.mjs["']''')
WEB_CALL_END = re.compile(r"\s*[,)]")
WEB_FORK = re.compile(
    r"\b(?:createWorkbenchStore|useShellLayoutState|bindWorkbenchShortcuts|useWorkbenchAppearance)\s*\("
    r"|\b(?:class|function|const|let|var)\s+buildWorkbench\b"
    r"|<(?:Workbench(?:ActivityBar|TitleBar|EditorArea|ViewContainer|QuickPick)|AppShell)\b"
)
GRAPH_DRAW = re.compile(r'''\.getContext\s*\(\s*["'`]2d["'`]''')
GRAPH_SCENE = re.compile(r"\b(?:minimap|drawMinimap|drawNode|drawEdge|canvasEdges|nodeGraph|graphScene)\b", re.I)

# These are renderer class names, not a ban on an application's own tabs,
# .dirty/.pinned states, or command-center and toolbar buttons in a header.
_TAB_SELECTOR = re.compile(
    r"""(?:\.|\[\s*class\s*[~*^$]?=\s*["']?)(?:"""
    r"workbench-(?:(?:(?:editor|panel|sidebar)-)?tabs?(?:-[\w-]+)?|editor-(?:caption|modified))"
    r"|editor-tabs?|document-tabs|separate-pins|rvis-theme-tabs|(?:view|panel|icon|active)-tab"
    r"|view-close|tab-(?:indicator|title|pin|modified)|(?:close|pin|dirty)-slot)(?![\w-])"
    r"|(?P<header>(?:\.workbench-view-header(?:\.(?:mounted|compact|panel|part-title))*|\.view-header-row)"
    r"(?:(?=\s*[:,{])|[\s>]+(?:button|\*|\.view-header-row|\.(?:selected|dirty|pinned))"
    r"(?:\.(?:selected|dirty|pinned|has-icon))*(?=[\s>:,{])))"
)
# Hosts place destinations, but cannot turn a visible pane or keyboard
# focus into another current destination. Leave badge and layout rules alone.
_NAVIGATION_CUE = re.compile(
    r"\.workbench-activity-(?:indicator|item)(?![\w-])"
    r"|\.activity(?:-views|-utilities)?(?![\w-])[^,;{}]*?\.(?:active-indicator|focus-ring)(?![\w-])"
    r"|\.active-indicator(?![\w-])"
)
_TOOL_CUE = re.compile(
    r"\.workbench-editor-tools(?![\w-])[^,;{}]*?(?:\.(?:selected|checked)\b|\[(?:data-tool-role|aria-pressed)\b)"
    r"|\.toolbar-(?:choice|toggle)(?![\w-])"
)
_COMMAND_CENTER = re.compile(r"\.command-center(?=[\s>.:])[^,;{}]*\Z")
_RULE_START = re.compile(r"""(?!["'`]\s*[),])[^;{}]*\{""")
# The same theme roles reach tabs via native theme.colors and CSS custom properties.
_TAB_ROLE = (r"(?:focusBorder|foreground|descriptionForeground|toolbar{sep}hoverBackground"
             r"|(?:tab|panelTitle|editorGroupHeader){sep}[\w.-]+)")
_TAB_TOKEN = (
    r"--(?:(?:size|line|space)-(?:editor-)?tab(?:-[\w-]+)?|tab-surface|(?:size|line)-header"
    rf"|font-body|(?:border|radius)-indicator|vscode-{_TAB_ROLE.format(sep='-')})"
)
_TAB_OVERRIDE = re.compile(
    rf'''(?<![\w-]){_TAB_TOKEN}\s*:|[{{,]\s*["'`]{_TAB_TOKEN}["'`]\s*:'''
    rf'''|\b[Ss]etProperty\s*\(\s*["'`]{_TAB_TOKEN}["'`]\s*,'''
)
_THEME_KEY = r'"\s*' + _TAB_ROLE.format(sep=r"\.") + r'\s*"'
_THEME_WRITE = re.compile(
    r"(?:(?<![\w.>])colors|\b\w*[Tt]heme\w*\s*(?:\.|->)\s*colors)\s*"
    rf"(?:\[\s*{_THEME_KEY}\s*\]\s*=(?!=)|\.\s*at\s*\(\s*{_THEME_KEY}\s*\)\s*=(?!=)"
    rf"|\.\s*(?:insert_or_assign|emplace|try_emplace)\s*\(\s*{_THEME_KEY}\s*,)"
)


def _app(path: str) -> bool:
    return path == "web/src/index.tsx" or (path.startswith("web/src/app/") and not path.startswith("web/src/app/chrome/"))


def _outside(path: str, name: str, boundary: str) -> bool:
    target = posixpath.normpath(posixpath.join(posixpath.dirname(path), name))
    if boundary:
        return not target.startswith(boundary + "/") or TEST.search(target) is not None
    return target == ".." or target.startswith("../") or TEST.search(target) is not None


def _bad_import(path: str, name: str) -> bool:
    name = unquote(re.split(r"[?#]", name, maxsplit=1)[0]).replace("\\", "/")
    if not path.startswith("web/src/"):
        return bool(ABSOLUTE.match(name) or _outside(path, name, "/".join(path.split("/")[:2])))
    if name.startswith(("/src/", "@/", "~/", "src/", "@app/", "app/")):
        target = posixpath.normpath("web/src/" + re.sub(r"^(?:/?src/|[@~]/|@)", "", name))
    elif name.startswith("."):
        target = posixpath.normpath(posixpath.join(posixpath.dirname(path), name))
    else:
        return bool(ABSOLUTE.match(name) or ".." in name.split("/") or re.search(r"(?:^|/)(?:apps|examples|web/src)/", name))
    if not target.startswith("web/src/") or TEST.search(target):
        return True
    if _app(path):
        return False
    if path.startswith("web/src/app/chrome/"):
        return target == "web/src/app" or _app(target)
    return target == "web/src/app" or target.startswith("web/src/app/") or _app(target)


def _definition(key: str) -> re.Pattern:
    # Match setting construction rather than edits, lookup, migration, or a list of IDs.
    return re.compile(
        rf"(?:\bSettingDefinition\s*(?:\w+\s*=?\s*)?[({{]|\b(?:emplace_back|register_?setting|define_?setting)\s*\()\s*{key}"
        rf"|\b(?:definitions|settings|defs)\s*\.\s*push_back\s*\(\s*\{{\s*{key}\s*,"
        rf"|\{{\s*(?:&[\w:]+\s*,\s*)?{key}\s*,\s*(?!{key})['\"`]"
        rf'''|(?:[.>]\s*id\s*=(?!=)|["']?\bid["']?\s*:)\s*{key}''', re.I,
    )


class _Settings:
    def __init__(self, rows: dict[str, dict]):
        self.ids = rows.keys()
        # The public C++ names follow the final component of each contract key, unless its row names a constant.
        names = [(row.get("constant") or re.sub(r"([A-Z])", r"_\1", key.rsplit(".", 1)[-1]).lower()) + "_setting"
                 for key, row in rows.items()]
        literal = r'''["'`](?:''' + "|".join(map(re.escape, rows)) + r''')["'`]'''
        symbol = (r"(?:\b\w+\s*::\s*)*(?:" + "|".join(map(re.escape, names)) +
                  r")\b|(?:appearance|framework)Settings\.\w+\.id\b")
        key = rf"(?:std::string(?:_view)?\s*[({{]\s*)?(?:{literal}|{symbol})\s*[}})]?"
        self.definition = _definition(key)
        self.alias = re.compile(rf"\b(\w+)\s*=(?!=)\s*{key}\s*;")
        self.declaration = re.compile(rf"\b\w+_setting\s*=(?!=)\s*{literal}|{literal}\s*:\s*\{{")

    def conflict(self, code: str) -> re.Match | None:
        if not any(word in code for word in ("_setting", "appearanceSettings", "frameworkSettings", *self.ids)):
            return None
        if found := self.declaration.search(code) or self.definition.search(code):
            return found
        aliases = self.alias.findall(code)
        if aliases:
            return _definition(r"\b(?:" + "|".join(map(re.escape, aliases)) + r")\b").search(code)
        return None


def _manifest_ids(data):
    if isinstance(data, list):
        for item in data:
            yield from _manifest_ids(item)
    elif isinstance(data, dict):
        for key, value in data.items():
            if key == "settings":
                if isinstance(value, dict):
                    yield from value
                elif isinstance(value, list):
                    for row in value:
                        if isinstance(row, dict) and isinstance(row.get("id"), str):
                            yield row["id"]
            yield from _manifest_ids(value)


def _unique_object(pairs: list[tuple[str, object]]) -> dict:
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate key {key!r}")
        result[key] = value
    return result


def _object(value, label: str, keys: set[str] | None = None) -> dict:
    if not isinstance(value, dict) or not value:
        raise ValueError(f"{label}: expected a nonempty object")
    if keys is not None and value.keys() != keys:
        raise ValueError(f"{label}: missing or unexpected keys: {', '.join(sorted(value.keys() ^ keys))}")
    return value


def _feature_file(path: Path) -> dict:
    if path.is_symlink() or not path.is_file() or path.parent.is_symlink():
        raise ValueError("missing or linked feature contract")
    data = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=_unique_object)
    _object(data, "feature contract", {"version", "features"})
    if type(data["version"]) is not int or data["version"] != 1:
        raise ValueError("expected version 1")
    return _object(data["features"], "features")


def _items(value, label: str) -> set[str]:
    if not isinstance(value, list) or not value or not all(isinstance(s, str) and s.strip() for s in value):
        raise ValueError(f"{label}: expected a nonempty list of strings")
    result = set(value)
    if len(result) != len(value):
        raise ValueError(f"{label}: duplicate entry")
    return result


def _public_sdk(path: str) -> bool:
    return bool(re.match(r"(?:core|modules)/[^/]+/include/rmlui_visual/", path) and
                not re.search(r"/(?:detail|internal|private)/", path))


_NON_PRODUCTION = re.compile(
    r"[:\\\x00-\x1f]|(?:^|/)(?:\.|(?:tests?|fixtures?|specs?|__tests__)[./_-])|[._-](?:tests?|spec|fixture)\.[^/]+$", re.I,
)
_IDENTIFIER = re.compile(r"[\w$]+")
# A host uses a word such as `message` or `t` for many things, so its definition is no sign of a copied implementation.
_COMMON_WORD = re.compile(r"[a-z]+")
# Generic data-structure names that non-UI host engines routinely define for
# their own domain models. Keep enforcing them inside the host's UI source
# tree, inside rmlui_visual itself, and in any file touching rmlui_visual or
# companion UI/rendering symbols.
_GENERIC_DOMAIN_SYMBOLS = frozenset({
    "GraphNode", "GraphEdge",
    "TableRow", "TableCell", "TableColumn",
})
_UI_CONTEXT_HINT = re.compile(
    r"\b(?:rmlui_visual|NodeGraphView|NodeGraphOptions|NodeGraphEvent|GraphScene|GraphPort|GraphGuide|NodeCardStyle"
    r"|TablePane|TableView|TableModel|TableSnapshot|TableQuery)\b|\bRml\s*::"
)
_WEB_DECL = re.compile(
    r"(?<![\w$])(export\s+(?!default\b))?(?:(?:default|async|abstract)\s+)*"
    r"(?:(?:const|let|var|function|class|interface|enum)\s+|type\s+(?=[\w$]+\s*[=<]))([\w$]+)"
)
_WEB_EXPORT = re.compile(r"\bexport\s+(?:type\s*)?\{([^{}]*)\}")
# Match the declaration before its module literal; skip examples in strings.
_WEB_BINDINGS = re.compile(
    QUOTED + r'''|(?<![\w$.])(import|export)\s*\{([^{}]*)\}\s*from\s*["']([^"'\n]+)["']'''
)
_CPP_TOKEN = re.compile(r"[\w$]+|::|->|&&|\S")
_DIRECTIVE = re.compile(r"^\s*#\s*(\w+)\s*(.*)")
_DISABLED = re.compile(r"\(*\s*(?:0|false)\s*\)*\s*")


def _has_body(tokens: list[str], start: int) -> bool:
    # Ignore defaults (including braced initializers) inside the parameter list.
    depth = 0
    for i in range(start, len(tokens)):
        token = tokens[i]
        if token == "(":
            depth += 1
        elif token == ")":
            depth -= 1
        elif not depth and token in {"{", ";", "="}:
            return token == "{"
    return False


def _native_symbols(code: str, names: dict[str, str], header: bool):
    tokens = [""]
    disabled = 0
    for line in code.splitlines():
        if directive := _DIRECTIVE.match(line):
            op, arg = directive.groups()
            if op.startswith("if"):
                if disabled or (op == "if" and _DISABLED.fullmatch(arg)):
                    disabled += 1
            elif op == "endif" and disabled:
                disabled -= 1
            elif op in {"else", "elif"} and disabled <= 1:
                disabled = int(op == "elif" and bool(_DISABLED.fullmatch(arg)))
            elif op == "define" and not disabled and not header:
                macro = re.match(r"\w+", arg)
                if macro and macro[0] in names:
                    yield macro[0], "definition"
        elif not disabled:
            tokens.extend(_CPP_TOKEN.findall(line))
    tokens.append("")

    # Only public members and namespace-scope declarations can anchor the SDK.
    access = [True]
    public_scope = False
    parens = 0
    for i, name in enumerate(tokens):
        if name == "(":
            parens += 1
        elif name == ")":
            parens -= 1
        if header:
            if name in {"namespace", "struct", "union", "class"}:
                public_scope = name != "class"
                j = i + 1
                while tokens[j].isidentifier() or tokens[j] == "::":
                    if tokens[j] in {"detail", "internal"}:
                        public_scope = False
                    j += 1
            elif name == "{":
                access.append(access[-1] and public_scope)
                public_scope = False
            elif name in {"}", ";"}:
                if name == "}" and len(access) > 1:
                    access.pop()
                public_scope = False
            elif name in {"private", "protected", "public"} and tokens[i + 1] == ":" and len(access) > 1:
                access[-1] = access[-2] and name == "public"
            if not access[-1]:
                continue
        if name not in names:
            continue
        after = tokens[i + 1]
        j = i - 1
        while j >= 2 and tokens[j] == "::" and tokens[j - 1].isidentifier():
            j -= 2
        before = tokens[j]
        if before in {"struct", "class", "union", "enum"}:
            if after in {"{", ":", "final"}:
                yield name, "definition"
            continue
        if before in {"using", "namespace"}:
            if before == "using" and after == "=":
                yield name, "definition"
            continue
        if before == "=" and j >= 3 and tokens[j - 2] in {"using", "namespace"}:
            continue
        if before == "(" and tokens[j - 1] in {"decltype", "sizeof", "noexcept"}:
            continue
        # A result type precedes a function declaration, unlike a qualified call,
        # a member access (including ->), or a return expression.
        while j and tokens[j] in {"*", "&"}:
            j -= 1
        # In `return scale * sdk::f()` the star multiplies, unlike `Scale* f()`.
        expression = after == "(" and before in {"*", "&"} and tokens[j - 1] in {
            "return", "co_return", "=", "(", ",", ".", "->", "+", "-", "/", "?",
        }
        before = "" if expression else tokens[j]
        typed = before == ">" or (before.isidentifier() and before not in {
            "return", "co_return", "co_await", "throw", "new", "delete", "const", "volatile", "typename", "else",
        })
        symbol = name + "()" if after == "(" else name
        if typed and after == "(":
            yield symbol, "definition" if not header and _has_body(tokens, i + 1) else "declaration"
        elif typed and parens and after in {"=", ",", ")", "["}:
            continue  # Parameter names are neither fields nor SDK uses.
        elif typed and after in {";", "=", "{", "["}:
            yield symbol, "definition"
        elif not header:
            yield symbol, "member" if after == "(" and before in {".", "->"} else "use"


def _web_symbols(code: str, owner: bool):
    # A named export must refer to a declaration in this file, not just a barrel.
    named = {}
    if owner:
        for block in _WEB_EXPORT.finditer(code):
            for item in block[1].split(","):
                parts = item.strip().removeprefix("type ").split()
                if parts:
                    named[parts[0]] = parts[-1]
    for match in _WEB_DECL.finditer(code):
        if not owner or match[1]:
            yield match[2], "definition"
        if match[2] in named:
            yield named[match[2]], "definition"


def _web_bindings(code: str):
    for match in _WEB_BINDINGS.finditer(code):
        if match[1]:
            for item in match[2].split(","):
                names = item.split()
                if len(names) == 1 or (len(names) == 3 and names[1] == "as"):
                    yield match[1], match[3], names[0], names[-1]


class _Features:
    def __init__(self, features: dict):
        self.names: dict[str, str] = {}
        self.pending: dict[str, set[str]] = {}
        self.requires: dict[str, set[str]] = {}
        self.public_web: dict[str, str] = {}
        self.published: set[str] = set()
        self.registration: dict[str, set[str]] = {}
        self.registered: set[str] = set()
        self.adapters: dict[str, set[str]] = {}
        self.uses: dict[str, set[str] | None] = {}
        for key, feature in features.items():
            if not re.fullmatch(r"[a-z][a-z0-9]*(?:_[a-z0-9]+)*", key) or PRODUCT.search(key):
                raise ValueError(f"invalid feature ID {key!r}")
            keys = {"framework", "host", "sdk", "web", "requires"}
            if isinstance(feature, dict):
                keys.update({"publicWeb", "registration"} & feature.keys())
            _object(feature, key, keys)
            for role in ("framework", "host"):
                text = feature[role]
                if not isinstance(text, str) or not text.strip() or PRODUCT.search(text):
                    raise ValueError(f"{key}.{role}: expected a nonempty product-neutral description")
            sdk = set()
            public = _items(feature["publicWeb"], f"{key}.publicWeb") if "publicWeb" in feature else set()
            for domain, label in (("sdk", "public SDK declaration"), ("web", "web export")):
                for path, entries in _object(feature[domain], f"{key}.{domain}").items():
                    if domain == "sdk":
                        valid = _public_sdk(path) and Path(path).suffix.lower() in NATIVE - UNITS
                        pattern = r"[a-zA-Z_]\w*(?:\(\))?"
                    else:
                        valid = (path.startswith("web/src/") and not _app(path) and
                                 path.endswith((".ts", ".tsx")) and not path.endswith(".d.ts"))
                        pattern = r"[a-zA-Z_$][\w$]*"
                    if not valid or _NON_PRODUCTION.search(path):
                        raise ValueError(f"{key}: invalid {label} path {path!r}")
                    symbols = _items(entries, f"{key}.{domain} {path}")
                    for symbol in symbols:
                        if not re.fullmatch(pattern, symbol, re.ASCII):
                            raise ValueError(f"{key}: invalid {label} {symbol!r} in {path}")
                        name = symbol.removesuffix("()")
                        if name in self.names:
                            raise ValueError(f"{key}: duplicate identifier {name} already owned by {self.names[name]}")
                        self.names[name] = key
                        if domain == "web" and symbol in public:
                            self.public_web[symbol] = path
                            public.remove(symbol)
                    self.pending.setdefault(path, set()).update(symbols)
                    if domain == "sdk":
                        sdk.update(symbols)
            if public:
                raise ValueError(f"{key}.publicWeb: not in web: {', '.join(sorted(public))}")
            required = _items(feature["requires"], f"{key}.requires")
            if not required <= sdk:
                raise ValueError(f"{key}.requires: not in sdk: {', '.join(sorted(required - sdk))}")
            self.requires[key] = required
            if "registration" in feature:
                if self.registration:
                    raise ValueError(f"{key}: duplicate workbench registration contract")
                registration = _object(feature["registration"], f"{key}.registration", {"loaders", "sdk", "web"})
                for group, values in registration.items():
                    names = _items(values, f"{key}.registration.{group}")
                    if group == "web":
                        valid = all(self.names.get(name) == key and name in self.public_web for name in names)
                    else:
                        valid = names <= sdk and (group != "loaders" or all(s.endswith("()") for s in names))
                    if not valid:
                        raise ValueError(f"{key}.registration.{group}: expected public APIs owned by {key}")
                    self.registration[group] = names

    def profile(self, adapters: dict) -> None:
        missing = self.requires.keys() - adapters.keys()
        unknown = adapters.keys() - self.requires.keys()
        if missing or unknown:
            raise ValueError("; ".join(f"{reason} feature {key}" for reason, keys in
                                       (("missing", missing), ("unknown", unknown)) for key in sorted(keys)))
        for key, entries in adapters.items():
            paths = _items(entries, f"{key} adapters")
            for path in paths:
                if Path(path).suffix.lower() not in NATIVE or path.startswith("tools/") or _NON_PRODUCTION.search(path):
                    raise ValueError(f"{key}: expected production C++ adapter {path!r}")
                self.uses[path] = None
            self.adapters[key] = paths

    def scan(self, path: str, kind: str, text: str, host: bool, consumer: bool, errors: list[str], *,
             native_adapter: bool = False, ui_source: bool = False) -> None:
        # Only exact paths encountered by the production walk count. Never resolve
        # or open paths supplied by either manifest.
        if not host and path == WEB_BARREL and self.public_web:
            code = _code(text, kind)
            for verb, module, symbol, alias in _web_bindings(code):
                if verb != "export":
                    continue
                target = posixpath.normpath(posixpath.join(posixpath.dirname(path), module))
                if symbol != alias or not module.startswith(".") or self.public_web.get(symbol) != target:
                    errors.append(f"{path}: unregistered public web export {alias} from {module}")
                else:
                    self.published.add(symbol)
            if re.search(r"\bexport\b(?!\s+(?:type|interface)\b)", _WEB_BINDINGS.sub(" ", code)):
                errors.append(f"{path}: use explicit named public web re-exports")
        owner = not host and path in self.pending
        if not (owner or consumer):
            return
        used = set() if host and path in self.uses else None
        if used is not None:
            self.uses[path] = used
        if kind in NATIVE:
            text = text.replace("\\\n", "")
        if not owner and not any(word[0] in self.names for word in _IDENTIFIER.finditer(text)):
            return
        # _code deliberately keeps quoted content for the existing policy rules.
        # Strip literals here, before it rewrites raw strings and decodes escapes.
        code = COMMENTS.sub(" ", text)
        symbols = _native_symbols(code, self.names, owner) if kind in NATIVE else _web_symbols(code, owner)
        ui_hint: bool | None = None
        for symbol, role in symbols:
            name = symbol.removesuffix("()")
            if owner:
                self.pending[path].discard(symbol)
            elif role == "definition" and name in self.names and not _COMMON_WORD.fullmatch(name):
                if host and not ui_source and name in _GENERIC_DOMAIN_SYMBOLS:
                    if ui_hint is None:
                        ui_hint = bool(_UI_CONTEXT_HINT.search(_code(text, kind)))
                    if not ui_hint:
                        continue
                label = ("host/" if host else "") + path
                errors.append(f"{label}: framework-owned {self.names[name]} symbol {name}")
            elif role in {"use", "member"}:
                if used is not None:
                    used.add(symbol)
                    if symbol != name:
                        used.add(name)
                if native_adapter and self.registration:
                    if (symbol in self.registration["loaders"] or
                            (symbol in self.registration["sdk"] and (symbol == name or role == "member"))):
                        self.registered.add(symbol)

    def check_registration(self, errors: list[str]) -> None:
        # Paired adapters use a loader and both registration methods natively.
        # Browser mounts delegate registration to the same public controller
        # that a headless adapter can instantiate directly.
        if not self.registration:
            errors.append("missing public workbench registration contract")
            return
        for symbol in self.registration["sdk"] - self.registered:
            errors.append(f"native workbench registration: missing SDK use of {symbol} in --host-source")
        for group, label in (("loaders", "native manifest loader"), ("web", "web workbench registration")):
            names = self.registration[group]
            if self.registered.isdisjoint(names):
                errors.append(f"{label}: expected a call to {' or '.join(sorted(names))}")

    def finish(self, errors: list[str]) -> None:
        for symbol in self.public_web.keys() - self.published:
            errors.append(f"{WEB_BARREL}: missing public web export {symbol} from {self.public_web[symbol]}")
        for path, missing in self.pending.items():
            label = "web export" if path.startswith("web/src/") else "public SDK declaration"
            for symbol in missing:
                key = self.names[symbol.removesuffix("()")]
                errors.append(f"{path}: {key}: missing {label} {symbol}")
        for key, paths in self.adapters.items():
            missing = self.requires[key].copy()
            for path in paths:
                used = self.uses[path]
                if used is None:
                    errors.append(f"host/{path}: {key}: missing or linked production adapter")
                elif used.isdisjoint(self.requires[key]):
                    errors.append(f"host/{path}: {key}: no required SDK usage")
                else:
                    missing.difference_update(used)
            for symbol in missing:
                errors.append(f"{key}: missing required SDK symbol {symbol} in {', '.join(sorted(paths))}")


# Generated from specs/messages.json. They hold no code, and also the text of the SDK's own applications.
MESSAGE_TABLES = {"core/model/src/messages.inc", "web/src/workbench/generated/locales.ts",
                  "web/src/app/generated/messages.ts"}
MESSAGE_TABLE_DIRS = ("web/src/workbench/generated/locales/", "web/src/app/generated/messages/")
HOST_EXCLUDED = {".git", ".venv", ".pytest_cache", ".mypy_cache", "build", "dist", "docs", "generated",
                 "third_party", "third-party", "thirdparty"}


def _files(root: Path, area: str, errors: list[str]):
    def fail(error):
        raise error

    base = root / area
    if not base.is_dir() or base.is_symlink() or (area == "web/src" and base.parent.is_symlink()):
        errors.append(f"{base}: missing or linked source directory")
        return
    for directory, dirs, files in os.walk(base, onerror=fail):
        here = Path(directory)
        if not area:
            dirs[:] = [d for d in dirs if d.lower() not in HOST_EXCLUDED and not d.startswith(("build-", "cmake-build-"))]
        for child in dirs[:]:
            if child in {"tests", "__tests__", "fixtures", "node_modules", "__pycache__"}:
                dirs.remove(child)
            elif (here / child).is_symlink():
                errors.append(f"{here / child}: linked UI source directory")
                dirs.remove(child)
        for file in files:
            path = here / file
            kind = ".cmake" if file == "CMakeLists.txt" else path.suffix.lower()
            if kind == ".in":
                kind = Path(path.stem).suffix.lower()
            if kind not in SOURCES:
                continue
            name = path.relative_to(root).as_posix()
            if TEST.search(name) or (area and (name in MESSAGE_TABLES or name.startswith(MESSAGE_TABLE_DIRS))):
                continue
            if path.is_symlink():
                errors.append(f"{path}: linked UI source")
                continue
            yield name, kind


def _host_path(value: str | Path, option: str) -> str:
    path = Path(value).as_posix()
    if path.startswith(("/", "tools/")) or _NON_PRODUCTION.search(path):
        raise ValueError(f"{option}: expected host-relative production path, got {value!r}")
    return path


def _verify_bundle(root: Path, host: Path, adapter: str, directory: str, inputs: set[str]) -> None:
    # A banner, even one with matching self-reported hashes, cannot authorize
    # skipping arbitrary JS/CSS. Rebuild via the trusted SDK, never a host script.
    header = None
    for ext in ("js", "css"):
        with (host / directory / f"workbench.{ext}").open(encoding="utf-8") as source:
            line = source.readline(16384)
        if header is not None and line != header:
            raise ValueError("mismatched SDK bundle headers")
        header = line
    if not header.startswith(WEB_BANNER) or not header.endswith(" */\n"):
        raise ValueError("missing SDK bundle header")
    data = json.loads(header[len(WEB_BANNER):-4], object_pairs_hook=_unique_object)
    _object(data, "SDK bundle", {"version", "name", "builder", "entry", "inputs", "js", "css"})
    expected = {posixpath.relpath(path, directory) for path in inputs | {adapter}}
    if (data["entry"] != posixpath.relpath(adapter, directory) or
            _object(data["inputs"], "SDK bundle inputs").keys() != expected or
            not isinstance(data["name"], str) or not re.fullmatch(r"[a-zA-Z_$][\w$]*", data["name"], re.ASCII)):
        raise ValueError("SDK bundle does not match the declared web adapter and inputs")
    builder = root / "web/sdk.mjs"
    if builder.is_symlink() or not builder.is_file():
        raise ValueError(f"{builder}: missing or linked SDK builder")
    command = """
        import {pathToFileURL} from "node:url";
        const [builder, entry, outDir, name] = process.argv.slice(1);
        const {buildWorkbench} = await import(pathToFileURL(builder));
        await buildWorkbench({entry, outDir, name, check: true});
    """
    result = subprocess.run(
        ["node", "--input-type=module", "--eval", command, "--", str(builder.resolve()),
         str((host / adapter).resolve()), str((host / directory).resolve()), data["name"]],
        cwd=root, capture_output=True, encoding="utf-8", errors="replace",
    )
    if result.returncode:
        raise ValueError(f"SDK bundle verification failed: {result.stderr.strip()}")


class _Contract:
    def __init__(self, settings: dict[str, dict], sources: list[tuple[str, str]], host_source: str | None,
                 web_adapter: str | None):
        self.host_source = host_source
        self.web_adapter = web_adapter
        self.web_builder = posixpath.join(posixpath.dirname(web_adapter), "build.mjs") if web_adapter else None
        self.web_inputs: set[str] = set()
        self.settings = _Settings(settings)
        self.features: _Features | None = None
        self.errors: list[str] = []
        self.public: set[str] = set()
        self.private: set[str] = set()
        self.uses_sdk = False
        self.fixtures: set[str] = set()
        self.dependencies: dict[str, list[str]] = {}
        for path, kind in sources:
            if kind not in NATIVE or not path.startswith(("core/", "modules/")):
                continue
            relative = path.split("/", 2)[-1]
            if _public_sdk(path):
                self.public.add(relative.removeprefix("include/"))
            elif relative.startswith(("src/", "include/rmlui_visual/")):
                self.private.add(relative.removeprefix("include/rmlui_visual/"))
                self.private.add(posixpath.basename(relative))

    def private_include(self, root: Path, path: str, name: str) -> bool:
        if PRIVATE.search(name) or "/rmlui_visual/" in name:
            return True
        if name.startswith("rmlui_visual/"):
            return name not in self.public
        # An unrelated library may own the same basename. Only an SDK-relative
        # path or an otherwise unresolved bare private include is suspicious.
        if posixpath.normpath(name) not in self.private:
            return False
        local = root / posixpath.dirname(path) / name
        return not local.is_file() and not (root / path.split("/")[0] / "include" / name).is_file()

    def host_web(self, path: str, kind: str, code: str, report) -> None:
        adapter = path == self.web_adapter
        builder = path == self.web_builder
        if match := WEB_ALIAS.search(code):
            report(match, "private web SDK alias; use @rmlui/visual")
        if kind in SCRIPT or kind in MARKUP:
            if match := WEB_FORK.search(code):
                report(match, "local renderer source; use the public workbench shell")
            if GRAPH_SCENE.search(code) and (match := GRAPH_DRAW.search(code)):
                report(match, "local renderer source; use the public node graph viewport")
            if builder:
                # A configurable SDK checkout is the only computed module path
                # allowed in a browser build adapter. Preserve report positions.
                code, computed = WEB_BUILD_IMPORT.subn(lambda m: " " * len(m[0]), code)
                if (not (computed or WEB_BUILD_STATIC.search(code)) or
                        not re.search(r"\bbuildWorkbench\s*\(", COMMENTS.sub(" ", code))):
                    self.errors.append(f"host/{path}: expected an import and call to the SDK buildWorkbench API")
            if match := DYNAMIC.search(code):
                report(match, "use a literal import path")
        if adapter or (kind in SCRIPT and WEB_PACKAGE in code):
            public = self.features.public_web if self.features else {}
            body = _WEB_BINDINGS.sub(" ", code) if adapter else ""
            used = False
            for verb, module, symbol, local in _web_bindings(code):
                if module != WEB_PACKAGE:
                    continue
                if symbol not in public:
                    self.errors.append(f"host/{path}: not a public {WEB_PACKAGE} export: {symbol}")
                elif adapter and (verb == "export" or re.search(rf"(?<![\w$]){re.escape(local)}(?![\w$])", body)):
                    used = True
                    if (self.host_source and verb == "import" and self.features and
                            re.search(rf"(?<![\w$.]){re.escape(local)}\s*\(\s*[^),\s]", body)):
                        self.features.registered.add(symbol)
            if adapter and not used:
                self.errors.append(f"host/{path}: expected a named public SDK import and usage from {WEB_PACKAGE}")
        for pattern in (IMPORT, ASSET):
            for match in pattern.finditer(code):
                name = match[1]
                if (pattern is IMPORT and "(" in match[0] and not match[0].startswith("new") and
                        ("${" in name or not WEB_CALL_END.match(code, match.end()))):
                    report(match, "use a literal import path")
                    continue
                if name == WEB_PACKAGE and not builder and pattern is IMPORT:
                    continue
                if builder:
                    if not (name.startswith("node:") or name.endswith("/web/sdk.mjs")):
                        report(match, "use the public web/sdk.mjs builder")
                elif adapter:
                    if (pattern is IMPORT and name.startswith(("./", "../")) and name.endswith(".json") and
                            not _outside(path, name, "")):
                        self.web_inputs.add(posixpath.normpath(posixpath.join(posixpath.dirname(path), name)))
                    else:
                        report(match, "web adapter imports must use @rmlui/visual or host JSON")
                else:
                    target = unquote(re.split(r"[?#]", name, maxsplit=1)[0]).replace("\\", "/")
                    if WEB_PRIVATE.search(target) or WEB_PRIVATE.search(posixpath.normpath(target)):
                        report(match, "private web SDK dependency; import @rmlui/visual")

    def scan(self, root: Path, path: str, kind: str, host: bool = False) -> None:
        shared = not host and path.startswith(("core/", "modules/", "web/src/"))
        generic = shared and not _app(path)
        label = ("host/" if host else "") + path
        native_tree = host and self.host_source is not None and path.startswith(self.host_source + "/")
        native_adapter = native_tree and kind in NATIVE
        # A declared native tree may itself be called apps/<app>/src. This
        # does not authorize vendored SDK subtrees or other apps' private code.
        source = path
        if native_adapter or (native_tree and kind == ".cmake"):
            source = re.sub(r"^apps/[^/]+/src/", "", path)
        if host and (PRIVATE.search(source) or "rmlui_visual/" in path or
                     (path != self.web_adapter and path != self.web_builder and
                      (kind in SCRIPT or kind in {".css", ".html"}) and BROWSER_SOURCE.search(path))):
            self.errors.append(f"{label}: local renderer source; use the pinned SDK and declarative UI config")
            if kind not in STYLE and kind not in SCRIPT and kind not in NATIVE:
                return
        if host:
            # Native plugins and shared headers can be included by the GUI.
            production = kind in NATIVE and not (kind in UNITS and path.startswith("tools/"))
            manifest = kind == ".json" and (path.endswith(".rvis.json") or path.startswith("cpp/") or
                                             re.search(r"(?:^|/)(?:ui-)?extensions/", path))
            web_config = kind in {".json", ".jsonc"} and re.fullmatch(
                r"(?:deno|package|tsconfig(?:\.[\w-]+)?|import[_-]?map)\.jsonc?", posixpath.basename(path), re.I,
            )
            if not (production or manifest or web_config or kind in WEB or kind in {".patch", ".diff", ".cmake"} or PATCH.search(path)):
                return
        text = (root / path).read_text(encoding="utf-8-sig")
        if host and (kind in SCRIPT or kind in STYLE) and text.startswith(WEB_BANNER):
            self.errors.append(f"{label}: undeclared SDK bundle output; verify the pair with --web-bundle")
            return
        if kind in {".patch", ".diff"}:
            targets = re.findall(r"^(?:diff --git |--- |\+\+\+ |Index: )(.+)$", text, re.M)
            if PATCH.search(path) or any(PATCH.search(target) for target in targets):
                self.errors.append(f"{label}: renderer patch; use public UI configuration")
            return
        if host and web_config:
            if match := WEB_ALIAS.search(_code(text, kind)):
                self.errors.append(f"{label}: private web SDK alias; use {WEB_PACKAGE}: {match[0]}")
            if not manifest:
                return
        if kind == ".json" and not shared:
            for key in _manifest_ids(json.loads(text)):
                if key in self.settings.ids:
                    self.errors.append(f"{label}: framework-owned setting {key}")
            return
        # DOM suites are colocated with their components, without a .test suffix.
        if shared and kind in SCRIPT and ("happy-dom" in text or "Deno.test" in text) and DOM_FIXTURE.search(text):
            self.fixtures.add(path)
            return
        ui_source = host and path.startswith((self.host_source or "cpp") + "/")
        if self.features and (kind in NATIVE or kind in SCRIPT):
            self.features.scan(path, kind, text, host, not generic, self.errors,
                               native_adapter=native_adapter and self.web_adapter is not None,
                               ui_source=ui_source)
        if path.endswith("/package-lock.json"):
            # Opaque SRI digests can spell host acronyms. Keep names and URLs in scope.
            text = re.sub(r'("integrity"\s*:\s*")sha(?:1|256|384|512)-[A-Za-z0-9+/]+={0,2}"', r'\1"', text)
        code = _code(text, kind)

        def report(match: re.Match, reason: str) -> None:
            line = code.count("\n", 0, match.start()) + 1
            self.errors.append(f"{label}:{line}: {reason}: {match[0].strip()[:100]}")

        if host and (kind in WEB or (kind in NATIVE and ("<script" in code or "@import" in code or "<link" in code))):
            self.host_web(path, kind, code, report)
        if host and (kind in WEB or kind in NATIVE):
            # Cover embedded styles (including C++ raw RCSS) without treating
            # class lookups or var() references as stylesheet overrides.
            for match in _TOOL_CUE.finditer(code):
                if kind == ".sass" or _RULE_START.match(code, match.end()):
                    report(match, "framework-owned tool state")
                    break
            for match in _NAVIGATION_CUE.finditer(code):
                if kind == ".sass" or _RULE_START.match(code, match.end()):
                    report(match, "framework-owned navigation cue")
                    break
            for match in _TAB_SELECTOR.finditer(code):
                if match["header"] and _COMMAND_CENTER.search(code, 0, match.start()):
                    continue
                if kind == ".sass" or _RULE_START.match(code, match.end()):
                    report(match, "framework-owned tab selector")
                    break
            if "--" in code and (found := _TAB_OVERRIDE.search(code)):
                report(found, "framework-owned tab token")
            if kind in NATIVE and "colors" in code and (found := _THEME_WRITE.search(code)):
                report(found, "framework-owned tab theme role")
        if shared:
            if found := PRODUCT.search(code):
                report(found, "product-specific UI")
            if PRODUCT.search(path):
                self.errors.append(f"{label}: product-specific source name")
        if generic:
            if found := DEMO.search(code):
                report(found, "demo application dependency")
            if found := POLICY.search(code):
                report(found, "host layout choice in shared UI")
        if (not shared or path.startswith("web/src/app/")) and (kind in NATIVE or kind in SCRIPT):
            if found := LOCAL_COPY.search(code):
                report(found, "use public SDK types and UI config serializers")
            if found := self.settings.conflict(code):
                report(found, "framework-owned setting")

        if kind in NATIVE:
            for match in INCLUDE.finditer(code):
                if not match[1]:
                    report(match, "use a literal header path")
                    continue
                name = match[1].replace("\\", "/")
                if host and name in self.public and (not self.host_source or native_adapter):
                    self.uses_sdk = True
                boundary = "" if host else "/".join(path.split("/")[:2])
                if (ABSOLUTE.match(name) or TEST.search(name) or
                        (".." in name.split("/") and _outside(path, name, boundary)) or
                        (shared and (PRIVATE.search(name) or re.search(r"(?:^|/)(?:apps|examples|web/src)/", name)))):
                    report(match, "include outside production layer")
                elif not shared and self.private_include(root, path, name):
                    report(match, "not a public SDK header")
        if shared and (kind in WEB or (kind in NATIVE and ("@import" in code or "<link" in code or "<script" in code))):
            imports = IMPORT if kind in SCRIPT else ASSET
            if kind in SCRIPT and (found := DYNAMIC.search(code)):
                report(found, "use a literal import path")
            for match in imports.finditer(code):
                name = match[1]
                # The web text engine reads the SDK's two packaged faces as
                # bytes. This is an asset reference, not a Notes code import.
                if match[0].startswith("new URL(") and posixpath.normpath(
                        posixpath.join(posixpath.dirname(path), name)) in {
                        "examples/notes/resources/IBMPlexSans-Regular.ttf",
                        "examples/notes/resources/IBMPlexSans-Semibold.ttf"}:
                    continue
                if match[0].lower().startswith("url(") and re.search(r"\.(?:ttf|woff2?|otf|png|jpe?g|webp)(?:[?#]|$)", name, re.I):
                    if not _outside(path, name, ""):
                        continue
                if _bad_import(path, name) or ("${" in name and "import" in match[0]):
                    report(match, "import outside production layer")
                elif name.startswith(".") and kind in SCRIPT:
                    target = posixpath.normpath(posixpath.join(posixpath.dirname(path), name))
                    self.dependencies.setdefault(target, []).append(label)
        if kind == ".cmake":
            if shared:
                found = re.search(r"(?:^|[/\s\"])(?:apps|examples|web/src)/|\.\./\.\./", code)
            else:
                found = re.search(r"(?:core|modules)/[^/]+/src\b|web/src\b|rmlui_visual/(?:detail|internal|private)\b",
                                  code.replace("\\", "/"), re.I)
            if found:
                report(found, "private build dependency")


def check(root: Path, host: Path | None = None, host_features: Path | None = None, *,
          host_source: str | Path | None = None, web_adapter: str | Path | None = None,
          web_bundle: str | Path | None = None) -> list[str]:
    if host is None:
        for option, value in (("--host-features", host_features), ("--host-source", host_source),
                              ("--web-adapter", web_adapter), ("--web-bundle", web_bundle)):
            if value is not None:
                return [f"{option} requires --host"]
    if web_bundle is not None and web_adapter is None:
        return ["--web-bundle requires --web-adapter"]
    try:
        if host_source is not None:
            host_source = _host_path(host_source, "--host-source")
        if web_adapter is not None:
            web_adapter = _host_path(web_adapter, "--web-adapter")
        if web_bundle is not None:
            web_bundle = _host_path(web_bundle, "--web-bundle")
    except ValueError as error:
        return [str(error)]
    settings: dict[str, dict] = {}
    for name in ("appearance", "settings"):
        spec = root / f"specs/{name}.json"
        if spec.is_symlink() or not spec.is_file():
            return [f"{spec}: missing or linked settings contract"]
        data = json.loads(spec.read_text(encoding="utf-8"))
        rows = data.get("settings") if isinstance(data, dict) else None
        if not isinstance(rows, dict) or not rows or not all(key and isinstance(row, dict) for key, row in rows.items()):
            return [f"{spec}: expected nonempty settings keyed by canonical ID"]
        settings.update(rows)
    errors: list[str] = []
    sources = []
    for area in ("core", "modules", "web/src", "apps", "examples"):
        files = list(_files(root, area, errors))
        if area != "web/src" and not any(kind in UNITS for _, kind in files):
            errors.append(f"{area}: missing production sources")
        sources.extend(files)
    contract = _Contract(settings, sources, host_source, web_adapter)
    spec = root / "specs/feature_ownership.json"
    try:
        contract.features = _Features(_feature_file(spec))
        if host_features is not None:
            spec = host_features
            contract.features.profile(_feature_file(spec))
    except (OSError, ValueError) as error:
        errors.append(f"{spec}: {error}")
    if not contract.public:
        errors.append("missing public rmlui_visual SDK headers")
    for path, kind in sources:
        contract.scan(root, path, kind)
    if not any(path.startswith("web/src/") and kind in SCRIPT and path not in contract.fixtures
               and "/generated/" not in path and not path.endswith(".d.ts") for path, kind in sources):
        errors.append("web/src: missing production sources")
    fixture_runners = {
        "web/src/visual/applicationChecks.ts",
        "web/src/workbench/layout/layoutBehavior.tsx",
    }
    for fixture in contract.fixtures:
        for source in contract.dependencies.get(fixture, ()):
            if source in contract.fixtures or source in fixture_runners:
                continue
            errors.append(f"{source}: production import of DOM test fixture {fixture}")
    if host is not None:
        native = host_source or "cpp"
        web_files = {}
        outputs = {f"{web_bundle}/workbench.{ext}" for ext in ("js", "css")} if web_bundle else set()
        has_native = False
        for path, kind in _files(host, "", errors):
            has_native |= path.startswith(native + "/") and kind in UNITS and not path.startswith("tools/")
            if web_adapter and (path == web_adapter or path in outputs or kind == ".json"):
                web_files[path] = kind
            if path not in outputs:
                contract.scan(host, path, kind, host=True)
        if web_adapter and (web_files.get(web_adapter) not in SCRIPT or web_adapter == contract.web_builder):
            errors.append(f"host/{web_adapter}: missing or invalid production web adapter")
        if not has_native:
            errors.append(f"{host / native}: missing production host sources")
        elif not contract.uses_sdk:
            errors.append(f"{host / native}: no public rmlui_visual SDK includes")
        for path in contract.web_inputs:
            if web_files.get(path) != ".json":
                errors.append(f"host/{path}: missing or linked production web input")
            else:
                data = json.loads((host / path).read_text(encoding="utf-8-sig"), object_pairs_hook=_unique_object)
                for key in _manifest_ids(data):
                    if key in settings:
                        errors.append(f"host/{path}: framework-owned setting {key}")
        if host_source and web_adapter and contract.features:
            contract.features.check_registration(errors)
        if web_bundle and web_adapter:
            if not outputs <= web_files.keys() or web_adapter in outputs:
                errors.append(f"host/{web_bundle}: missing or invalid SDK bundle pair")
            elif not errors and not contract.errors:
                try:
                    _verify_bundle(root, host, web_adapter, web_bundle, contract.web_inputs)
                except (OSError, ValueError) as error:
                    errors.append(f"host/{web_bundle}: {error}")
    if contract.features:
        contract.features.finish(errors)
    return sorted(errors + contract.errors)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, help="also check this host checkout against the framework SDK")
    parser.add_argument("--host-features", type=Path, help="require this host adapter profile to cover all features")
    parser.add_argument("--host-source", help="host-relative production native directory (default: cpp)")
    parser.add_argument("--web-adapter", help="host-relative @rmlui/visual entry and adjacent SDK build.mjs; "
                        "with --host-source require SDK workbench registration on both platforms")
    parser.add_argument("--web-bundle", help="host-relative directory with the SDK workbench.js/.css pair; verify with Node")
    args = parser.parse_args(argv)
    try:
        errors = check(ROOT, args.host, args.host_features, host_source=args.host_source,
                       web_adapter=args.web_adapter, web_bundle=args.web_bundle)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Cannot check UI ownership: {error}\n")
    if errors:
        print("\n".join(errors), file=sys.stderr)
        if args.host is not None:
            print(
                "Host applications must build UI through rmlui_visual's public framework APIs; "
                "see docs/USING_THE_UI_FRAMEWORK.md and specs/feature_ownership.json.",
                file=sys.stderr,
            )
        return 1
    print("UI ownership contract passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
