import type { HelpShortcutRow } from "./helpDialog.ts";

export const accessibilityCommands = {
  help: { id: "local.accessibilityHelp", title: "Accessibility Help", shortcut: "Alt+F1" },
  view: { id: "local.accessibleView", title: "Open Accessible View", shortcut: "Alt+F2" },
  hover: { id: "local.lockHover", title: "Lock and Focus Hover", shortcut: "Ctrl+F1" },
};

export type ShortcutLabel = (id: string, defaultLabel?: string) => string | undefined;

export function accessibilityRows(shortcut?: ShortcutLabel): HelpShortcutRow[] {
  const { help, view, hover } = accessibilityCommands;
  const key = (command: typeof help) => shortcut
    ? shortcut(command.id, command.shortcut) ?? "Unassigned"
    : command.shortcut;
  return [
    { keys: key(help), action: "Accessibility Help for the focused region" },
    { keys: key(view), action: "Read hover text, recent notifications and progress in Accessible View" },
    { keys: key(hover), action: "Lock the hover and focus its actions" },
  ];
}

interface Guide {
  selector: string;
  name: string;
  navigation: string;
  actions: string;
  leave?: string;
}

const tab = "Tab and Shift+Tab move between controls.";
const activate = "Press Enter or Space on a button to activate it.";
const dismiss = "Escape closes this surface and returns focus.";
const rows = "Up and Down move between items. Home and End jump to the first and last items.";
const guides: Guide[] = [
  {
    selector: ".workbench-locked-hover", name: "Locked hover", navigation: tab,
    actions: "Open the text in Accessible View or close the hover.", leave: dismiss,
  },
  {
    selector: ".workbench-reader", name: "Accessible View",
    navigation: "Use arrows, Home, End and Page Up or Page Down to read the text.",
    actions: "Hold Shift to select text for copying.", leave: dismiss,
  },
  {
    selector: '.workbench-quick-pick-results[role="menu"]', name: "Menu",
    navigation: rows, actions: "Enter or Space runs the selected command.", leave: dismiss,
  },
  {
    selector: ".workbench-quick-pick", name: "Quick Input",
    navigation: "Type to filter. Up and Down move through available results. Ctrl+Home and Ctrl+End jump to the first and last.",
    actions: "Enter accepts the selected result.", leave: dismiss,
  },
  {
    selector: '.workbench-menu, [role="menu"]', name: "Menu", navigation: rows,
    actions: "Enter or Space runs the focused item. In a command menu, type the start of a label to move to it.",
    leave: dismiss,
  },
  {
    selector: ".workbench-notification-center", name: "Notification Center", navigation: tab,
    actions: "Run a notification action, clear entries or toggle Do Not Disturb.", leave: dismiss,
  },
  {
    selector: '.rvis-dialog-content, [role="dialog"], [role="alertdialog"]', name: "Dialog",
    navigation: tab, actions: activate, leave: dismiss,
  },
  {
    selector: ".workbench-toast", name: "Notification", navigation: tab,
    actions: "Activate the available action or close button. Review expired messages in Notification Center.",
    leave: "Tab moves out of the notification. Escape dismisses a closable notification.",
  },
  {
    selector: '.workbench-sash, [role="separator"]', name: "Resize handle",
    navigation: tab, actions: "Use the arrow keys across the divider to resize. Hold Shift for smaller steps.",
  },
  {
    selector: '.wb-table, [role="grid"]', name: "Table",
    navigation: "Tab through the filter, grid and headers. Up, Down, Page Up, Page Down, Home and End navigate rows. In the grid, Left and Right scroll columns. Ctrl+Left or Ctrl+Right jumps to the first or last column.",
    actions: "Type in the filter; Escape clears it. Enter sorts a sortable header. Left and Right resize a header; hold Shift for fine steps. Home resets its width.",
  },
  {
    selector: ".wb-agent-confirm", name: "Dangerously skip permissions", navigation: tab,
    actions: "Enable without prompts allows current and future eligible tools to run without review for every client in this session.",
    leave: "Escape cancels and returns to Tool access.",
  },
  {
    selector: ".wb-agent-permissions", name: "Tool permissions", navigation: tab,
    actions: "Set access for all tools or choose a tool and change its permission. Changes apply to this session only.",
    leave: "Escape returns to chat without stopping a request.",
  },
  {
    selector: ".wb-agent", name: "Assistant", navigation: tab,
    actions: "Enter sends your message. Shift+Enter inserts a new line. Escape stops a request. Review the arguments before approving once, allowing a tool for the session or rejecting a request.",
  },
  {
    selector: ".wb-jobs", name: "Jobs", navigation: tab,
    actions: "Cancel a running job when allowed or dismiss a finished job. Accessible View reads progress and errors.",
  },
  {
    selector: '[role="tree"]', name: "Tree", navigation: rows,
    actions: "Left and Right collapse or expand branches and move between parent and child. Enter or Space selects an item.",
  },
  {
    selector: '[role="listbox"]', name: "List", navigation: rows,
    actions: "Enter or Space selects the focused item.",
  },
  {
    selector: ".workbench-editor-tabs, .workbench-editor-tab-strip", name: "Editor tabs",
    navigation: "Left and Right switch tabs. Home and End move to the first and last tabs.",
    actions: "Shift+F10 opens the tab menu for pinning, moving and splitting. Delete closes a closable tab.",
  },
  {
    selector: '[role="tablist"]', name: "Tabs",
    navigation: "Left and Right switch tabs. Home and End move to the first and last tabs.",
    actions: "Enter or Space activates the focused tab.",
  },
  {
    selector: ".workbench-activity-utilities", name: "Activity Bar",
    navigation: tab, actions: activate,
  },
  {
    selector: ".workbench-activity-bar", name: "Activity Bar",
    navigation: "Use Up and Down on a side rail or Left and Right on a horizontal bar. Home and End jump to the first and last destinations.",
    actions: "Enter or Space opens a destination. Activating the current destination again hides the Primary Side Bar.",
  },
  {
    selector: ".workbench-status-bar", name: "Status Bar",
    navigation: "Left and Right move between actions. Home and End jump to the first and last actions.",
    actions: "Enter activates an item, including Notification Center. Shift+F10 customizes visible items.",
  },
  {
    selector: ".workbench-menubar", name: "Menu bar",
    navigation: "Left and Right move between menus.", actions: "Enter, Up or Down opens a menu.",
  },
  {
    selector: ".workbench-titlebar", name: "Title Bar", navigation: tab,
    actions: "Enter activates a command, opens a menu or toggles a layout control.",
  },
  {
    selector: ".rvis-viewport2d", name: "2D viewport", navigation: tab,
    actions: "Use the viewport tools to choose an interaction. More tools lists commands that do not fit.",
  },
  {
    selector: ".rvis-viewport3d", name: "3D viewport", navigation: tab,
    actions: "Arrow keys orbit; plus and minus zoom the camera. With a visible timeline, Left and Right step frames instead.",
  },
  {
    selector: ".workbench-sidebar", name: "Side Bar", navigation: tab,
    actions: "Enter or Space activates a view or expands and collapses a section.",
  },
  {
    selector: ".workbench-panel-area", name: "Panel", navigation: tab,
    actions: "Activate a view, maximize or restore the panel, or close it.",
  },
  {
    selector: ".workbench-editor-group", name: "Editor group", navigation: tab,
    actions: "Use the tab strip to change editors or split the group. Open the Command Palette for editor actions.",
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
    if (current && current !== "false") states.push("current");
    for (const [attribute, yes, no] of [
      ["aria-expanded", "expanded", "collapsed"], ["aria-checked", "checked", "not checked"],
      ["aria-pressed", "pressed", "not pressed"], ["aria-selected", "selected", "not selected"],
    ]) {
      const value = target.getAttribute(attribute);
      if (value === "true" || value === "false") states.push(value === "true" ? yes : no);
      else if (value === "mixed") states.push("mixed");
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
    ? "Escape closes the side drawer and returns focus."
    : target?.closest('[aria-modal="true"]') ? dismiss
    : "F6 moves to the next workbench region; Shift+F6 moves to the previous one.";
  return [
    guide?.name ?? "Workbench",
    focus && `Focus: ${focus}`,
    states.length && `State: ${states.join(", ")}.`,
    activeItem && `Current item: ${activeItem}`,
    `Navigation: ${guide?.navigation ?? tab}`,
    `Actions: ${guide?.actions ?? activate}`,
    description !== focus && description !== activeItem && description,
    commands.length && `Available controls: ${commands.join(", ")}.`,
    `Leave: ${guide?.leave ?? exit}`,
    "\nAccessibility shortcuts",
    ...accessibilityRows(shortcut).map((row) => `${row.keys}: ${row.action}.`),
    `\nProgress and error sounds are ${signals ? "enabled" : "muted"}. Use Toggle Accessibility Signals in the Command Palette to change this. Text remains available in Accessible View.`,
  ].filter(Boolean).join("\n");
}
