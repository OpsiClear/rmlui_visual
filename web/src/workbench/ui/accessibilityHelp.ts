import { message, t } from "../locale.ts";
import type { HelpShortcutRow } from "./helpDialog.ts";

export const accessibilityCommands = {
  help: { id: "local.accessibilityHelp", title: message("Accessibility Help"), shortcut: "Alt+F1" },
  view: { id: "local.accessibleView", title: message("Open Accessible View"), shortcut: "Alt+F2" },
  hover: { id: "local.lockHover", title: message("Lock and Focus Hover"), shortcut: "Ctrl+F1" },
};

export type ShortcutLabel = (id: string, defaultLabel?: string) => string | undefined;

export function accessibilityRows(shortcut?: ShortcutLabel): HelpShortcutRow[] {
  const { help, view, hover } = accessibilityCommands;
  const key = (command: { id: string; shortcut: string }) => shortcut
    ? shortcut(command.id, command.shortcut) ?? t("Unassigned")
    : command.shortcut;
  return [
    { keys: key(help), action: t("Accessibility Help for the focused region") },
    { keys: key(view), action: t("Read hover text, recent notifications and progress in Accessible View") },
    { keys: key(hover), action: t("Lock the hover and focus its actions") },
  ];
}

interface Guide {
  selector: string;
  name: string;
  navigation: string;
  actions: string;
  leave?: string;
}

