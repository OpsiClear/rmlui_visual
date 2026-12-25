import { createEffect, createMemo, createSignal, createUniqueId, For, type JSX, onCleanup, Show } from "solid-js";
import { accessibleIconName, stripIcons } from "../icons/iconNames.ts";
import { useTheme, vscodeThemePresets } from "../theme/index.ts";
import { commandCenterId, layoutButtons } from "./components/chromeVisibility.ts";
import { frameworkSettings } from "./generated/settingsContract.ts";
import { language, locales, t } from "./locale.ts";
import { type PreferenceScope, settings, themeSetting } from "./workbenchPreferences.ts";
import { fitsSetting, type SettingsCatalog, type SettingValue } from "./workbenchPreferencesData.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";

/** One setting as declared, by the framework or by the application. Its texts are English until shown. */
export interface SettingRow {
  readonly id: string;
  readonly title: string;
  readonly description?: string;
  readonly section: string;
  readonly default: SettingValue | readonly string[];
  readonly choices?: readonly SettingChoice[];
  readonly minimum?: number;
  readonly maximum?: number;
  readonly step?: number;
  readonly unit?: string;
  readonly keywords?: string;
}

interface SettingChoice {
  readonly value: string | number;
  readonly label: string;
}

export interface SettingSection {
  /** Unique, even when the application reuses a framework section's title. */
  readonly key: string;
  readonly title: string;
  readonly application: boolean;
  readonly rows: readonly SettingRow[];
}

/** What a row needs from the panel around it. */
export interface SettingsPanel {
  readonly store: WorkbenchStore;
  scope(): PreferenceScope;
  /** Apply a change, and tell the host's story recorder about it. */
  perform(interaction: "settings.change" | "settings.reset", run: () => void): void;
  focusSearch(): void;
}

const languageSetting = settings.language.id;
const notificationSettings = "Notifications";
const themeChoices = frameworkSettings.theme.choices;

/** Framework sections first, then the application's own, in the order they were declared. */
export function settingSections(catalog: SettingsCatalog, notifications: boolean): SettingSection[] {
  const sections = new Map<string, { title: string; application: boolean; rows: SettingRow[] }>();
  function add(row: SettingRow, application: boolean) {
    const key = `${application ? "application" : "framework"}:${row.section}`;
    const section = sections.get(key);
    if (section) section.rows.push(row);
    else sections.set(key, { title: row.section, application, rows: [row] });
  }
  for (const setting of Object.values(frameworkSettings)) {
    if ("hidden" in setting) continue;
    const offered = setting.kind === "core" || (catalog.framework?.includes(setting.id) ?? true);
    if (offered && (notifications || setting.section !== notificationSettings)) add(setting, false);
  }
  for (const setting of catalog.settings) add(setting, true);
  return [...sections].map(([key, section]) => ({ key, ...section }));
}

/** Themes and languages go by their own names. */
function choiceLabel({ id }: SettingRow, { value, label }: SettingChoice) {
  return id === themeSetting || (id === languageSetting && value !== "auto") ? label : t(label);
}

/** Lowercase text that finds a setting, in English and in the current language. */
export function settingSearchText(row: SettingRow) {
  const { id, title, section, description = "", keywords = "", choices = [] } = row;
  const texts = [title, section, description, keywords, ...choices.map(({ label }) => label)];
  const shown = [title, section, description, keywords].map((text) => text && t(text));
  return [id, ...texts, ...shown, ...choices.map((choice) => choiceLabel(row, choice))].join("\n").toLowerCase();
}

