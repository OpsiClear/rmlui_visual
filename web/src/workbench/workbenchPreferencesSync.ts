import { batch, createSignal } from "solid-js";
import { message } from "./locale.ts";
import { maxUserDataBytes, UserDataError, writeUserData } from "./workbenchPreferencesData.ts";
import { parseUserData, type WorkbenchPreferences } from "./workbenchPreferences.ts";

export interface SyncFile {
  readonly name: string;
  getFile(): Promise<Blob>;
  createWritable(options?: { mode: "exclusive" }): Promise<{
    write(data: string): Promise<void>;
    close(): Promise<void>;
    abort(): Promise<void>;
  }>;
}

interface Review {
  name: string;
  local: string;
  incoming: string | null;
}

export interface PreferenceSync {
  file(): SyncFile | undefined;
  busy(): boolean;
  /** English text, translated where it is shown. */
  status(): string;
  error(): Error | undefined;
  review(): Review | undefined;
  connect(file: SyncFile): Promise<void>;
  disconnect(): void;
  stageImport(blob: Blob, name: string): Promise<void>;
  synchronize(choice?: "local" | "file"): Promise<void>;
}

async function readFile(blob: Blob): Promise<string> {
  if (blob.size > maxUserDataBytes) throw new UserDataError(message("User data files must not exceed 1 MiB."));
  const json = new TextDecoder("utf-8", { fatal: true }).decode(await blob.arrayBuffer());
  return writeUserData(parseUserData(json));
}

// A session owns the file handle only while linked. The baseline is the last
// snapshot both sides agreed on, not a timestamp from one device's clock.
export function createPreferenceSync(preferences: WorkbenchPreferences): PreferenceSync {
  const [file, setFile] = createSignal<SyncFile>();
  const [review, setReview] = createSignal<Review>();
  const [busy, setBusy] = createSignal(false);
  const [status, setStatus] = createSignal("");
  const [error, setError] = createSignal<Error>();
  let baseline: string | undefined;
  let generation = 0;

  function disconnect() {
    ++generation;
    baseline = undefined;
    batch(() => {
      setFile(undefined);
      setReview(undefined);
      setError(undefined);
      setStatus("");
      setBusy(false);
    });
  }

  async function operation(run: (current: () => boolean) => Promise<void>) {
    if (busy()) return;
    const start = generation;
    const scope = preferences.workspaceScope();
    const current = () => start === generation && scope === preferences.workspaceScope();
    setBusy(true);
    setError(undefined);
    setStatus("");
    try {
      await run(current);
    } catch (cause) {
      if (current()) {
        setError(cause instanceof Error ? cause : new UserDataError(message("Could not access the user data file.")));
      }
    } finally {
      if (start === generation) setBusy(false);
    }
  }

  function stageImport(blob: Blob, name: string) {
    return operation(async (current) => {
      const incoming = await readFile(blob);
      if (current()) setReview({ name, local: preferences.exportUserData(), incoming });
    });
  }

  async function synchronize(choice?: "local" | "file") {
    const handle = file();
    const pending = review();
    if (pending && !choice) return;
    if (choice && !pending) return;
    if (!handle && !pending) return;
    await operation(async (current) => {
      const read = async (linked: SyncFile) => {
        const blob = await linked.getFile();
        return !blob.size && !baseline ? null : readFile(blob);
      };
      const incoming = handle ? await read(handle) : pending!.incoming;
      if (preferences.saving()) await preferences.flushStorage();
      if (!current()) return;
      const local = preferences.exportUserData();
      if (preferences.storageConflict()) {
        throw new UserDataError(message("Resolve the browser storage conflict before syncing."));
      }
      if (handle && !preferences.saved()) {
        throw new UserDataError(message("Save browser preferences before syncing."));
      }
      const stale = pending && (pending.local !== local || pending.incoming !== incoming);
      if (local !== incoming && (stale || (!choice && local !== baseline && incoming !== baseline))) {
        setReview({ name: handle?.name ?? pending!.name, incoming, local });
        if (stale) setError(new UserDataError(message("The data changed during review. Review both versions again.")));
        return;
      }
      let agreed = local;
      if (local === incoming) {
        setStatus(handle ? message("Up to date.") : message("These profiles already match."));
      } else if (choice === "file" || (!choice && local === baseline)) {
        if (!incoming) throw new UserDataError(message("Cannot import an empty file."));
        preferences.importUserData(incoming);
        if (preferences.saving()) await preferences.flushStorage();
        if (!current()) return;
        if (!preferences.saved()) {
          throw new UserDataError(message("Imported changes are not saved. Resolve browser storage before syncing."));
        }
        agreed = incoming;
        setStatus(handle ? message("Updated from the sync file.") : message("User data imported."));
      } else if (handle) {
        const stream = await handle.createWritable({ mode: "exclusive" });
        let committed = false;
        try {
          if (!current()) return;
          await stream.write(local);
          // createWritable stages writes. Abort rather than replacing a file
          // edited by another application while permission was being granted.
          const latest = await read(handle);
          if (!current()) return;
          if (latest !== incoming || preferences.exportUserData() !== local || !preferences.saved()) {
            throw new UserDataError(message("User data changed during save. Sync again to compare the latest versions."));
          }
          await stream.close();
          committed = true;
        } finally {
          if (!committed) await stream.abort();
        }
        if (!current()) return;
        setStatus(message("Updated the sync file."));
      }
      baseline = handle ? agreed : undefined;
      setReview(undefined);
    });
  }

  function connect(handle: SyncFile) {
    disconnect();
    setFile(handle);
    return synchronize();
  }

  return { file, busy, error, status, review, stageImport, connect, synchronize, disconnect };
}
