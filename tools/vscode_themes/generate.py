# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Generate rmlui_visual's VS Code color registry and built-in color themes.

Usage: uv run tools/vscode_themes/generate.py <vscode-checkout> <output-directory> [--web-output <dir>] [--check]
   or: uv run tools/vscode_themes/generate.py --from-cpp <cpp-dir> --web-output <dir> [--check]
   or: uv run tools/vscode_themes/generate.py --from-cpp <cpp-dir> --fetch-themes [--web-output <dir>] [--check]

A checkout at tag 1.148.0 needs src/vs and the extensions in builtins.json. --from-cpp alone regenerates web
data offline. Add --fetch-themes to update the C++ themes from the pinned Microsoft sources without checking
out src/vs or changing the C++ registry. All upstream files are read as data; none of their code is executed.
"""

from __future__ import annotations

import argparse
import bisect
import json
import math
import posixpath
import re
import sys
from collections.abc import Callable
from dataclasses import dataclass
from functools import cache
from pathlib import Path
from urllib.request import urlopen

TAG = "1.148.0"
COMMIT = "661626d0e72f97806550790a98fb87116c9db825"
IDS = Path(__file__).with_name("color_ids.txt")
REGISTRY_FILE = "vscode_color_registry.cpp"
THEMES_FILE = "vscode_builtin_themes.cpp"
COLOR_UTILS = "src/vs/platform/theme/common/colorUtils.ts"
COLOR_CLASS = "src/vs/base/common/color.ts"
BUILTINS = Path(__file__).with_name("builtins.json")
LICENSE = Path(__file__).resolve().parents[2] / "third_party/vscode/LICENSE.txt"
UI_THEME_TYPES = {"vs": "Light", "vs-dark": "Dark", "hc-black": "HighContrastDark", "hc-light": "HighContrastLight"}
# colorThemeData.ts drops a theme color whose value is this string.
DEFAULT_COLOR_CONFIG_VALUE = "default"
WIDTH = 120
NONE = ("none",)


class GenerateError(Exception):
    """An input, ID or construct the generator cannot translate."""


class Missing(GenerateError):
    """A name that a module neither declares nor imports, or does not export."""


class ParseError(Exception):
    """An expression outside the subset of TypeScript the generator reads."""


# ---- VS Code's color arithmetic, from src/vs/base/common/color.ts


def js_round(value: float) -> float:
    """Math.round: the nearest integer, with halves rounded up."""
    floor = math.floor(value)
    return floor + 1 if value - floor >= 0.5 else floor


def round_float(value: float, decimals: int) -> float:
    scale = 10.0 ** decimals
    return js_round(value * scale) / scale


def make_rgba(r: float, g: float, b: float, a: float = 1.0) -> tuple:
    """new RGBA(r, g, b, a): channels clamp and truncate, alpha clamps and rounds to three decimals."""
    def channel(value: float) -> int:
        return int(min(255.0, max(0.0, value)))
    return ("literal", channel(r), channel(g), channel(b), round_float(max(min(1.0, a), 0.0), 3))


def parse_hex(text: str) -> tuple | None:
    """Color.Format.CSS.parseHex: a digit that is not hexadecimal reads as 0, and a bad length is None."""
    if not text.isascii():
        raise GenerateError(f"Color {text!r} is not ASCII")
    def digit(index: int) -> int:
        return int(text[index], 16) if text[index] in "0123456789abcdefABCDEF" else 0
    if not text.startswith("#"):
        return None
    if len(text) == 7:
        return make_rgba(16 * digit(1) + digit(2), 16 * digit(3) + digit(4), 16 * digit(5) + digit(6))
    if len(text) == 9:
        return make_rgba(16 * digit(1) + digit(2), 16 * digit(3) + digit(4), 16 * digit(5) + digit(6),
                         (16 * digit(7) + digit(8)) / 255)
    if len(text) == 4:
        return make_rgba(17 * digit(1), 17 * digit(2), 17 * digit(3))
    if len(text) == 5:
        return make_rgba(17 * digit(1), 17 * digit(2), 17 * digit(3), 17 * digit(4) / 255)
    return None


# ---- TypeScript tokens


@dataclass(frozen=True)
class Token:
    kind: str  # name, number, string, template, regex, punct or end
    value: object
    pos: int
    substituted: bool = False


PUNCTUATORS = sorted("... === !== **= <<= >>= >>> &&= ||= ??= => == != <= >= && || ?? ++ -- += -= *= /= %= &= |= ^= "
                     "<< >> **".split(), key=len, reverse=True)
REGEX_KEYWORDS = {"return", "typeof", "instanceof", "in", "of", "new", "delete", "void", "throw", "case", "do", "else",
                  "yield", "await"}
NAME = re.compile(r"[A-Za-z_$][\w$]*")
NUMBER = re.compile(r"0[xX][\da-fA-F_]+n?|0[bB][01_]+n?|0[oO][0-7_]+n?|"
                    r"(?:\d[\d_]*(?:\.[\d_]*)?|\.\d[\d_]*)(?:[eE][+-]?\d[\d_]*)?n?")
SPACE = " \t\r\n\f\v\N{ZERO WIDTH NO-BREAK SPACE}\N{NO-BREAK SPACE}\N{LINE SEPARATOR}\N{PARAGRAPH SEPARATOR}"
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "b": "\b", "f": "\f", "v": "\v", "0": "\0"}


class Lexer:
    def __init__(self, text: str, where: str):
        self.text = text
        self.where = where
        self.starts = [0] + [match.end() for match in re.finditer("\n", text)]

    def line(self, pos: int) -> int:
        return bisect.bisect_right(self.starts, pos)

    def error(self, pos: int, message: str) -> GenerateError:
        return GenerateError(f"{self.where}:{self.line(pos)}: {message}")

    def tokens(self) -> list[Token]:
        result, pos = [], 0
        while True:
            token, pos = self.scan(pos, result[-1] if result else None)
            result.append(token)
            if token.kind == "end":
                return result + [token] * 3

    def skip_space(self, pos: int) -> int:
        text = self.text
        while pos < len(text):
            if text[pos] in SPACE:
                pos += 1
            elif text.startswith("//", pos):
                end = text.find("\n", pos)
                pos = len(text) if end < 0 else end
            elif text.startswith("/*", pos):
                end = text.find("*/", pos + 2)
                if end < 0:
                    raise self.error(pos, "unterminated comment")
                pos = end + 2
            else:
                break
        return pos

    def scan(self, pos: int, previous: Token | None) -> tuple[Token, int]:
        text = self.text
        pos = self.skip_space(pos)
        if pos >= len(text):
            return Token("end", None, pos), pos
        char = text[pos]
        if char in "'\"":
            value, end = self.string(pos)
            return Token("string", value, pos), end
        if char == "`":
            value, end, substituted = self.template(pos)
            return Token("template", value, pos, substituted), end
        match = NAME.match(text, pos)
        if match:
            return Token("name", match.group(), pos), match.end()
        match = NUMBER.match(text, pos)
        if match:
            return Token("number", self.number(match.group()), pos), match.end()
        if char == "/" and self.starts_regex(previous):
            end = self.regex(pos)
            return Token("regex", text[pos:end], pos), end
        if text.startswith("?.", pos) and not text[pos + 2:pos + 3].isdigit():
            return Token("punct", "?.", pos), pos + 2
        for punctuator in PUNCTUATORS:
            if text.startswith(punctuator, pos):
                return Token("punct", punctuator, pos), pos + len(punctuator)
        return Token("punct", char, pos), pos + 1

    @staticmethod
    def starts_regex(previous: Token | None) -> bool:
        if previous is None:
            return True
        if previous.kind == "name":
            return previous.value in REGEX_KEYWORDS
        if previous.kind == "punct":
            return previous.value not in (")", "]", "}")
        return False

    @staticmethod
    def number(text: str) -> float | None:
        raw = text.replace("_", "")
        if raw.endswith("n"):
            return None
        for prefix, base in (("0x", 16), ("0b", 2), ("0o", 8)):
            if raw[:2].lower() == prefix:
                return float(int(raw[2:], base))
        return float(raw)

    def escape(self, pos: int) -> tuple[str, int]:
        text = self.text
        char = text[pos + 1:pos + 2]
        try:
            if char in ESCAPES:
                return ESCAPES[char], pos + 2
            if char == "x":
                return chr(int(text[pos + 2:pos + 4], 16)), pos + 4
            if char == "u" and text[pos + 2:pos + 3] == "{":
                end = text.index("}", pos)
                return chr(int(text[pos + 3:end], 16)), end + 1
            if char == "u":
                return chr(int(text[pos + 2:pos + 6], 16)), pos + 6
        except ValueError:
            raise self.error(pos, "bad escape sequence") from None
        if char == "\r":
            return "", pos + (3 if text[pos + 2:pos + 3] == "\n" else 2)
        if char == "":
            raise self.error(pos, "unterminated escape sequence")
        return ("" if char == "\n" else char), pos + 2

    def string(self, pos: int) -> tuple[str, int]:
        text, quote = self.text, self.text[pos]
        out, index = [], pos + 1
        while index < len(text) and text[index] != "\n":
            char = text[index]
            if char == quote:
                return "".join(out), index + 1
            if char == "\\":
                value, index = self.escape(index)
                out.append(value)
            else:
                out.append(char)
                index += 1
        raise self.error(pos, "unterminated string")

    def template(self, pos: int) -> tuple[str, int, bool]:
        text = self.text
        out, index, substituted = [], pos + 1, False
        while index < len(text):
            char = text[index]
            if char == "`":
                return "".join(out), index + 1, substituted
            if char == "\\":
                value, index = self.escape(index)
                out.append(value)
            elif text.startswith("${", index):
                substituted = True
                index = self.substitution(index + 2)
            else:
                out.append(char)
                index += 1
        raise self.error(pos, "unterminated template literal")

    def substitution(self, pos: int) -> int:
        depth, previous = 0, Token("punct", "${", pos)
        while True:
            token, pos = self.scan(pos, previous)
            if token.kind == "end":
                raise self.error(pos, "unterminated template substitution")
            if token.kind == "punct" and token.value == "{":
                depth += 1
            elif token.kind == "punct" and token.value == "}":
                if depth == 0:
                    return pos
                depth -= 1
            previous = token

    def regex(self, pos: int) -> int:
        text, index, in_class = self.text, pos + 1, False
        while index < len(text) and text[index] != "\n":
            char = text[index]
            if char == "\\":
                index += 2
                continue
            if in_class:
                in_class = char != "]"
            elif char == "[":
                in_class = True
            elif char == "/":
                index += 1
                while index < len(text) and (text[index].isalnum() or text[index] in "_$"):
                    index += 1
                return index
            index += 1
        raise self.error(pos, "unterminated regular expression")


# ---- Modules: declarations, imports and exports


class Module:
    def __init__(self, root: Path, rel: str):
        self.rel = rel
        self.lexer = Lexer((root / rel).read_text(encoding="utf-8"), rel)
        self.tokens = self.lexer.tokens()
        self.consts: dict[str, list[int]] = {}  # name -> token index of each initializer
        self.declared: dict[str, str] = {}  # name -> function, class or enum
        self.imports: dict[str, tuple[str, str]] = {}  # local name -> (specifier, imported name or *)
        self.export_all: list[str] = []
        self.export_from: dict[str, tuple[str, str]] = {}  # exported name -> (specifier, name there or *)
        self.export_local: dict[str, str] = {}  # exported name -> local name
        self.calls: list[int] = []  # token index of each registerColor call
        self.scan()

    def where(self, index: int) -> str:
        return f"{self.rel}:{self.lexer.line(self.tokens[index].pos)}"

    def punct(self, index: int, value: str) -> bool:
        token = self.tokens[index]
        return token.kind == "punct" and token.value == value

    def word(self, index: int, value: str | None = None) -> bool:
        token = self.tokens[index]
        return token.kind == "name" and (value is None or token.value == value)

    def scan(self) -> None:
        tokens, index = self.tokens, 0
        while tokens[index].kind != "end":
            token = tokens[index]
            after_dot = index > 0 and tokens[index - 1].kind == "punct" and tokens[index - 1].value in (".", "?.")
            if token.kind == "name" and not after_dot:
                value = token.value
                if value == "import" and not (self.punct(index + 1, "(") or self.punct(index + 1, ".")):
                    index = self.scan_import(index + 1)
                    continue
                if value == "export":
                    end = self.scan_export(index + 1)
                    if end is not None:
                        index = end
                        continue
                elif value == "const" and self.word(index + 1):
                    if self.word(index + 1, "enum") and self.word(index + 2):
                        self.declared.setdefault(tokens[index + 2].value, "enum")
                    else:
                        self.scan_const(index + 1)
                elif value in ("function", "class", "enum") and self.word(index + 1):
                    self.declared.setdefault(tokens[index + 1].value, value)
                elif value == "registerColor" and self.punct(index + 1, "(") and not (
                        index > 0 and tokens[index - 1].kind == "name"
                        and tokens[index - 1].value in ("function", "public", "private", "protected")):
                    self.calls.append(index)
            index += 1

    def scan_const(self, index: int) -> None:
        name, after = self.tokens[index].value, index + 1
        if self.punct(after, ":"):
            after = self.skip_type(after + 1)
        if after is not None and self.punct(after, "="):
            self.consts.setdefault(name, []).append(after + 1)

    def skip_type(self, index: int) -> int | None:
        depth = 0
        while True:
            token = self.tokens[index]
            if token.kind == "end":
                return None
            if token.kind == "punct":
                if token.value in ("(", "[", "{", "<"):
                    depth += 1
                elif token.value in (")", "]", "}", ">", ">>", ">>>"):
                    depth -= len(token.value) if token.value.startswith(">") else 1
                    if depth < 0:
                        return None
                elif depth == 0 and token.value in ("=", ";", ","):
                    return index if token.value == "=" else None
            index += 1

    def specifiers(self, index: int) -> tuple[list[tuple[str, str]], int] | None:
        """Reads `{ a, b as c, type d }` from its opening brace into (name, alias) pairs."""
        tokens, pairs = self.tokens, []
        index += 1
        while not self.punct(index, "}"):
            if self.word(index, "type") and (self.word(index + 1) or tokens[index + 1].kind == "string") \
                    and not self.word(index + 1, "as"):
                index += 1
            if not (self.word(index) or tokens[index].kind == "string"):
                return None
            name = alias = tokens[index].value
            index += 1
            if self.word(index, "as") and (self.word(index + 1) or tokens[index + 1].kind == "string"):
                alias = tokens[index + 1].value
                index += 2
            pairs.append((name, alias))
            if self.punct(index, ","):
                index += 1
            elif not self.punct(index, "}"):
                return None
        return pairs, index + 1

    def source(self, index: int) -> str | None:
        if self.word(index, "from") and self.tokens[index + 1].kind == "string":
            return self.tokens[index + 1].value
        return None

    def scan_import(self, index: int) -> int:
        tokens = self.tokens
        if tokens[index].kind == "string":
            return index + 1
        if self.word(index, "type") and (self.punct(index + 1, "{") or self.punct(index + 1, "*")
                                         or (self.word(index + 1) and not self.word(index + 1, "from"))):
            index += 1
        names = []
        if self.word(index) and not self.word(index, "from"):
            names.append((tokens[index].value, "default"))
            index += 1
            if self.punct(index, ","):
                index += 1
        if self.punct(index, "*") and self.word(index + 1, "as") and self.word(index + 2):
            names.append((tokens[index + 2].value, "*"))
            index += 3
        elif self.punct(index, "{"):
            read = self.specifiers(index)
            if read is None:
                return index + 1
            pairs, index = read
            names += [(alias, name) for name, alias in pairs]
        specifier = self.source(index)
        if specifier is None:
            return index
        for local, imported in names:
            self.imports[local] = (specifier, imported)
        return index + 2

    def scan_export(self, index: int) -> int | None:
        if self.word(index, "type") and (self.punct(index + 1, "{") or self.punct(index + 1, "*")):
            index += 1
        if self.punct(index, "*"):
            index += 1
            alias = None
            if self.word(index, "as") and self.word(index + 1):
                alias = self.tokens[index + 1].value
                index += 2
            specifier = self.source(index)
            if specifier is None:
                return index
            if alias:
                self.export_from[alias] = (specifier, "*")
            else:
                self.export_all.append(specifier)
            return index + 2
        if self.punct(index, "{"):
            read = self.specifiers(index)
            if read is None:
                return index + 1
            pairs, index = read
            specifier = self.source(index)
            for name, alias in pairs:
                if specifier is None:
                    self.export_local[alias] = name
                else:
                    self.export_from[alias] = (specifier, name)
            return index if specifier is None else index + 2
        return None


@dataclass(frozen=True)
class Binding:
    module: Module
    kind: str  # const, function, class, enum or namespace
    name: str
    start: int = -1  # token index of a const's initializer


class Program:
    """The modules of the checkout, loaded on demand, and the bindings between them."""

    def __init__(self, root: Path):
        self.root = root
        self.modules: dict[str, Module] = {}

    def module(self, rel: str) -> Module:
        if rel not in self.modules:
            self.modules[rel] = Module(self.root, rel)
        return self.modules[rel]

    def resolve(self, module: Module, specifier: str) -> Module:
        if specifier.startswith("."):
            base = posixpath.normpath(posixpath.join(posixpath.dirname(module.rel), specifier))
        elif specifier.startswith("vs/"):
            base = "src/" + specifier
        else:
            raise GenerateError(f"{module.rel}: cannot follow the import of {specifier}")
        stem = base[:-3] if base.endswith(".js") else base
        for candidate in (stem + ".ts", stem + "/index.ts"):
            if (self.root / candidate).is_file():
                return self.module(candidate)
        raise GenerateError(f"{module.rel}: cannot find the module {specifier}")

    def lookup(self, module: Module, name: str, trail: frozenset = frozenset()) -> Binding:
        key = (module.rel, name)
        if key in trail:
            raise GenerateError(f"{module.rel}: {name} refers to itself")
        trail |= {key}
        starts, kind = module.consts.get(name, []), module.declared.get(name)
        if len(starts) + (kind is not None) > 1:
            raise GenerateError(f"{module.rel}: {name} is declared more than once")
        if starts:
            return Binding(module, "const", name, starts[0])
        if kind:
            return Binding(module, kind, name)
        if name in module.imports:
            specifier, imported = module.imports[name]
            target = self.resolve(module, specifier)
            return Binding(target, "namespace", name) if imported == "*" else self.export(target, imported, trail)
        raise Missing(f"{module.rel}: {name} is neither declared nor imported")

    def export(self, module: Module, name: str, trail: frozenset = frozenset()) -> Binding:
        key = (module.rel, "export " + name)
        if key in trail:
            raise GenerateError(f"{module.rel}: the export of {name} refers to itself")
        trail |= {key}
        if name in module.export_local:
            return self.lookup(module, module.export_local[name], trail)
        if name in module.consts or name in module.declared:
            return self.lookup(module, name, trail)
        if name in module.export_from:
            specifier, original = module.export_from[name]
            target = self.resolve(module, specifier)
            return Binding(target, "namespace", name) if original == "*" else self.export(target, original, trail)
        found = []
        for specifier in module.export_all:
            try:
                found.append(self.export(self.resolve(module, specifier), name, trail))
            except Missing:
                pass
        if len(found) > 1:
            raise GenerateError(f"{module.rel}: {name} is exported by more than one module")
        if not found:
            raise Missing(f"{module.rel} does not export {name}")
        return found[0]


# ---- Expressions: the subset of TypeScript that color defaults use

TERMINATORS = {",", ")", "]", "}", ";"}
KEYWORDS = {"function", "class", "this", "typeof", "void", "delete", "await", "yield", "super", "import", "async"}


class Parser:
    def __init__(self, module: Module):
        self.module = module
        self.tokens = module.tokens

    def expect(self, index: int, value: str) -> int:
        if not self.module.punct(index, value):
            raise ParseError(f"expected '{value}' at {self.module.where(index)}")
        return index + 1

    def expression(self, index: int) -> tuple[tuple, int]:
        node, index = self.unary(index)
        token = self.tokens[index]
        if token.kind != "end" and not (token.kind == "punct" and token.value in TERMINATORS):
            raise ParseError(f"unsupported '{token.value}' at {self.module.where(index)}")
        return node, index

    def unary(self, index: int) -> tuple[tuple, int]:
        if self.module.punct(index, "-") or self.module.punct(index, "+"):
            node, after = self.unary(index + 1)
            if node[0] != "num":
                raise ParseError(f"unsupported unary operator at {self.module.where(index)}")
            return ("num", -node[1] if self.module.punct(index, "-") else node[1]), after
        return self.postfix(index)

    def postfix(self, index: int) -> tuple[tuple, int]:
        node, index = self.primary(index)
        while True:
            if self.module.punct(index, "."):
                if not self.module.word(index + 1):
                    raise ParseError(f"expected a property name at {self.module.where(index)}")
                node, index = ("member", node, self.tokens[index + 1].value), index + 2
            elif self.module.punct(index, "("):
                arguments, index = self.arguments(index)
                node = ("call", node, arguments)
            else:
                return node, index

    def arguments(self, index: int) -> tuple[tuple, int]:
        """Reads a parenthesized argument list. An argument it cannot read becomes an unsupported node."""
        index = self.expect(index, "(")
        arguments = []
        while not self.module.punct(index, ")"):
            start = index
            try:
                node, index = self.expression(index)
            except ParseError as error:
                node, index = ("unsupported", str(error)), self.skip(start)
            arguments.append(node)
            if self.module.punct(index, ","):
                index += 1
            elif not self.module.punct(index, ")"):
                raise ParseError(f"expected ',' or ')' at {self.module.where(index)}")
        return tuple(arguments), index + 1

    def skip(self, index: int) -> int:
        depth = 0
        while True:
            token = self.tokens[index]
            if token.kind == "end":
                raise ParseError(f"unexpected end of {self.module.rel}")
            if token.kind == "punct":
                if token.value in ("(", "[", "{"):
                    depth += 1
                elif token.value in (")", "]", "}"):
                    if depth == 0:
                        return index
                    depth -= 1
                elif token.value == "," and depth == 0:
                    return index
            index += 1

    def primary(self, index: int) -> tuple[tuple, int]:
        token = self.tokens[index]
        if token.kind == "string":
            return ("str", token.value), index + 1
        if token.kind == "template" and not token.substituted:
            return ("str", token.value), index + 1
        if token.kind == "number" and token.value is not None:
            return ("num", token.value), index + 1
        if token.kind == "name":
            if token.value in ("null", "undefined"):
                return (token.value,), index + 1
            if token.value == "new":
                callee, after = self.primary(index + 1)
                while self.module.punct(after, ".") and self.module.word(after + 1):
                    callee, after = ("member", callee, self.tokens[after + 1].value), after + 2
                if not self.module.punct(after, "("):
                    raise ParseError(f"'new' without arguments at {self.module.where(index)}")
                arguments, after = self.arguments(after)
                return ("new", callee, arguments), after
            if token.value in KEYWORDS:
                raise ParseError(f"unsupported '{token.value}' at {self.module.where(index)}")
            return ("name", token.value), index + 1
        if token.kind == "punct" and token.value == "(":
            node, after = self.expression(index + 1)
            return node, self.expect(after, ")")
        if token.kind == "punct" and token.value == "{":
            return self.object(index)
        if token.kind == "punct" and token.value == "[":
            return self.array(index)
        raise ParseError(f"unsupported '{token.value}' at {self.module.where(index)}")

    def object(self, index: int) -> tuple[tuple, int]:
        entries, index = [], index + 1
        while not self.module.punct(index, "}"):
            token = self.tokens[index]
            if token.kind not in ("name", "string"):
                raise ParseError(f"unsupported object member at {self.module.where(index)}")
            key, index = token.value, index + 1
            if self.module.punct(index, ":"):
                value, index = self.expression(index + 1)
            elif token.kind == "name" and (self.module.punct(index, ",") or self.module.punct(index, "}")):
                value = ("name", key)
            else:
                raise ParseError(f"unsupported object member '{key}' at {self.module.where(index)}")
            entries.append((key, value))
            if self.module.punct(index, ","):
                index += 1
            elif not self.module.punct(index, "}"):
                raise ParseError(f"expected ',' or '}}' at {self.module.where(index)}")
        return ("object", tuple(entries)), index + 1

    def array(self, index: int) -> tuple[tuple, int]:
        items, index = [], index + 1
        while not self.module.punct(index, "]"):
            node, index = self.expression(index)
            items.append(node)
            if self.module.punct(index, ","):
                index += 1
            elif not self.module.punct(index, "]"):
                raise ParseError(f"expected ',' or ']' at {self.module.where(index)}")
        return ("array", tuple(items)), index + 1


def describe(node: tuple) -> str:
    kind = node[0]
    if kind == "name":
        return node[1]
    if kind == "member":
        return f"{describe(node[1])}.{node[2]}"
    if kind == "call":
        return f"{describe(node[1])}(...)"
    if kind == "new":
        return f"new {describe(node[1])}(...)"
    if kind == "str":
        return json.dumps(node[1])
    if kind == "num":
        return cpp_number(node[1])
    if kind == "unsupported":
        return node[1]
    return kind


def check_id(text: str, context: str) -> str:
    if not re.fullmatch(r"[A-Za-z0-9_.-]+", text):
        raise GenerateError(f"{context}: {text!r} is not a color ID")
    return text


# ---- Translation into the ColorValue builders of color_theme.hpp

# Each ColorTransformType: (required fields, optional fields), from the ColorTransform union in colorUtils.ts.
TRANSFORM_FIELDS = {
    "Darken": ({"value", "factor"}, set()),
    "Lighten": ({"value", "factor"}, set()),
    "Transparent": ({"value", "factor"}, set()),
    "Opacity": ({"value", "opacity"}, set()),
    "Opaque": ({"value", "background"}, set()),
    "OneOf": ({"values"}, set()),
    "LessProminent": ({"value", "background", "factor", "transparency"}, set()),
    "IfDefinedThenElse": ({"if", "then", "else"}, set()),
    "Mix": ({"color", "with"}, {"ratio"}),
}


class Translator:
    """Turns a registration's defaults into a tuple of four ColorValue trees: dark, light, hcDark and hcLight."""

    def __init__(self, program: Program):
        self.program = program
        self.utils = program.module(COLOR_UTILS)
        self.color = program.module(COLOR_CLASS)
        self.initializers: dict[tuple[str, int], tuple] = {}
        self.statics = self.read_statics()

    def read_statics(self) -> dict[str, tuple]:
        """Color.white and its siblings, read from color.ts."""
        statics, tokens = {}, self.color.tokens
        for index in range(len(tokens) - 4):
            if [token.value for token in tokens[index:index + 2]] != ["static", "readonly"] \
                    or not self.color.word(index + 2) or not self.color.punct(index + 3, "="):
                continue
            try:
                node, _ = Parser(self.color).expression(index + 4)
                color = self.new_color(self.color, node, self.color.where(index))
            except (ParseError, GenerateError):
                continue
            name = tokens[index + 2].value
            if name in statics:
                raise GenerateError(f"{COLOR_CLASS}: Color.{name} is declared twice")
            statics[name] = color
        if "red" not in statics:
            raise GenerateError(f"{COLOR_CLASS}: Color.red, the fallback of Color.fromHex, is missing")
        return statics

    def from_hex(self, text: str) -> tuple:
        """Color.fromHex: a string it cannot parse is Color.red."""
        return parse_hex(text) or self.statics["red"]

    def initializer(self, binding: Binding) -> tuple:
        key = (binding.module.rel, binding.start)
        if key not in self.initializers:
            try:
                node, _ = Parser(binding.module).expression(binding.start)
            except ParseError as error:
                node = ("unsupported", f"the initializer of {binding.name}: {error}")
            self.initializers[key] = node
        return self.initializers[key]

    def const(self, module: Module, name: str, context: str, trail: frozenset) -> tuple[Binding, tuple, frozenset]:
        binding = self.program.lookup(module, name)
        if binding.kind != "const":
            raise GenerateError(f"{context}: {name} is a {binding.kind}, not a value")
        key = (binding.module.rel, binding.name)
        if key in trail:
            raise GenerateError(f"{context}: {name} refers to itself")
        return binding, self.initializer(binding), trail | {key}

    def is_declared(self, module: Module, node: tuple, kind: str, name: str, owner: Module) -> bool:
        if node[0] != "name":
            return False
        try:
            binding = self.program.lookup(module, node[1])
        except GenerateError:
            return False
        return binding.kind == kind and binding.name == name and binding.module is owner

    def string(self, module: Module, node: tuple, context: str, trail: frozenset = frozenset()) -> str:
        if node[0] == "str":
            return node[1]
        if node[0] == "name":
            binding, value, trail = self.const(module, node[1], context, trail)
            return self.string(binding.module, value, context, trail)
        raise GenerateError(f"{context}: expected a string, found {describe(node)}")

    def number(self, module: Module, node: tuple, context: str, trail: frozenset = frozenset()) -> float:
        if node[0] == "num":
            return node[1]
        if node[0] == "name":
            binding, value, trail = self.const(module, node[1], context, trail)
            return self.number(binding.module, value, context, trail)
        raise GenerateError(f"{context}: expected a number, found {describe(node)}")

    def color_id(self, module: Module, node: tuple, context: str) -> str:
        value, _ = self.value(module, node, context)
        if value[0] != "reference":
            raise GenerateError(f"{context}: expected a color ID, found {describe(node)}")
        return value[1]

    def new_color(self, module: Module, node: tuple, context: str) -> tuple:
        """new Color(new RGBA(r, g, b, a))."""
        if node[0] != "new" or not self.is_declared(module, node[1], "class", "Color", self.color) \
                or len(node[2]) != 1:
            raise GenerateError(f"{context}: unsupported {describe(node)}")
        inner = node[2][0]
        if inner[0] != "new" or not self.is_declared(module, inner[1], "class", "RGBA", self.color) \
                or not 3 <= len(inner[2]) <= 4:
            raise GenerateError(f"{context}: unsupported Color argument {describe(inner)}")
        return make_rgba(*(self.number(module, argument, context) for argument in inner[2]))

    def defaults(self, module: Module, node: tuple, context: str, trail: frozenset = frozenset()) -> tuple:
        """ColorRegistry.resolveDefaultColor: a ColorDefaults object, or one value for every theme type."""
        kind = node[0]
        if kind == "unsupported":
            raise GenerateError(f"{context}: {node[1]}")
        if kind in ("null", "undefined") or node == ("str", ""):
            return (NONE,) * 4
        if kind == "name":
            binding = self.program.lookup(module, node[1])
            if binding.kind == "const":
                binding, value, trail = self.const(module, node[1], context, trail)
                return self.defaults(binding.module, value, context, trail)
        if kind == "object":
            fields = dict(node[1])
            if "light" in fields and "dark" in fields:
                def pick(key: str) -> tuple:
                    return self.value(module, fields[key], f"{context} {key}")[0] if key in fields else NONE
                return pick("dark"), pick("light"), pick("hcDark"), pick("hcLight")
        value, _ = self.value(module, node, context, trail)
        return (value,) * 4

    def value(self, module: Module, node: tuple, context: str, trail: frozenset = frozenset()) -> tuple[tuple, bool]:
        """resolveColorValue's input. The flag says whether the value is a Color object rather than a string or a
        transform, which decides whether Color methods may be called on it."""
        kind = node[0]
        if kind == "unsupported":
            raise GenerateError(f"{context}: {node[1]}")
        if kind in ("null", "undefined"):
            return NONE, False
        if kind == "str":
            if node[1].startswith("#"):
                return self.from_hex(node[1]), False
            return ("reference", check_id(node[1], context)), False
        if kind == "name":
            binding, value, trail = self.const(module, node[1], context, trail)
            return self.value(binding.module, value, context, trail)
        if kind == "member":
            owner, name = node[1], node[2]
            if self.is_declared(module, owner, "class", "Color", self.color):
                if name not in self.statics:
                    raise GenerateError(f"{context}: Color.{name} is not a color")
                return self.statics[name], True
            if owner[0] == "name" and self.program.lookup(module, owner[1]).kind == "namespace":
                binding = self.program.export(self.program.lookup(module, owner[1]).module, name)
                if binding.kind != "const":
                    raise GenerateError(f"{context}: {describe(node)} is a {binding.kind}, not a value")
                return self.value(binding.module, self.initializer(binding), context, trail)
            raise GenerateError(f"{context}: unsupported {describe(node)}")
        if kind == "call":
            return self.call(module, node, context, trail)
        if kind == "new":
            return self.new_color(module, node, context), True
        if kind == "object":
            return self.transform(module, node, context, trail), False
        raise GenerateError(f"{context}: unsupported {describe(node)}")

    def call(self, module: Module, node: tuple, context: str, trail: frozenset) -> tuple[tuple, bool]:
        callee, arguments = node[1], node[2]
        if callee[0] == "member":
            owner, method = callee[1], callee[2]
            if self.is_declared(module, owner, "class", "Color", self.color):
                if method != "fromHex" or len(arguments) != 1:
                    raise GenerateError(f"{context}: unsupported Color.{method}")
                return self.from_hex(self.string(module, arguments[0], context)), True
            receiver, is_color = self.value(module, owner, context, trail)
            if not is_color:
                raise GenerateError(f"{context}: .{method}() is called on {describe(owner)}, which is not a Color")
            # The eager Color methods match the transforms that executeTransform runs.
            if method in ("transparent", "darken", "lighten") and len(arguments) == 1:
                return (method, receiver, self.number(module, arguments[0], context)), True
            raise GenerateError(f"{context}: unsupported Color method {method}")
        if callee[0] == "name":
            binding = self.program.lookup(module, callee[1])
            if binding.kind == "function" and binding.module is self.utils:
                return self.helper(binding.name, module, arguments, context, trail), False
        raise GenerateError(f"{context}: unsupported call of {describe(callee)}")

    def helper(self, name: str, module: Module, arguments: tuple, context: str, trail: frozenset) -> tuple:
        def color(index: int) -> tuple:
            return self.value(module, arguments[index], context, trail)[0]

        def number(index: int) -> float:
            return self.number(module, arguments[index], context)

        def arity(count: int) -> None:
            if len(arguments) != count:
                raise GenerateError(f"{context}: {name} takes {count} arguments, found {len(arguments)}")

        if name == "registerColor":
            if len(arguments) < 2:
                raise GenerateError(f"{context}: registerColor without defaults")
            return "reference", check_id(self.string(module, arguments[0], context), context)
        if name in ("darken", "lighten", "transparent"):
            arity(2)
            return name, color(0), number(1)
        if name == "withOpacity":
            arity(2)
            return "opacity", color(0), number(1)
        if name == "opaque":
            arity(2)
            return "opaque", color(0), color(1)
        if name == "oneOf":
            return "one_of", tuple(color(index) for index in range(len(arguments)))
        if name == "ifDefinedThenElse":
            arity(3)
            return "if_defined_then_else", self.color_id(module, arguments[0], context), color(1), color(2)
        if name == "lessProminent":
            arity(4)
            return "less_prominent", color(0), color(1), number(2), number(3)
        raise GenerateError(f"{context}: unsupported color function {name}")

    def transform(self, module: Module, node: tuple, context: str, trail: frozenset) -> tuple:
        """A ColorTransform written as an object literal: { op: ColorTransformType.Mix, color, with, ratio }."""
        fields = dict(node[1])
        op = fields.pop("op", None)
        if op is None or op[0] != "member" \
                or not self.is_declared(module, op[1], "enum", "ColorTransformType", self.utils) \
                or op[2] not in TRANSFORM_FIELDS:
            raise GenerateError(f"{context}: an object that is neither a color transform nor color defaults")
        required, optional = TRANSFORM_FIELDS[op[2]]
        if not required <= set(fields) <= required | optional:
            raise GenerateError(f"{context}: ColorTransformType.{op[2]} with fields {sorted(fields)}")

        def color(key: str) -> tuple:
            return self.value(module, fields[key], context, trail)[0]

        def number(key: str) -> float:
            return self.number(module, fields[key], context)

        op = op[2]
        if op in ("Darken", "Lighten", "Transparent"):
            return op.lower(), color("value"), number("factor")
        if op == "Opacity":
            return "opacity", color("value"), number("opacity")
        if op == "Opaque":
            return "opaque", color("value"), color("background")
        if op == "OneOf":
            if fields["values"][0] != "array":
                raise GenerateError(f"{context}: ColorTransformType.OneOf without an array of values")
            return "one_of", tuple(self.value(module, item, context, trail)[0] for item in fields["values"][1])
        if op == "LessProminent":
            return "less_prominent", color("value"), color("background"), number("factor"), number("transparency")
        if op == "IfDefinedThenElse":
            return "if_defined_then_else", self.color_id(module, fields["if"], context), color("then"), color("else")
        ratio = number("ratio") if "ratio" in fields and fields["ratio"] != ("undefined",) else None
        return "mix", color("color"), color("with"), ratio


