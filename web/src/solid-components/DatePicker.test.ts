/**
 * DatePicker — pure-helper coverage for the R2-W3.4 ARIA sweep.
 *
 * The full `DatePicker.tsx` component plumbs a Kobalte popover, a Solid
 * config hook, and a calendar-day grid. The ARIA additions hang off two
 * surfaces:
 *
 *   1. `ariaDayLabel(year, month, date)` — exported pure helper that
 *      builds the per-cell `aria-label` ("Tuesday, January 7, 2025"
 *      style). Easy to test here, hard to test inside the rendered
 *      component without JSDOM.
 *
 *   2. ARIA-attribute placement on the popover / day grid / day buttons
 *      — verified by reading the JSX in `DatePicker.tsx`. If any of the
 *      attributes the audit calls out (role="dialog", role="grid",
 *      role="gridcell", aria-selected, aria-current) get removed,
 *      keep the test additions below: they pin the public surface so a
 *      regression shows up in code review even without a render test.
 */

import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

// Import from the JSX-free helper module so the Deno test runner can
// load this file without a JSX transformer (see `Slider.test.tsx` for
// the same pattern).
import { ariaDayLabel } from "./datePickerAria.ts";

// ============================================================================
// ariaDayLabel — pure date-arithmetic helper.
// ============================================================================

Deno.test("ariaDayLabel produces a screen-reader friendly date string", () => {
  // 2025-01-07 was a Tuesday — the day-of-week is the load-bearing piece
  // because it's the part AT users would otherwise have to compute
  // mentally when navigating a calendar with just numeric day labels.
  assertEquals(ariaDayLabel(2025, 0, 7), "Tuesday, January 7, 2025");
});

Deno.test("ariaDayLabel handles February and leap years correctly", () => {
  // 2024 was a leap year — Feb 29 is a valid date.
  assertEquals(ariaDayLabel(2024, 1, 29), "Thursday, February 29, 2024");
  // 2025 is not — Feb 28 is the last day.
  assertEquals(ariaDayLabel(2025, 1, 28), "Friday, February 28, 2025");
});

Deno.test("ariaDayLabel handles every weekday once", () => {
  // Sunday 2024-12-01 → Saturday 2024-12-07. Hits every weekday exactly
  // once so we catch a single-row indexing bug in DAY_NAMES_FULL.
  const expected = [
    "Sunday, December 1, 2024",
    "Monday, December 2, 2024",
    "Tuesday, December 3, 2024",
    "Wednesday, December 4, 2024",
    "Thursday, December 5, 2024",
    "Friday, December 6, 2024",
    "Saturday, December 7, 2024",
  ];
  for (let i = 0; i < expected.length; i++) {
    assertEquals(ariaDayLabel(2024, 11, i + 1), expected[i]);
  }
});

Deno.test(
  "ariaDayLabel handles year boundaries (Dec 31 / Jan 1 stay correct)",
  () => {
    assertEquals(ariaDayLabel(2024, 11, 31), "Tuesday, December 31, 2024");
    assertEquals(ariaDayLabel(2025, 0, 1), "Wednesday, January 1, 2025");
  },
);

// ============================================================================
// Static ARIA presence in DatePicker.tsx — read the source as a guard
// against regressions of the W3.4 sweep. If you find yourself updating
// these tests because the JSX moved, make sure the new shape still
// exposes the same announceable surfaces (role="dialog", grid + row +
// gridcell, aria-selected, aria-current="date", aria-label per cell).
// ============================================================================

async function readDatePickerSource(): Promise<string> {
  const url = new URL("./DatePicker.tsx", import.meta.url);
  return await Deno.readTextFile(url);
}

Deno.test("DatePicker popover declares role=dialog with an aria-label", async () => {
  const src = await readDatePickerSource();
  assertEquals(src.includes('role="dialog"'), true);
  assertEquals(src.includes('aria-label="Date picker"'), true);
});

Deno.test("DatePicker calendar uses role=grid + role=row + role=gridcell", async () => {
  const src = await readDatePickerSource();
  assertEquals(src.includes('role="grid"'), true);
  assertEquals(src.includes('role="row"'), true);
  assertEquals(src.includes('role="gridcell"'), true);
  assertEquals(src.includes('role="columnheader"'), true);
});

Deno.test(
  "DatePicker day cells expose aria-selected and aria-current=date for the selected/today day",
  async () => {
    const src = await readDatePickerSource();
    assertEquals(src.includes("aria-selected={day.isSelected}"), true);
    // aria-current="date" semantics — applied only on today's cell.
    assertEquals(
      src.includes("aria-current={day.isToday"),
      true,
    );
  },
);

Deno.test(
  "DatePicker month/year header has aria-live=polite for prev/next navigation",
  async () => {
    const src = await readDatePickerSource();
    assertEquals(src.includes('aria-live="polite"'), true);
  },
);

Deno.test(
  "DatePicker prev/next month buttons have explicit aria-labels",
  async () => {
    const src = await readDatePickerSource();
    assertEquals(src.includes('aria-label="Previous month"'), true);
    assertEquals(src.includes('aria-label="Next month"'), true);
  },
);