export function ThemeSelect(props: {
  id: string;
  describedBy?: string;
  /** A preset, "custom", or "" to follow the host. */
  selected: string;
  choose: (preset: string) => void;
}) {
  const theme = useTheme();
  const initial = () => t("Default ({name})", { name: theme.defaultTheme().name });
  const group = (builtin: boolean) => (
    <For each={themeChoices.filter(({ value }) => (!!vscodeThemePresets[value].preset || value === "obsidian" || value === "paper") === builtin)}>
      {({ value, label }) => <option value={value}>{label}</option>}
    </For>
  );
  const picker = (
    <select
      id={props.id}
      class="rvis-input-base"
      title={props.selected === "custom" ? t("Custom theme")
        : themeChoices.find(({ value }) => value === props.selected)?.label ?? initial()}
      aria-describedby={props.describedBy}
      onChange={(event) => props.choose(event.currentTarget.value)}
    >
      <option value="">{initial()}</option>
      <Show when={props.selected === "custom"}><option value="custom" disabled>{t("Custom theme")}</option></Show>
      <optgroup label={t("VS Code built-in")}>{group(true)}</optgroup>
      <optgroup label={t("Community")}>{group(false)}</optgroup>
    </select>
  ) as HTMLSelectElement;
  // The options mount after the control, and "Custom theme" comes and goes.
  createEffect(() => { picker.value = props.selected; });
  return picker;
}

/** A number or text field. Input that does not fit stays in the field and is not saved. */
function Field(props: {
  row: SettingRow;
  id: string;
  describedBy?: string;
  value: SettingValue;
  invalid: boolean;
  setInvalid: (invalid: boolean) => void;
  commit: (value: SettingValue) => void;
}) {
  const { row } = props;
  const numeric = typeof row.default === "number";
  const unit = `${props.id}-unit`;
  let input!: HTMLInputElement;
  let edited = false;
  // An empty or malformed number reads as NaN, which never fits.
  const read = () => numeric ? Number.parseFloat(input.value) : input.value;
  function save() {
    edited = false;
    const value = read();
    const fits = fitsSetting(row, value);
    props.setInvalid(!fits);
    if (fits) props.commit(value);
  }
  createEffect(() => {
    input.value = String(props.value);
    edited = false;
    props.setInvalid(false);
  });
  // Closing the panel removes a focused field without a change event.
  onCleanup(() => { if (edited) save(); });
  return (
    <>
      <input
        ref={input}
        id={props.id}
        type={numeric ? "number" : "text"}
        class="rvis-input-base"
        min={row.minimum}
        max={row.maximum}
        step={numeric ? row.step ?? "any" : undefined}
        aria-invalid={props.invalid}
        aria-describedby={[row.unit && unit, props.describedBy].filter(Boolean).join(" ") || undefined}
        onInput={() => {
          edited = true;
          if (props.invalid && fitsSetting(row, read())) props.setInvalid(false);
        }}
        onChange={save}
      />
      <Show when={row.unit}>{(text) => <span id={unit} class="wb-setting-unit">{t(text())}</span>}</Show>
    </>
  );
}

function fieldProblem({ default: initial, minimum, maximum }: SettingRow) {
  if (typeof initial === "string") return t("This text is too long. Use at most 1024 bytes.");
  if (minimum !== undefined && maximum !== undefined) {
    return t("Enter a number from {minimum} to {maximum}.", { minimum, maximum });
  }
  if (minimum !== undefined) return t("Enter a number of at least {minimum}.", { minimum });
  if (maximum !== undefined) return t("Enter a number of at most {maximum}.", { maximum });
  return t("Enter a number.");
}

