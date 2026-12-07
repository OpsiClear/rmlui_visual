/**
 * Pure date-arithmetic helpers used by `DatePicker.tsx` for ARIA labels.
 * Kept in a JSX-free module so the Deno test runner can import them
 * without a JSX transformer — `DatePicker.tsx` re-exports the helpers
 * for ergonomics.
 */

export const MONTH_NAMES = [
  "January",
  "February",
  "March",
  "April",
  "May",
  "June",
  "July",
  "August",
  "September",
  "October",
  "November",
  "December",
];

export const DAY_NAMES_FULL = [
  "Sunday",
  "Monday",
  "Tuesday",
  "Wednesday",
  "Thursday",
  "Friday",
  "Saturday",
];

/**
 * Produces a screen-reader friendly label like "Tuesday, January 7, 2025".
 * Used for each day-cell button's `aria-label` so AT users hear the full
 * date instead of just the number.
 *
 * Month is 0-indexed to match the rest of the calendar code (which uses
 * the same convention as `Date.prototype.getMonth()`).
 */
export function ariaDayLabel(
  year: number,
  month: number,
  date: number,
): string {
  // Day-of-week derived from the date itself so it's accurate across
  // arbitrary month/year navigation, not just the current view.
  const dayOfWeek = DAY_NAMES_FULL[new Date(year, month, date).getDay()];
  return `${dayOfWeek}, ${MONTH_NAMES[month]} ${date}, ${year}`;
}
