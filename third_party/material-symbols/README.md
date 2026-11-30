# Material Symbols subset

`MaterialSymbolsOutlined-subset.ttf` is a static subset of Material Symbols Outlined from
[google/material-design-icons](https://github.com/google/material-design-icons) at commit
`10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7`. The font is licensed under Apache-2.0 (`LICENSE`).

The subset holds the glyphs for the names in `icons.txt`, pinned at FILL 0, GRAD 0, opsz 20 and wght 300. It has no
layout features and no hinting. `codepoints.txt` lists each name with its codepoint in hex, taken from the upstream
`.codepoints` file.

To regenerate, download these files from the commit into one empty directory:

- `variablefont/MaterialSymbolsOutlined[FILL,GRAD,opsz,wght].ttf`
- `variablefont/MaterialSymbolsOutlined[FILL,GRAD,opsz,wght].codepoints`
- `LICENSE`

Then run, from the repository root:

```sh
uv run tools/material_symbols/subset.py <directory>
```

The script declares its fontTools dependency inline. The build does not run it. CMake embeds the committed font into
`rmlui_visual::workbench` when it configures.
