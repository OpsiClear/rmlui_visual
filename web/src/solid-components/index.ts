/**
 * SolidJS UI Components Index
 *
 * This file exports PUBLIC components - reusable UI primitives with clean,
 * context-free APIs that can be used outside the viser GUI system.
 *
 * INTERNAL components (not exported here) include:
 * - PropertyInput.tsx - Scene tree property editor widgets
 * - ShareModal.tsx - Viser-specific URL sharing dialog
 * - ThemeBrowserDialog.tsx - VS Code theme browser
 * - NotificationContainer.tsx - Global notification system
 * - QRCode.tsx - QR code generator (used by ShareModal)
 *
 * Note: Some exported components (Folder, RgbComponent, etc.) depend on
 * GuiComponentContext and are designed for use within the viser GUI system.
 */

// Common utilities and wrappers
export * from "./common.tsx";
export * from "./colorUtils.ts";

// ============================================================================
// PURE UI PRIMITIVES (No viser context dependencies)
// ============================================================================

// Basic input components
export { default as Button } from "./Button.tsx";
export { default as ButtonGroup } from "./ButtonGroup.tsx";
export { default as Checkbox } from "./Checkbox.tsx";
export { default as ToggleButton } from "./ToggleButton.tsx";
export { default as Radio } from "./Radio.tsx";

// Text/number input components
export { default as TextInput } from "./TextInput.tsx";
export { default as NumberInput } from "./NumberInput.tsx";
export { default as Slider } from "./Slider.tsx";
export { default as MultiSlider } from "./MultiSlider.tsx";
// Note: MultiSliderComponent.tsx contains the raw UI component (used internally)

// Color picker - pure component with value/onChange API
export { ColorSwatch } from "./ColorSwatch.tsx";

// Selection components
export { default as Dropdown } from "./Dropdown.tsx";
export { default as DatePicker } from "./DatePicker.tsx";
export { default as UploadButton } from "./UploadButton.tsx";

// Container/structure components
export { default as TabGroup } from "./TabGroup.tsx";
export { default as Tree } from "./Tree.tsx";
export { default as List } from "./List.tsx";

// Display components
export { default as Label } from "./Label.tsx";
export { default as Image } from "./Image.tsx";
export { default as Markdown } from "./Markdown.tsx";
export { default as Html } from "./Html.tsx";
export { default as ProgressBar } from "./ProgressBar.tsx";
export { default as StatusItem } from "./StatusItem.tsx";

// Dialog primitive - generic compound component
export { ViserDialog } from "./ViserDialog.tsx";

// Chart components
export { default as PlotlyComponent } from "./PlotlyComponent.tsx";
export { default as UplotComponent } from "./UplotComponent.tsx";

// ============================================================================
// GUI SYSTEM COMPONENTS (Depend on GuiComponentContext)
// These work within the viser GUI rendering system
// ============================================================================

// Color input with GUI context integration
export { RgbaComponent, RgbComponent } from "./Color.tsx";

// Container that renders child GUI components
export { default as Folder } from "./Folder.tsx";

// Vector inputs with GUI context
export { Vector2Component, Vector3Component } from "./Vector.tsx";

// Menu and activity bar (GUI system specific)
export { default as Menu } from "./Menu.tsx";
export { default as ActivityBarItem } from "./ActivityBarItem.tsx";
export { default as Table } from "./Table.tsx";

// Toolbar system
export { default as ToolbarContainer } from "./ToolbarContainer.tsx";
export { default as ToolbarIconButton } from "./ToolbarIconButton.tsx";
export { default as ToolbarSeparator } from "./ToolbarSeparator.tsx";
export { default as ToolbarDropdown } from "./ToolbarDropdown.tsx";

// File browser with tree-based navigation
export { default as FileBrowser } from "./FileBrowser.tsx";
export { FileIcon } from "./FileIcon.tsx";

// Code editing components
export { MonacoEditor } from "./MonacoEditor.tsx";
export { CodeEditorDialog } from "./CodeEditorDialog.tsx";
