# VS Code colors

`generate.py` translates VS Code 1.148.0's color registry and built-in color themes into C++ data for the `model`
library. It writes `core/model/src/vscode_color_registry.cpp` and `core/model/src/vscode_builtin_themes.cpp`. Both
files are committed, and the build never runs the generator.

## Run the generator

Clone VS Code at the pinned tag, outside this repository. A shallow, sparse clone is enough:

```sh
git clone --depth 1 --branch 1.148.0 --filter=blob:none --sparse https://github.com/microsoft/vscode <dir>
git -C <dir> sparse-checkout set src/vs extensions/theme-defaults
```

Run the generator from the repository root:

```sh
uv run tools/vscode_themes/generate.py <dir> core/model/src
```

Pass `--web-output web/src/theme/generated` to emit the TypeScript color AST and four built-in themes from the
same inputs. To regenerate only the web artifacts from the checked-in C++ data, without a VS Code checkout:

```sh
uv run tools/vscode_themes/generate.py --from-cpp core/model/src --web-output web/src/theme/generated
```

Add `--check` to either command to compare every requested output without writing. Missing or changed files are
reported on stderr and return exit status 1. Identical files return 0. The TypeScript files use LF and match the
web project's `deno fmt` configuration.

Offline generator regression tests run with `python -m unittest discover -s tools/vscode_themes -p 'test_*.py'`.

The generator checks the clone's version and, when the clone has Git metadata, its commit
(`661626d0e72f97806550790a98fb87116c9db825`). It reads the clone as data and never runs its code. Its output depends
only on its inputs, so a second run leaves both files unchanged.

## Inputs

- `color_ids.txt` lists the color IDs the workbench reads. The registry holds their defaults and the defaults of every
  ID those defaults refer to.
- Every `registerColor(...)` call under `src/vs`, outside test directories, gives an ID's dark, light, high-contrast
  dark and high-contrast light defaults. The generator follows imports and constants across files. It translates the
  transforms of `colorUtils.ts` and the `Color` constants and methods of `color.ts` into the builders of
  `color_theme.hpp`.
- `extensions/theme-defaults` gives Dark 2026, Light 2026, Dark High Contrast and Light High Contrast. Each theme's
  colors follow its include chain, read with VS Code's rules for JSON with comments.

The Agents window changes two defaults with `updateDefaultColor` in `src/vs/sessions`. Those changes are not workbench
defaults, and the generator does not apply them.

When an ID is not registered, or a default uses a construct the generator cannot translate, the run fails, names the
ID and its source line, and writes nothing.

## Changes

To add a color, add its ID to `color_ids.txt` and run the generator. To move to another VS Code release, change `TAG`
and `COMMIT` in `generate.py`, clone that release, run the generator and review the diff of the generated files.

VS Code is MIT-licensed. Its notice is `third_party/vscode/LICENSE.txt`, and the install rules ship it with the other
notices.
