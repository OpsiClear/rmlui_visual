import {
  type BuiltinColorThemeData,
  VSCODE_BUILTIN_THEMES,
} from "./generated/vscodeBuiltinThemes.generated.ts";
import {
  fetchVSCodeThemeWithIncludes,
  mergeWithDefaults,
  type VSCodeTheme,
} from "./VSCodeTheme.ts";
import {
  catppuccinMocha,
  dracula,
  githubDark,
  gruvboxDark,
  nativeThemes,
  nord,
  oneDarkPro,
  vscodeThemePresets,
} from "./themes/vscode/index.ts";

export interface CatalogTheme {
  id: string;
  /** Only Microsoft built-ins have a generated portable identity. */
  preset?: BuiltinColorThemeData["preset"];
  name: string;
  author: string;
  type: "dark" | "light" | "hc" | "hcLight";
  description: string;
  /** Either a theme JSON object (bundled) or a URL string (remote) */
  source: VSCodeTheme | string;
  /** Preview colors for the theme card */
  preview: {
    background: string;
    foreground: string;
    accent: string;
    secondary: string;
  };
  /** Tags for filtering */
  tags: string[];
}

function builtinEntry(data: BuiltinColorThemeData, author = "Microsoft", description?: string): CatalogTheme {
  const { id, label, preset, type, colors } = data;
  let defaults: VSCodeTheme["colors"] | undefined;
  const color = (key: string) =>
    colors[key] ?? (defaults ??= mergeWithDefaults(colors, type))[key]!;
  const tags = ["built-in", type === "light" || type === "hcLight" ? "light" : "dark"];
  if (author === "Microsoft") tags.unshift("official");
  if (type === "hc" || type === "hcLight") tags.push("high-contrast", "accessibility");
  if (id === "obsidian" || id === "paper") {
    tags.push("default", "modern", "accessibility");
  }
  return {
    id,
    preset,
    name: label,
    author,
    type,
    description: description ?? `${label} · Built into VS Code`,
    source: vscodeThemePresets[preset],
    preview: {
      background: color("editor.background"),
      foreground: color("editor.foreground"),
      accent: color("focusBorder"),
      secondary: color("sideBar.background"),
    },
    tags,
  };
}

