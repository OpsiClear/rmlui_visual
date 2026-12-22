import { createEffect, createMemo, createSignal, For, on, onCleanup, onMount, Show } from "solid-js";
import { accessibleIconName } from "../icons/iconNames.ts";
import { message, t } from "./locale.ts";
import { canRecordShortcut, shortcutFromEvent } from "./shortcutKeys.ts";
import {
  commandShortcutKeys,
  type ShortcutCommand,
  shortcutConflicts,
  shortcutIndex,
} from "./shortcutDispatcher.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";

function Recorder(props: {
  title: string;
  conflicts: (key: string) => string;
  close: (key?: string) => void;
}) {
  const [key, setKey] = createSignal("");
  const [reserved, setReserved] = createSignal(false);
  const conflict = createMemo(() => key() ? props.conflicts(key()) : "");
  const ready = () => !!key() && !conflict();
  let input!: HTMLInputElement;
  function record(event: KeyboardEvent) {
    if (event.target !== input || event.isComposing) return;
    const plain = !event.ctrlKey && !event.metaKey && !event.altKey;
    if (plain && event.key === "Tab") return;
    event.preventDefault();
    event.stopPropagation();
    if (event.repeat) return;
    if (plain && event.key === "Escape") return props.close();
    if (plain && event.key === "Enter") {
      if (ready()) props.close(key());
      return;
    }
    const candidate = shortcutFromEvent(event);
    if (!candidate) return;
    if (!canRecordShortcut(candidate)) {
      setKey("");
      setReserved(true);
      return;
    }
    setReserved(false);
    setKey(candidate);
  }
  onMount(() => {
    input.focus();
    // Escape cancels recording before the dialog's document-level dismissal handler.
    const view = input.ownerDocument.defaultView!;
    view.addEventListener("keydown", record, true);
    onCleanup(() => view.removeEventListener("keydown", record, true));
  });
  return (
    <div class="wb-key-recorder">
      <div class="wb-preference-controls">
        <input
          ref={input}
          type="text"
          data-shortcut-recorder
          class="rvis-input-base"
          aria-label={t("Record shortcut for {command}", { command: props.title })}
          placeholder={t("Press desired keys")}
          value={key()}
          readOnly
        />
        <button type="button" class="rvis-button-base" disabled={!ready()} onClick={() => props.close(key())}>
          {t("Save")}
        </button>
        <button type="button" class="rvis-button-base rvis-button-secondary" onClick={() => props.close()}>
          {t("Cancel")}
        </button>
      </div>
      <div class="rvis-setting-hint">{t("Press Enter to save, Escape to cancel.")}</div>
      <div role="alert">{reserved() ? t("Reserved for keyboard navigation.") : conflict()}</div>
    </div>
  );
}

function commandLabel(action: ShortcutCommand) {
  const title = accessibleIconName(t(action.title)) || t("Unnamed command");
  return action.category ? `${t(action.category)}: ${title}` : title;
}

