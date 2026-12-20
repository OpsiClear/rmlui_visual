import { createEffect, createSignal, on, onCleanup, Show } from "solid-js";
import { parseUserData, type WorkbenchPreferences } from "./workbenchPreferences.ts";
import type { UserData } from "./workbenchPreferencesData.ts";
import { createPreferenceSync, type PreferenceSync, type SyncFile } from "./workbenchPreferencesSync.ts";

const filename = "workbench-user-data.json";
const types = [{ description: "Workbench user data", accept: { "application/json": [".json"] } }];
interface SyncPickers {
  showDirectoryPicker?: (options: { mode: "readwrite" }) => Promise<{
    getFileHandle(name: string, options: { create: true }): Promise<SyncFile>;
  }>;
  showOpenFilePicker?: (options: { types: typeof types }) => Promise<Array<SyncFile & {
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
    overrides += Object.keys(profile.user).length + Number(!!profile.theme);
    bindings += Object.keys(profile.bindings).length;
  }
  return `Active: ${active} · Profiles: ${profiles.map(({ name }) => name).join(", ")} · ` +
    `Settings: ${overrides} · Shortcuts: ${bindings}`;
}

function changes(local: UserData, incoming: UserData) {
  const lines: string[] = [];
  const remaining = new Map(incoming.profiles.map((item) => [item.name, item]));
  if (local.active !== incoming.active) lines.push(`Active profile: ${local.active} → ${incoming.active}`);
  for (const profile of local.profiles) {
    const other = remaining.get(profile.name);
    if (!other) {
      lines.push(`Only in this window: ${profile.name}`);
      continue;
    }
    remaining.delete(profile.name);
    const compare = (section: string, before: Record<string, unknown>, after: Record<string, unknown>) => {
      for (const key of new Set([...Object.keys(before), ...Object.keys(after)])) {
        const current = Object.hasOwn(before, key) ? JSON.stringify(before[key]) : undefined;
        const next = Object.hasOwn(after, key) ? JSON.stringify(after[key]) : undefined;
        if (current !== next) {
          lines.push(`${profile.name} · ${section} ${key}: ${current ?? "Inherited"} → ${next ?? "Inherited"}`);
        }
      }
    };
    compare("Setting", { ...profile.user, theme: profile.theme }, { ...other.user, theme: other.theme });
    compare("Shortcut", profile.bindings, other.bindings);
  }
  for (const name of remaining.keys()) lines.push(`Only in the file: ${name}`);
  return lines.join("\n") || "No setting or shortcut differences.";
}

