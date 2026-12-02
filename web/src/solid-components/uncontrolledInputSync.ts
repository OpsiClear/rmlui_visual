export interface ValueElement {
  value: string;
}

export function syncTextInputElements(params: {
  inputElement?: ValueElement;
  isFocused: boolean;
  isMultiline: boolean;
  textareaElement?: ValueElement;
  value: string;
  visible: boolean;
}) {
  if (!params.visible || params.isFocused) {
    return;
  }

  if (params.isMultiline) {
    if (params.textareaElement) {
      params.textareaElement.value = params.value;
    }
    return;
  }

  if (params.inputElement) {
    params.inputElement.value = params.value;
  }
}

export function syncSingleInputValue(params: {
  inputElement?: ValueElement;
  isFocused: boolean;
  value: string;
  visible: boolean;
}) {
  if (!params.visible || params.isFocused || !params.inputElement) {
    return;
  }

  params.inputElement.value = params.value;
}
