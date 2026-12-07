/**
 * Layout Tokens
 *
 * Fixed layout tokens that do not vary by theme mode.
 * Includes spacing, typography, radius, shadow, motion, and z-index.
 */

export const layoutTokens = {
  spacing: {
    xxs: "0.125rem", // 2px - extra tight
    xs: "0.25rem", // 4px - tight
    sm: "0.5rem", // 8px - compact
    md: "1rem", // 16px - normal
    lg: "1.5rem", // 24px - large
    xl: "2rem", // 32px - extra large
    xxl: "3rem", // 48px - huge
  },
  typography: {
    fontFamily: {
      sans:
        '"Inter", -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif',
      mono: '"JetBrains Mono", "Fira Code", "SF Mono", Consolas, monospace',
    },
    fontSize: {
      xs: "0.625rem", // 10px - tiny text, log output, status indicators
      sm: "0.6875rem", // 11px - ultra small text, labels, captions
      md: "0.75rem", // 12px - default UI text, inputs, buttons
      lg: "0.8125rem", // 13px - larger text, headings
      xl: "0.875rem", // 14px - dialog titles, emphasis text
    },
    fontWeight: {
      normal: "400",
      medium: "500",
      semibold: "600",
      bold: "700",
    },
    lineHeight: {
      tight: "1.2",
      normal: "1.35", // Tighter for compact UI (was 1.5)
      relaxed: "1.5",
    },
  },
  radius: {
    none: "0",
    xs: "0.125rem", // 2px
    sm: "0.25rem", // 4px
    md: "0.5rem", // 8px
    lg: "1rem", // 16px
    xl: "1.5rem", // 24px
    full: "9999px",
  },
  shadow: {
    none: "none",
    sm: "0 1px 2px 0 rgba(0, 0, 0, 0.05)",
    md: "0 4px 6px -1px rgba(0, 0, 0, 0.1), 0 2px 4px -1px rgba(0, 0, 0, 0.06)",
    lg:
      "0 10px 15px -3px rgba(0, 0, 0, 0.1), 0 4px 6px -2px rgba(0, 0, 0, 0.05)",
    xl:
      "0 20px 25px -5px rgba(0, 0, 0, 0.1), 0 10px 10px -5px rgba(0, 0, 0, 0.04)",
    // Component-specific shadows
    panel: "0.1em 0 1em 0 rgba(0, 0, 0, 0.1)",
    dropdown: "0 4px 12px rgba(0, 0, 0, 0.15)",
    slider: "0 1px 3px rgba(0, 0, 0, 0.3)",
    sliderPopover: "0 2px 8px rgba(0, 0, 0, 0.25)",
    notification: "0 4px 12px rgba(0, 0, 0, 0.15)",
    colorSwatch: "inset 0 0 0 1px rgba(0, 0, 0, 0.1)",
  },
  overlay: {
    dark: "rgba(0, 0, 0, 0.6)",
    medium: "rgba(0, 0, 0, 0.4)",
    light: "rgba(255, 255, 255, 0.1)",
    subtle: "rgba(0, 0, 0, 0.1)",
  },
  error: {
    background: "rgba(255, 0, 0, 0.1)",
  },
  panel: {
    menuMinWidth: "160px",
    menuMinWidthWide: "220px",
    floatingMaxWidth: "800px",
    modalMaxWidth: "90%",
  },
  opacity: {
    disabled: "0.5", // Standard disabled state opacity
    dimmed: "0.5",
    muted: "0.3",
    subtle: "0.7",
  },
  motion: {
    fast: "100ms",
    normal: "200ms",
    slow: "300ms",
  },
  zIndex: {
    base: "1",
    // UI chrome layers (panels, resize handles, Three.js canvas overlays)
    // Live below all overlay surfaces so they never pierce popups or modals.
    sticky: "200",
    // Dropdowns / context menus — above chrome, below dialogs
    dropdown: "1000",
    // Server-side modals (ViserDialog / ViserModal) and the CodeEditorDialog
    // overlay use the Kobalte Dialog portal; Kobalte itself forces 9999+, so
    // keep our named token above chrome but below notification/tooltip.
    modal: "2000",
    // Popovers (color swatches, date-pickers) sit above modals so they are
    // usable inside a dialog body.
    popover: "3000",
    // Notifications always float above everything except the tooltip.
    notification: "9000",
    // Tooltips must be the topmost layer — nothing should cover a tooltip.
    tooltip: "9500",
    // Generic full-screen overlay backdrop (CodeEditorDialog, drag handles).
    overlay: "2000",
  },
} as const;

export type LayoutTokens = typeof layoutTokens;
