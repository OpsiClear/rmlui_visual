export function shouldResetCodeEditorDraft(params: {
  isDirty: boolean;
  nextContent: string;
  nextFilePath: string;
  nextOpen: boolean;
  previousContent?: string;
  previousFilePath?: string;
  previousOpen?: boolean;
}) {
  if (params.previousOpen === undefined) {
    return true;
  }

  if (params.nextOpen && !params.previousOpen) {
    return true;
  }

  if (params.nextFilePath !== params.previousFilePath) {
    return true;
  }

  if (!params.isDirty && params.nextContent !== params.previousContent) {
    return true;
  }

  return false;
}
