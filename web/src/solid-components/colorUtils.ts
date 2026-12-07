// Utility functions for color conversions.

export type RgbTuple = [number, number, number];
export type RgbaTuple = [number, number, number, number]; // R, G, B in [0, 255], A in [0, 255].
export type HsvTuple = [number, number, number]; // H in [0, 359], S and V in [0, 100].

// Clamp RGB channel value to [0, 255]
export const clampRgb = (value: string): number =>
  Math.max(0, Math.min(255, parseInt(value, 10) || 0));

// HSV to RGB conversion
// H in [0, 360), S and V in [0, 100]
export function hsvToRgb(h: number, s: number, v: number): RgbTuple {
  // Normalize hue to 0-359 range
  h = ((h % 360) + 360) % 360;
  s /= 100;
  v /= 100;
  const c = v * s;
  const x = c * (1 - Math.abs(((h / 60) % 2) - 1));
  const m = v - c;
  let r = 0, g = 0, b = 0;

  if (h < 60) {
    r = c;
    g = x;
  } else if (h < 120) {
    r = x;
    g = c;
  } else if (h < 180) {
    g = c;
    b = x;
  } else if (h < 240) {
    g = x;
    b = c;
  } else if (h < 300) {
    r = x;
    b = c;
  } else {
    r = c;
    b = x;
  }

  return [
    Math.round((r + m) * 255),
    Math.round((g + m) * 255),
    Math.round((b + m) * 255),
  ];
}

// RGB to HSV conversion
// RGB values in [0, 255]
// Returns H in [0, 359], S and V in [0, 100]
export function rgbToHsv(r: number, g: number, b: number): HsvTuple {
  r /= 255;
  g /= 255;
  b /= 255;
  const max = Math.max(r, g, b);
  const min = Math.min(r, g, b);
  const d = max - min;
  let h = 0;
  const s = max === 0 ? 0 : d / max;

  if (max !== min) {
    switch (max) {
      case r:
        h = ((g - b) / d + (g < b ? 6 : 0)) * 60;
        break;
      case g:
        h = ((b - r) / d + 2) * 60;
        break;
      case b:
        h = ((r - g) / d + 4) * 60;
        break;
    }
  }
  return [Math.round(h) % 360, Math.round(s * 100), Math.round(max * 100)];
}

/**
 * Convert an RGB tuple to a hex color string or handle null value
 * @param color RGB tuple, string color name, or null
 * @returns A hex color string (e.g. "#ff0000"), the original string color name, or undefined for null
 */
export function toHexColor(
  color: [number, number, number] | string | null,
): string | undefined {
  // Handle null case.
  if (color === null) {
    return undefined;
  }

  // If color is an RGB tuple, convert to hex.
  if (Array.isArray(color)) {
    const [r, g, b] = color;
    return `#${r.toString(16).padStart(2, "0")}${
      g
        .toString(16)
        .padStart(2, "0")
    }${b.toString(16).padStart(2, "0")}`;
  }

  // If it's already a string, return as is.
  return color;
}

// Convert RGB tuple to rgb() string.
// Input: RGB values in [0, 255].
export function rgbToString(rgb: RgbTuple): string {
  return `rgb(${Math.round(rgb[0])}, ${Math.round(rgb[1])}, ${
    Math.round(
      rgb[2],
    )
  })`;
}

// Convert RGBA tuple to rgba() string.
// Input: RGB values in [0, 255], A in [0, 255].
// Output: CSS rgba() string with alpha in [0, 1].
export function rgbaToString(rgba: RgbaTuple): string {
  return `rgba(${Math.round(rgba[0])}, ${Math.round(rgba[1])}, ${
    Math.round(
      rgba[2],
    )
  }, ${(rgba[3] / 255).toFixed(4)})`;
}

