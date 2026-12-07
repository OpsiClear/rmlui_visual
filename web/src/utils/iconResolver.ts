/**
 * Resolves icon names (kebab-case) to SVG HTML strings.
 *
 * Tries Lucide first, then lazily loads Tabler icons (@iconify-json/tabler)
 * only when a non-Lucide icon name is requested.
 */
import { icons as lucideIcons } from "lucide";
import { createSignal } from "solid-js";

type TablerIconSet = {
  icons: Record<string, { body: string; width?: number; height?: number }>;
};

let cachedTablerSet: TablerIconSet | null = null;
let tablerLoadPromise: Promise<void> | null = null;
const [tablerRevision, setTablerRevision] = createSignal(0);

function ensureTablerLoaded() {
  if (cachedTablerSet || tablerLoadPromise) return;
  tablerLoadPromise = import("@iconify-json/tabler/icons.json", {
    with: { type: "json" },
  })
    .then((mod) => {
      cachedTablerSet = mod.default as TablerIconSet;
      for (const [key, value] of svgCache.entries()) {
        if (value === null) svgCache.delete(key);
      }
      setTablerRevision((rev) => rev + 1);
    })
    .catch(() => {
      // Leave fallback empty if optional chunk fails to load.
    });
}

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
  tablerRevision();
  if (!cachedTablerSet) {
    ensureTablerLoaded();
    return null;
  }
  const iconData = cachedTablerSet.icons[name];
  if (!iconData) return null;

  const w = iconData.width ?? 24;
  const h = iconData.height ?? 24;
  return `<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 ${w} ${h}" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${iconData.body}</svg>`;
}

/**
 * Resolve a kebab-case icon name to an SVG HTML string.
 * Tries Lucide synchronously first, then lazily loads Tabler.
 */
export function iconNameToSvg(name: string): string | null {
  if (!name) return null;
  const cached = svgCache.get(name);
  if (cached !== undefined) {
    if (cached === null && cachedTablerSet) {
      svgCache.delete(name);
    } else {
      if (cached === null) tablerRevision();
      return cached;
    }
  }

  const lucideSvg = resolveLucide(name);
  if (lucideSvg) {
    svgCache.set(name, lucideSvg);
    return lucideSvg;
  }

  const tablerSvg = resolveTabler(name);
  if (tablerSvg || cachedTablerSet) {
    svgCache.set(name, tablerSvg);
  }
  return tablerSvg;
}
