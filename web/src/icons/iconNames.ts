import {
  MATERIAL_SYMBOL_CODEPOINTS,
  type MaterialSymbolName,
} from "./materialSymbols.generated.ts";

export interface IconSegment {
  text: string;
  icon: string;
}

export function isValidIconName(name: string): name is MaterialSymbolName {
  return Object.hasOwn(MATERIAL_SYMBOL_CODEPOINTS, name);
}

export function iconCodepoint(name: string): number | undefined {
  return isValidIconName(name) ? MATERIAL_SYMBOL_CODEPOINTS[name] : undefined;
}

export function iconGlyph(name: string): string | undefined {
  const cp = iconCodepoint(name);
  return cp === undefined ? undefined : String.fromCodePoint(cp);
}

export function parseIconLabel(label: string): IconSegment[] {
  const segments: IconSegment[] = [];
  const literal = (text: string) => {
    if (segments.length === 0 || segments[segments.length - 1].icon !== "") {
      segments.push({ text: "", icon: "" });
    }
    segments[segments.length - 1].text += text;
  };
  for (let i = 0; i < label.length;) {
    if (label.startsWith("\\$(", i)) {
      literal("$(");
      i += 3;
      continue;
    }
    const token = label[i] === "$"
      ? /^\$\(([a-z0-9_]+)\)/.exec(label.slice(i))
      : null;
    if (token && iconCodepoint(token[1]) !== undefined) {
      segments.push({ text: "", icon: token[1] });
      i += token[0].length;
    } else {
      literal(label[i++]);
    }
  }
  return segments;
}

export function stripIcons(text: string): string {
  const segments = parseIconLabel(text);
  let result = "";
  let spacePending = false;
  for (let i = 0; i < segments.length; i++) {
    const segment = segments[i];
    if (segment.icon !== "") continue;
    let piece = segment.text;
    const lead = /^[ \t]/.test(piece);
    const trail = /[ \t]$/.test(piece);
    const afterIcon = i > 0;
    const beforeIcon = i + 1 < segments.length;
    if (afterIcon || beforeIcon) {
      piece = piece.replace(/^[ \t]+|[ \t]+$/g, "");
    }
    if (afterIcon && lead) spacePending = true;
    if (piece === "") continue;
    if (spacePending && result !== "") result += " ";
    result += piece;
    spacePending = beforeIcon && trail;
  }
  return result;
}

export function accessibleIconName(label: string, fallback = ""): string {
  const name = stripIcons(label);
  return name === "" ? stripIcons(fallback) : name;
}
