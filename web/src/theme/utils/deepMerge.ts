/**
 * Deep Merge Utility
 *
 * Recursively merges objects for theme customization.
 * Used to apply partial theme overrides on top of base themes.
 */

/**
 * Check if a value is a plain object (not array, null, etc.)
 */
function isPlainObject(item: unknown): item is Record<string, unknown> {
  return (
    item !== null &&
    typeof item === "object" &&
    !Array.isArray(item) &&
    Object.prototype.toString.call(item) === "[object Object]"
  );
}

function toMergeRecord(value: object): Record<string, unknown> {
  return value as Record<string, unknown>;
}

/**
 * Deep merge two objects.
 * Properties from source override properties in target.
 * Nested objects are recursively merged.
 *
 * @param target - Base object
 * @param source - Object with overrides (can be partial)
 * @returns Merged object
 */
type DeepMergePartial<T> = T extends ((...args: unknown[]) => unknown) ? T
  : T extends Array<infer U> ? Array<DeepMergePartial<U>>
  : T extends object ? { [P in keyof T]?: DeepMergePartial<T[P]> }
  : T;

export function deepMerge<T extends object>(
  target: T,
  source: DeepMergePartial<T> | undefined | null,
): T {
  if (!source) {
    return target;
  }

  const targetRecord = toMergeRecord(target);
  const sourceRecord = toMergeRecord(source);
  const result: Record<string, unknown> = { ...targetRecord };

  for (const key in sourceRecord) {
    if (Object.prototype.hasOwnProperty.call(sourceRecord, key)) {
      const sourceValue = sourceRecord[key];
      const targetValue = targetRecord[key];

      if (sourceValue === undefined) {
        continue;
      }

      if (isPlainObject(sourceValue) && isPlainObject(targetValue)) {
        // Recursively merge nested objects
        result[key] = deepMerge(
          targetValue,
          sourceValue,
        );
      } else {
        // Override with source value
        result[key] = sourceValue;
      }
    }
  }

  return result as T;
}

/**
 * Deep merge multiple objects.
 * Later objects override earlier ones.
 *
 * @param objects - Objects to merge (first is base, rest are overrides)
 * @returns Merged object
 */
export function deepMergeAll<T extends object>(
  base: T,
  ...objects: (DeepMergePartial<T> | undefined | null)[]
): T {
  return objects.reduce<T>((acc, obj) => deepMerge(acc, obj), base);
}

/**
 * Flatten a nested object into CSS variable format.
 * Example: { color: { brand: { primary: "#fff" } } }
 * Becomes: { "--viser-color-brand-primary": "#fff" }
 *
 * @param obj - Nested object to flatten
 * @param prefix - CSS variable prefix (default: "--viser")
 * @returns Flat object with CSS variable keys
 */
export function flattenToCssVars(
  obj: Record<string, unknown>,
  prefix: string = "--viser",
): Record<string, string> {
  const result: Record<string, string> = {};

  function recurse(current: unknown, path: string[]): void {
    if (isPlainObject(current)) {
      for (const key in current) {
        if (Object.prototype.hasOwnProperty.call(current, key)) {
          recurse(current[key], [...path, key]);
        }
      }
    } else if (current !== null && current !== undefined) {
      const varName = [prefix, ...path].join("-");
      result[varName] = String(current);
    }
  }

  recurse(obj, []);
  return result;
}
