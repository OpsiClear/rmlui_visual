import { Tabs } from "@kobalte/core/tabs";
import {
  type Component,
  createMemo,
  createSignal,
  createUniqueId,
  For,
  onCleanup,
  Show,
} from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useTheme } from "../../theme/index.ts";
import {
  type CatalogTheme,
  loadTheme,
  searchThemes,
  vscodeThemeCatalog,
} from "../../theme/VSCodeThemeCatalog.ts";
import {
  fetchVSCodeThemeWithIncludes,
  loadVSCodeThemeFromFile,
  parseThemeJson,
  type VSCodeTheme,
} from "../../theme/VSCodeTheme.ts";
import WorkbenchDialog from "../../workbench/ui/WorkbenchDialog.tsx";

interface ThemeBrowserDialogProps {
  open: boolean;
  onOpenChange: (open: boolean) => void;
}

const filters = [
  { value: "all", label: "All" },
  { value: "dark", label: "Dark" },
  { value: "light", label: "Light" },
  { value: "contrast", label: "High contrast" },
] as const;

const importMethods = [
  { value: "url", label: "From URL" },
  { value: "json", label: "Paste JSON" },
  { value: "file", label: "Upload file" },
] as const;

function ThemeChoices<T extends string>(props: {
  label: string;
  options: readonly { value: T; label: string }[];
  value: T;
  disabled: boolean;
  onChange: (value: T) => void;
}) {
  const name = createUniqueId();
  return (
    <fieldset
      class="rvis-theme-choices"
      aria-label={props.label}
      disabled={props.disabled}
    >
      <For each={props.options}>
        {(option) => (
          <label>
            <input
              type="radio"
              name={name}
              value={option.value}
              checked={props.value === option.value}
              onChange={() => props.onChange(option.value)}
            />
            <span>{option.label}</span>
          </label>
        )}
      </For>
    </fieldset>
  );
}