export function ShortcutEditor(props: { store: WorkbenchStore; live: boolean; query: string }) {
  const preferences = props.store.preferences;
  const index = createMemo(() => shortcutIndex(props.store, props.live));
  const [editing, setEditing] = createSignal<string>();
  const [filter, setFilter] = createSignal("");
  const [showIds, setShowIds] = createSignal(false);
  const profile = createMemo(preferences.profile);
  createEffect(on([profile, filter, () => props.query], () => setEditing(undefined), { defer: true }));
  const catalog = createMemo(() => {
    const { commands, overrides } = index();
    const available = new Set(commands.map((command) => command.id));
    const extras = Object.keys(overrides).filter((id) => !available.has(id));
    const items = extras.length ? commands.concat(extras.map((id) => ({
      id, title: message("Unavailable command"),
    }))) : commands;
    return { items, available };
  });
  const rows = createMemo(() => {
    const query = props.query.trim().toLowerCase();
    const { items, available } = catalog();
    if (!query && !filter()) return items;
    const terms = query ? query.split(/\s+/) : [];
    if (filter()) terms.push(filter());
    return items.filter((action) => {
      const keys = commandShortcutKeys(props.store, action, props.live);
      const source = preferences.isBound(action.id) ? "user" : "default";
      return terms.every((term) => {
        if (term === "@modified") return source === "user";
        if (term === "@unassigned") return !keys.length;
        if (term === "@conflicts") return available.has(action.id) && !!shortcutConflicts(index(), action, keys).length;
        if (term.startsWith("@source:")) return term.slice(8) === source;
        if (term.startsWith("@command:")) return action.id.toLowerCase() === term.slice(9);
        if (term.startsWith("@keybinding:")) return keys.some((key) => key.toLowerCase() === term.slice(12));
        const { category, title, keywords } = action;
        return [action.id, category, title, keywords, action.when, action.enablement, ...keys]
          .some((value) => value?.toLowerCase().includes(term)) ||
          [category, title, keywords].some((source) => source && t(source).toLowerCase().includes(term));
      });
    });
  });
  function conflicts(action: ShortcutCommand, keys: string[]) {
    const others = shortcutConflicts(index(), action, keys);
    return others.length
      ? t("Conflicts with: {commands}", { commands: others.map(commandLabel).join(", ") })
      : "";
  }
  return (
    <>
    <div class="wb-preference-controls wb-setting-filters">
      <select class="rvis-input-base" aria-label={t("Shortcut filter")}
        onChange={(event) => setFilter(event.currentTarget.value)}>
        <option value="">{t("All shortcuts")}</option>
        <option value="@modified">{t("Modified")}</option>
        <option value="@conflicts">{t("Conflicting")}</option>
        <option value="@unassigned">{t("Unassigned")}</option>
      </select>
      <button type="button" aria-pressed={showIds()} class="rvis-button-base"
        classList={{ "rvis-button-secondary": !showIds() }} onClick={() => setShowIds(!showIds())}>{t("Command IDs")}</button>
      <span role="status">{t("{count} commands", { count: rows().length })}</span>
    </div>
    <For each={rows()} fallback={<div role="status">{t("No matching shortcuts")}</div>}>
      {(action) => {
        const title = createMemo(() => commandLabel(action));
        const context = [action.when, action.enablement].filter(Boolean).join(" · ");
        const keys = createMemo(() => commandShortcutKeys(props.store, action, props.live));
        const available = () => catalog().available.has(action.id);
        const conflict = createMemo(() => available() ? conflicts(action, keys()) : "");
        const label = () => preferences.shortcut(action.id, action.shortcut);
        let edit!: HTMLButtonElement;
        function finish() {
          setEditing(undefined);
          if (edit.isConnected) edit.focus();
          else edit.ownerDocument.querySelector<HTMLInputElement>('.wb-preferences [type="search"]')?.focus();
        }
        return (
          <div class="wb-preference-row" data-command={action.id}>
            <div class="wb-preference-info">
              <strong>{title()}</strong>
              <Show when={showIds() || !available()}>
                <div class="rvis-setting-hint">{t("Command ID:")} <code>{action.id}</code></div>
              </Show>
              <Show when={context}><div>{t("When: {condition}", { condition: context })}</div></Show>
              <div class="wb-preference-controls">
                <For each={keys()} fallback={<span>{label() || t("Unassigned")}</span>}>
                  {(key) => <kbd class="workbench-keybinding-chip">{key}</kbd>}
                </For>
                <span>{preferences.isBound(action.id) ? t("User") : t("Default")}</span>
              </div>
              <Show when={conflict()}><div role="status">{conflict()}</div></Show>
            </div>
            <div class="wb-preference-controls">
              <button
                ref={edit}
                type="button"
                class="rvis-button-base"
                aria-label={label() ? t("Edit shortcut for {command}", { command: title() })
                  : t("Record shortcut for {command}", { command: title() })}
                disabled={!available()}
                onClick={() => setEditing(action.id)}
              >{label() ? t("Edit") : t("Record")}</button>
              <button
                type="button"
                class="rvis-button-base rvis-button-secondary"
                aria-label={t("Remove shortcut for {command}", { command: title() })}
                disabled={!label()}
                onClick={() => {
                  preferences.setShortcut(action.id, null);
                  finish();
                }}
              >{t("Remove")}</button>
              <button
                type="button"
                class="rvis-button-base rvis-button-secondary"
                aria-label={t("Reset shortcut for {command}", { command: title() })}
                disabled={!preferences.isBound(action.id)}
                onClick={() => {
                  preferences.resetShortcut(action.id);
                  finish();
                }}
              >{t("Reset")}</button>
            </div>
            <Show when={editing() === action.id}>
              <Recorder
                title={title()}
                conflicts={(key) => conflicts(action, commandShortcutKeys(props.store, action, props.live, key))}
                close={(key) => {
                  if (key) preferences.setShortcut(action.id, key);
                  finish();
                }}
              />
            </Show>
          </div>
        );
      }}
    </For>
    </>
  );
}
