/**
 * Normalize icon name to kebab-case for LucideIcon.
 * Handles both kebab-case and snake_case inputs.
 */
export function normalizeIconName(name: string | null): string {
  if (!name) return "circle";
  return name.replace(/_/g, "-");
}
