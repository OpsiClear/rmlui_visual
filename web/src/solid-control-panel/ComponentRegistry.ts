/**
 * Component Registry for GUI Components
 *
 * Centralizes component imports and type-to-component mapping.
 * Follows Open/Closed principle - extend by adding entries, not modifying switch statements.
 */

import type { Component } from "solid-js";
import type { GuiComponentMessage } from "../WebsocketMessages.ts";

// Component imports
import ButtonComponent from "../solid-components/Button.tsx";
import SliderComponent from "../solid-components/Slider.tsx";
import NumberInputComponent from "../solid-components/NumberInput.tsx";
import TextInputComponent from "../solid-components/TextInput.tsx";
import CheckboxComponent from "../solid-components/Checkbox.tsx";
import {
  Vector2Component,
  Vector3Component,
} from "../solid-components/Vector.tsx";
import DropdownComponent from "../solid-components/Dropdown.tsx";
import { RgbaComponent, RgbComponent } from "../solid-components/Color.tsx";
import ButtonGroupComponent from "../solid-components/ButtonGroup.tsx";
import MarkdownComponent from "../solid-components/Markdown.tsx";
import PlotlyComponent from "../solid-components/PlotlyComponent.tsx";
import UplotComponent from "../solid-components/UplotComponent.tsx";
import TabGroupComponent from "../solid-components/TabGroup.tsx";
import FolderComponent from "../solid-components/Folder.tsx";
import MultiSliderComponent from "../solid-components/MultiSlider.tsx";
import UploadButtonComponent from "../solid-components/UploadButton.tsx";
import ProgressBarComponent from "../solid-components/ProgressBar.tsx";
import ImageComponent from "../solid-components/Image.tsx";
import HtmlComponent from "../solid-components/Html.tsx";
import ToggleButtonComponent from "../solid-components/ToggleButton.tsx";
import ListComponent from "../solid-components/List.tsx";
import TableComponent from "../solid-components/Table.tsx";
import RadioComponent from "../solid-components/Radio.tsx";
import DatePickerComponent from "../solid-components/DatePicker.tsx";
import TreeComponent from "../solid-components/Tree.tsx";
import MenuComponent from "../solid-components/Menu.tsx";
import ActivityBarItemComponent from "../solid-components/ActivityBarItem.tsx";
import LabelComponent from "../solid-components/Label.tsx";
import StatusItemComponent from "../solid-components/StatusItem.tsx";
import FileBrowserComponent from "../solid-components/FileBrowser.tsx";
import SeparatorComponent from "../solid-components/Separator.tsx";
import LogComponent from "../solid-components/Log.tsx";
import ToolbarContainerComponent from "../solid-components/ToolbarContainer.tsx";
import ToolbarIconButtonComponent from "../solid-components/ToolbarIconButton.tsx";
import ToolbarSeparatorComponent from "../solid-components/ToolbarSeparator.tsx";
import ToolbarDropdownComponent from "../solid-components/ToolbarDropdown.tsx";

// Type for all GUI component message types
export type GuiComponentType = GuiComponentMessage["type"];

// Component registry - maps message types to components
// Using Record for type safety and extensibility
// deno-lint-ignore no-explicit-any
const componentRegistry: Partial<Record<GuiComponentType, Component<any>>> = {
  GuiButtonMessage: ButtonComponent,
  GuiSliderMessage: SliderComponent,
  GuiNumberMessage: NumberInputComponent,
  GuiTextMessage: TextInputComponent,
  GuiCheckboxMessage: CheckboxComponent,
  GuiVector2Message: Vector2Component,
  GuiVector3Message: Vector3Component,
  GuiDropdownMessage: DropdownComponent,
  GuiRgbMessage: RgbComponent,
  GuiRgbaMessage: RgbaComponent,
  GuiButtonGroupMessage: ButtonGroupComponent,
  GuiMarkdownMessage: MarkdownComponent,
  GuiPlotlyMessage: PlotlyComponent,
  GuiUplotMessage: UplotComponent,
  GuiTabGroupMessage: TabGroupComponent,
  GuiMultiSliderMessage: MultiSliderComponent,
  GuiUploadButtonMessage: UploadButtonComponent,
  GuiProgressBarMessage: ProgressBarComponent,
  GuiImageMessage: ImageComponent,
  GuiHtmlMessage: HtmlComponent,
  GuiToggleButtonMessage: ToggleButtonComponent,
  GuiListMessage: ListComponent,
  GuiTableMessage: TableComponent,
  GuiRadioMessage: RadioComponent,
  GuiDateMessage: DatePickerComponent,
  GuiTreeMessage: TreeComponent,
  GuiMenuMessage: MenuComponent,
  GuiActivityBarItemMessage: ActivityBarItemComponent,
  GuiLabelMessage: LabelComponent,
  GuiStatusMessage: StatusItemComponent,
  GuiFileBrowserMessage: FileBrowserComponent,
  GuiSeparatorMessage: SeparatorComponent,
  GuiLogMessage: LogComponent,
  // Toolbar system
  GuiToolbarContainerMessage: ToolbarContainerComponent,
  GuiToolbarIconButtonMessage: ToolbarIconButtonComponent,
  GuiToolbarSeparatorMessage: ToolbarSeparatorComponent,
  GuiToolbarDropdownMessage: ToolbarDropdownComponent,
};

// Special components that need custom handling
export const specialComponents = {
  // FolderComponent needs nextGuiUuid prop
  GuiFolderMessage: FolderComponent,
  // ToolbarButtonMessage is handled by toolbar store, returns null
  GuiToolbarButtonMessage: null,
} as const;

/**
 * Get the component for a given message type.
 * Returns undefined if no component is registered.
 */
// deno-lint-ignore no-explicit-any
export function getComponent(type: string): Component<any> | undefined {
  return componentRegistry[type as GuiComponentType];
}

/**
 * Check if a type requires special handling.
 */
export function isSpecialComponent(type: string): boolean {
  return type in specialComponents;
}

/**
 * Get the folder component (needs special props).
 */
export function getFolderComponent() {
  return specialComponents.GuiFolderMessage;
}

/**
 * Check if a type is registered (including special components).
 */
export function isRegisteredType(type: string): boolean {
  return type in componentRegistry || type in specialComponents;
}

// Re-export FolderComponent for use in Generated.tsx
export { FolderComponent };
