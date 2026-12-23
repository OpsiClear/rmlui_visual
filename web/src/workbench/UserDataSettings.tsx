import { createEffect, createSignal, on, onCleanup, Show } from "solid-js";
import { message, t } from "./locale.ts";
import { parseUserData, type SettingKey, settings, themeTitle, type WorkbenchPreferences } from "./workbenchPreferences.ts";
import { type UserData, UserDataError } from "./workbenchPreferencesData.ts";
import { createPreferenceSync, type PreferenceSync, type SyncFile } from "./workbenchPreferencesSync.ts";

const filename = "workbench-user-data.json";
interface SyncPickers {
  showDirectoryPicker?: (options: { mode: "readwrite" }) => Promise<{
    getFileHandle(name: string, options: { create: true }): Promise<SyncFile>;
  }>;
  showOpenFilePicker?: (options: {
    types: { description: string; accept: Record<string, string[]> }[];
  }) => Promise<Array<SyncFile & {
    requestPermission(options: { mode: "readwrite" }): Promise<PermissionState>;
  }>>;
}

export function usePreferenceSync(preferences: WorkbenchPreferences) {
  const sync = createPreferenceSync(preferences);
  createEffect(on(preferences.workspaceScope, () => sync.disconnect(), { defer: true }));
  createEffect(() => {
    if (!sync.file() || sync.error() || sync.review()) return;
    const check = () => {
      if (!document.hidden && !sync.busy()) void sync.synchronize();
    };
    const view = document.defaultView!;
    const timer = view.setInterval(check, 15000);
    view.addEventListener("focus", check);
    onCleanup(() => {
      view.clearInterval(timer);
      view.removeEventListener("focus", check);
    });
  });
  onCleanup(sync.disconnect);
  return sync;
}

function summary({ profiles, active }: UserData) {
  let overrides = 0;
  let bindings = 0;
  for (const profile of profiles) {
    const shown = Object.keys(profile.user).filter((key) => !("hidden" in settings[key as SettingKey]));
    overrides += shown.length + Number(!!profile.theme);
    bindings += Object.keys(profile.bindings).length;
  }
  return t("Active: {active} · Profiles: {profiles} · Settings: {settings} · Shortcuts: {shortcuts}", {
    active, profiles: profiles.map(({ name }) => name).join(", "), settings: overrides, shortcuts: bindings,
  });
}

function changes(local: UserData, incoming: UserData) {
  const lines: string[] = [];
  const remaining = new Map(incoming.profiles.map((item) => [item.name, item]));
  if (local.active !== incoming.active) {
    lines.push(t("Active profile: {before} → {after}", { before: local.active, after: incoming.active }));
  }
  for (const profile of local.profiles) {
    const other = remaining.get(profile.name);
    if (!other) {
      lines.push(t("Only in this window: {name}", { name: profile.name }));
      continue;
    }
    remaining.delete(profile.name);
    const compare = (
      line: string, before: Record<string, unknown>, after: Record<string, unknown>, title: (key: string) => string,
    ) => {
      for (const key of new Set([...Object.keys(before), ...Object.keys(after)])) {
        const current = Object.hasOwn(before, key) ? JSON.stringify(before[key]) : undefined;
        const next = Object.hasOwn(after, key) ? JSON.stringify(after[key]) : undefined;
        if (current === next) continue;
        lines.push(t(line, {
          profile: profile.name, name: title(key), before: current ?? t("Inherited"), after: next ?? t("Inherited"),
        }));
      }
    };
    compare(message("{profile} · Setting {name}: {before} → {after}"),
      { ...profile.user, theme: profile.theme }, { ...other.user, theme: other.theme },
      (key) => t(key === "theme" ? themeTitle : settings[key as SettingKey].title));
    compare(message("{profile} · Shortcut {name}: {before} → {after}"), profile.bindings, other.bindings, (id) => id);
  }
  for (const name of remaining.keys()) lines.push(t("Only in the file: {name}", { name }));
  return lines.join("\n") || t("No setting or shortcut differences.");
}