def references(value: tuple) -> set[str]:
    found = set()
    if value[0] == "reference":
        found.add(value[1])
    for part in value[1:]:
        if isinstance(part, tuple) and part:
            if isinstance(part[0], str):
                found |= references(part)
            else:
                for item in part:
                    found |= references(item)
    return found


# ---- The registry: every listed ID and every ID their defaults depend on


@dataclass(frozen=True)
class Registration:
    module: Module
    index: int
    defaults: tuple


def discover(program: Program, translator: Translator, root: Path) -> tuple[dict[str, list[Registration]], list[str]]:
    """Finds every registerColor call under src/vs outside tests. Calls whose ID is not a constant string are listed
    separately, so that a missing ID can name them."""
    registrations: dict[str, list[Registration]] = {}
    unknown: list[str] = []
    for path in sorted((root / "src" / "vs").rglob("*.ts")):
        rel = path.relative_to(root).as_posix()
        if rel.endswith(".d.ts") or "/test/" in rel or "registerColor" not in path.read_text(encoding="utf-8"):
            continue
        try:
            module = program.module(rel)
        except GenerateError as error:
            unknown.append(str(error))
            continue
        for index in module.calls:
            try:
                arguments, _ = Parser(module).arguments(index + 1)
                color_id = translator.string(module, arguments[0], module.where(index)) if len(arguments) > 1 else None
            except (ParseError, GenerateError):
                color_id = None
            if color_id is None:
                unknown.append(module.where(index))
            else:
                registrations.setdefault(color_id, []).append(Registration(module, index, arguments[1]))
    return registrations, unknown


