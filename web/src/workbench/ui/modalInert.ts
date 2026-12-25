/**
 * Marks the workbench shell inert while any modal overlay (WorkbenchDialog or
 * WorkbenchQuickPick) is mounted in a body-level portal, so keyboard focus and
 * AT traversal cannot enter aria-hidden background elements.
 *
 * Refcounted so stacked modals (e.g. Quick Pick opened over Settings) keep the
 * background inert until the last modal closes.
 */

interface InertSnapshot {
  hadInert: boolean;
  inertValue: string | null;
  hadAriaHidden: boolean;
  ariaHiddenValue: string | null;
}

const activeCounts = new WeakMap<Element, number>();
const snapshots = new WeakMap<Element, InertSnapshot>();

function backdropTargets(doc: Document): Element[] {
  const shells = doc.querySelectorAll(".app-shell");
  if (shells.length > 0) return Array.from(shells);
  return [];
}

export function acquireModalInert(doc: Document): () => void {
  const targets = backdropTargets(doc);
  for (const el of targets) {
    const count = activeCounts.get(el) ?? 0;
    if (count === 0) {
      snapshots.set(el, {
        hadInert: el.hasAttribute("inert"),
        inertValue: el.getAttribute("inert"),
        hadAriaHidden: el.hasAttribute("aria-hidden"),
        ariaHiddenValue: el.getAttribute("aria-hidden"),
      });
      (el as HTMLElement).inert = true;
      el.setAttribute("inert", "");
      el.setAttribute("aria-hidden", "true");
    }
    activeCounts.set(el, count + 1);
  }

  let released = false;
  return () => {
    if (released) return;
    released = true;
    for (const el of targets) {
      const next = (activeCounts.get(el) ?? 1) - 1;
      if (next > 0) {
        activeCounts.set(el, next);
        continue;
      }
      activeCounts.delete(el);
      const snap = snapshots.get(el);
      snapshots.delete(el);
      if (!snap) continue;
      if (snap.hadInert) {
        (el as HTMLElement).inert = true;
        el.setAttribute("inert", snap.inertValue ?? "");
      } else {
        (el as HTMLElement).inert = false;
        el.removeAttribute("inert");
      }
      if (snap.hadAriaHidden) {
        el.setAttribute("aria-hidden", snap.ariaHiddenValue ?? "true");
      } else {
        el.removeAttribute("aria-hidden");
      }
    }
  };
}
