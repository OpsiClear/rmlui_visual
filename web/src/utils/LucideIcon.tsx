/**
 * Unified Lucide icon component.
 *
 * Replaces direct lucide-solid imports with a single component that uses
 * the lucide package's icon data at runtime via iconResolver.
 *
 * Usage:
 *   <LucideIcon name="camera" size={16} />
 *   <LucideIcon name="arrow-left" stroke-width={1.5} />
 *   <LucideIcon name="check" fill="currentColor" stroke="none" />
 */

import { type Component, createMemo } from "solid-js";
import { iconNameToSvg } from "./iconResolver.ts";

export interface LucideIconProps {
  /** Icon name in kebab-case ("arrow-left") or PascalCase ("ArrowLeft"). */
  name: string;
  /** Icon size in pixels. Default: 24. */
  size?: number | string;
  /** Stroke width. Default: 2. */
  "stroke-width"?: number | string;
  /** Fill color. Default: "none". */
  fill?: string;
  /** Stroke color. Default: "currentColor". */
  stroke?: string;
  /** CSS class. */
  class?: string;
  /** Native title tooltip (shown on hover). */
  title?: string;
}

/** Convert PascalCase to kebab-case: "ArrowLeft" → "arrow-left" */
function toKebabCase(name: string): string {
  if (name.includes("-")) return name; // Already kebab-case.
  return name.replace(/([a-z0-9])([A-Z])/g, "$1-$2").toLowerCase();
}

/**
 * Render a Lucide icon by name. Drop-in replacement for lucide-solid components.
 */
export const LucideIcon: Component<LucideIconProps> = (props) => {
  const svg = createMemo(() => {
    const kebab = toKebabCase(props.name);
    const baseSvg = iconNameToSvg(kebab);
    if (!baseSvg) return "";

    // Apply custom attributes by replacing defaults in the SVG string.
    let result = baseSvg;
    const size = props.size ?? 24;
    result = result
      .replace('width="24"', `width="${size}"`)
      .replace('height="24"', `height="${size}"`);
    if (props["stroke-width"] !== undefined) {
      result = result.replace(
        'stroke-width="2"',
        `stroke-width="${props["stroke-width"]}"`,
      );
    }
    if (props.fill !== undefined) {
      result = result.replace('fill="none"', `fill="${props.fill}"`);
    }
    if (props.stroke !== undefined) {
      result = result.replace(
        'stroke="currentColor"',
        `stroke="${props.stroke}"`,
      );
    }
    return result;
  });

  // deno-lint-ignore no-explicit-any
  return (
    <span
      class={props.class}
      title={props.title}
      style={{
        display: "inline-flex",
        "align-items": "center",
        "justify-content": "center",
      }}
      innerHTML={svg()}
    />
  ) as any;
};