def collect(listed: list[str], registrations: dict[str, list[Registration]], translator: Translator,
            unknown: list[str]) -> dict[str, tuple]:
    registry: dict[str, tuple] = {}
    needed_by: dict[str, str] = {}
    queue = list(listed)
    while queue:
        color_id = queue.pop(0)
        if color_id in registry:
            continue
        found = registrations.get(color_id)
        if not found:
            message = f"Color ID {color_id} is not registered under src/vs"
            if color_id in needed_by:
                message += f"; the default of {needed_by[color_id]} refers to it"
            if unknown:
                message += f". These registerColor calls have IDs the generator cannot read: {', '.join(unknown)}"
            raise GenerateError(message)
        translated = set()
        for item in found:
            context = f"{color_id} ({item.module.where(item.index)})"
            try:
                translated.add(translator.defaults(item.module, item.defaults, context))
            except GenerateError as error:
                message = str(error)
                raise GenerateError(message if message.startswith(context) else f"{context}: {message}") from None
        if len(translated) > 1:
            places = ", ".join(item.module.where(item.index) for item in found)
            raise GenerateError(f"Color ID {color_id} is registered with different defaults at {places}")
        registry[color_id] = translated.pop()
        for reference in sorted(set().union(*(references(value) for value in registry[color_id]))):
            if reference not in registry and reference not in needed_by:
                needed_by[reference] = color_id
                queue.append(reference)
    return registry


