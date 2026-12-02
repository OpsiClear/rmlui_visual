/**
 * Style Constants for SolidJS Components
 *
 * This file provides CSS variable aliases for VS Code theme tokens.
 * Colors come from VS Code theme (--vscode-*), layout from viser tokens (--viser-*).
 *
 * IMPORTANT: This file should NOT duplicate values from layoutTokens.ts or componentTokens.ts.
 * Those are applied as CSS variables by ThemeProvider.tsx.
 */

// Color tokens - aliases for VS Code CSS variables
export const COLORS = {
  // Primary colors (VS Code button)
  primary: "var(--vscode-button-background)",
  primaryHover: "var(--vscode-button-hoverBackground)",
  primaryLight: "var(--vscode-list-inactiveSelectionBackground)",
  primaryLightHover: "var(--vscode-list-hoverBackground)",

  // Background colors
  body: "var(--vscode-editor-background)",
  white: "var(--vscode-input-background)",

  // Text colors
  text: "var(--vscode-foreground)",
  textDimmed: "var(--vscode-descriptionForeground)",
  textWhite: "#ffffff",
  textBlack: "#000000",

  // Border colors (with High Contrast support)
  border:
    "var(--vscode-contrastBorder, var(--vscode-editorWidget-border, transparent))",
  borderGray4: "var(--vscode-editorWidget-border)",

  // State colors
  hoverBg: "var(--vscode-list-hoverBackground)",
  selectedBg: "var(--vscode-list-activeSelectionBackground)",
  selectedText: "#ffffff",

  // Gray scale - mapped to VS Code semantic colors
  gray0: "var(--vscode-editor-background)",
  gray1: "var(--vscode-button-secondaryBackground)",
  gray2: "var(--vscode-input-background)",
  gray3: "var(--vscode-editorWidget-border)",
  gray4: "var(--vscode-editorWidget-border)",
  gray5: "var(--vscode-disabledForeground)",
  gray6: "var(--vscode-foreground)",
  gray7: "var(--vscode-sideBar-background)",
  gray8: "var(--vscode-sideBar-background)",
  gray9: "var(--vscode-sideBar-background)",

  // Blue scale - mapped to VS Code button/selection colors
  blue1: "var(--vscode-list-inactiveSelectionBackground)",
  blue6: "var(--vscode-button-background)",
  blue8: "var(--vscode-button-background)",
  blue9: "var(--vscode-button-background)",

  // Notification color palette (hardcoded for consistent notification styling)
  red5: "var(--vscode-errorForeground)",
  red6: "var(--vscode-errorForeground)",
  pink6: "var(--viser-color-pink, #e64980)",
  grape6: "var(--viser-color-grape, #be4bdb)",
  violet6: "var(--viser-color-violet, #7950f2)",
  indigo6: "var(--viser-color-indigo, #4c6ef5)",
  cyan6: "var(--viser-color-cyan, #15aabf)",
  green6: "var(--viser-color-green, var(--vscode-testing-iconPassed))",
  yellow6: "var(--viser-color-yellow, #fab005)",
  lime6: "var(--viser-color-lime, #82c91e)",
  orange6: "var(--viser-color-orange, #fd7e14)",
  teal6: "var(--viser-color-teal, #12b886)",

  // Dark mode specific
  dark4: "var(--vscode-sideBar-background)",
  dark5: "var(--vscode-sideBar-background)",
  dark6: "var(--vscode-editor-background)",

  // Primary color alpha variants
  primaryAlpha10:
    "color-mix(in srgb, var(--vscode-button-background) 10%, transparent)",
  primaryAlpha15:
    "color-mix(in srgb, var(--vscode-button-background) 15%, transparent)",
  primaryAlpha20:
    "color-mix(in srgb, var(--vscode-button-background) 20%, transparent)",
  primaryAlpha25:
    "color-mix(in srgb, var(--vscode-button-background) 25%, transparent)",
  primaryAlpha40:
    "color-mix(in srgb, var(--vscode-button-background) 40%, transparent)",

  // QR code colors (hardcoded for scanner compatibility)
  qrCodeForeground: "#000000",
  qrCodeBackground: "#ffffff",
  qrCodeBackgroundTransparent: "rgba(0,0,0,0)",

  // Mac window colors (hardcoded to match macOS chrome)
  macRedButton: "#ff5f57",
  macYellowButton: "#febc2e",
  macGreenButton: "#28c840",
  macTitlebarBg: "#f6f6f6",
  macBorderColor: "rgba(0, 0, 0, 0.2)",
  macSeparatorColor: "rgba(0, 0, 0, 0.075)",

  // Overlay colors
  whiteAlpha10: "rgba(255, 255, 255, 0.1)",
  whiteAlpha90: "rgba(255, 255, 255, 0.9)",
} as const;

