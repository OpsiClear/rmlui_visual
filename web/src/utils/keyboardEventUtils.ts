export interface KeyboardEditableElementLike {
  getAttribute?: (qualifiedName: string) => string | null;
  isContentEditable?: boolean;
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

function keyboardElementRole(
  element: KeyboardEditableElementLike | null | undefined,
) {
  return element?.getAttribute?.("role")?.toLowerCase() ?? null;
}

function isInteractiveKeyboardElement(
  element: KeyboardEditableElementLike | null | undefined,
) {
  if (!element) {
    return false;
  }

  const tagName = element.tagName?.toLowerCase() ?? "";
  if (
    tagName === "button" ||
    tagName === "a" ||
    tagName === "summary"
  ) {
    return true;
  }

  const role = keyboardElementRole(element);
  return role === "button" ||
    role === "checkbox" ||
    role === "combobox" ||
    role === "link" ||
    role === "listbox" ||
    role === "menuitem" ||
    role === "menuitemcheckbox" ||
    role === "menuitemradio" ||
    role === "option" ||
    role === "radio" ||
    role === "slider" ||
    role === "spinbutton" ||
    role === "switch" ||
    role === "tab" ||
    role === "textbox";
}

export function shouldIgnoreKeyboardTargets(params: {
  activeElement?: KeyboardEditableElementLike | null;
  target?: KeyboardEditableElementLike | null;
}) {
  return isEditableKeyboardElement(params.target) ||
    isEditableKeyboardElement(params.activeElement) ||
    isInteractiveKeyboardElement(params.target) ||
    isInteractiveKeyboardElement(params.activeElement);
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