export const ThemeBrowserDialog: Component<ThemeBrowserDialogProps> = (
  props,
) => {
  const theme = useTheme();
  const viewer = useViewer();
  const [importMethod, setImportMethod] = createSignal<
    typeof importMethods[number]["value"]
  >("url");
  const [themeFilter, setThemeFilter] = createSignal<
    typeof filters[number]["value"]
  >("all");
  const [searchQuery, setSearchQuery] = createSignal("");
  const [jsonInput, setJsonInput] = createSignal("");
  const [urlInput, setUrlInput] = createSignal("");
  const [importError, setImportError] = createSignal("");
  const [loading, setLoading] = createSignal("");
  const busy = () => !!loading();
  let status!: HTMLDivElement;
  let disposed = false;
  onCleanup(() => {
    disposed = true;
  });

  const filteredCatalog = createMemo(() => {
    const query = searchQuery().trim();
    const themes = query ? searchThemes(query) : vscodeThemeCatalog;
    const filter = themeFilter();
    if (filter === "all") return themes;
    return themes.filter(({ type }) =>
      filter === "contrast"
        ? type === "hc" || type === "hcLight"
        : type === filter
    );
  });

  const activePreset = createMemo(theme.themePreset);
  const appearance = createMemo(() => {
    const status = theme.appearanceStatus();
    const reset = status.hasUserVSCodeTheme || status.hasExplicitModePreference;
    const retained = reset && !status.usesLocalThemeOverride && !status.usesLocalModeOverride;
    const mode = theme.resolvedMode() === "light" ? "Light" : "Dark";
    const source = status.usesLocalThemeOverride
      ? theme.themeName()
      : status.usesLocalModeOverride
      ? "Local mode"
      : status.source === "server-default"
      ? "Server default"
      : "Built-in default";
    return {
      title: `${source} · ${mode}`,
      detail: retained
        ? "A live host update is active. Your profile still has a saved appearance override."
        : viewer.messageSource === "websocket"
        ? "Changes apply only to this viewer for the current server."
        : "Changes apply only to this viewer.",
      resetLabel: retained ? "Clear saved override" : reset
        ? status.hasServerDefaultVSCodeTheme
          ? "Use server default"
          : "Use built-in default"
        : "",
    };
  });

  const applyTheme = async (
    request: () => VSCodeTheme | Promise<VSCodeTheme>,
    item?: CatalogTheme,
  ) => {
    setImportError("");
    setLoading(item ? `Loading ${item.name}…` : "Loading theme…");
    try {
      const data = await request();
      // A remote request can finish after the viewer dismissed this dialog.
      if (disposed || !props.open) return;
      theme.setVSCodeTheme(data.colors, item?.type ?? data.type, item?.name ?? data.name);
      props.onOpenChange(false);
    } catch (error) {
      const name = item?.name ?? "theme";
      setImportError(
        `Could not load ${name}: ${
          error instanceof Error ? error.message : String(error)
        }`,
      );
    } finally {
      setLoading("");
    }
  };

  return (
    <WorkbenchDialog open={props.open} onOpenChange={props.onOpenChange} size="lg">
      <WorkbenchDialog.Header>
        <WorkbenchDialog.Title>VS Code Themes</WorkbenchDialog.Title>
        <WorkbenchDialog.CloseButton>
          <WorkbenchIcon name="close" aria-label="Close" />
        </WorkbenchDialog.CloseButton>
      </WorkbenchDialog.Header>
      <Tabs
        class="rvis-theme-browser"
        defaultValue="browse"
        disabled={busy()}
        onChange={() => setImportError("")}
      >
        <Tabs.List class="workbench-panel-tabs rvis-theme-tabs" aria-label="Theme source">
          <Tabs.Trigger class="workbench-panel-tab" value="browse">Browse themes</Tabs.Trigger>
          <Tabs.Trigger class="workbench-panel-tab" value="import">Import custom</Tabs.Trigger>
        </Tabs.List>

        <WorkbenchDialog.Body>
          <div class="rvis-theme-status">
            <div ref={status} role="status" tabIndex={-1}>
              <strong>{appearance().title}</strong>
              <div class="rvis-setting-hint">{appearance().detail}</div>
            </div>
            <Show when={appearance().resetLabel}>
              <button
                type="button"
                class="rvis-button-base rvis-button-secondary"
                disabled={busy()}
                onClick={() => {
                  setImportError("");
                  theme.resetAppearanceOverrides();
                  status.focus();
                }}
              >
                {appearance().resetLabel}
              </button>
            </Show>
          </div>

          <Tabs.Content value="browse">
            <div class="rvis-theme-filters">
              <input
                type="search"
                class="rvis-input-base"
                aria-label="Search themes by name, author or tag"
                placeholder="Search by name, author or tag"
                value={searchQuery()}
                disabled={busy()}
                onInput={(e) => {
                  setImportError("");
                  setSearchQuery(e.currentTarget.value);
                }}
              />
              <ThemeChoices
                label="Theme type"
                options={filters}
                value={themeFilter()}
                disabled={busy()}
                onChange={(value) => {
                  setImportError("");
                  setThemeFilter(value);
                }}
              />
            </div>
            <div class="rvis-theme-count" role="status">
              {filteredCatalog().length === 0
                ? "No matching themes. Try another search or filter."
                : `${filteredCatalog().length} ${
                  filteredCatalog().length === 1 ? "theme" : "themes"
                }`}
            </div>
            <div class="rvis-theme-grid" aria-busy={busy()}>
              <For each={filteredCatalog()}>
                {(item) => (
                  <button
                    type="button"
                    class="rvis-theme-card"
                    title={item.description}
                    aria-label={`Apply ${item.name} by ${item.author}`}
                    aria-disabled={busy()}
                    aria-pressed={item.preset ? activePreset() === item.preset : undefined}
                    onClick={() => {
                      if (busy()) return;
                      if (item.preset) {
                        theme.setThemePreset(item.preset);
                        props.onOpenChange(false);
                      } else applyTheme(() => loadTheme(item.source), item);
                    }}
                  >
                    <span
                      aria-hidden="true"
                      class="rvis-theme-preview"
                      style={{
                        background: item.preview.background,
                        color: item.preview.foreground,
                        "border-color": item.preview.secondary,
                        "--preview-accent": item.preview.accent,
                      }}
                    >
                      <span>Aa</span>
                      <span class="rvis-theme-sample" />
                    </span>
                    <span class="rvis-theme-name">{item.name}</span>
                    <span class="rvis-theme-author">{item.author}</span>
                  </button>
                )}
              </For>
            </div>
          </Tabs.Content>

          <Tabs.Content value="import" class="rvis-theme-import">
            <ThemeChoices
              label="Import method"
              options={importMethods}
              value={importMethod()}
              disabled={busy()}
              onChange={(value) => {
                setImportError("");
                setImportMethod(value);
              }}
            />
            <Show when={importMethod() === "url"}>
              <form
                onSubmit={(event) => {
                  event.preventDefault();
                  if (urlInput().trim() && !busy()) {
                    applyTheme(() => fetchVSCodeThemeWithIncludes(urlInput().trim()));
                  }
                }}
              >
                <label class="rvis-setting-field">
                  Theme URL
                  <input
                    type="text"
                    inputmode="url"
                    spellcheck={false}
                    class="rvis-input-base"
                    placeholder="https://example.com/theme.json"
                    value={urlInput()}
                    disabled={busy()}
                    required
                    onInput={(e) => {
                      setImportError("");
                      setUrlInput(e.currentTarget.value);
                    }}
                  />
                </label>
                <div class="rvis-setting-hint">
                  Link directly to the JSON file. On GitHub, open the theme file
                  and copy the URL from the Raw view.
                </div>
                <button
                  type="submit"
                  class="rvis-button-base"
                  disabled={!urlInput().trim() || busy()}
                >
                  Fetch and apply
                </button>
              </form>
            </Show>

            <Show when={importMethod() === "json"}>
              <label class="rvis-setting-field">
                Theme JSON
                <textarea
                  class="rvis-input-base"
                  spellcheck={false}
                  rows={9}
                  placeholder="Paste the contents of a VS Code theme file"
                  value={jsonInput()}
                  onInput={(e) => {
                    setImportError("");
                    setJsonInput(e.currentTarget.value);
                  }}
                />
              </label>
              <button
                type="button"
                class="rvis-button-base"
                disabled={!jsonInput().trim()}
                onClick={() => applyTheme(() => parseThemeJson(jsonInput()))}
              >
                Apply theme
              </button>
            </Show>

            <Show when={importMethod() === "file"}>
              <label class="rvis-setting-field">
                Theme file
                <input
                  type="file"
                  accept=".json,.jsonc"
                  disabled={busy()}
                  onChange={(e) => {
                    const file = e.currentTarget.files?.[0];
                    if (!file) return;
                    e.currentTarget.value = "";
                    applyTheme(() => loadVSCodeThemeFromFile(file));
                  }}
                />
              </label>
              <div class="rvis-setting-hint">
                Choose a VS Code theme file to apply it. Installed themes are
                usually in <code>~/.vscode/extensions/[extension]/themes/</code>.
              </div>
            </Show>
          </Tabs.Content>
        </WorkbenchDialog.Body>

        <Show when={loading()}>
          <div role="status" class="rvis-theme-message">{loading()}</div>
        </Show>
        <Show when={importError()}>
          <div role="alert" class="rvis-theme-message" tabIndex={0}>
            {importError()}
          </div>
        </Show>
      </Tabs>
    </WorkbenchDialog>
  );
};

export default ThemeBrowserDialog;
