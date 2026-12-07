/**
 * Editor Store
 *
 * Manages the state for the code editor dialog, including:
 * - Currently open file
 * - File content and metadata
 * - Dirty state tracking
 */

import { createStore } from "solid-js/store";

export interface EditorState {
  /** Whether the editor dialog is open */
  isOpen: boolean;
  /** UUID of the component that triggered the editor */
  componentUuid: string | null;
  /** Path of the file being edited */
  filePath: string | null;
  /** Original file content */
  content: string;
  /** Language for syntax highlighting */
  language: string;
  /** Whether the file is read-only */
  readonly: boolean;
}

export interface EditorActions {
  /** Open the editor with file content */
  openEditor: (params: {
    componentUuid: string;
    filePath: string;
    content: string;
    language: string;
    readonly: boolean;
  }) => void;
  /** Close the editor */
  closeEditor: () => void;
  /** Get whether editor is open */
  isEditorOpen: () => boolean;
}

export interface EditorStore {
  state: EditorState;
  actions: EditorActions;
}

const initialState: EditorState = {
  isOpen: false,
  componentUuid: null,
  filePath: null,
  content: "",
  language: "plaintext",
  readonly: false,
};

export function createEditorStore(): EditorStore {
  const [state, setState] = createStore<EditorState>({ ...initialState });

  const actions: EditorActions = {
    openEditor: (params) => {
      setState({
        isOpen: true,
        componentUuid: params.componentUuid,
        filePath: params.filePath,
        content: params.content,
        language: params.language,
        readonly: params.readonly,
      });
    },

    closeEditor: () => {
      setState({ ...initialState });
    },

    isEditorOpen: () => state.isOpen,
  };

  return { state, actions };
}

export type { EditorStore as EditorStoreType };