def read_ids(path: Path) -> list[str]:
    ids: list[str] = []
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        check_id(line, f"{path.name}:{number}")
        if line in ids:
            raise GenerateError(f"{path.name}:{number}: {line} is listed twice")
        ids.append(line)
    if not ids:
        raise GenerateError(f"{path.name} lists no color IDs")
    return ids


# ---- JSON with comments, read as VS Code's jsonc parser does with its default options

JSON_TOKEN = re.compile(r"""
    (?P<space>[ \t\r\n]+)
  | (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<string>"(?:[^"\\\n]|\\.)*")
  | (?P<number>-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?)
  | (?P<word>true|false|null)
  | (?P<punct>[{}\[\]:,])
""", re.VERBOSE | re.DOTALL)


def parse_jsonc(text: str, where: str) -> object:
    """Comments and trailing commas are allowed. As in JavaScript, a repeated key keeps its first position and its
    last value."""
    tokens, pos = [], 1 if text.startswith("\N{ZERO WIDTH NO-BREAK SPACE}") else 0
    while pos < len(text):
        match = JSON_TOKEN.match(text, pos)
        if not match:
            raise GenerateError(f"{where}:{text.count(chr(10), 0, pos) + 1}: invalid JSON")
        if match.lastgroup not in ("space", "comment"):
            tokens.append((match.lastgroup, match.group(), text.count("\n", 0, pos) + 1))
        pos = match.end()
    tokens.append(("end", "", text.count("\n") + 1))

    def fail(index: int) -> GenerateError:
        return GenerateError(f"{where}:{tokens[index][2]}: unexpected {tokens[index][1] or 'end of file'}")

    def value(index: int) -> tuple[object, int]:
        kind, raw, _ = tokens[index]
        if kind in ("string", "number"):
            try:
                return json.loads(raw), index + 1
            except json.JSONDecodeError:
                raise fail(index) from None
        if kind == "word":
            return {"true": True, "false": False, "null": None}[raw], index + 1
        if raw == "{":
            result, index = {}, index + 1
            while tokens[index][1] != "}":
                if tokens[index][0] != "string" or tokens[index + 1][1] != ":":
                    raise fail(index)
                key = json.loads(tokens[index][1])
                result[key], index = value(index + 2)
                if tokens[index][1] == ",":
                    index += 1
                elif tokens[index][1] != "}":
                    raise fail(index)
            return result, index + 1
        if raw == "[":
            items, index = [], index + 1
            while tokens[index][1] != "]":
                item, index = value(index)
                items.append(item)
                if tokens[index][1] == ",":
                    index += 1
                elif tokens[index][1] != "]":
                    raise fail(index)
            return items, index + 1
        raise fail(index)

    result, index = value(0)
    if tokens[index][0] != "end":
        raise fail(index)
    return result


