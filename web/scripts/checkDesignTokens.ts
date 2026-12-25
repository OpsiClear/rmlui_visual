import {
  DESIGN_METRIC_TOKENS,
  DESIGN_SHADOW_TOKENS,
} from "../src/theme/generated/designTokens.generated.ts";

// These must still be read even if a file disappears from discovery.
export const STRICT_WORKBENCH_SHEETS: readonly string[] = [
  "src/App.css",
  "src/component-styles.css",
  "src/index.css",
  "src/icons/workbenchIcon.css",
  "src/workbench/workbenchChrome.css",
  "src/workbench/workbenchContrast.css",
  "src/workbench/views/workbenchViews.css",
  "src/modules/timeline/AnimationEditor.css",
  "src/modules/timeline/AnimationTracks.css",
  "src/modules/viewport2d/viewport2d.css",
];

export const GENERATED_DESIGN_TOKEN_SHEET =
  "src/theme/generated/designTokens.generated.css";

export async function discoverStrictSheets(root: URL): Promise<string[]> {
  const sheets: string[] = [];
  async function visit(dir: string): Promise<void> {
    for await (const entry of Deno.readDir(new URL(`${dir}/`, root))) {
      const path = `${dir}/${encodeURIComponent(entry.name)}`;
      if (entry.isDirectory) await visit(path);
      else if (
        entry.isFile && /\.css$/i.test(entry.name) &&
        path !== GENERATED_DESIGN_TOKEN_SHEET
      ) {
        sheets.push(path);
      }
    }
  }
  await visit("src");
  return sheets.sort();
}

function mask(source: string): string {
  return source.replace(/[^\n]/g, " ");
}

// Lengths in font descriptors and animation frames are outside layout policy.
function maskMetadataBlocks(source: string): string {
  const start = /@(?:font-face|(?:-[a-z]+-)?keyframes)\b[^;{]*\{/gi;
  let match: RegExpExecArray | null;
  while ((match = start.exec(source)) !== null) {
    const tokens = /"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|[{}]/g;
    tokens.lastIndex = start.lastIndex;
    let depth = 1;
    let token: RegExpExecArray | null;
    while (depth && (token = tokens.exec(source)) !== null) {
      if (token[0] === "{") depth++;
      if (token[0] === "}") depth--;
    }
    const end = depth ? source.length : tokens.lastIndex;
    source = source.slice(0, match.index) +
      mask(source.slice(match.index, end)) + source.slice(end);
    start.lastIndex = end;
  }
  // CSS custom properties are invalid in @media query conditions (e.g. viewport
  // breakpoints), so mask only the prelude while keeping the block body checked.
  return source.replace(/@media\b[^{;]*/gi, mask);
}

export function lintDesignTokenSource(
  source: string,
  filename: string,
  options: { checkLengths?: boolean } = {},
): string[] {
  const css = source.replace(/\/\*[\s\S]*?\*\//g, mask);
  const errors: string[] = [];
  function report(text: string, pattern: RegExp, reason: string): void {
    for (const match of text.matchAll(pattern)) {
      const line = text.slice(0, match.index).split("\n").length;
      errors.push(`${filename}:${line}: ${reason}: ${match[0].trim()}`);
    }
  }
  report(
    css,
    /#[\da-f]{3}(?:[\da-f](?:[\da-f]{2}(?:[\da-f]{2})?)?)?(?![\w-])/gi,
    "literal hex color",
  );
  report(css, /\b(?:rgba?|hsla?)\(/gi, "literal color function");
  report(
    css,
    /\.light(?![a-zA-Z0-9_-])/g,
    "legacy .light selector",
  );
  report(
    css,
    /var\(\s*--color-[a-zA-Z0-9_-]*\s*(?=[,)])/g,
    "legacy --color-* role token",
  );
  if (options.checkLengths) {
    const lengths = maskMetadataBlocks(css).replace(
      /var\(\s*--[a-zA-Z0-9_-]+/g,
      mask,
    );
    const pattern =
      /(?<![\w#.+-])[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?(?:px|rem|em|dp)(?![\w-])/gi;
    for (const match of lengths.matchAll(pattern)) {
      if (Number.parseFloat(match[0]) !== 0) {
        const line = lengths.slice(0, match.index).split("\n").length;
        errors.push(
          `${filename}:${line}: literal non-zero length: ${match[0]}`,
        );
      }
    }
  }
  return errors;
}

if (import.meta.main) {
  const root = new URL("../", import.meta.url);
  const errors: string[] = [];
  const filename = "src/theme/generated/designTokens.generated.css";
  try {
    const css =
      (await Deno.readTextFile(new URL(filename, root)))
        .replace(/\/\*[\s\S]*?\*\//g, mask);
    const definitions = new Set(
      Array.from(css.matchAll(/(?:^|[;{}])\s*(--[\w-]+)\s*:/g), (m) => m[1]),
    );
    for (
      const name of [
        ...Object.keys(DESIGN_METRIC_TOKENS),
        ...Object.keys(DESIGN_SHADOW_TOKENS),
      ]
    ) {
      if (!definitions.has(name)) errors.push(`${filename}: missing ${name}`);
    }
  } catch (error) {
    errors.push(`${filename}: ${error}`);
  }
  const sheets = new Set(STRICT_WORKBENCH_SHEETS);
  for (const sheet of await discoverStrictSheets(root)) sheets.add(sheet);
  for (const sheet of sheets) {
    try {
      const source = await Deno.readTextFile(new URL(sheet, root));
      errors.push(
        ...lintDesignTokenSource(source, sheet, { checkLengths: true }),
      );
    } catch (error) {
      errors.push(`${sheet}: ${error}`);
    }
  }
  if (errors.length) {
    console.error(errors.join("\n"));
    Deno.exit(1);
  }
}