const tab = message("Tab and Shift+Tab move between controls.");
const activate = message("Press Enter or Space on a button to activate it.");
const dismiss = message("Escape closes this surface and returns focus.");
const rows = message("Up and Down move between items. Home and End jump to the first and last items.");
const guides: Guide[] = [
  {
    selector: ".workbench-locked-hover", name: message("Locked hover"), navigation: tab,
    actions: message("Open the text in Accessible View or close the hover."), leave: dismiss,
  },
  {
    selector: ".workbench-reader", name: message("Accessible View"),
    navigation: message("Use arrows, Home, End and Page Up or Page Down to read the text."),
    actions: message("Hold Shift to select text for copying."), leave: dismiss,
  },
  {
    selector: '.workbench-quick-pick-results[role="menu"]', name: message("Menu"),
    navigation: rows, actions: message("Enter or Space runs the selected command."), leave: dismiss,
  },
  {
    selector: ".workbench-quick-pick", name: message("Quick Input"),
    navigation: message("Type to filter. Up and Down move through available results. Ctrl+Home and Ctrl+End jump to the first and last."),
    actions: message("Enter accepts the selected result."), leave: dismiss,
  },
  {
    selector: '.workbench-menu, [role="menu"]', name: message("Menu"), navigation: rows,
    actions: message("Enter or Space runs the focused item. In a command menu, type the start of a label to move to it."),
    leave: dismiss,
  },
  {
    selector: ".workbench-notification-center", name: message("Notification Center"), navigation: tab,
    actions: message("Run a notification action, clear entries or toggle Do Not Disturb."), leave: dismiss,
  },
  {
    selector: '.rvis-dialog-content, [role="dialog"], [role="alertdialog"]', name: message("Dialog"),
    navigation: tab, actions: activate, leave: dismiss,
  },
  {
    selector: ".workbench-toast", name: message("Notification"), navigation: tab,
    actions: message("Activate the available action or close button. Review expired messages in Notification Center."),
    leave: message("Tab moves out of the notification. Escape dismisses a closable notification."),
  },
  {
    selector: '.workbench-sash, [role="separator"]', name: message("Resize handle"),
    navigation: tab, actions: message("Use the arrow keys across the divider to resize. Hold Shift for smaller steps."),
  },
  {
    selector: '.wb-table, [role="grid"]', name: message("Table"),
    navigation: message("Tab through the filter, grid and headers. Up, Down, Page Up, Page Down, Home and End navigate rows. In the grid, Left and Right scroll columns. Ctrl+Left or Ctrl+Right jumps to the first or last column."),
    actions: message("Type in the filter; Escape clears it. Enter sorts a sortable header. Left and Right resize a header; hold Shift for fine steps. Home resets its width."),
  },
  {
    selector: ".wb-agent-confirm", name: message("Dangerously skip permissions"), navigation: tab,
    actions: message("Enable without prompts allows current and future eligible tools to run without review for every client in this session."),
    leave: message("Escape cancels and returns to Tool access."),
  },
  {
    selector: ".wb-agent-permissions", name: message("Tool permissions"), navigation: tab,
    actions: message("Set access for all tools or choose a tool and change its permission. Changes apply to this session only."),
    leave: message("Escape returns to chat without stopping a request."),
  },
  {
    selector: ".wb-agent", name: message("Assistant"), navigation: tab,
    actions: message("Enter sends your message. Shift+Enter inserts a new line. Escape stops a request. Review the arguments before approving once, allowing a tool for the session or rejecting a request."),
  },
  {
    selector: ".wb-jobs", name: message("Jobs"), navigation: tab,
    actions: message("Cancel a running job when allowed or dismiss a finished job. Accessible View reads progress and errors."),
  },
  {
    selector: '[role="tree"]', name: message("Tree"), navigation: rows,
    actions: message("Left and Right collapse or expand branches and move between parent and child. Enter or Space selects an item."),
  },
  {
    selector: '[role="listbox"]', name: message("List"), navigation: rows,
    actions: message("Enter or Space selects the focused item."),
  },
  {
    selector: ".workbench-editor-tabs, .workbench-editor-tab-strip", name: message("Editor tabs"),
    navigation: message("Left and Right switch tabs. Home and End move to the first and last tabs."),
    actions: message("Shift+F10 opens the tab menu for pinning, moving and splitting. Delete closes a closable tab."),
  },
  {
    selector: '[role="tablist"]', name: message("Tabs"),
    navigation: message("Left and Right switch tabs. Home and End move to the first and last tabs."),
    actions: message("Enter or Space activates the focused tab."),
  },
  {
    selector: ".workbench-activity-utilities", name: message("Activity Bar"),
    navigation: tab, actions: activate,
  },
  {
    selector: ".workbench-activity-bar", name: message("Activity Bar"),
    navigation: message("Use Up and Down on a side rail or Left and Right on a horizontal bar. Home and End jump to the first and last destinations."),
    actions: message("Enter or Space opens a destination. Activating the current destination again hides the Primary Side Bar."),
  },
  {
    selector: ".workbench-status-bar", name: message("Status Bar"),
    navigation: message("Left and Right move between actions. Home and End jump to the first and last actions."),
    actions: message("Enter activates an item, including Notification Center. Shift+F10 customizes visible items."),
  },
  {
    selector: ".workbench-menubar", name: message("Menu bar"),
    navigation: message("Left and Right move between menus."), actions: message("Enter, Up or Down opens a menu."),
  },
  {
    selector: ".workbench-titlebar", name: message("Title Bar"), navigation: tab,
    actions: message("Enter activates a command, opens a menu or toggles a layout control."),
  },
  {
    selector: ".rvis-viewport2d", name: message("2D viewport"), navigation: tab,
    actions: message("Use the viewport tools to choose an interaction. More tools lists commands that do not fit."),
  },
  {
    selector: ".rvis-viewport3d", name: message("3D viewport"), navigation: tab,
    actions: message("Arrow keys orbit; plus and minus zoom the camera. With a visible timeline, Left and Right step frames instead."),
  },
  {
    selector: ".workbench-sidebar", name: message("Side Bar"), navigation: tab,
    actions: message("Enter or Space activates a view or expands and collapses a section."),
  },
  {
    selector: ".workbench-panel-area", name: message("Panel"), navigation: tab,
    actions: message("Activate a view, maximize or restore the panel, or close it."),
  },
  {
    selector: ".workbench-editor-group", name: message("Editor group"), navigation: tab,
    actions: message("Use the tab strip to change editors or split the group. Open the Command Palette for editor actions."),
  },
];
const selector = guides.map((guide) => guide.selector).join(", ");