// Size tokens - references to CSS variables from layoutTokens/componentTokens
export const SIZES = {
  // Border radius (from layoutTokens)
  radiusXs: "var(--viser-radius-xs)",
  radiusSm: "var(--viser-radius-sm)",
  radiusMd: "var(--viser-radius-md)",
  radiusLg: "var(--viser-radius-lg)",
  radiusDefault: "var(--viser-radius-sm)",
  radiusCircle: "50%",
  radiusFull: "9999px",
  radiusNone: "0",

  // Font sizes (from layoutTokens)
  fontXs: "var(--viser-typography-fontSize-sm)",
  fontSm: "var(--viser-typography-fontSize-sm)",
  fontMd: "var(--viser-typography-fontSize-md)",
  fontLg: "var(--viser-typography-fontSize-lg)",

  // Spacing (matches layoutTokens 7-value scale)
  spacingXxs: "0.125rem", // 2px
  spacingXs: "0.25rem", // 4px
  spacingSm: "0.5rem", // 8px
  spacingMd: "1rem", // 16px
  spacingLg: "1.5rem", // 24px
  spacingXl: "2rem", // 32px
  // Icon sizes
  iconSizeTiny: "14px",
  iconSizeSm: "1rem",
  iconSizeMd: "1.125rem",
  iconSizeLg: "1.25rem",

  // Toolbar sizes (from componentTokens)
  toolbarIconSize: "var(--viser-component-toolbar-iconSize)",
  toolbarButtonSize: "var(--viser-component-toolbar-buttonSize)",
  toolbarButtonPadding: "var(--viser-component-toolbar-buttonPadding)",

  // Line heights
  lineHeightNormal: "1.5em",

  // Font weights
  fontWeightBold: "500",

  // Stroke widths
  strokeWidthNormal: "2",
} as const;

// Spacing for positioned elements
export const SPACING = {
  notificationTop: "1.25rem",
  notificationRight: "1.25rem",
} as const;

// Shared label font style for menus, toolbar buttons, and panel headers
export const LABEL_FONT_STYLE = {
  "font-size": "var(--viser-typography-fontSize-sm)",
  "font-weight": "var(--viser-typography-fontWeight-medium)",
  "letter-spacing": "var(--viser-component-typography-letterSpacingTight)",
} as const;

// Interactive element styles
export const INTERACTIVE_STYLES = {
  // Cursor states
  pointer: "pointer",
  notAllowed: "not-allowed",
  default: "default",

  // Opacity states
  fullOpacity: "1",

  // Transitions
  transition: "all 150ms ease",
  transitionBg: "background-color 150ms ease",
  transitionBorder: "border-color 150ms ease",

  // Animations
  animationPulse: "pulse 1.5s ease-in-out infinite",
  animationSlideIn: "slideIn 0.3s ease-out",
  animationSpin: "spin 0.6s linear infinite",

  // Background blur
  backdropBlur: "blur(4px)",
} as const;

// Shadow tokens - references to CSS variables from layoutTokens
export const SHADOWS = {
  none: "var(--viser-shadow-none)",
  sm: "var(--viser-shadow-sm)",
  md: "var(--viser-shadow-md)",
  lg: "var(--viser-shadow-lg)",
  xl: "var(--viser-shadow-xl)",
  panel: "var(--viser-shadow-panel)",
  dropdown: "var(--viser-shadow-dropdown)",
  slider: "var(--viser-shadow-slider)",
  sliderPopover: "var(--viser-shadow-sliderPopover)",
  notification: "var(--viser-shadow-notification)",
  colorSwatch: "var(--viser-shadow-colorSwatch)",
} as const;

