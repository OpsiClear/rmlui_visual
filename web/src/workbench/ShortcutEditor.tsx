import { createEffect, createMemo, createSignal, For, on, onCleanup, onMount, Show } from "solid-js";
import { accessibleIconName } from "../icons/iconNames.ts";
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
  const [warning, setWarning] = createSignal("");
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
      setWarning("Reserved for keyboard navigation.");
      return;
    }
    setWarning("");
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
          aria-label={`Record shortcut for ${props.title}`}
          placeholder="Press desired keys"
          value={key()}
          readOnly
        />
        <button type="button" class="rvis-button-base" disabled={!ready()} onClick={() => props.close(key())}>
          Save
        </button>
        <button type="button" class="rvis-button-base rvis-button-secondary" onClick={() => props.close()}>
          Cancel
        </button>
      </div>
      <div class="rvis-setting-hint">Press Enter to save, Escape to cancel.</div>
      <div role="alert">{warning() || conflict()}</div>
    </div>
  );
}

function commandLabel(action: ShortcutCommand) {
  const title = accessibleIconName(action.title) || "Unnamed command";
  return action.category ? `${action.category}: ${title}` : title;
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
      id, title: "Unavailable command",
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
        return [action.id, action.category, action.title, action.keywords, action.when, action.enablement, ...keys]
          .some((value) => value?.toLowerCase().includes(term));
      });
    });
  });
  function conflicts(action: ShortcutCommand, keys: string[]) {
    const others = shortcutConflicts(index(), action, keys);
    return others.length
      ? `Conflicts with: ${others.map(commandLabel).join(", ")}`
      : "";
  }
  return (
    <>
    <div class="wb-preference-controls wb-setting-filters">
      <select class="rvis-input-base" aria-label="Shortcut filter"
        onChange={(event) => setFilter(event.currentTarget.value)}>
        <option value="">All shortcuts</option>
        <option value="@modified">Modified</option>
        <option value="@conflicts">Conflicting</option>
        <option value="@unassigned">Unassigned</option>
      </select>
      <button type="button" aria-pressed={showIds()} class="rvis-button-base"
        classList={{ "rvis-button-secondary": !showIds() }} onClick={() => setShowIds(!showIds())}>Command IDs</button>
      <span role="status">{rows().length} commands</span>
    </div>
    <For each={rows()} fallback={<div role="status">No matching shortcuts</div>}>
      {(action) => {
        const title = commandLabel(action);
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
              <strong>{title}</strong>
              <Show when={showIds() || !available()}>
                <div class="rvis-setting-hint">Command ID: <code>{action.id}</code></div>
              </Show>
              <Show when={context}><div>When: {context}</div></Show>
              <div class="wb-preference-controls">
                <For each={keys()} fallback={<span>{label() || "Unassigned"}</span>}>
                  {(key) => <kbd class="workbench-keybinding-chip">{key}</kbd>}
                </For>
                <span>{preferences.isBound(action.id) ? "User" : "Default"}</span>
              </div>
              <Show when={conflict()}><div role="status">{conflict()}</div></Show>
            </div>
            <div class="wb-preference-controls">
              <button
                ref={edit}
                type="button"
                class="rvis-button-base"
                aria-label={`${label() ? "Edit" : "Record"} shortcut for ${title}`}
                disabled={!available()}
                onClick={() => setEditing(action.id)}
              >{label() ? "Edit" : "Record"}</button>
              <button
                type="button"
                class="rvis-button-base rvis-button-secondary"
                aria-label={`Remove shortcut for ${title}`}
                disabled={!label()}
                onClick={() => {
                  preferences.setShortcut(action.id, null);
                  finish();
                }}
              >Remove</button>
              <button
                type="button"
                class="rvis-button-base rvis-button-secondary"
                aria-label={`Reset shortcut for ${title}`}
                disabled={!preferences.isBound(action.id)}
                onClick={() => {
                  preferences.resetShortcut(action.id);
                  finish();
                }}
              >Reset</button>
            </div>
            <Show when={editing() === action.id}>
              <Recorder
                title={title}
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
