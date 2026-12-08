/**
 * ThemeBrowserDialog - Dialog for browsing and importing VS Code themes.
 *
 * Uses ViserDialog with size="lg" for consistent sizing.
 */
import { Component, createMemo, createSignal, For, Show } from "solid-js";
import { useViewer } from "../context/ViewerContext.tsx";
import { useTheme } from "../theme/index.ts";
import {
  type CatalogTheme,
  loadTheme,
  vscodeThemeCatalog,
} from "../theme/VSCodeThemeCatalog.ts";
import {
  fetchVSCodeThemeWithIncludes,
  loadVSCodeThemeFromFile,
} from "../theme/VSCodeTheme.ts";
import {
  buttonBase,
  buttonGroupContainer,
  buttonGroupItem,
  themeCard,
} from "./ComponentStyles.css.ts";
import ViserDialog from "./ViserDialog.tsx";

interface ThemeBrowserDialogProps {
  open: boolean;
  onOpenChange: (open: boolean) => void;
}

export const ThemeBrowserDialog: Component<ThemeBrowserDialogProps> = (
  props,
) => {
  const theme = useTheme();
  const viewer = useViewer();
  const [activeTab, setActiveTab] = createSignal<"browse" | "import">("browse");
  const [importMethod, setImportMethod] = createSignal<"json" | "url" | "file">(
    "url",
  );
  const [themeFilter, setThemeFilter] = createSignal<"all" | "dark" | "light">(
    "all",
  );
  const [searchQuery, setSearchQuery] = createSignal("");
  const [jsonInput, setJsonInput] = createSignal("");
  const [urlInput, setUrlInput] = createSignal("");
  const [importError, setImportError] = createSignal<string | null>(null);
  const [isLoading, setIsLoading] = createSignal(false);
  const [loadingThemeId, setLoadingThemeId] = createSignal<string | null>(null);

  const filteredCatalog = createMemo(() => {
    let themes = vscodeThemeCatalog;

    // Filter by type
    if (themeFilter() !== "all") {
      themes = themes.filter((t) => t.type === themeFilter());
    }

    // Filter by search query
    const query = searchQuery().toLowerCase();
    if (query) {
      themes = themes.filter(
        (t) =>
          t.name.toLowerCase().includes(query) ||
          t.author.toLowerCase().includes(query) ||
          t.tags.some((tag) => tag.includes(query)),
      );
    }

    return themes;
  });

  const appearanceStatusSummary = createMemo(() => {
    const status = theme.appearanceStatus();
    const subject = viewer.messageSource === "websocket"
      ? "Active server theme"
      : "Standalone theme";

    if (status.usesLocalThemeOverride) {
      return {
        title: `${subject}: local VS Code theme override active`,
        detail: status.hasServerDefaultVSCodeTheme
          ? "A server-provided default is available, but this viewer is using a locally selected theme."
          : "No server-provided default theme is active for this viewer.",
        canReset: true,
      };
    }

    if (status.usesLocalModeOverride) {
      return {
        title: `${subject}: local light/dark override active`,
        detail: status.hasServerDefaultVSCodeTheme
          ? "This viewer is forcing a local light/dark mode instead of following the server default theme."
          : "This viewer is forcing a local light/dark mode.",
        canReset: true,
      };
    }

    if (status.source === "server-default") {
      return {
        title: `${subject}: following server default`,
        detail:
          "This viewer is currently using the backend-provided default VS Code theme.",
        canReset: false,
      };
    }

    return {
      title: `${subject}: using built-in fallback`,
      detail:
        "No local override or active server default theme is applied, so the built-in fallback theme is in use.",
      canReset: false,
    };
  });

  const handleApplyCatalogTheme = async (catalogTheme: CatalogTheme) => {
    setImportError(null);
    setLoadingThemeId(catalogTheme.id);
    try {
      const themeData = await loadTheme(catalogTheme.source);
      theme.setVSCodeTheme(themeData.colors, catalogTheme.type);
      props.onOpenChange(false);
    } catch (e) {
      setImportError(
        `Failed to load ${catalogTheme.name}: ${
          e instanceof Error ? e.message : "Unknown error"
        }`,
      );
    } finally {
      setLoadingThemeId(null);
    }
  };

  const handleImportJson = () => {
    setImportError(null);
    try {
      const success = theme.loadVSCodeTheme(jsonInput());
      if (success) {
        props.onOpenChange(false);
        setJsonInput("");
      } else {
        setImportError("Failed to parse theme JSON");
      }
    } catch (e) {
      setImportError(
        `Error: ${e instanceof Error ? e.message : "Unknown error"}`,
      );
    }
  };

  const handleImportUrl = async () => {
    setImportError(null);
    setIsLoading(true);
    try {
      const themeData = await fetchVSCodeThemeWithIncludes(urlInput());
      theme.setVSCodeTheme(
        themeData.colors,
        themeData.type as "dark" | "light",
      );
      props.onOpenChange(false);
      setUrlInput("");
    } catch (e) {
      setImportError(
        `Error: ${e instanceof Error ? e.message : "Failed to fetch theme"}`,
      );
    } finally {
      setIsLoading(false);
    }
  };

  const handleFileUpload = async (e: Event) => {
    const input = e.target as HTMLInputElement;
    const file = input.files?.[0];
    if (!file) return;

    setImportError(null);
    setIsLoading(true);
    try {
      const themeData = await loadVSCodeThemeFromFile(file);
      theme.setVSCodeTheme(
        themeData.colors,
        themeData.type as "dark" | "light",
      );
      props.onOpenChange(false);
    } catch (e) {
      setImportError(
        `Error: ${
          e instanceof Error ? e.message : "Failed to load theme file"
        }`,
      );
    } finally {
      setIsLoading(false);
      input.value = "";
    }
  };

  const styles = {
    mainTabs: {
      display: "flex",
      "border-bottom": "1px solid var(--vscode-editorWidget-border)",
      padding: "0 var(--viser-spacing-md)",
    },
    statusCard: {
      display: "flex",
      "align-items": "flex-start",
      "justify-content": "space-between",
      gap: "var(--viser-spacing-md)",
      padding: "var(--viser-spacing-sm) var(--viser-spacing-md)",
      margin:
        "0 var(--viser-spacing-md) var(--viser-spacing-md) var(--viser-spacing-md)",
      border: "1px solid var(--vscode-editorWidget-border)",
      "border-radius": "var(--viser-radius-sm)",
      background: "var(--vscode-editorWidget-background)",
    },
    statusText: {
      display: "flex",
      "flex-direction": "column" as const,
      gap: "var(--viser-spacing-xs)",
    },
    statusTitle: {
      margin: "0",
      "font-size": "var(--viser-typography-fontSize-sm)",
      "font-weight": "var(--viser-typography-fontWeight-medium)",
      color: "var(--vscode-editor-foreground)",
    },
    statusDetail: {
      margin: "0",
      "font-size": "var(--viser-typography-fontSize-sm)",
      color: "var(--vscode-descriptionForeground)",
    },
    mainTab: {
      padding: "var(--viser-spacing-sm) var(--viser-spacing-md)",
      border: "none",
      background: "transparent",
      color: "var(--vscode-descriptionForeground)",
      cursor: "pointer",
      "font-size": "var(--viser-typography-fontSize-sm)",
      "border-bottom": "2px solid transparent",
      "margin-bottom": "-1px",
    },
    mainTabActive: {
      color: "var(--vscode-editor-foreground)",
      "border-bottom-color": "var(--vscode-button-background)",
    },
    filterRow: {
      display: "flex",
      gap: "var(--viser-spacing-md)",
      "margin-bottom": "var(--viser-spacing-md)",
      "align-items": "center",
    },
    searchInput: {
      flex: "1",
      padding: "var(--viser-spacing-sm) var(--viser-spacing-md)",
      border: "1px solid var(--vscode-editorWidget-border)",
      "border-radius": "var(--viser-radius-sm)",
      background: "var(--vscode-input-background)",
      color: "var(--vscode-input-foreground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
    themeGrid: {
      display: "grid",
      "grid-template-columns": "repeat(auto-fill, minmax(200px, 1fr))",
      gap: "var(--viser-spacing-md)",
    },
    themeCardStyle: {
      border: "1px solid var(--vscode-editorWidget-border)",
      "border-radius": "var(--viser-radius-sm)",
      overflow: "hidden",
      cursor: "pointer",
      transition: "border-color 0.15s, box-shadow 0.15s",
    },
    themePreview: {
      height: "60px",
      display: "flex",
      "align-items": "center",
      "justify-content": "center",
      gap: "var(--viser-spacing-xs)",
      padding: "var(--viser-spacing-sm)",
    },
    colorDot: {
      width: "28px",
      height: "28px",
      "border-radius": "50%",
      border: "2px solid var(--viser-overlay-light)",
    },
    themeInfo: {
      padding: "var(--viser-spacing-sm) var(--viser-spacing-md)",
      "border-top": "1px solid var(--vscode-editorWidget-border)",
    },
    themeName: {
      "font-size": "var(--viser-typography-fontSize-sm)",
      "font-weight": "var(--viser-typography-fontWeight-normal)",
      margin: "0 0 2px 0",
    },
    themeAuthor: {
      "font-size": "var(--viser-typography-fontSize-sm)",
      color: "var(--vscode-descriptionForeground)",
      margin: "0",
    },
    textarea: {
      width: "100%",
      height: "180px",
      "font-family": "monospace",
      "font-size": "var(--viser-typography-fontSize-sm)",
      padding: "var(--viser-spacing-sm)",
      border: "1px solid var(--vscode-editorWidget-border)",
      "border-radius": "var(--viser-radius-sm)",
      background: "var(--vscode-input-background)",
      color: "var(--vscode-input-foreground)",
      resize: "vertical" as const,
    },
    input: {
      width: "100%",
      padding: "var(--viser-spacing-sm)",
      border: "1px solid var(--vscode-editorWidget-border)",
      "border-radius": "var(--viser-radius-sm)",
      background: "var(--vscode-input-background)",
      color: "var(--vscode-input-foreground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
    buttonRow: {
      display: "flex",
      gap: "var(--viser-spacing-sm)",
      "margin-top": "var(--viser-spacing-md)",
      "justify-content": "flex-end",
    },
    button: {
      padding: "var(--viser-spacing-xs) var(--viser-spacing-md)",
      border: "none",
      "border-radius": "var(--viser-radius-sm)",
      cursor: "pointer",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
    primaryButton: {
      background: "var(--vscode-button-background)",
      color: "var(--vscode-button-foreground)",
    },
    error: {
      color: "var(--vscode-errorForeground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
      "margin-top": "var(--viser-spacing-sm)",
      padding: "var(--viser-spacing-sm)",
      background: "var(--viser-error-background)",
      "border-radius": "var(--viser-radius-sm)",
    },
    hint: {
      color: "var(--vscode-descriptionForeground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
      "margin-top": "var(--viser-spacing-sm)",
    },
    loadingOverlay: {
      position: "absolute" as const,
      inset: "0",
      background: "var(--viser-overlay-medium)",
      display: "flex",
      "align-items": "center",
      "justify-content": "center",
      "border-radius": "var(--viser-radius-sm)",
      color: "var(--vscode-editor-foreground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
  };

  return (
    <ViserDialog open={props.open} onOpenChange={props.onOpenChange} size="lg">
      <ViserDialog.Header>
        <ViserDialog.Title>VS Code Themes</ViserDialog.Title>
        <ViserDialog.CloseButton />
      </ViserDialog.Header>

      {/* Main Tabs */}
      <div style={styles.mainTabs}>
        <button
          type="button"
          style={{
            ...styles.mainTab,
            ...(activeTab() === "browse" ? styles.mainTabActive : {}),
          }}
          onClick={() =>
            setActiveTab("browse")}
        >
          Browse Themes
        </button>
        <button
          type="button"
          style={{
            ...styles.mainTab,
            ...(activeTab() === "import" ? styles.mainTabActive : {}),
          }}
          onClick={() =>
            setActiveTab("import")}
        >
          Import Custom
        </button>
      </div>

      <div style={styles.statusCard}>
        <div style={styles.statusText}>
          <p style={styles.statusTitle}>{appearanceStatusSummary().title}</p>
          <p style={styles.statusDetail}>{appearanceStatusSummary().detail}</p>
        </div>
        <Show when={appearanceStatusSummary().canReset}>
          <button
            type="button"
            style={{
              ...styles.button,
              ...styles.primaryButton,
              "flex-shrink": 0,
            }}
            onClick={() =>
              theme.resetAppearanceOverrides()}
          >
            Follow Server/Default
          </button>
        </Show>
      </div>

      <ViserDialog.Body showSeparator={false}>
        {/* Browse Tab */}
        <Show when={activeTab() === "browse"}>
          {/* Filter Row */}
          <div style={styles.filterRow}>
            <input
              type="text"
              placeholder="Search themes..."
              style={styles.searchInput}
              value={searchQuery()}
              onInput={(e) => setSearchQuery(e.currentTarget.value)}
            />
            <div class={buttonGroupContainer}>
              {(["all", "dark", "light"] as const).map((filter, index, arr) => (
                <button
                  type="button"
                  class={`${buttonBase} ${buttonGroupItem}`}
                  onClick={() => setThemeFilter(filter)}
                  style={{
                    "flex-grow": "1",
                    "flex-basis": "0",
                    padding: "0.2rem 0.75rem",
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    border: "none",
                    "border-right": index < arr.length - 1
                      ? "1px solid var(--vscode-editorWidget-border)"
                      : "none",
                    "border-radius": "0",
                    "background-color": themeFilter() === filter
                      ? "var(--vscode-button-secondaryBackground)"
                      : "transparent",
                    color: themeFilter() === filter
                      ? "var(--vscode-button-secondaryForeground)"
                      : "var(--vscode-foreground)",
                    cursor: "pointer",
                    transition: "background-color 0.15s ease, color 0.15s ease",
                  }}
                >
                  {filter === "all"
                    ? "All"
                    : filter === "dark"
                    ? "Dark"
                    : "Light"}
                </button>
              ))}
            </div>
          </div>

          {/* Theme Grid */}
          <div style={styles.themeGrid}>
            <For each={filteredCatalog()}>
              {(catalogTheme) => (
                <div
                  class={themeCard}
                  style={styles.themeCardStyle}
                  onClick={() => handleApplyCatalogTheme(catalogTheme)}
                >
                  {/* Color Preview */}
                  <div
                    style={{
                      ...styles.themePreview,
                      background: catalogTheme.preview.background,
                      position: "relative",
                    }}
                  >
                    <Show when={loadingThemeId() === catalogTheme.id}>
                      <div style={styles.loadingOverlay}>Loading...</div>
                    </Show>
                    <div
                      style={{
                        ...styles.colorDot,
                        background: catalogTheme.preview.foreground,
                      }}
                    />
                    <div
                      style={{
                        ...styles.colorDot,
                        background: catalogTheme.preview.accent,
                      }}
                    />
                    <div
                      style={{
                        ...styles.colorDot,
                        background: catalogTheme.preview.secondary,
                      }}
                    />
                  </div>
                  {/* Info */}
                  <div style={styles.themeInfo}>
                    <p style={styles.themeName}>{catalogTheme.name}</p>
                    <p style={styles.themeAuthor}>by {catalogTheme.author}</p>
                  </div>
                </div>
              )}
            </For>
          </div>

          <Show when={filteredCatalog().length === 0}>
            <p
              style={{
                "text-align": "center",
                color: "var(--vscode-descriptionForeground)",
              }}
            >
              No themes found matching your search.
            </p>
          </Show>
        </Show>

        {/* Import Tab */}
        <Show when={activeTab() === "import"}>
          {/* Import Method Tabs */}
          <div style={{ "margin-bottom": "var(--viser-spacing-md)" }}>
            <div class={buttonGroupContainer}>
              {([
                { value: "url", label: "From URL" },
                { value: "json", label: "Paste JSON" },
                { value: "file", label: "Upload File" },
              ] as const).map((method, index, arr) => (
                <button
                  type="button"
                  class={`${buttonBase} ${buttonGroupItem}`}
                  onClick={() => setImportMethod(method.value)}
                  style={{
                    "flex-grow": "1",
                    "flex-basis": "0",
                    padding: "0.2rem 0.75rem",
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    border: "none",
                    "border-right": index < arr.length - 1
                      ? "1px solid var(--vscode-editorWidget-border)"
                      : "none",
                    "border-radius": "0",
                    "background-color": importMethod() === method.value
                      ? "var(--vscode-button-secondaryBackground)"
                      : "transparent",
                    color: importMethod() === method.value
                      ? "var(--vscode-button-secondaryForeground)"
                      : "var(--vscode-foreground)",
                    cursor: "pointer",
                    transition: "background-color 0.15s ease, color 0.15s ease",
                  }}
                >
                  {method.label}
                </button>
              ))}
            </div>
          </div>

          {/* URL Input */}
          <Show when={importMethod() === "url"}>
            <input
              type="url"
              style={styles.input}
              placeholder="https://raw.githubusercontent.com/.../theme.json"
              value={urlInput()}
              onInput={(e) => setUrlInput(e.currentTarget.value)}
            />
            <p style={styles.hint}>
              Enter a URL to any VS Code theme JSON file. GitHub raw URLs work
              great!
              <br />
              <br />
              <strong>How to find theme URLs:</strong>
              <br />
              1. Go to the theme's GitHub repository
              <br />
              2. Navigate to the themes folder (usually themes/ or src/)
              <br />
              3. Click on the .json theme file
              <br />
              4. Click "Raw" button and copy the URL
            </p>
            <div style={styles.buttonRow}>
              <button
                type="button"
                style={{ ...styles.button, ...styles.primaryButton }}
                onClick={handleImportUrl}
                disabled={!urlInput().trim() || isLoading()}
              >
                {isLoading() ? "Loading..." : "Fetch & Apply"}
              </button>
            </div>
          </Show>

          {/* JSON Paste */}
          <Show when={importMethod() === "json"}>
            <textarea
              style={styles.textarea}
              placeholder='Paste VS Code theme JSON here...

{
  "name": "My Theme",
  "type": "dark",
  "colors": {
    "editor.background": "#1e1e1e",
    "editor.foreground": "#d4d4d4",
    ...
  }
}'
              value={jsonInput()}
              onInput={(e) => setJsonInput(e.currentTarget.value)}
            />
            <p style={styles.hint}>
              Paste the contents of a VS Code theme JSON file.
            </p>
            <div style={styles.buttonRow}>
              <button
                type="button"
                style={{ ...styles.button, ...styles.primaryButton }}
                onClick={handleImportJson}
                disabled={!jsonInput().trim()}
              >
                Apply Theme
              </button>
            </div>
          </Show>

          {/* File Upload */}
          <Show when={importMethod() === "file"}>
            <input
              type="file"
              accept=".json"
              style={styles.input}
              onChange={handleFileUpload}
            />
            <p style={styles.hint}>
              Upload a VS Code theme JSON file from your computer.
              <br />
              <br />
              You can export themes from VS Code by copying them from:
              <br />
              <code
                style={{ "font-size": "var(--viser-typography-fontSize-sm)" }}
              >
                ~/.vscode/extensions/[theme-extension]/themes/
              </code>
            </p>
          </Show>
        </Show>

        {/* Error Message */}
        <Show when={importError()}>
          <p style={styles.error}>{importError()}</p>
        </Show>
      </ViserDialog.Body>
    </ViserDialog>
  );
};

export default ThemeBrowserDialog;