export const vscodeThemeCatalog: CatalogTheme[] = [
  ...nativeThemes.map((data) =>
    builtinEntry(data, "rmlui_visual", `${data.label} · High-contrast DesignVerify default`)
  ),
  ...Object.values(VSCODE_BUILTIN_THEMES).map((data) => builtinEntry(data)),

  // === COMMUNITY THEMES (BUNDLED) ===
  {
    id: "dracula-official",
    name: "Dracula",
    author: "Dracula Theme",
    type: "dark",
    description: "A dark theme for many editors, shells, and more",
    source: dracula,
    preview: {
      background: "#282A36",
      foreground: "#F8F8F2",
      accent: "#BD93F9",
      secondary: "#44475A",
    },
    tags: ["popular", "dark", "purple"],
  },
  {
    id: "one-dark-pro",
    name: "One Dark Pro",
    author: "binaryify",
    type: "dark",
    description: "Atom's iconic One Dark theme for VS Code",
    source: oneDarkPro,
    preview: {
      background: "#282C34",
      foreground: "#ABB2BF",
      accent: "#61AFEF",
      secondary: "#3E4451",
    },
    tags: ["popular", "dark", "atom"],
  },
  {
    id: "github-dark-default",
    name: "GitHub Dark",
    author: "GitHub",
    type: "dark",
    description: "GitHub's official dark theme",
    source: githubDark,
    preview: {
      background: "#0D1117",
      foreground: "#C9D1D9",
      accent: "#58A6FF",
      secondary: "#21262D",
    },
    tags: ["popular", "dark", "github"],
  },
  {
    id: "nord",
    name: "Nord",
    author: "arcticicestudio",
    type: "dark",
    description: "An arctic, north-bluish clean and elegant theme",
    source: nord,
    preview: {
      background: "#2E3440",
      foreground: "#D8DEE9",
      accent: "#88C0D0",
      secondary: "#3B4252",
    },
    tags: ["popular", "dark", "blue", "minimal"],
  },
  {
    id: "catppuccin-mocha",
    name: "Catppuccin Mocha",
    author: "Catppuccin",
    type: "dark",
    description: "Soothing pastel theme for the high-spirited",
    source: catppuccinMocha,
    preview: {
      background: "#1E1E2E",
      foreground: "#CDD6F4",
      accent: "#CBA6F7",
      secondary: "#313244",
    },
    tags: ["popular", "dark", "pastel", "purple"],
  },
  {
    id: "gruvbox-dark",
    name: "Gruvbox Dark",
    author: "jdinhify",
    type: "dark",
    description: "Retro groove color scheme",
    source: gruvboxDark,
    preview: {
      background: "#282828",
      foreground: "#EBDBB2",
      accent: "#FE8019",
      secondary: "#3C3836",
    },
    tags: ["popular", "dark", "retro", "warm"],
  },

  // === COMMUNITY THEMES (FETCHED FROM URLs) ===
  {
    id: "tokyo-night",
    name: "Tokyo Night",
    author: "enkia",
    type: "dark",
    description: "A clean VS Code theme celebrating lights of Tokyo at night",
    source:
      "https://raw.githubusercontent.com/enkia/tokyo-night-vscode-theme/master/themes/tokyo-night-color-theme.json",
    preview: {
      background: "#1A1B26",
      foreground: "#A9B1D6",
      accent: "#7AA2F7",
      secondary: "#24283B",
    },
    tags: ["popular", "dark", "blue", "modern"],
  },
  {
    id: "ayu-dark",
    name: "Ayu Dark",
    author: "teabyii",
    type: "dark",
    description: "A simple theme with bright colors",
    source:
      "https://raw.githubusercontent.com/ayu-theme/vscode-ayu/master/ayu-dark.json",
    preview: {
      background: "#0A0E14",
      foreground: "#B3B1AD",
      accent: "#E6B450",
      secondary: "#0D1117",
    },
    tags: ["dark", "minimal", "modern"],
  },
  {
    id: "night-owl",
    name: "Night Owl",
    author: "Sarah Drasner",
    type: "dark",
    description: "A VS Code theme for the night owls out there",
    source:
      "https://raw.githubusercontent.com/sdras/night-owl-vscode-theme/main/themes/Night%20Owl-color-theme.json",
    preview: {
      background: "#011627",
      foreground: "#D6DEEB",
      accent: "#82AAFF",
      secondary: "#0B2942",
    },
    tags: ["popular", "dark", "blue"],
  },
  {
    id: "synthwave-84",
    name: "SynthWave '84",
    author: "Robb Owen",
    type: "dark",
    description: "Synthwave-inspired color theme with neon glow",
    source:
      "https://raw.githubusercontent.com/robb0wen/synthwave-vscode/master/themes/synthwave-color-theme.json",
    preview: {
      background: "#262335",
      foreground: "#F4EEE4",
      accent: "#FF7EDB",
      secondary: "#34294F",
    },
    tags: ["dark", "retro", "neon", "pink"],
  },
  {
    id: "palenight",
    name: "Palenight",
    author: "whizkydee",
    type: "dark",
    description: "An elegant and juicy material-like theme",
    source:
      "https://raw.githubusercontent.com/whizkydee/vscode-palenight-theme/master/themes/palenight.json",
    preview: {
      background: "#292D3E",
      foreground: "#A6ACCD",
      accent: "#82AAFF",
      secondary: "#32374D",
    },
    tags: ["dark", "material", "purple"],
  },
  {
    id: "cobalt2",
    name: "Cobalt2",
    author: "Wes Bos",
    type: "dark",
    description: "Official Cobalt2 Theme - The best blue theme",
    source:
      "https://raw.githubusercontent.com/wesbos/cobalt2-vscode/master/theme/cobalt2.json",
    preview: {
      background: "#193549",
      foreground: "#FFFFFF",
      accent: "#FFC600",
      secondary: "#15232D",
    },
    tags: ["dark", "blue", "bold"],
  },
  {
    id: "andromeda",
    name: "Andromeda",
    author: "EliverLara",
    type: "dark",
    description: "Dark theme with vivid colors",
    source:
      "https://raw.githubusercontent.com/EliverLara/Andromeda/master/themes/Andromeda-color-theme.json",
    preview: {
      background: "#23262E",
      foreground: "#D5CED9",
      accent: "#00E8C6",
      secondary: "#2B2E36",
    },
    tags: ["dark", "vivid", "teal"],
  },
  {
    id: "shades-of-purple",
    name: "Shades of Purple",
    author: "Ahmad Awais",
    type: "dark",
    description:
      "A professional theme suite with hand-picked bold shades of purple",
    source:
      "https://raw.githubusercontent.com/ahmadawais/shades-of-purple-vscode/master/themes/shades-of-purple-color-theme.json",
    preview: {
      background: "#2D2B55",
      foreground: "#A599E9",
      accent: "#FAD000",
      secondary: "#1E1E3F",
    },
    tags: ["dark", "purple", "bold"],
  },
  {
    id: "aura-dark",
    name: "Aura Dark",
    author: "DaltonMenezes",
    type: "dark",
    description: "A beautiful dark theme with purple accents",
    source:
      "https://raw.githubusercontent.com/daltonmenezes/aura-theme/main/packages/vscode/themes/aura-dark-color-theme.json",
    preview: {
      background: "#15141B",
      foreground: "#EDECEE",
      accent: "#A277FF",
      secondary: "#1C1B22",
    },
    tags: ["dark", "purple", "modern"],
  },
  // === LIGHT THEMES ===
  {
    id: "ayu-light",
    name: "Ayu Light",
    author: "teabyii",
    type: "light",
    description: "A simple theme with bright colors",
    source:
      "https://raw.githubusercontent.com/ayu-theme/vscode-ayu/master/ayu-light.json",
    preview: {
      background: "#FAFAFA",
      foreground: "#5C6166",
      accent: "#FF9940",
      secondary: "#F3F4F5",
    },
    tags: ["light", "minimal"],
  },
  {
    id: "atom-one-light",
    name: "Atom One Light",
    author: "Mahmoud Ali",
    type: "light",
    description: "One Light theme based on Atom",
    source:
      "https://raw.githubusercontent.com/akamud/vscode-theme-onelight/master/themes/OneLight.json",
    preview: {
      background: "#FAFAFA",
      foreground: "#383A42",
      accent: "#4078F2",
      secondary: "#EAEAEB",
    },
    tags: ["light", "atom"],
  },
  {
    id: "night-owl-light",
    name: "Night Owl Light",
    author: "Sarah Drasner",
    type: "light",
    description: "Light version of the Night Owl theme",
    source:
      "https://raw.githubusercontent.com/sdras/night-owl-vscode-theme/main/themes/Night%20Owl-Light-color-theme.json",
    preview: {
      background: "#FBFBFB",
      foreground: "#403F53",
      accent: "#4876D6",
      secondary: "#F0F0F0",
    },
    tags: ["light", "soft"],
  },
  {
    id: "gruvbox-light",
    name: "Gruvbox Material Light",
    author: "sainnhe",
    type: "light",
    description: "Gruvbox Material color scheme - light variant",
    source:
      "https://raw.githubusercontent.com/sainnhe/gruvbox-material-vscode/master/themes/gruvbox-material-light.json",
    preview: {
      background: "#FBF1C7",
      foreground: "#3C3836",
      accent: "#D65D0E",
      secondary: "#EBDBB2",
    },
    tags: ["light", "retro", "warm"],
  },
];

