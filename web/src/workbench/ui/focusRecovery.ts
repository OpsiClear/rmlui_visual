/**
 * Deterministic focus recovery for workbench dialogs, popovers, and quick picks.
 * Never lets focus fall back to document.body when an opener was unmounted,
 * hidden, or disabled while the overlay was open.
 */

const FOCUSABLE_SELECTOR = [
  "button:not(:disabled)",
  "[href]",
  "input:not(:disabled)",
  "select:not(:disabled)",
  "textarea:not(:disabled)",
  '[tabindex]:not([tabindex="-1"])',
].join(", ");

function isUsableTarget(node: Element | null | undefined): node is HTMLElement {
  if (!(node instanceof HTMLElement)) return false;
  if (
    node === node.ownerDocument.body ||
    node === node.ownerDocument.documentElement
  ) {
    return false;
  }
  if (!node.isConnected) return false;
  if (node.hasAttribute("disabled")) return false;
  if (node.closest("[inert], [hidden], [aria-hidden='true']")) return false;
  if (node.getAttribute("aria-disabled") === "true") return false;
  const style = node.ownerDocument.defaultView?.getComputedStyle(node);
  if (style && (style.display === "none" || style.visibility === "hidden")) {
    return false;
  }
  return true;
}

export function restoreWorkbenchFocus(
  previous: Element | null | undefined,
  doc: Document,
): boolean {
  if (isUsableTarget(previous)) {
    previous.focus({ preventScroll: true });
    if (doc.activeElement === previous) return true;
  }

  const dialogFallbacks = [
    ".rvis-dialog-content [data-workbench-focus-fallback]",
    ".rvis-dialog-content input:not(:disabled)",
    ".rvis-dialog-content select:not(:disabled)",
    ".rvis-dialog-content button:not(:disabled)",
    '.rvis-dialog-content [tabindex]:not([tabindex="-1"])',
  ];

  for (const selector of dialogFallbacks) {
    const candidate = doc.querySelector(selector);
    if (isUsableTarget(candidate)) {
      candidate.focus({ preventScroll: true });
      if (doc.activeElement === candidate) return true;
    }
  }

  const fallbacks = [
    "[data-workbench-focus-fallback]",
    ".workbench-editor-surface input:not(:disabled)",
    ".workbench-editor-surface button:not(:disabled)",
    '.workbench-editor-surface [tabindex]:not([tabindex="-1"])',
    '.workbench-editor-body[tabindex="0"]',
    '.workbench-editor-body [tabindex="0"]',
    ".workbench-editor-start button:not(:disabled)",
    ".workbench-activity-item[aria-current]",
    ".workbench-activity-item",
    ".workbench-menubar-trigger",
  ];

  for (const selector of fallbacks) {
    const candidate = doc.querySelector(selector);
    if (isUsableTarget(candidate)) {
      candidate.focus({ preventScroll: true });
      if (doc.activeElement === candidate) return true;
    }
  }

  const shell = doc.querySelector(".app-shell");
  if (shell) {
    for (const candidate of shell.querySelectorAll(FOCUSABLE_SELECTOR)) {
      if (isUsableTarget(candidate)) {
        candidate.focus({ preventScroll: true });
        if (doc.activeElement === candidate) return true;
      }
    }
  }

  return false;
}