export function UserDataSettings(props: {
  preferences: WorkbenchPreferences;
  sync: PreferenceSync;
}) {
  const { preferences, sync } = props;
  const picker = document.defaultView! as Window & SyncPickers;
  const canSync = picker.top === picker && !!picker.showOpenFilePicker;
  const [picking, setPicking] = createSignal(false);
  const [issue, setIssue] = createSignal("");
  let input!: HTMLInputElement;
  let closed = false;
  onCleanup(() => { closed = true; });

  function download(backup?: string) {
    setIssue("");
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
      setIssue(cause instanceof Error ? cause.message : "Unable to export user data.");
    }
  }

  async function chooseSyncFile(create: boolean) {
    const scope = preferences.workspaceScope();
    setIssue("");
    setPicking(true);
    try {
      let handle: SyncFile;
      if (create) {
        // A save picker can truncate an existing file before we can inspect it.
        const folder = await picker.showDirectoryPicker!({ mode: "readwrite" });
        if (closed || scope !== preferences.workspaceScope()) return;
        handle = await folder.getFileHandle(filename, { create: true });
      } else {
        const [selected] = await picker.showOpenFilePicker!({ types });
        if (await selected.requestPermission({ mode: "readwrite" }) !== "granted") {
          setIssue("Read and write permission is required for sync.");
          return;
        }
        handle = selected;
      }
      if (!closed && scope === preferences.workspaceScope()) await sync.connect(handle);
    } catch (cause) {
      if (cause instanceof Error && cause.name === "AbortError") return;
      setIssue(cause instanceof Error ? cause.message : "Unable to open the sync file.");
    } finally {
      setPicking(false);
    }
  }

  return (
    <div class="wb-user-data">
      <strong>Profiles and user data</strong>
      <div class="rvis-setting-hint">
        Includes all profiles, built-in theme selections, User settings, keyboard shortcuts and hidden toolbar
        and status items. Workspace settings, custom theme JSON, projects, host settings and credentials stay local.
      </div>
      <div class="wb-preference-controls">
        <button type="button" class="rvis-button-base" onClick={() => download()}>Export User Data</button>
        <input
          ref={input}
          hidden
          type="file"
          accept=".json,application/json"
          aria-label="User data file"
          onChange={(event) => {
            const file = event.currentTarget.files?.[0];
            event.currentTarget.value = "";
            setIssue("");
            if (file) void sync.stageImport(file, file.name);
          }}
        />
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={!!sync.file() || picking() || sync.busy() || !!sync.review()}
          onClick={() => input.click()}>Import User Data</button>
      </div>
      <strong>Settings Sync</strong>
      <Show when={canSync} fallback={
        <div class="rvis-setting-hint">
          Automatic sync requires a top-level browser window with local file access. Use Export and Import to
          transfer a JSON file manually in this browser.
        </div>
      }>
        <div class="rvis-setting-hint">
          Use the same JSON file in a synced folder on each device. While connected, changes sync both ways
          every 15 seconds when visible and on focus. Conflicting changes pause sync for review.
          Closing this tab or changing workspace disconnects the file.
        </div>
        <Show when={!sync.file() && !sync.review()}>
          <div class="wb-preference-controls">
            <button type="button" class="rvis-button-base" disabled={picking() || sync.busy()}
              onClick={() => void chooseSyncFile(false)}>Open Sync File</button>
            <Show when={!!picker.showDirectoryPicker}>
              <button type="button" class="rvis-button-base rvis-button-secondary" disabled={picking() || sync.busy()}
                onClick={() => void chooseSyncFile(true)}>Create Sync File</button>
              <span class="rvis-setting-hint">
                Choose a folder to create {filename} or review the existing file.
              </span>
            </Show>
          </div>
        </Show>
      </Show>
      <Show when={sync.file()}>
        {(handle) => (
          <div class="wb-preference-controls">
            <span>Sync file: {handle().name}</span>
            <Show when={!sync.review()}>
              <button type="button" class="rvis-button-base" disabled={sync.busy()}
                onClick={() => void sync.synchronize()}>Sync Now</button>
            </Show>
            <button type="button" class="rvis-button-base rvis-button-secondary"
              onClick={sync.disconnect}>Disconnect</button>
          </div>
        )}
      </Show>
      <Show when={sync.review()} keyed>
        {(pending) => {
          const local = parseUserData(pending.local);
          const incoming = pending.incoming ? parseUserData(pending.incoming) : undefined;
          return (
          <div class="wb-user-data wb-sync-review" role="group" aria-label="Review user data">
            <strong>Review before replacing user data</strong>
            <div>This window: {summary(local)}</div>
            <div>{pending.name}: {incoming ? summary(incoming) : "Empty file"}</div>
            <Show when={incoming}>
              {(data) => (
                <details>
                  <summary>Compare this window → file</summary>
                  <div class="wb-sync-differences">{changes(local, data())}</div>
                </details>
              )}
            </Show>
            <div class="rvis-setting-hint">
              The selected version replaces all profiles on the other side. Export a backup first to keep both.
            </div>
            <div class="wb-preference-controls">
              <Show when={pending.incoming}>
                <button type="button" class="rvis-button-base" disabled={sync.busy()}
                  onClick={() => void sync.synchronize("file")}>
                  {sync.file() ? "Use File Version" : "Replace Local Profiles"}
                </button>
              </Show>
              <Show when={sync.file()} fallback={
                <button type="button" class="rvis-button-base rvis-button-secondary" onClick={sync.disconnect}>
                  Cancel
                </button>
              }>
                <Show when={pending.incoming}>
                  {(json) => (
                    <button type="button" class="rvis-button-base rvis-button-secondary"
                      onClick={() => download(json())}>Back Up File Version</button>
                  )}
                </Show>
                <button type="button" class="rvis-button-base rvis-button-secondary" disabled={sync.busy()}
                  onClick={() => void sync.synchronize("local")}>
                  {pending.incoming ? "Replace File with Local" : "Start Sync with Local"}
                </button>
              </Show>
            </div>
          </div>
          );
        }}
      </Show>
      <div role="status">{sync.busy() ? "Comparing user data…" : sync.status()}</div>
      <Show when={issue() || sync.error()}><div role="alert">{issue() || sync.error()}</div></Show>
    </div>
  );
}