def js_truthy(value: object) -> bool:
    if value is None or value is False:
        return False
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return value == value and value != 0
    if isinstance(value, str):
        return value != ""
    return True


# ---- Built-in themes, loaded as colorThemeData.ts's _loadColorTheme does


@dataclass(frozen=True)
class Builtin:
    builtin: str
    preset: str
    package: str
    contribution: str
    native: str | None = None
    id: str | None = None

    @property
    def function(self) -> str:
        return self.preset.replace("-", "_")

    @property
    def key(self) -> str:
        return self.builtin[0].lower() + self.builtin[1:]


def read_builtins() -> list[Builtin]:
    specs = [Builtin(**entry) for entry in json.loads(BUILTINS.read_text(encoding="utf-8"))]
    names, ids = set(), set()
    for spec in specs:
        choices = {spec.preset, spec.native or spec.preset, spec.id or spec.preset}
        if spec.key in names or ids.intersection(choices):
            raise GenerateError(f"{BUILTINS.name}: duplicate name or ID for {spec.builtin}")
        names.add(spec.key)
        ids.update(choices)
    return specs


def load_theme_file(document: Callable[[str], dict], package: str, rel: str, colors: dict[str, tuple],
                    chain: tuple[str, ...] = ()) -> None:
    rel = posixpath.normpath(rel)
    where = f"{package}/{rel}"
    if rel == ".." or rel.startswith(("../", "/")) or "\\" in rel or ":" in rel:
        raise GenerateError(f"{where}: expected a package-relative path")
    if rel in chain:
        raise GenerateError(f"{where} includes itself")
    content = document(where)
    include = content.get("include")
    if js_truthy(include):
        if not isinstance(include, str):
            raise GenerateError(f"{where}: include must be a path")
        target = posixpath.join(posixpath.dirname(rel), include)
        load_theme_file(document, package, target, colors, chain + (rel,))
    if isinstance(content.get("settings"), list):
        raise GenerateError(f"{where}: TextMate settings themes are not supported")
    theme_colors = content.get("colors")
    if js_truthy(theme_colors):
        if not isinstance(theme_colors, dict):
            raise GenerateError(f"{where}: colors must be an object")
        for color_id, color in theme_colors.items():
            check_id(color_id, where)
            if color == DEFAULT_COLOR_CONFIG_VALUE:
                colors.pop(color_id, None)
            elif isinstance(color, str):
                # Color.fromHex falls back to Color.red for an unparseable string.
                colors[color_id] = parse_hex(color) or make_rgba(255, 0, 0)


