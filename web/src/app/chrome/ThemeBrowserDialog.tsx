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
import { message, t } from "../../workbench/locale.ts";

interface ThemeBrowserDialogProps {
  open: boolean;
  onOpenChange: (open: boolean) => void;
}

const filters = [
  { value: "all", label: message("All") },
  { value: "dark", label: message("Dark") },
  { value: "light", label: message("Light") },
  { value: "contrast", label: message("High contrast") },
] as const;

const importMethods = [
  { value: "url", label: message("From URL") },
  { value: "json", label: message("Paste JSON") },
  { value: "file", label: message("Upload file") },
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
            <span>{t(option.label)}</span>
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
  // Messages stay functions so that one on screen follows a language change.
  const [importError, setErrorText] = createSignal<() => string>();
  const setImportError = (text?: () => string) => setErrorText(() => text);
  const [loading, setLoading] = createSignal<() => string>();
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
    const mode = theme.resolvedMode() === "light" ? t("Light") : t("Dark");
    const source = status.usesLocalThemeOverride
      ? theme.themeName()
      : status.usesLocalModeOverride
      ? t("Local mode")
      : status.source === "server-default"
      ? t("Server default")
      : t("Built-in default");
    return {
      title: `${source} · ${mode}`,
      detail: retained
        ? t("A live host update is active. Your profile still has a saved appearance override.")
        : viewer.messageSource === "websocket"
        ? t("Changes apply only to this viewer for the current server.")
        : t("Changes apply only to this viewer."),
      resetLabel: retained ? t("Clear saved override") : reset
        ? status.hasServerDefaultVSCodeTheme
          ? t("Use server default")
          : t("Use built-in default")
        : "",
    };
  });

  const applyTheme = async (
    request: () => VSCodeTheme | Promise<VSCodeTheme>,
    item?: CatalogTheme,
  ) => {
    setImportError();
    setLoading(() => () => item ? t("Loading {name}…", { name: item.name }) : t("Loading theme…"));
    try {
      const data = await request();
      // A remote request can finish after the viewer dismissed this dialog.
      if (disposed || !props.open) return;
      theme.setVSCodeTheme(data.colors, item?.type ?? data.type, item?.name ?? data.name);
      props.onOpenChange(false);
    } catch (error) {
      const reason = error instanceof Error ? error.message : String(error);
      setImportError(() =>
        item
          ? t("Could not load {name}: {reason}", { name: item.name, reason })
          : t("Could not load theme: {reason}", { reason })
      );
    } finally {
      setLoading(undefined);
    }
  };

  return (
    <WorkbenchDialog open={props.open} onOpenChange={props.onOpenChange} size="lg">
      <WorkbenchDialog.Header>
        <WorkbenchDialog.Title>{t("VS Code Themes")}</WorkbenchDialog.Title>
        <WorkbenchDialog.CloseButton>
          <WorkbenchIcon name="close" aria-label={t("Close")} />
        </WorkbenchDialog.CloseButton>
      </WorkbenchDialog.Header>
      <Tabs
        class="rvis-theme-browser"
        defaultValue="browse"
        disabled={busy()}
        onChange={() => setImportError()}
      >
        <Tabs.List class="workbench-panel-tabs rvis-theme-tabs" aria-label={t("Theme source")}>
          <Tabs.Trigger class="workbench-panel-tab" value="browse">{t("Browse themes")}</Tabs.Trigger>
          <Tabs.Trigger class="workbench-panel-tab" value="import">{t("Import custom")}</Tabs.Trigger>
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
                  setImportError();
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
                aria-label={t("Search themes by name, author or tag")}
                placeholder={t("Search by name, author or tag")}
                value={searchQuery()}
                disabled={busy()}
                onInput={(e) => {
                  setImportError();
                  setSearchQuery(e.currentTarget.value);
                }}
              />
              <ThemeChoices
                label={t("Theme type")}
                options={filters}
                value={themeFilter()}
                disabled={busy()}
                onChange={(value) => {
                  setImportError();
                  setThemeFilter(value);
                }}
              />
            </div>
            <div class="rvis-theme-count" role="status">
              {filteredCatalog().length === 0
                ? t("No matching themes. Try another search or filter.")
                : filteredCatalog().length === 1
                ? t("{count} theme", { count: 1 })
                : t("{count} themes", { count: filteredCatalog().length })}
            </div>
            <div class="rvis-theme-grid" aria-busy={busy()}>
              <For each={filteredCatalog()}>
                {(item) => (
                  <button
                    type="button"
                    class="rvis-theme-card"
                    title={item.description}
                    aria-label={t("Apply {name} by {author}", { name: item.name, author: item.author })}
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
              label={t("Import method")}
              options={importMethods}
              value={importMethod()}
              disabled={busy()}
              onChange={(value) => {
                setImportError();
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
                  {t("Theme URL")}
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
                      setImportError();
                      setUrlInput(e.currentTarget.value);
                    }}
                  />
                </label>
                <div class="rvis-setting-hint">
                  {t("Link directly to the JSON file. On GitHub, open the theme file and copy the URL from the Raw view.")}
                </div>
                <button
                  type="submit"
                  class="rvis-button-base"
                  disabled={!urlInput().trim() || busy()}
                >
                  {t("Fetch and apply")}
                </button>
              </form>
            </Show>

            <Show when={importMethod() === "json"}>
              <label class="rvis-setting-field">
                {t("Theme JSON")}
                <textarea
                  class="rvis-input-base"
                  spellcheck={false}
                  rows={9}
                  placeholder={t("Paste the contents of a VS Code theme file")}
                  value={jsonInput()}
                  onInput={(e) => {
                    setImportError();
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
                {t("Apply theme")}
              </button>
            </Show>

            <Show when={importMethod() === "file"}>
              <label class="rvis-setting-field">
                {t("Theme file")}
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
                {(() => {
                  const [before, after] = t(
                    "Choose a VS Code theme file to apply it. Installed themes are usually in {path}.",
                  ).split("{path}");
                  return <>{before}<code>~/.vscode/extensions/[extension]/themes/</code>{after}</>;
                })()}
              </div>
            </Show>
          </Tabs.Content>
        </WorkbenchDialog.Body>

        <Show when={loading()}>
          {(text) => <div role="status" class="rvis-theme-message">{text()()}</div>}
        </Show>
        <Show when={importError()}>
          {(text) => <div role="alert" class="rvis-theme-message" tabIndex={0}>{text()()}</div>}
        </Show>
      </Tabs>
    </WorkbenchDialog>
  );
};

export default ThemeBrowserDialog;
