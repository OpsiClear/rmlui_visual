import { createEffect, createMemo, createSignal, For, on, onCleanup, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import type { ActionPresentation, CollectionEmptyAction, CollectionState, JobCommand, JobsSnapshot } from "../types.ts";
import "./workbenchViews.css";

const commandLabels = { cancel: "Cancel", dismiss: "Dismiss" };

export function JobsView(props: {
  snapshot: JobsSnapshot;
  emptyState?: CollectionState;
  emptyMessage?: string;
  emptyAction?: CollectionEmptyAction & { disabledReason?: string };
  openAction?: (jobId: string) => ActionPresentation | undefined;
  onAction?: (id: string, item?: string) => void;
  sendJobCommand: (command: JobCommand) => void;
}) {
  const byId = createMemo(() =>
    new Map(props.snapshot.entries.map((entry) => [entry.id, entry]))
  );
  const ids = createMemo(() => props.snapshot.entries.map((entry) => entry.id));
  const loading = () => props.emptyState === "Loading";

  return (
    <Show
      when={ids().length > 0}
      fallback={
        <div
          class="workbench-view-empty workbench-view-empty--guide wb-jobs-empty"
          role="region"
          aria-label="Jobs"
          aria-busy={loading()}
        >
          <span role={props.emptyState === "Error" ? "alert" : "status"}>
            {props.emptyMessage || (loading() ? "Loading jobs..."
              : props.emptyState === "Error" ? "Could not load jobs." : "No jobs.")}
          </span>
          <Show when={!loading() && props.onAction && props.emptyAction}>
            {(action) => (
              <button
                type="button"
                class="workbench-view-action"
                disabled={!action().enabled}
                title={action().disabledReason}
                aria-description={action().disabledReason}
                onClick={() => props.onAction?.(action().id)}
              >
                <IconLabel text={action().label} />
              </button>
            )}
          </Show>
        </div>
      }
    >
      <ul class="wb-jobs workbench-list" aria-label="Jobs">
        <For each={ids()}>
          {(id) => {
            const job = () => byId().get(id)!;
            const open = createMemo(() => props.onAction && props.openAction?.(id));
            const action = createMemo<keyof typeof commandLabels | undefined>(() => {
              const { running, cancellable, cancelled, finished, error } = job();
              if (running && cancellable && !cancelled && !finished) return "cancel";
              if (!running && (finished || cancelled || error)) return "dismiss";
            });
            const state = createMemo(() => {
              const { error, cancelled, finished, running } = job();
              if (error) return "Failed";
              if (cancelled) return "Cancelled";
              if (finished) return "Completed";
              return running ? "Running" : "Queued";
            });
            const detail = createMemo(() => {
              const phase = job().phase;
              if (!phase) return state();
              return state() !== "Running" && phase !== state()
                ? `${phase} - ${state()}`
                : phase;
            });
            const percent = createMemo(() => {
              const fraction = job().fraction;
              return Number.isFinite(fraction)
                ? Math.min(1, Math.max(0, fraction)) * 100
                : 0;
            });
            const jobSnapshotKey = () => {
              const { running, cancelled, finished, error } = job();
              return `${running}-${cancelled}-${finished}-${Boolean(error)}`;
            };
            const key = createMemo(jobSnapshotKey);
            const [submittedKey, setSubmittedKey] = createSignal<string | undefined>(undefined);
            const submitted = () => submittedKey() === key();
            createEffect(on(key, () => setSubmittedKey(undefined), { defer: true }));
            createEffect(() => {
              if (!submitted()) return;
              const clickedKey = key();
              const timer = globalThis.setTimeout(() => {
                setSubmittedKey((current) => (current === clickedKey ? undefined : current));
              }, 5000);
              onCleanup(() => globalThis.clearTimeout(timer));
            });
            return (
              <li class="wb-job" data-state={state()}>
                <div class="wb-job-heading">
                  <Show when={job().error || job().cancelled || job().finished}>
                    <WorkbenchIcon
                      name={job().error ? "error" : job().cancelled ? "stop" : "check_circle"}
                      aria-label={state()}
                      title={state()}
                    />
                  </Show>
                  <strong title={job().label}>{job().label}</strong>
                  <Show when={open()?.definition.id} keyed>
                    {(actionId) => (
                      <button
                        type="button"
                        class="wb-job-action"
                        aria-label={`${accessibleIconName(open()!.definition.title, "Open task")} ${job().label}`}
                        disabled={!open()!.status.enabled}
                        title={open()!.status.disabledReason}
                        aria-description={open()!.status.disabledReason}
                        onClick={() => props.onAction?.(actionId, id)}
                      >
                        <IconLabel text={open()!.definition.title} />
                      </button>
                    )}
                  </Show>
                  <Show when={action()} keyed>
                    {(command) => (
                      <button
                        type="button"
                        class="wb-job-action"
                        aria-disabled={submitted() || undefined}
                        aria-busy={submitted() || undefined}
                        aria-label={`${commandLabels[command]} ${job().label}`}
                        onClick={() => {
                          if (submitted()) return;
                          setSubmittedKey(key());
                          props.sendJobCommand({
                            viewId: props.snapshot.viewId,
                            jobId: id,
                            command,
                          });
                        }}
                      >
                        {commandLabels[command]}
                      </button>
                    )}
                  </Show>
                </div>
                <div
                  class="wb-job-detail"
                  role="status"
                  aria-live="polite"
                  aria-atomic="true"
                  aria-label={`${job().label}: ${detail()}${state() === "Queued" ? "" : `, ${Math.round(percent())}%`}`}
                >
                  <span title={detail()}>{detail()}</span>
                  <Show when={state() !== "Queued"}><span>{Math.round(percent())}%</span></Show>
                </div>
                <Show when={state() !== "Queued"}>
                  <div
                    class="wb-job-progress"
                    role="progressbar"
                    aria-label={job().label}
                    aria-valuemin={0}
                    aria-valuemax={100}
                    aria-valuenow={Math.round(percent())}
                  >
                    <div classList={{ "wb-job-filled": percent() === 100 }} style={{ width: percent() + "%" }} />
                  </div>
                </Show>
                <Show when={job().error}>
                  <div class="wb-job-error" role="alert">{job().error}</div>
                </Show>
              </li>
            );
          }}
        </For>
      </ul>
    </Show>
  );
}