/** Toolbar and status bar items that the user has hidden, each with a way back. */
function HiddenItems(props: { row: SettingRow; panel: SettingsPanel; items: readonly string[]; labelledBy: string }) {
  const { store } = props.panel;
  function name(key: string) {
    // An editor's tool is stored with its view in front.
    const id = key.slice(key.lastIndexOf(":") + 1);
    const status = store.statusBarItems().find((item) => item.id === key);
    if (status) return stripIcons(t(status.text)).trim() || key;
    if (id === commandCenterId) return t("Command Center");
    const button = layoutButtons.find((item) => item.id === id);
    const title = button?.label ?? store.describeAction(id)?.definition.title;
    return title ? accessibleIconName(t(title), id) : key;
  }
  function show(item: string, button: HTMLButtonElement) {
    const list = button.closest(".wb-setting-items")!;
    const buttons = list.getElementsByTagName("button");
    const index = [...buttons].indexOf(button);
    const remaining = props.items.filter((entry) => entry !== item);
    props.panel.perform("settings.change", () =>
      store.preferences.setSetting(props.row.id, remaining, props.panel.scope()));
    // The list goes away with its last item.
    if (list.isConnected) (buttons[index] ?? buttons[index - 1]).focus();
    else props.panel.focusSearch();
  }
  return (
    <Show when={props.items.length}>
      <ul class="wb-setting-items" aria-labelledby={props.labelledBy}>
        <For each={props.items}>
          {(item) => (
            <li>
              <span>{name(item)}</span>
              <button
                type="button"
                class="rvis-button-base rvis-button-secondary"
                aria-label={t("Show {name}", { name: name(item) })}
                onClick={(event) => show(item, event.currentTarget)}
              >{t("Show")}</button>
            </li>
          )}
        </For>
      </ul>
    </Show>
  );
}

