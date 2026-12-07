/**
 * Visualization Theme Token Values
 *
 * Default tokens for 3D visualization elements.
 * These apply to both light and dark modes by default,
 * but can be customized independently.
 */

import type { VisualizationTokens } from "../types.ts";
import { primitiveColors } from "../primitives/colors.ts";

// Light mode visualization defaults
export const lightVizTheme: VisualizationTokens = {
  mesh: {
    default: primitiveColors.blue[500],
    selected: primitiveColors.yellow[400],
    hovered: primitiveColors.blue[300],
    wireframe: primitiveColors.gray[600],
  },
  point: {
    default: primitiveColors.green[500],
    selected: primitiveColors.yellow[400],
    trajectory: primitiveColors.orange[500],
  },
  axis: {
    x: "#ff4444", // Red - X axis convention
    y: "#44ff44", // Green - Y axis convention
    z: "#4444ff", // Blue - Z axis convention
  },
  grid: {
    major: primitiveColors.gray[400],
    minor: primitiveColors.gray[300],
    background: primitiveColors.transparent,
  },
  light: {
    main: primitiveColors.white,
    ambient: primitiveColors.gray[200],
  },
  label: {
    text: primitiveColors.black,
    background: "rgba(255, 255, 255, 0.85)",
  },
};

// Dark mode visualization defaults
export const darkVizTheme: VisualizationTokens = {
  mesh: {
    default: primitiveColors.blue[400],
    selected: primitiveColors.yellow[300],
    hovered: primitiveColors.blue[200],
    wireframe: primitiveColors.gray[400],
  },
  point: {
    default: primitiveColors.green[400],
    selected: primitiveColors.yellow[300],
    trajectory: primitiveColors.orange[400],
  },
  axis: {
    x: "#ff6666", // Brighter red for dark mode
    y: "#66ff66", // Brighter green for dark mode
    z: "#6666ff", // Brighter blue for dark mode
  },
  grid: {
    major: primitiveColors.gray[600],
    minor: primitiveColors.gray[700],
    background: primitiveColors.transparent,
  },
  light: {
    main: primitiveColors.white,
    ambient: primitiveColors.gray[700],
  },
  label: {
    text: primitiveColors.white,
    background: "rgba(0, 0, 0, 0.85)",
  },
};
