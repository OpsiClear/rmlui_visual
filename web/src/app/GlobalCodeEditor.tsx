import type { Component } from "solid-js";
import { useMessageSender, useViewer } from "../context/ViewerContext.tsx";
import { CodeEditorDialog } from "../solid-components/CodeEditorDialog.tsx";

/**
 * Global code editor dialog component.
 *
 * Renders the Monaco editor dialog when a file is opened for editing.
 * Reads state from the editorStore and renders CodeEditorDialog.
 */
export const GlobalCodeEditor: Component = () => {
  const viewer = useViewer();
  const sendMessage = useMessageSender();
  const { state, actions } = viewer.editorStore;

  const handleClose = (dirty: boolean) => {
    // Send close message to server
    if (state.componentUuid && state.filePath) {
      sendMessage({
        type: "FileEditorCloseMessage",
        uuid: state.componentUuid,
        file_path: state.filePath,
        dirty,
      });
    }
    actions.closeEditor();
  };

  const handleSave = (content: string) => {
    // Send save message to server
    if (state.componentUuid && state.filePath) {
      sendMessage({
        type: "FileEditorSaveMessage",
        uuid: state.componentUuid,
        file_path: state.filePath,
        content,
      });
    }
  };

  return (
    <CodeEditorDialog
      open={state.isOpen}
      filePath={state.filePath ?? ""}
      content={state.content}
      language={state.language}
      readonly={state.readonly}
      onClose={handleClose}
      onSave={handleSave}
    />
  );
};
