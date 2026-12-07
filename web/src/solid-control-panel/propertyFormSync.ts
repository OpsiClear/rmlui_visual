export function mergePropertyFormValues(params: {
  currentValues: Record<string, string>;
  nextInitialValues: Record<string, string>;
  previousInitialValues?: Record<string, string>;
}) {
  if (params.previousInitialValues === undefined) {
    return params.nextInitialValues;
  }

  return Object.fromEntries(
    Object.entries(params.nextInitialValues).map(([key, nextInitialValue]) => {
      const currentValue = params.currentValues[key];
      const previousInitialValue = params.previousInitialValues?.[key];
      const hasLocalEdit = currentValue !== undefined &&
        currentValue !== previousInitialValue;

      return [key, hasLocalEdit ? currentValue : nextInitialValue];
    }),
  );
}
