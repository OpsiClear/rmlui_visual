export interface KeyboardEditableElementLike {
  getAttribute?: (qualifiedName: string) => string | null;
  isContentEditable?: boolean;
  ownerDocument?: Document;
  parentElement?: KeyboardEditableElementLike | null;
  tagName?: string | null;
}

interface KeyboardContainerElementLike extends KeyboardEditableElementLike {
  contains?: (other: Node | null) => boolean;
}

/**
 * Strict editable-target check: an element is "editable" only if the user is
 * actively typing into it (text inputs, textareas, selects, or
 * contentEditable hosts). Buttons, sliders, links, and other interactive
 * widgets that take focus but do NOT consume printable keystrokes are not
 * editable — global hotkeys like "?" should still fire when one of those is
 * focused. Use this instead of {@link shouldIgnoreKeyboardTargets} when the
 * hotkey only needs to defer to typing, not to all focusable widgets.
 */
export function isEditableKeyboardElement(
  element: KeyboardEditableElementLike | null | undefined,
) {
  if (!element) {
    return false;
  }

  if (element.isContentEditable) {
    return true;
  }

  return /^(?:input|textarea|select)$/i.test(element.tagName ?? "");
}

/**
 * Convenience wrapper around {@link isEditableKeyboardElement} that checks
 * both `event.target` and `document.activeElement` — mirrors the params
 * shape used by {@link shouldIgnoreKeyboardTargets}.
 */
export function isEditableKeyboardContext(params: {
  activeElement?: KeyboardEditableElementLike | null;
  target?: KeyboardEditableElementLike | null;
}) {
  return isEditableKeyboardElement(params.target) ||
    isEditableKeyboardElement(params.activeElement);
}

const widgetRoles: Record<string, true> = {
  alertdialog: true,
  button: true,
  checkbox: true,
  columnheader: true,
  combobox: true,
  dialog: true,
  grid: true,
  gridcell: true,
  link: true,
  listbox: true,
  menu: true,
  menubar: true,
  menuitem: true,
  menuitemcheckbox: true,
  menuitemradio: true,
  option: true,
  radio: true,
  radiogroup: true,
  row: true,
  rowheader: true,
  scrollbar: true,
  searchbox: true,
  separator: true,
  slider: true,
  spinbutton: true,
  switch: true,
  tab: true,
  tablist: true,
  textbox: true,
  toolbar: true,
  tree: true,
  treegrid: true,
  treeitem: true,
};

function isKeyboardWidget(
  element: KeyboardEditableElementLike | null | undefined,
) {
  for (let node = element; node; node = node.parentElement) {
    if (
      isEditableKeyboardElement(node) ||
      /^(?:button|a|summary|dialog)$/i.test(node.tagName ?? "") ||
      Object.hasOwn(widgetRoles, node.getAttribute?.("role")?.toLowerCase() ?? "")
    ) return true;
  }
  return false;
}

// Portalled dialogs can be open before focus moves from the scene into them.
export function hasOpenKeyboardDialog(doc: Document = globalThis.document) {
  return !!doc?.querySelector(
    '.rvis-dialog-overlay:not([data-closed]), [aria-modal="true"]:not([hidden], [data-closed]), dialog[open]',
  );
}

export function shouldIgnoreKeyboardTargets(params: {
  activeElement?: KeyboardEditableElementLike | null;
  target?: KeyboardEditableElementLike | null;
}) {
  const { activeElement, target } = params;
  const doc = activeElement?.ownerDocument ?? target?.ownerDocument;
  return isKeyboardWidget(target) ||
    (activeElement !== target && isKeyboardWidget(activeElement)) ||
    hasOpenKeyboardDialog(doc) ||
    (doc !== undefined && doc !== globalThis.document && hasOpenKeyboardDialog(globalThis.document));
}

export function isPlainKeyboardShortcut(event: KeyboardEvent, allowShift = false) {
  return !event.defaultPrevented && !event.isComposing &&
    !event.altKey && !event.ctrlKey && !event.metaKey &&
    (allowShift || !event.shiftKey);
}

export function shouldHandlePlaybackSpacebar(params: {
  activeElement?: KeyboardEditableElementLike | null;
  code: string;
  target?: KeyboardEditableElementLike | null;
}) {
  return params.code === "Space" && !shouldIgnoreKeyboardTargets(params);
}

export function shouldHandlePlaybackTransportKey(params: {
  activeElement?: KeyboardEditableElementLike | null;
  code: string;
  target?: KeyboardEditableElementLike | null;
}) {
  return (
    (params.code === "Space" ||
      params.code === "ArrowLeft" ||
      params.code === "ArrowRight") &&
    !shouldIgnoreKeyboardTargets(params)
  );
}

function keyboardTargetInside(
  container: KeyboardContainerElementLike | null | undefined,
  target: KeyboardEditableElementLike | null | undefined,
) {
  return container !== null &&
    container !== undefined &&
    target !== null &&
    target !== undefined &&
    (container === target || container.contains?.(target as Node) === true);
}

export function shouldHandleTimelineDeleteKey(params: {
  activeElement?: KeyboardEditableElementLike | null;
  key: string;
  target?: KeyboardEditableElementLike | null;
  timelineRoot?: KeyboardContainerElementLike | null;
}) {
  return (
    (params.key === "Delete" || params.key === "Backspace") &&
    !shouldIgnoreKeyboardTargets(params) &&
    (keyboardTargetInside(params.timelineRoot, params.target) ||
      keyboardTargetInside(params.timelineRoot, params.activeElement))
  );
}