// Parse any string to RGB tuple.
// Output: RGB values in [0, 255].
export function parseToRgb(value: string): RgbTuple | null {
  // Try to parse rgb(r, g, b) format.
  const rgbMatch = value.match(/rgb\((\d+),\s*(\d+),\s*(\d+)\)/);
  if (rgbMatch) {
    return [
      parseInt(rgbMatch[1]),
      parseInt(rgbMatch[2]),
      parseInt(rgbMatch[3]),
    ];
  }

  // Try to parse hex format (#RGB or #RRGGBB).
  const hexMatch = value.match(/^#([0-9A-Fa-f]{3}|[0-9A-Fa-f]{6})$/);
  if (hexMatch) {
    const hex = hexMatch[1];
    let r, g, b;

    if (hex.length === 3) {
      // Convert #RGB to full RGB values.
      r = parseInt(hex[0] + hex[0], 16);
      g = parseInt(hex[1] + hex[1], 16);
      b = parseInt(hex[2] + hex[2], 16);
    } else {
      // Parse #RRGGBB format.
      r = parseInt(hex.substring(0, 2), 16);
      g = parseInt(hex.substring(2, 4), 16);
      b = parseInt(hex.substring(4, 6), 16);
    }

    return [r, g, b];
  }

  return null;
}

// Parse any string to RGBA tuple.
// Output: RGB values in [0, 255], A in [0, 255].
export function parseToRgba(value: string): RgbaTuple | null {
  // Try to parse CSS `rgba(r, g, b, a)` format.
  const rgbaMatch = value.match(/rgba\((\d+),\s*(\d+),\s*(\d+),\s*([\d.]+)\)/);
  if (rgbaMatch) {
    return [
      parseInt(rgbaMatch[1]),
      parseInt(rgbaMatch[2]),
      parseInt(rgbaMatch[3]),
      Math.round(parseFloat(rgbaMatch[4]) * 255),
    ];
  }

  // Try to parse hex format (#RGB, #RGBA, #RRGGBB, or #RRGGBBAA).
  const hexMatch = value.match(/^#([0-9A-Fa-f]{3,8})$/);
  if (hexMatch) {
    const hex = hexMatch[1];
    if (hex.length === 4) {
      // Convert #RGBA to full RGBA values.
      return [
        parseInt(hex[0] + hex[0], 16),
        parseInt(hex[1] + hex[1], 16),
        parseInt(hex[2] + hex[2], 16),
        parseInt(hex[3] + hex[3], 16),
      ];
    } else if (hex.length === 8) {
      // Parse #RRGGBBAA format.
      return [
        parseInt(hex.substring(0, 2), 16),
        parseInt(hex.substring(2, 4), 16),
        parseInt(hex.substring(4, 6), 16),
        parseInt(hex.substring(6, 8), 16),
      ];
    }
  }

  // Try to parse RGB format and add default alpha.
  const rgbResult = parseToRgb(value);
  if (rgbResult) {
    return [...rgbResult, 255];
  }

  return null;
}

// Check if two RGB tuples are equal.
// Input: RGB values in [0, 255].
export function rgbEqual(a: RgbTuple, b: RgbTuple): boolean {
  return a[0] === b[0] && a[1] === b[1] && a[2] === b[2];
}

// Check if two RGBA tuples are equal.
// Input: RGB values in [0, 255], A in [0, 255].
export function rgbaEqual(a: RgbaTuple, b: RgbaTuple): boolean {
  return a[0] === b[0] && a[1] === b[1] && a[2] === b[2] && a[3] === b[3];
}

// Convert RGB tuple to hex color string.
// Input: RGB values in [0, 255].
// Output: hex string like "#ff0000"
export function rgbToHex(rgb: RgbTuple): string {
  return `#${rgb[0].toString(16).padStart(2, "0")}${
    rgb[1].toString(16).padStart(2, "0")
  }${rgb[2].toString(16).padStart(2, "0")}`;
}

// Convert RGBA tuple to hex color string (without alpha).
// Input: RGB values in [0, 255], A in [0, 255].
// Output: hex string like "#ff0000"
export function rgbaToHex(rgba: RgbaTuple): string {
  const r = Math.round(rgba[0]).toString(16).padStart(2, "0");
  const g = Math.round(rgba[1]).toString(16).padStart(2, "0");
  const b = Math.round(rgba[2]).toString(16).padStart(2, "0");
  const a = Math.round(rgba[3]).toString(16).padStart(2, "0");
  return `#${r}${g}${b}${a}`;
}

// Convert hex color string to RGB tuple.
// Input: hex string like "#ff0000" or "#f00"
// Output: RGB values in [0, 255]
export function hexToRgb(hex: string): RgbTuple | null {
  const result = parseToRgb(hex);
  return result;
}

// Convert hex color string to RGBA tuple (with full alpha).
// Input: hex string like "#ff0000" or "#f00"
// Output: RGBA values with RGB in [0, 255] and A = 255
export function hexToRgba(hex: string): RgbaTuple | null {
  const rgb = parseToRgb(hex);
  if (rgb) {
    return [...rgb, 255];
  }
  return null;
}
