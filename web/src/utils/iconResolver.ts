/**
 * Resolves icon names (kebab-case) to SVG HTML strings.
 *
 * Tries Lucide first, then falls back to Tabler (via @iconify-json/tabler).
 */
import { icons as lucideIcons } from "lucide";
import tablerIconSet from "@iconify-json/tabler/icons.json" with {
  type: "json",
};

/** Convert kebab-case to PascalCase: "arrow-left" → "ArrowLeft" */
function kebabToPascal(name: string): string {
  return name
    .split("-")
    .map((part) => part.charAt(0).toUpperCase() + part.slice(1))
    .join("");
}

/** Cache resolved SVG strings to avoid repeated generation. */
const svgCache = new Map<string, string | null>();

/**
 * Try to resolve as a Lucide icon. Returns SVG string or null.
 */
function resolveLucide(name: string): string | null {
  const pascalName = kebabToPascal(name);
  const iconData = (
    lucideIcons as Record<string, [string, Record<string, string>][]>
  )[pascalName];
  if (!iconData) return null;

  const children = iconData
    .map(([tag, attrs]) => {
      const attrStr = Object.entries(attrs)
        .map(([k, v]) => `${k}="${v}"`)
        .join(" ");
      return `<${tag} ${attrStr} />`;
    })
    .join("");

  return `<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${children}</svg>`;
}

/**
 * Try to resolve as a Tabler icon. Returns SVG string or null.
 */
function resolveTabler(name: string): string | null {
  const iconData = (
    tablerIconSet as {
      icons: Record<string, { body: string; width?: number; height?: number }>;
    }
  ).icons[name];
  if (!iconData) return null;

  const w = iconData.width ?? 24;
  const h = iconData.height ?? 24;
  return `<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 ${w} ${h}" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${iconData.body}</svg>`;
}

/**
 * Resolve a kebab-case icon name to an SVG HTML string.
 * Tries Lucide first, then Tabler. Returns null if not found in either.
 */
export function iconNameToSvg(name: string): string | null {
  if (svgCache.has(name)) return svgCache.get(name)!;

  const svg = resolveLucide(name) ?? resolveTabler(name);
  svgCache.set(name, svg);
  return svg;
}
