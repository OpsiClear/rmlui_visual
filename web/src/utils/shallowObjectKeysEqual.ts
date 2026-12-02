/**
 * Shallow object keys equality function for solid-js/store selectors.
 * Prevents re-renders when object keys haven't changed.
 * Compares objects by checking if they have the same set of keys.
 *
 * NOTE: We intentionally do NOT use `a === b` as a shortcut here because
 * solid-js/store returns Proxy objects with stable identity. When items are
 * added/removed via `produce`, the Proxy reference stays the same but the
 * contents change. Using `a === b` would incorrectly return true and prevent
 * re-renders when the object's keys have actually changed.
 */
export function shallowObjectKeysEqual<T extends Record<string, any>>(
  a: T | undefined,
  b: T | undefined,
): boolean {
  // Handle undefined/null cases
  if (!a || !b) return a === b;

  const keysA = Object.keys(a);
  const keysB = Object.keys(b);

  if (keysA.length !== keysB.length) return false;

  // Check if all keys in A exist in B.
  for (const key of keysA) {
    if (!(key in b)) return false;
  }

  return true;
}
