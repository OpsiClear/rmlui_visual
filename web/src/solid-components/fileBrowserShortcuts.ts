export interface FileBrowserShortcutEvent {
  key: string;
  preventDefault: () => void;
}

export interface HandleFileBrowserShortcutKeyDownParams {
  event: FileBrowserShortcutEvent;
  isDisabled: boolean;
  isEditable: boolean;
  onDelete: () => void;
  onRename: () => void;
  selectedCount: number;
}

export function handleFileBrowserShortcutKeyDown(
  params: HandleFileBrowserShortcutKeyDownParams,
) {
  if (!params.isEditable || params.isDisabled) {
    return false;
  }

  if (params.event.key === "F2" && params.selectedCount === 1) {
    params.event.preventDefault();
    params.onRename();
    return true;
  }

  if (params.event.key === "Delete" && params.selectedCount > 0) {
    params.event.preventDefault();
    params.onDelete();
    return true;
  }

  return false;
}