/**
 * Load a theme from either a JSON object or a URL string
 * Simple: if it's an object, use it; if it's a string, fetch it
 * Supports JSONC format (JSON with comments) used by many VS Code themes
 */
export async function loadTheme(
  source: VSCodeTheme | string,
): Promise<VSCodeTheme> {
  if (typeof source !== "string") return source;

  try {
    return await fetchVSCodeThemeWithIncludes(source);
  } catch (error) {
    const message = error instanceof Error ? error.message : String(error);
    throw new Error(`Failed to load theme from ${source}: ${message}`, {
      cause: error,
    });
  }
}

/**
 * Get themes by type (dark, light, hc, or hcLight)
 */
export function getThemesByType(
  type: "dark" | "light" | "hc" | "hcLight",
): CatalogTheme[] {
  return vscodeThemeCatalog.filter((theme) => theme.type === type);
}

/**
 * Get popular themes
 */
export function getPopularThemes(): CatalogTheme[] {
  return vscodeThemeCatalog.filter((theme) => theme.tags.includes("popular"));
}

/**
 * Search themes by name or tags
 */
export function searchThemes(query: string): CatalogTheme[] {
  const lowerQuery = query.toLowerCase();
  return vscodeThemeCatalog.filter(
    (theme) =>
      theme.name.toLowerCase().includes(lowerQuery) ||
      theme.author.toLowerCase().includes(lowerQuery) ||
      theme.tags.some((tag) => tag.includes(lowerQuery)),
  );
}
