/**
 * Theme Contract Definition
 *
 * Uses vanilla-extract's createThemeContract to define CSS variable structure.
 * These contracts are generated at build time but values are set at runtime.
 *
 * CSS Variable naming: --viser-{category}-{element}-{variant}
 */

import { createThemeContract } from "@vanilla-extract/css";

// =============================================================================
// Visualization Theme Contract (3D)
// =============================================================================

export const vizContract = createThemeContract({
  mesh: {
    default: null,
    selected: null,
    hovered: null,
    wireframe: null,
  },
  point: {
    default: null,
    selected: null,
    trajectory: null,
  },
  axis: {
    x: null,
    y: null,
    z: null,
  },
  grid: {
    major: null,
    minor: null,
    background: null,
  },
  light: {
    main: null,
    ambient: null,
  },
  label: {
    text: null,
    background: null,
  },
});

// =============================================================================
// Type Exports
// =============================================================================

export type VizContractType = typeof vizContract;