@dataclass(frozen=True)
class Theme:
    spec: Builtin
    label: str
    type: str
    colors: dict[str, tuple]


def fetch_pinned(path: str) -> str:
    with urlopen(f"https://raw.githubusercontent.com/microsoft/vscode/{COMMIT}/{path}", timeout=30) as response:
        return response.read().decode("utf-8")


def load_themes(read: Callable[[str], str], specs: list[Builtin]) -> list[Theme]:
    if read("LICENSE.txt").splitlines() != LICENSE.read_text(encoding="utf-8").splitlines():
        raise GenerateError("VS Code LICENSE.txt differs from third_party/vscode/LICENSE.txt")

    @cache
    def document(path: str) -> dict:
        content = parse_jsonc(read(path), path)
        if not isinstance(content, dict):
            raise GenerateError(f"{path}: expected an object")
        return content

    contributions = {}
    for name in dict.fromkeys(spec.package for spec in specs):
        path = f"extensions/{name}/package.json"
        manifest = document(path)
        if manifest.get("name") != name or manifest.get("publisher") != "vscode" or manifest.get("license") != "MIT":
            raise GenerateError(f"{path}: expected Microsoft's MIT-licensed {name} extension")
        for entry in manifest["contributes"]["themes"]:
            key = (name, entry["id"])
            if key in contributions:
                raise GenerateError(f"{path}: duplicate theme {entry['id']}")
            contributions[key] = entry

    themes = []
    for spec in specs:
        package = f"extensions/{spec.package}"
        entry = contributions.pop((spec.package, spec.contribution), None)
        if entry is None:
            raise GenerateError(f"{package}/package.json does not contribute {spec.contribution}")
        path = entry["path"]
        ui_theme = entry.get("uiTheme") or "vs-dark"
        if ui_theme not in UI_THEME_TYPES:
            raise GenerateError(f"{package}/{path}: unknown uiTheme {ui_theme}")
        label = entry.get("label") or posixpath.basename(path)
        placeholder = re.fullmatch(r"%(.+)%", label)
        if placeholder:
            strings = document(f"{package}/package.nls.json")
            if placeholder[1] not in strings:
                raise GenerateError(f"{package}/package.nls.json has no {placeholder[1]}")
            label = strings[placeholder[1]]
        colors: dict[str, tuple] = {}
        load_theme_file(document, package, path, colors)
        themes.append(Theme(spec, label, UI_THEME_TYPES[ui_theme], colors))
    if contributions:
        raise GenerateError(f"{BUILTINS.name} omits themes: {', '.join(name for _, name in contributions)}")
    return themes


# ---- C++ output


def cpp_number(value: float) -> str:
    if value == int(value) and abs(value) < 1e15:
        return str(int(value))
    return repr(value)


def hex_text(color: tuple) -> str | None:
    """#rrggbb or #rrggbbaa when parsing it gives back exactly this color, else None."""
    _, r, g, b, a = color
    byte = int(js_round(a * 255))
    if not 0 <= byte <= 255 or round_float(byte / 255, 3) != a:
        return None
    return f"#{r:02x}{g:02x}{b:02x}" + ("" if byte == 255 else f"{byte:02x}")


def cpp_value(value: tuple) -> str:
    kind = value[0]
    if kind == "none":
        return "no_color()"
    if kind == "literal":
        text = hex_text(value)
        return f'hex("{text}")' if text else f"rgba({value[1]}, {value[2]}, {value[3]}, {cpp_number(value[4])})"
    if kind == "reference":
        return f'reference("{value[1]}")'
    if kind in ("darken", "lighten", "transparent", "opacity"):
        return f"{kind}({cpp_value(value[1])}, {cpp_number(value[2])})"
    if kind == "opaque":
        return f"opaque({cpp_value(value[1])}, {cpp_value(value[2])})"
    if kind == "one_of":
        return "one_of({" + ", ".join(cpp_value(item) for item in value[1]) + "})"
    if kind == "less_prominent":
        return (f"less_prominent({cpp_value(value[1])}, {cpp_value(value[2])}, {cpp_number(value[3])}, "
                f"{cpp_number(value[4])})")
    if kind == "if_defined_then_else":
        return f'if_defined_then_else("{value[1]}", {cpp_value(value[2])}, {cpp_value(value[3])})'
    if kind == "mix":
        ratio = "" if value[3] is None else f", {cpp_number(value[3])}"
        return f"mix({cpp_value(value[1])}, {cpp_value(value[2])}{ratio})"
    raise AssertionError(kind)


def cpp_defaults(defaults: tuple) -> str:
    if all(value == NONE for value in defaults):
        return "{}"
    if len(set(defaults)) == 1:
        return f"same({cpp_value(defaults[0])})"
    return "{" + ", ".join(cpp_value(value) for value in defaults) + "}"


def wrap(code: str, indent: int) -> list[str]:
    """Breaks a statement after commas, continuing with a double indent, to stay within the line width."""
    lead = " " * indent
    if len(lead) + len(code) <= WIDTH:
        return [lead + code]
    pieces, start, quoted = [], 0, False
    for index, char in enumerate(code):
        if char == '"':
            quoted = not quoted
        elif char == "," and not quoted and code[index + 1:index + 2] == " ":
            pieces.append(code[start:index + 1])
            start = index + 2
    pieces.append(code[start:])
    lines, line = [], lead + pieces[0]
    for piece in pieces[1:]:
        if len(line) + 1 + len(piece) <= WIDTH:
            line += " " + piece
        else:
            lines.append(line)
            line = " " * (indent + 8) + piece
    lines.append(line)
    return lines