function referencedText(element: Element, attribute: string) {
  return element.getAttribute(attribute)?.split(/\s+/)
    .map((id) => element.ownerDocument.getElementById(id)?.textContent)
    .join(" ").replace(/\p{Co}/gu, "").trim();
}

function nameOf(element: Element | null) {
  if (!element) return;
  const name = referencedText(element, "aria-labelledby") || element.getAttribute("aria-label");
  if (name) return name;
  const labels = (element as HTMLInputElement).labels;
  const label = labels?.length && Array.from(labels, (node) => node.textContent).join(" ").trim();
  if (label) return label;
  const text = element.matches("button, [role^=menuitem], [role=option], [role=treeitem], [role=row], [role=tab]")
    ? element.textContent?.replace(/\p{Co}/gu, "").trim()
    : undefined;
  return text || element.getAttribute("title");
}

export function activeDescendantText(target: Element | null) {
  const id = target?.getAttribute("aria-activedescendant");
  if (!id || !target) return;
  const item = target.ownerDocument.getElementById(id);
  return nameOf(item);
}

/** Resolve the innermost region before the help dialog itself takes focus. */
export function accessibilityHelp(target: Element | null, shortcut: ShortcutLabel, signals: boolean) {
  const region = target?.closest(".workbench-notification-center") ?? target?.closest(selector);
  const guide = region && guides.find((entry) => region.matches(entry.selector));
  const focus = nameOf(target);
  const activeItem = activeDescendantText(target);
  const description = target && (referencedText(target, "aria-describedby") || target.getAttribute("aria-description"));
  const states: string[] = [];
  if (target) {
    const current = target.getAttribute("aria-current");
    if (current && current !== "false") states.push(t("state|current"));
    for (const [attribute, yes, no] of [
      ["aria-expanded", message("state|expanded"), message("state|collapsed")],
      ["aria-checked", message("state|checked"), message("state|not checked")],
      ["aria-pressed", message("state|pressed"), message("state|not pressed")],
      ["aria-selected", message("state|selected"), message("state|not selected")],
    ]) {
      const value = target.getAttribute(attribute);
      if (value === "true" || value === "false") states.push(t(value === "true" ? yes : no));
      else if (value === "mixed") states.push(t("state|mixed"));
    }
  }
  const commands: string[] = [];
  if (region) {
    for (const control of region.querySelectorAll('button, [role^="menuitem"]')) {
      if (control.closest(':disabled, [hidden], [inert], [aria-hidden="true"], [aria-disabled="true"]')) continue;
      const name = nameOf(control);
      if (name && !commands.includes(name)) commands.push(name);
      if (commands.length === 6) break;
    }
  }
  const exit = target?.closest(".app-side-drawer")
    ? message("Escape closes the side drawer and returns focus.")
    : target?.closest('[aria-modal="true"]') ? dismiss
    : message("F6 moves to the next workbench region; Shift+F6 moves to the previous one.");
  return [
    t(guide?.name ?? message("Workbench")),
    focus && t("Focus: {name}", { name: focus }),
    states.length && t("State: {states}.", { states: states.join(", ") }),
    activeItem && t("Current item: {item}", { item: activeItem }),
    t("Navigation: {help}", { help: t(guide?.navigation ?? tab) }),
    t("Actions: {help}", { help: t(guide?.actions ?? activate) }),
    description !== focus && description !== activeItem && description,
    commands.length && t("Available controls: {names}.", { names: commands.join(", ") }),
    t("Leave: {help}", { help: t(guide?.leave ?? exit) }),
    "\n" + t("Accessibility shortcuts"),
    ...accessibilityRows(shortcut).map((row) => `${row.keys}: ${row.action}.`),
    "\n" + (signals
      ? t("Progress and error sounds are enabled. Use Toggle Accessibility Signals in the Command Palette to change this. Text remains available in Accessible View.")
      : t("Progress and error sounds are muted. Use Toggle Accessibility Signals in the Command Palette to change this. Text remains available in Accessible View.")),
  ].filter(Boolean).join("\n");
}