export function UserDataSettings(props: {
  preferences: WorkbenchPreferences;
  sync: PreferenceSync;
}) {
  const { preferences, sync } = props;
  const picker = document.defaultView! as Window & SyncPickers;
  const canSync = picker.top === picker && !!picker.showOpenFilePicker;
  const [picking, setPicking] = createSignal(false);
  const [issue, setIssue] = createSignal<Error>();
  let input!: HTMLInputElement;
  let closed = false;
  onCleanup(() => { closed = true; });
  function problem() {
    const error = issue() ?? sync.error();
    return error && t(error.message, error instanceof UserDataError ? error.values : undefined);
  }

  function download(backup?: string) {
    setIssue(undefined);
    try {
      const blob = new Blob([backup ?? preferences.exportUserData()], { type: "application/json" });
      const url = URL.createObjectURL(blob);
      const link = document.createElement("a");
      link.download = backup ? "workbench-file-backup.json" : filename;
      link.href = url;
      document.body.append(link);
      link.click();
      link.remove();
      URL.revokeObjectURL(url);
    } catch (cause) {
      setIssue(cause instanceof Error ? cause : new UserDataError(message("Unable to export user data.")));
    }
  }

  async function chooseSyncFile(create: boolean) {
    const scope = preferences.workspaceScope();
    setIssue(undefined);
    setPicking(true);
    try {
      let handle: SyncFile;
      if (create) {
        // A save picker can truncate an existing file before we can inspect it.
        const folder = await picker.showDirectoryPicker!({ mode: "readwrite" });
        if (closed || scope !== preferences.workspaceScope()) return;
        handle = await folder.getFileHandle(filename, { create: true });
      } else {
        const [selected] = await picker.showOpenFilePicker!({
          types: [{ description: t("Workbench user data"), accept: { "application/json": [".json"] } }],
        });
        if (await selected.requestPermission({ mode: "readwrite" }) !== "granted") {
          setIssue(new UserDataError(message("Read and write permission is required for sync.")));
          return;
        }
        handle = selected;
      }
      if (!closed && scope === preferences.workspaceScope()) await sync.connect(handle);
    } catch (cause) {
      if (cause instanceof Error && cause.name === "AbortError") return;
      setIssue(cause instanceof Error ? cause : new UserDataError(message("Unable to open the sync file.")));
    } finally {
      setPicking(false);
    }
  }

  return (
    <div class="wb-user-data">
      <strong>{t("Profiles and user data")}</strong>
      <div class="rvis-setting-hint">
        {t("Includes all profiles, built-in theme selections, User settings, keyboard shortcuts and hidden toolbar and status items. Workspace settings, custom theme JSON, application settings, projects and credentials stay local.")}
      </div>
      <div class="wb-preference-controls">
        <button type="button" class="rvis-button-base" onClick={() => download()}>{t("Export User Data")}</button>
        <input
          ref={input}
          hidden
          type="file"
          accept=".json,application/json"
          aria-label={t("User data file")}
          onChange={(event) => {
            const file = event.currentTarget.files?.[0];
            event.currentTarget.value = "";
            setIssue(undefined);
            if (file) void sync.stageImport(file, file.name);
          }}
        />
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={!!sync.file() || picking() || sync.busy() || !!sync.review()}
          onClick={() => input.click()}>{t("Import User Data")}</button>
      </div>
      <strong>{t("Settings Sync")}</strong>
      <Show when={canSync} fallback={
        <div class="rvis-setting-hint">
          {t("Automatic sync requires a top-level browser window with local file access. Use Export and Import to transfer a JSON file manually in this browser.")}
        </div>
      }>
        <div class="rvis-setting-hint">
          {t("Use the same JSON file in a synced folder on each device. While connected, changes sync both ways every 15 seconds when visible and on focus. Conflicting changes pause sync for review. Closing this tab or changing workspace disconnects the file.")}
        </div>
        <Show when={!sync.file() && !sync.review()}>
          <div class="wb-preference-controls">
            <button type="button" class="rvis-button-base" disabled={picking() || sync.busy()}
              onClick={() => void chooseSyncFile(false)}>{t("Open Sync File")}</button>
            <Show when={!!picker.showDirectoryPicker}>
              <button type="button" class="rvis-button-base rvis-button-secondary" disabled={picking() || sync.busy()}
                onClick={() => void chooseSyncFile(true)}>{t("Create Sync File")}</button>
              <span class="rvis-setting-hint">
                {t("Choose a folder to create {file} or review the existing file.", { file: filename })}
              </span>
            </Show>
          </div>
        </Show>
      </Show>
      <Show when={sync.file()}>
        {(handle) => (
          <div class="wb-preference-controls">
            <span>{t("Sync file: {name}", { name: handle().name })}</span>
            <Show when={!sync.review()}>
              <button type="button" class="rvis-button-base" disabled={sync.busy()}
                onClick={() => void sync.synchronize()}>{t("Sync Now")}</button>
            </Show>
            <button type="button" class="rvis-button-base rvis-button-secondary"
              onClick={sync.disconnect}>{t("Disconnect")}</button>
          </div>
        )}
      </Show>
      <Show when={sync.review()} keyed>
        {(pending) => {
          const local = parseUserData(pending.local);
          const incoming = pending.incoming ? parseUserData(pending.incoming) : undefined;
          return (
          <div class="wb-user-data wb-sync-review" role="group" aria-label={t("Review user data")}>
            <strong>{t("Review before replacing user data")}</strong>
            <div>{t("This window: {summary}", { summary: summary(local) })}</div>
            <div>
              {t("{name}: {summary}", {
                name: pending.name, summary: incoming ? summary(incoming) : t("Empty file"),
              })}
            </div>
            <Show when={incoming}>
              {(data) => (
                <details>
                  <summary>{t("Compare this window → file")}</summary>
                  <div class="wb-sync-differences">{changes(local, data())}</div>
                </details>
              )}
            </Show>
            <div class="rvis-setting-hint">
              {t("The selected version replaces all profiles on the other side. Export a backup first to keep both.")}
            </div>
            <div class="wb-preference-controls">
              <Show when={pending.incoming}>
                <button type="button" class="rvis-button-base" disabled={sync.busy()}
                  onClick={() => void sync.synchronize("file")}>
                  {sync.file() ? t("Use File Version") : t("Replace Local Profiles")}
                </button>
              </Show>
              <Show when={sync.file()} fallback={
                <button type="button" class="rvis-button-base rvis-button-secondary" onClick={sync.disconnect}>
                  {t("Cancel")}
                </button>
              }>
                <Show when={pending.incoming}>
                  {(json) => (
                    <button type="button" class="rvis-button-base rvis-button-secondary"
                      onClick={() => download(json())}>{t("Back Up File Version")}</button>
                  )}
                </Show>
                <button type="button" class="rvis-button-base rvis-button-secondary" disabled={sync.busy()}
                  onClick={() => void sync.synchronize("local")}>
                  {pending.incoming ? t("Replace File with Local") : t("Start Sync with Local")}
                </button>
              </Show>
            </div>
          </div>
          );
        }}
      </Show>
      <div role="status">{sync.busy() ? t("Comparing user data…") : sync.status() && t(sync.status())}</div>
      <Show when={problem()}>{(text) => <div role="alert">{text()}</div>}</Show>
    </div>
  );
}