HEADER = f"""\
// Generated by tools/vscode_themes/generate.py from VS Code {TAG}, commit
// {COMMIT}. Do not edit this file: change the generator or its inputs and run it again.
// The color data is VS Code's, under the MIT license in third_party/vscode/LICENSE.txt.
"""

HELPERS = (
    (r"\bhex\(", "ColorValue hex(const char* text) { return literal(*parse_theme_color(text)); }"),
    (r"\brgba\(", "ColorValue rgba(double r, double g, double b, double a) { return literal({r, g, b, a}); }"),
    (r"\bsame\(", "ColorDefaults same(const ColorValue& value) { return {value, value, value, value}; }"),
)


def registry_source(registry: dict[str, tuple]) -> str:
    statements = []
    for color_id in sorted(registry):
        statements += wrap(f'registry.add("{color_id}", {cpp_defaults(registry[color_id])});', 4)
    body = "\n".join(statements)
    helpers = "\n\n".join(helper for pattern, helper in HELPERS if re.search(pattern, body))
    return f"""{HEADER}
#include <rmlui_visual/color_theme.hpp>

namespace rmlui_visual {{

namespace {{

{helpers}

// Each ID lists its dark, light, high-contrast dark and high-contrast light defaults, in that order.
ColorRegistry make_registry() {{
    ColorRegistry registry;
{body}
    return registry;
}}

}}

const ColorRegistry& vscode_color_registry() {{
    static const ColorRegistry registry = make_registry();
    return registry;
}}

}}
"""


def themes_source(themes: list[Theme]) -> str:
    functions = []
    for theme in themes:
        entries = []
        for color_id in sorted(theme.colors):
            text = hex_text(theme.colors[color_id])
            if text is None:
                raise GenerateError(f"{theme.label}: {color_id} has no exact hexadecimal form")
            entries.append(f'        {{"{color_id}", "{text}"}},')
        functions.append(f"""const ColorTheme& {theme.spec.function}() {{
    static const ColorTheme theme = make_theme({json.dumps(theme.label)}, ColorThemeType::{theme.type}, {{
""" + "\n".join(entries) + """
    });
    return theme;
}""")
    catalog = "\n".join(f'        {{BuiltinTheme::{theme.spec.builtin}, "{theme.spec.preset}", '
                        f'{json.dumps(theme.label)}}},' for theme in themes)
    aliases = "\n".join(f'    if (id == "{alias}") return BuiltinTheme::{theme.spec.builtin};'
                        for theme in themes for alias in dict.fromkeys((theme.spec.native, theme.spec.id)) if alias)
    cases = "\n".join(f"    case BuiltinTheme::{theme.spec.builtin}: return {theme.spec.function}();"
                      for theme in themes)
    return f"""{HEADER}
#include <rmlui_visual/color_theme.hpp>

#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {{

namespace {{

ColorTheme make_theme(const char* label, ColorThemeType type,
        std::initializer_list<std::pair<const char*, const char*>> colors) {{
    ColorTheme theme;
    theme.label = label;
    theme.type = type;
    for (const auto& [id, color] : colors) theme.colors.emplace(id, *parse_theme_color(color));
    return theme;
}}

{(chr(10) * 2).join(functions)}

}}

const std::vector<BuiltinThemeInfo>& builtin_color_themes() {{
    static const std::vector<BuiltinThemeInfo> themes = {{
{catalog}
    }};
    return themes;
}}

std::optional<BuiltinTheme> find_builtin_color_theme(std::string_view id) {{
{aliases}
    for (const auto& info : builtin_color_themes())
        if (info.id == id) return info.theme;
    return std::nullopt;
}}

const ColorTheme& builtin_color_theme(BuiltinTheme theme) {{
    switch (theme) {{
{cases}
    }}
    throw std::invalid_argument("Unknown built-in theme");
}}

}}
"""


# ---- The checkout


class CppReader:
    """Read only the expression grammar emitted above; never execute C++ input."""

    def __init__(self, source: str):
        self.tokens = Lexer(source, "generated C++").tokens()
        self.index = 0

    def take(self, expected=None):
        token = self.tokens[self.index]
        if expected is not None and token.value != expected:
            raise GenerateError(f"Expected {expected!r}, got {token.value!r} in generated C++")
        self.index += 1
        return token

    def value(self):
        token = self.take()
        if token.kind in ("number", "string"):
            return token.value
        if token.value == "-":
            return -self.take().value
        if token.value == "{":
            values = []
            while self.tokens[self.index].value != "}":
                values.append(self.value())
                if self.tokens[self.index].value != "}":
                    self.take(",")
            self.take("}")
            return tuple(values)
        name = token.value
        self.take("(")
        args = []
        while self.tokens[self.index].value != ")":
            args.append(self.value())
            if self.tokens[self.index].value != ")":
                self.take(",")
        self.take(")")
        arities = {"no_color": (0,), "hex": (1,), "rgba": (4,), "reference": (1,),
                   "darken": (2,), "lighten": (2,), "transparent": (2,), "opacity": (2,),
                   "opaque": (2,), "one_of": (1,), "less_prominent": (4,),
                   "if_defined_then_else": (3,), "mix": (2, 3), "same": (1,)}
        if name not in arities or len(args) not in arities[name]:
            raise GenerateError(f"Unsupported C++ construct: {name} with {len(args)} arguments")
        if name == "no_color":
            return NONE
        if name == "hex":
            result = parse_hex(args[0])
            if result is None:
                raise GenerateError(f"Invalid C++ hex color: {args[0]}")
            return result
        if name == "rgba":
            return make_rgba(*args)
        if name == "same":
            return (args[0],) * 4
        if name == "mix" and len(args) == 2:
            args.append(None)  # color_theme.hpp defaults to 0.5
        return (name, *args)


def load_cpp_registry(root: Path) -> dict[str, tuple]:
    source = (root / REGISTRY_FILE).read_text(encoding="utf-8")
    if not source.startswith(HEADER):
        raise GenerateError(f"{root / REGISTRY_FILE}: expected the generated VS Code {TAG} registry at {COMMIT}")
    registry = {}
    for match in re.finditer(r'\bregistry\.add\(\s*("(?:[^"\\]|\\.)*")\s*,', source):
        color_id = json.loads(match[1])
        reader = CppReader(source[match.end():source.find(";", match.end()) + 1])
        defaults = reader.value()
        reader.take(")")
        reader.take(";")
        if defaults == ():
            defaults = (NONE,) * 4
        if len(defaults) != 4 or color_id in registry:
            raise GenerateError(f"Invalid or duplicate C++ registry entry: {color_id}")
        registry[color_id] = defaults
    if not registry:
        raise GenerateError(f"{root / REGISTRY_FILE}: no registry entries")
    return registry


def load_cpp(root: Path) -> tuple[dict[str, tuple], list[Theme]]:
    registry = load_cpp_registry(root)
    source = (root / THEMES_FILE).read_text(encoding="utf-8")
    themes = []
    for spec in read_builtins():
        match = re.search(r'const ColorTheme& ' + spec.function + r'\(\)\s*\{\s*'
                          r'static const ColorTheme theme = make_theme\(\s*'
                          r'("(?:[^"\\]|\\.)*"),\s*ColorThemeType::(\w+),\s*', source)
        if not match:
            raise GenerateError(f"Missing C++ theme function: {spec.function}")
        reader = CppReader(source[match.end():source.find(";", match.end()) + 1])
        colors = {color_id: parse_hex(color) for color_id, color in reader.value()}
        reader.take(")")
        reader.take(";")
        themes.append(Theme(spec, json.loads(match[1]), match[2], colors))
    return registry, themes


WEB_TYPES = {"Dark": "dark", "Light": "light", "HighContrastDark": "hc", "HighContrastLight": "hcLight"}