function Row(props: { row: SettingRow; panel: SettingsPanel }) {
  const { row, panel } = props;
  const { preferences } = panel.store;
  const id = createUniqueId();
  const control = `${id}-control`;
  const theme = useTheme();
  // A change to another setting must not disturb this row, which may hold a draft.
  const state = createMemo(
    () => preferences.settingState(row.id, panel.scope()) ?? preferences.settingState(row.id, "user")!,
    undefined,
    {
      equals: (a, b) => a.value === b.value && a.modified === b.modified && a.source === b.source &&
        a.rejected === b.rejected,
    },
  );
  const [invalid, setInvalid] = createSignal(false);
  const list = Array.isArray(row.default);
  let frame!: HTMLDivElement;

  function commit(value: SettingValue) {
    if (value === state().value && state().source !== "session") return;
    panel.perform("settings.change", () => preferences.setSetting(row.id, value, panel.scope()));
  }
  function reset() {
    panel.perform("settings.reset", () => preferences.resetSetting(row.id, panel.scope()));
    const next = frame.querySelector<HTMLElement>(".wb-setting-control :is(input, select)");
    if (next) next.focus();
    else panel.focusSearch();
  }

  function shown(value: unknown) {
    if (typeof value === "boolean") return value ? t("On") : t("Off");
    const choice = row.choices?.find((item) => item.value === value);
    return choice ? choiceLabel(row, choice) : String(value);
  }
  const notes = createMemo(() => {
    const { value, source, rejected } = state();
    const lines: string[] = [];
    if (row.id === languageSetting && value === "auto") {
      const name = locales.find(({ locale }) => locale === language())?.name ?? language();
      lines.push(t("Now using {language}.", { language: name }));
    }
    if (row.id === themeSetting && value !== "" && !theme.appearanceStatus().usesLocalModeOverride &&
      !theme.appearanceStatus().usesLocalThemeOverride) {
      lines.push(t("The connected host's theme is showing. Your choice is kept."));
    }
    if (rejected) lines.push(t("The saved value is not valid, so it is ignored."));
    if (source === "session") lines.push(t("Set for this session only."));
    else if (source === "workspace" && panel.scope() === "user") {
      lines.push(list ? t("This workspace has its own list.")
        : t("This workspace uses {value} instead.", { value: shown(preferences.setting(row.id)) }));
    }
    return lines;
  });
  const described = () => [
    row.description && `${id}-description`, notes().length && `${id}-notes`,
    state().modified && `${id}-modified`, invalid() && `${id}-problem`,
  ].filter(Boolean).join(" ") || undefined;

  function input(): JSX.Element {
    if (row.id === themeSetting) {
      return <ThemeSelect id={control} describedBy={described()} selected={state().value as string} choose={commit} />;
    }
    if (list) {
      return <Show when={!(state().value as string[]).length}><span class="rvis-setting-hint">{t("None")}</span></Show>;
    }
    if (typeof row.default === "boolean") {
      return (
        <input
          id={control}
          type="checkbox"
          checked={state().value as boolean}
          aria-describedby={described()}
          onChange={(event) => commit(event.currentTarget.checked)}
        />
      );
    }
    const { choices } = row;
    if (!choices) {
      return (
        <Field row={row} id={control} describedBy={described()} value={state().value as SettingValue}
          invalid={invalid()} setInvalid={setInvalid} commit={commit} />
      );
    }
    return (
      <select
        id={control}
        class="rvis-input-base"
        title={shown(state().value)}
        aria-describedby={described()}
        onChange={(event) => commit(choices[event.currentTarget.selectedIndex].value)}
      >
        <For each={choices}>
          {(choice) => (
            <option value={String(choice.value)} selected={choice.value === state().value}>
              {choiceLabel(row, choice)}
            </option>
          )}
        </For>
      </select>
    );
  }

  return (
    <div
      ref={frame}
      class="wb-setting"
      classList={{ "wb-setting-modified": state().modified, "wb-setting-toggle": typeof row.default === "boolean" }}
      data-setting={row.id}
    >
      <div class="wb-setting-info">
        <div class="wb-setting-heading">
          <Show when={list} fallback={<label class="wb-setting-title" for={control}>{t(row.title)}</label>}>
            <span id={`${id}-title`} class="wb-setting-title">{t(row.title)}</span>
          </Show>
          <Show when={state().modified}>
            <span id={`${id}-modified`} class="rvis-setting-hint">{t("Modified")}</span>
            <button
              type="button"
              class="wb-setting-reset"
              aria-label={t("Reset {name}", { name: t(row.title) })}
              onClick={reset}
            >{t("Reset")}</button>
          </Show>
        </div>
        <Show when={row.description}>
          {(description) => <div id={`${id}-description`} class="rvis-setting-hint">{t(description())}</div>}
        </Show>
        <Show when={notes().length > 0}>
          <div id={`${id}-notes`} class="rvis-setting-hint">
            <For each={notes()}>{(note) => <div>{note}</div>}</For>
          </div>
        </Show>
      </div>
      <div class="wb-setting-control">{input()}</div>
      <Show when={list}>
        <HiddenItems row={row} panel={panel} items={state().value as string[]} labelledBy={`${id}-title`} />
      </Show>
      <Show when={invalid()}>
        <div id={`${id}-problem`} class="wb-setting-problem" role="alert">{fieldProblem(row)}</div>
      </Show>
    </div>
  );
}

/** Every section in one list. A filter hides rows in place, so the others keep their focus and drafts. */
export function SettingsList(props: {
  panel: SettingsPanel;
  sections: readonly SettingSection[];
  visible: ReadonlySet<SettingRow>;
  /** Heading above the application's sections. */
  application: string;
}) {
  const heading = createUniqueId();
  const firstApplication = createMemo(() =>
    props.sections.find(({ application, rows }) => application && rows.some((row) => props.visible.has(row)))
  );
  return (
    <For each={props.sections}>
      {(section) => {
        const id = createUniqueId();
        const rows = createMemo(() => section.rows.filter((row) => props.visible.has(row)));
        return (
          <Show when={rows().length > 0}>
            <Show when={section === firstApplication()}>
              <div id={heading} class="wb-settings-application">{props.application}</div>
            </Show>
            <section
              class="wb-settings-section"
              data-section={section.key}
              aria-labelledby={section.application ? `${heading} ${id}` : id}
            >
              <h3 id={id} class="wb-setting-category">{t(section.title)}</h3>
              <For each={rows()}>{(row) => <Row row={row} panel={props.panel} />}</For>
            </section>
          </Show>
        );
      }}
    </For>
  );
}
