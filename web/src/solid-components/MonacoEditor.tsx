/**
 * Monaco Editor component for SolidJS.
 *
 * This component wraps Monaco Editor for code editing with syntax highlighting,
 * autocomplete, and other VS Code-like features.
 *
 * Uses dynamic script loading to avoid TypeScript issues with the loader package.
 */

import { createEffect, createSignal, onCleanup, onMount } from "solid-js";

// Monaco types - we use 'any' for the actual Monaco instance since we load it dynamically
// deno-lint-ignore no-explicit-any
type MonacoType = any;

// Global Monaco instance (loaded once)
let monacoPromise: Promise<MonacoType> | null = null;

/**
 * Load Monaco Editor from CDN.
 * Returns a promise that resolves to the Monaco instance.
 */
function loadMonaco(): Promise<MonacoType> {
  if (monacoPromise) {
    return monacoPromise;
  }

  monacoPromise = new Promise((resolve, reject) => {
    // Check if Monaco is already loaded
    // deno-lint-ignore no-explicit-any
    if ((window as any).monaco) {
      // deno-lint-ignore no-explicit-any
      resolve((window as any).monaco);
      return;
    }

    // Load Monaco via require.js (AMD)
    const script = document.createElement("script");
    script.src =
      "https://cdn.jsdelivr.net/npm/monaco-editor@0.52.0/min/vs/loader.js";
    script.async = true;

    script.onload = () => {
      // deno-lint-ignore no-explicit-any
      const require = (window as any).require;
      require.config({
        paths: {
          vs: "https://cdn.jsdelivr.net/npm/monaco-editor@0.52.0/min/vs",
        },
      });

      require(["vs/editor/editor.main"], () => {
        // deno-lint-ignore no-explicit-any
        resolve((window as any).monaco);
      });
    };

    script.onerror = () => {
      reject(new Error("Failed to load Monaco Editor"));
    };

    document.head.appendChild(script);
  });

  return monacoPromise;
}

export interface MonacoEditorProps {
  /** Initial code content */
  value: string;
  /** Language for syntax highlighting */
  language?: string;
  /** Whether the editor is read-only */
  readonly?: boolean;
  /** Callback when content changes */
  onChange?: (value: string) => void;
  /** Callback when editor is saved (Ctrl+S) */
  onSave?: (value: string) => void;
  /** Editor height (CSS value) */
  height?: string;
  /** Editor theme */
  theme?: "vs-dark" | "vs" | "hc-black";
  /** Whether to show minimap */
  minimap?: boolean;
  /** Font size */
  fontSize?: number;
  /** Word wrap mode */
  wordWrap?: "on" | "off" | "wordWrapColumn" | "bounded";
}

export function MonacoEditor(props: MonacoEditorProps) {
  let containerRef: HTMLDivElement | undefined;
  // deno-lint-ignore no-explicit-any
  let editor: any | undefined;
  let monaco: MonacoType | undefined;
  let disposed = false;

  // Store disposables for cleanup
  // deno-lint-ignore no-explicit-any
  const disposables: any[] = [];

  const [isLoading, setIsLoading] = createSignal(true);
  const [error, setError] = createSignal<string | null>(null);

  onMount(async () => {
    try {
      // Load Monaco
      monaco = await loadMonaco();
      if (disposed) {
        return;
      }

      if (!containerRef) {
        if (!disposed) {
          setError("Container not found");
        }
        return;
      }

      // Create editor
      editor = monaco.editor.create(containerRef, {
        value: props.value,
        language: props.language ?? "plaintext",
        readOnly: props.readonly ?? false,
        theme: props.theme ?? "vs-dark",
        minimap: { enabled: props.minimap ?? true },
        fontSize: props.fontSize ?? 14,
        wordWrap: props.wordWrap ?? "on",
        automaticLayout: true,
        scrollBeyondLastLine: false,
        lineNumbers: "on",
        glyphMargin: false,
        folding: true,
        lineDecorationsWidth: 10,
        lineNumbersMinChars: 3,
        renderLineHighlight: "all",
        scrollbar: {
          vertical: "auto",
          horizontal: "auto",
          useShadows: false,
          verticalScrollbarSize: 10,
          horizontalScrollbarSize: 10,
        },
        overviewRulerBorder: false,
        overviewRulerLanes: 0,
        hideCursorInOverviewRuler: true,
        contextmenu: true,
        quickSuggestions: true,
        suggestOnTriggerCharacters: true,
        acceptSuggestionOnEnter: "on",
        tabCompletion: "on",
        parameterHints: { enabled: true },
      });

      // Handle content changes - store disposable for cleanup
      const contentChangeDisposable = editor.onDidChangeModelContent(() => {
        if (props.onChange && editor) {
          props.onChange(editor.getValue());
        }
      });
      disposables.push(contentChangeDisposable);

      // Handle Ctrl+S save - store disposable for cleanup
      const saveCommandDisposable = editor.addCommand(
        monaco.KeyMod.CtrlCmd | monaco.KeyCode.KeyS,
        () => {
          if (props.onSave && editor) {
            props.onSave(editor.getValue());
          }
        },
      );
      if (saveCommandDisposable) {
        disposables.push(saveCommandDisposable);
      }

      if (!disposed) {
        setIsLoading(false);
      }
    } catch (err) {
      if (!disposed) {
        setError(err instanceof Error ? err.message : "Failed to load editor");
        setIsLoading(false);
      }
    }
  });

  // Update value when props change
  createEffect(() => {
    const newValue = props.value;
    if (editor && editor.getValue() !== newValue) {
      editor.setValue(newValue);
    }
  });

  // Update language when props change
  createEffect(() => {
    const lang = props.language;
    if (editor && monaco && lang) {
      const model = editor.getModel();
      if (model) {
        monaco.editor.setModelLanguage(model, lang);
      }
    }
  });

  // Update readonly when props change
  createEffect(() => {
    if (editor) {
      editor.updateOptions({ readOnly: props.readonly ?? false });
    }
  });

  // Update theme when props change
  createEffect(() => {
    if (editor && monaco) {
      monaco.editor.setTheme(props.theme ?? "vs-dark");
    }
  });

  onCleanup(() => {
    disposed = true;

    // Dispose all event listeners first
    for (const disposable of disposables) {
      try {
        disposable?.dispose?.();
      } catch {
        // Ignore disposal errors
      }
    }
    disposables.length = 0;

    // Dispose the model before the editor (correct order)
    if (editor) {
      const model = editor.getModel();
      if (model) {
        model.dispose();
      }
      editor.dispose();
    }
  });

  return (
    <div
      style={{
        height: props.height ?? "400px",
        width: "100%",
        position: "relative",
        border: "1px solid var(--vds-panel-border)",
        "border-radius": "4px",
        overflow: "hidden",
      }}
    >
      {isLoading() && (
        <div
          style={{
            position: "absolute",
            top: "50%",
            left: "50%",
            transform: "translate(-50%, -50%)",
            color: "var(--vds-text-secondary)",
          }}
        >
          Loading editor...
        </div>
      )}
      {error() && (
        <div
          style={{
            position: "absolute",
            top: "50%",
            left: "50%",
            transform: "translate(-50%, -50%)",
            color: "var(--vds-error)",
          }}
        >
          Error: {error()}
        </div>
      )}
      <div
        ref={containerRef}
        style={{
          height: "100%",
          width: "100%",
          display: isLoading() || error() ? "none" : "block",
        }}
      />
    </div>
  );
}

export default MonacoEditor;