def web_expr(value: tuple) -> dict:
    kind = value[0]
    result = {"kind": kind}
    if kind == "literal":
        result["color"] = dict(zip(("r", "g", "b", "a"), value[1:], strict=True))
    elif kind == "reference":
        result["id"] = value[1]
    elif kind in ("darken", "lighten", "transparent", "opacity"):
        result.update(value=web_expr(value[1]), factor=value[2])
    elif kind in ("opaque", "mix", "less_prominent"):
        result.update(value=web_expr(value[1]), background=web_expr(value[2]))
        if kind == "mix":
            result["factor"] = 0.5 if value[3] is None else value[3]
        elif kind == "less_prominent":
            result.update(factor=value[3], transparency=value[4])
    elif kind == "one_of":
        result["values"] = [web_expr(item) for item in value[1]]
    elif kind == "if_defined_then_else":
        result.update(id=value[1], then=web_expr(value[2]), otherwise=web_expr(value[3]))
    elif kind != "none":
        raise GenerateError(f"Unknown web expression: {kind}")
    return result


def ts_data(value, indent=0) -> str:
    """A deliberately expanded TS literal, stable under deno fmt (80 columns)."""
    if isinstance(value, (dict, list, tuple)) and value:
        mapping = isinstance(value, dict)
        lines = []
        items = value.items() if mapping else enumerate(value)
        for key, item in items:
            prefix = (json.dumps(key) + ": ") if mapping else ""
            lines.append(" " * (indent + 2) + prefix + ts_data(item, indent + 2) + ",")
        return ("{" if mapping else "[") + "\n" + "\n".join(lines) + "\n" + " " * indent + ("}" if mapping else "]")
    return json.dumps(value, ensure_ascii=True)


def web_sources(registry: dict[str, tuple], themes: list[Theme]) -> dict[str, str]:
    header = (f"// Generated by tools/vscode_themes/generate.py from VS Code {TAG}.\n"
              f"// Commit: {COMMIT}. Do not edit.\n"
              "// VS Code color data: MIT license, third_party/vscode/LICENSE.txt.\n\n")
    types = """export type ColorValueExpr =
  | { kind: "none" }
  | { kind: "literal"; color: { r: number; g: number; b: number; a: number } }
  | { kind: "reference"; id: string }
  | {
    kind: "darken" | "lighten" | "transparent" | "opacity";
    value: ColorValueExpr;
    factor: number;
  }
  | { kind: "opaque"; value: ColorValueExpr; background: ColorValueExpr }
  | { kind: "one_of"; values: readonly ColorValueExpr[] }
  | {
    kind: "less_prominent";
    value: ColorValueExpr;
    background: ColorValueExpr;
    factor: number;
    transparency: number;
  }
  | {
    kind: "if_defined_then_else";
    id: string;
    then: ColorValueExpr;
    otherwise: ColorValueExpr;
  }
  | {
    kind: "mix";
    value: ColorValueExpr;
    background: ColorValueExpr;
    factor: number;
  };

export interface ColorRegistryEntry {
  id: string;
  defaults: Record<"dark" | "light" | "hc" | "hcLight", ColorValueExpr>;
}

"""
    entries = [{"id": key, "defaults": dict(zip(WEB_TYPES.values(), map(web_expr, registry[key]), strict=True))}
               for key in sorted(registry)]
    registry_ts = header + types + "export const VSCODE_COLOR_REGISTRY: readonly ColorRegistryEntry[] = " + ts_data(entries) + ";\n\n"
    registry_ts += ("export const VSCODE_COLOR_IDS: readonly string[] = VSCODE_COLOR_REGISTRY\n"
                    "  .map((entry) => entry.id);\n")
    data = {}
    for theme in themes:
        spec = theme.spec
        data[spec.key] = {"id": spec.id or spec.preset, "preset": spec.preset, "builtin": spec.builtin,
                          "label": theme.label, "type": WEB_TYPES[theme.type],
                          "colors": {key: hex_text(color) for key, color in sorted(theme.colors.items())}}
    presets = "\n".join(f'    | "{theme.spec.preset}"' for theme in themes)
    builtins = "\n".join(f'    | "{theme.spec.builtin}"' for theme in themes)
    themes_ts = header + f"""export interface BuiltinColorThemeData {{
  id: string;
  preset:
{presets};
  builtin:
{builtins};
  label: string;
  type: "dark" | "light" | "hc" | "hcLight";
  colors: Record<string, string>;
}}

export const VSCODE_BUILTIN_THEMES: Record<
  Uncapitalize<BuiltinColorThemeData["builtin"]>,
  BuiltinColorThemeData
> = """ + ts_data(data) + ";\n"
    return {"vscodeColorRegistry.generated.ts": registry_ts, "vscodeBuiltinThemes.generated.ts": themes_ts}


def git_head(root: Path) -> str | None:
    """The commit of the checkout's HEAD, read from its Git metadata without running Git."""
    git = root / ".git"
    if git.is_file():
        pointer = re.match(r"gitdir: (.+)", git.read_text(encoding="utf-8").strip())
        git = (root / pointer.group(1)).resolve() if pointer else git
    if not git.is_dir():
        return None
    head = (git / "HEAD").read_text(encoding="utf-8").strip()
    if not head.startswith("ref: "):
        return head
    ref = head[5:]
    if (git / ref).is_file():
        return (git / ref).read_text(encoding="utf-8").strip()
    packed = git / "packed-refs"
    if packed.is_file():
        for line in packed.read_text(encoding="utf-8").splitlines():
            if line.endswith(" " + ref):
                return line.split()[0]
    return None


def check_checkout(root: Path) -> None:
    package = root / "package.json"
    if not package.is_file() or not (root / COLOR_UTILS).is_file():
        raise GenerateError(f"{root} is not a VS Code checkout with src/vs")
    version = parse_jsonc(package.read_text(encoding="utf-8"), "package.json").get("version")
    if version != TAG:
        raise GenerateError(f"The checkout is VS Code {version}, not {TAG}")
    commit = git_head(root)
    if commit is None:
        print(f"generate.py: no Git metadata in {root}; checked the version only", file=sys.stderr)
    elif commit != COMMIT:
        raise GenerateError(f"The checkout is at commit {commit}, not {COMMIT}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate rmlui_visual's VS Code colors from a VS Code checkout.")
    parser.add_argument("checkout", nargs="?", type=Path, help=f"a checkout of VS Code at tag {TAG}")
    parser.add_argument("output", nargs="?", type=Path, help="the directory that receives the generated .cpp files")
    parser.add_argument("--from-cpp", type=Path, help="read the generated C++ sources instead of a checkout")
    parser.add_argument("--fetch-themes", action="store_true",
                        help="refresh themes in --from-cpp from the pinned VS Code extensions on GitHub")
    parser.add_argument("--web-output", type=Path, help="directory for generated TypeScript")
    parser.add_argument("--check", action="store_true", help="check outputs without writing")
    args = parser.parse_args(argv)
    try:
        listed = read_ids(IDS)
        outputs = {}
        if args.from_cpp:
            if args.checkout:
                raise GenerateError("--from-cpp cannot be combined with a checkout")
            if args.fetch_themes:
                registry = load_cpp_registry(args.from_cpp)
                themes = load_themes(fetch_pinned, read_builtins())
                outputs[args.from_cpp / THEMES_FILE] = themes_source(themes)
            else:
                registry, themes = load_cpp(args.from_cpp)
        else:
            if args.fetch_themes:
                raise GenerateError("--fetch-themes requires --from-cpp")
            if not args.checkout or (not args.output and not args.web_output):
                raise GenerateError("provide checkout and output, or --from-cpp and --web-output")
            root = args.checkout.resolve()
            check_checkout(root)
            program = Program(root)
            translator = Translator(program)
            registrations, unknown = discover(program, translator, root)
            registry = collect(listed, registrations, translator, unknown)
            themes = load_themes(lambda path: (root / path).read_text(encoding="utf-8"), read_builtins())
        if args.output:
            if not args.output.is_dir():
                raise GenerateError(f"{args.output} is not a directory")
            outputs.update({args.output / REGISTRY_FILE: registry_source(registry),
                            args.output / THEMES_FILE: themes_source(themes)})
        if args.web_output:
            outputs.update({args.web_output / name: text for name, text in web_sources(registry, themes).items()})
        if not outputs:
            raise GenerateError("no output requested")
    except (GenerateError, OSError) as error:
        print(f"generate.py: {error}", file=sys.stderr)
        return 1
    drifted = False
    for path, text in outputs.items():
        encoded = text.encode("utf-8")
        if path.is_file() and path.read_bytes() == encoded:
            continue
        if args.check:
            print(f"generate.py: drifted or missing: {path}", file=sys.stderr)
            drifted = True
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(encoded)
    print(f"{len(listed)} listed IDs, {len(registry)} registered with the IDs their defaults depend on")
    for theme in themes:
        print(f"{theme.label}: {len(theme.colors)} colors")
    return 1 if drifted else 0


if __name__ == "__main__":
    sys.exit(main())