// Tree component tokens - references to CSS variables from componentTokens
// Uses expanderSize/indentWidth from tokens with reasonable fallbacks
export const TREE = {
  rowPadding: "var(--viser-spacing-xs, 4px)",
  rowGap: "var(--viser-spacing-xxs, 2px)",
  indentWidth: "var(--viser-component-tree-indentWidth, 1rem)",
  expansionIconSize: "var(--viser-component-tree-expanderSize, 1rem)",
  actionIconSize: "var(--viser-component-tree-expanderSize, 1rem)",
  checkboxSize: "14px",
} as const;

// Slider component tokens
export const SLIDER = {
  trackHeight: "var(--viser-component-slider-trackHeight)",
  thumbWidth: "var(--viser-component-slider-thumbWidth)",
  thumbHeight: "var(--viser-component-slider-thumbHeight)",
  thumbRadius: "var(--viser-component-slider-thumbRadius)",
  inlineInputWidth: "var(--viser-component-slider-inlineInputWidth)",
  inlineInputHeight: "var(--viser-component-slider-inlineInputHeight)",
  inlineInputFontSize: "var(--viser-component-slider-inlineInputFontSize)",
  markFontSize: "var(--viser-component-slider-markFontSize)",
} as const;

// Color picker tokens
export const COLOR_PICKER = {
  width: "var(--viser-component-colorPicker-width)",
  widthRgba: "var(--viser-component-colorPicker-widthRgba)",
  saturationHeight: "var(--viser-component-colorPicker-saturationHeight)",
  barWidth: "var(--viser-component-colorPicker-barWidth)",
  thumbSize: "var(--viser-component-colorPicker-thumbSize)",
  thumbBorder: "var(--viser-component-colorPicker-thumbBorder)",
  inputWidth: "var(--viser-component-colorPicker-inputWidth)",
  inputWidthRgba: "var(--viser-component-colorPicker-inputWidthRgba)",
} as const;

// Progress bar tokens
export const PROGRESS_BAR = {
  height: "var(--viser-component-progressBar-height)",
  borderRadius: "var(--viser-component-progressBar-borderRadius)",
} as const;

// Table tokens
export const TABLE = {
  maxHeight: "var(--viser-component-table-maxHeight)",
  letterSpacing: "var(--viser-component-table-letterSpacing)",
} as const;

// List tokens
export const LIST = {
  maxHeight: "var(--viser-component-list-maxHeight)",
  buttonHeight: "var(--viser-component-list-buttonHeight)",
} as const;

// Status bar tokens
export const STATUS_BAR = {
  height: "var(--viser-component-statusBar-height)",
  iconSize: "var(--viser-component-statusBar-iconSize)",
  dotSize: "var(--viser-component-statusBar-dotSize)",
} as const;

// Toolbar panel tokens (full-width bar below top panel)
export const TOOLBAR_PANEL = {
  height: "var(--viser-component-toolbarPanel-height)",
  padding: "var(--viser-component-toolbarPanel-padding)",
} as const;

// Playback controls tokens
export const PLAYBACK = {
  controlsWidth: "var(--viser-component-playback-controlsWidth)",
  progressHeight: "var(--viser-component-playback-progressHeight)",
  numberInputWidth: "var(--viser-component-playback-numberInputWidth)",
  speedSelectorWidth: "var(--viser-component-playback-speedSelectorWidth)",
  thumbSize: "var(--viser-component-playback-thumbSize)",
} as const;

// Typography tokens
export const TYPOGRAPHY = {
  letterSpacingTight: "var(--viser-component-typography-letterSpacingTight)",
  letterSpacingCompact:
    "var(--viser-component-typography-letterSpacingCompact)",
} as const;

// Props editor tokens (scene tree node properties popover)
export const PROPS_EDITOR = {
  width: "var(--viser-component-propsEditor-width)",
  labelWidth: "var(--viser-component-propsEditor-labelWidth)",
  maxHeight: "var(--viser-component-propsEditor-maxHeight)",
} as const;
