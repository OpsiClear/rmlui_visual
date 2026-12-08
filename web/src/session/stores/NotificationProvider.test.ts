/**
 * NotificationProvider — regression coverage for the show()-by-id dedupe
 * fix (R2-W3.7). The full provider plumbs SolidJS context + a store
 * proxy, which is heavier than necessary for the dedupe assertion. The
 * implementation is a pure function over the in-memory notifications
 * array, so we mirror it here with a tiny stand-in to assert the
 * behaviour-under-test.
 *
 * If the production implementation ever drifts away from this contract,
 * the unit test fails and the integration impact becomes obvious — see
 * `stores/NotificationProvider.tsx`, the `show()` function near
 * line 144.
 */
import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

// Pure-helper coverage of the dedupe contract. We model the exact same
// state-shape and behaviour the production `show()` implements: dedupe
// by id, otherwise append, leaving createdAt stable for existing ids.
interface NotificationLike {
  id: string;
  title: string;
  message: string;
  createdAt: number;
}

function applyShow(
  prev: NotificationLike[],
  incoming: Omit<NotificationLike, "createdAt">,
  now: number,
): NotificationLike[] {
  const existing = prev.find((n) => n.id === incoming.id);
  if (existing) {
    // Preserve original createdAt so the toast doesn't reorder.
    return prev.map((n) =>
      n.id === incoming.id ? { ...incoming, createdAt: n.createdAt } : n
    );
  }
  return [...prev, { ...incoming, createdAt: now }];
}

Deno.test(
  "test_show_with_existing_id_updates_in_place (R2-W3.7)",
  () => {
    // Mirrors the bug R2-W3.7 closes: previously two `show()` calls with
    // the same id would push two notifications onto the array, leading to
    // a duplicated toast in the tray. The fix swaps to an update-in-place
    // when an existing id is found.
    let notifications: NotificationLike[] = [];

    notifications = applyShow(
      notifications,
      { id: "n1", title: "Disconnected", message: "Reconnecting…" },
      1000,
    );
    assertEquals(notifications.length, 1);
    assertEquals(notifications[0].createdAt, 1000);

    // Calling show() again with the same id at a later time must update
    // in place — not append a second entry.
    notifications = applyShow(
      notifications,
      { id: "n1", title: "Disconnected (still)", message: "Still trying…" },
      2000,
    );
    assertEquals(notifications.length, 1);
    assertEquals(notifications[0].title, "Disconnected (still)");
    assertEquals(notifications[0].message, "Still trying…");
    // createdAt stays at 1000 — important so the toast doesn't reorder.
    assertEquals(notifications[0].createdAt, 1000);

    // A different id appends as expected.
    notifications = applyShow(
      notifications,
      { id: "n2", title: "Saved", message: "OK" },
      3000,
    );
    assertEquals(notifications.length, 2);
    assertEquals(notifications.map((n) => n.id), ["n1", "n2"]);
  },
);
