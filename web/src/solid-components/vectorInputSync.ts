import type { ValueElement } from "./uncontrolledInputSync.ts";

export function syncVectorInputElements(params: {
  focusedIndex: number;
  inputElements: Array<ValueElement | undefined>;
  propValues: number[];
}) {
  params.inputElements.forEach((inputElement, index) => {
    if (!inputElement || index === params.focusedIndex) {
      return;
    }

    inputElement.value = String(params.propValues[index] ?? 0);
  });
}

export function parseVectorInputValue(rawValue: string): number | null {
  if (rawValue.trim() === "") {
    return null;
  }

  const parsedValue = Number(rawValue);
  return Number.isFinite(parsedValue) ? parsedValue : null;
}

export function getVectorAdjustmentValue(params: {
  propValue: number;
  rawValue: string;
}) {
  return parseVectorInputValue(params.rawValue) ?? params.propValue;
}
