import { For, Show } from "solid-js";
import type { JobCommand, JobsSnapshot } from "../types.ts";
import "./workbenchViews.css";

export function JobsView(props: {
  snapshot: JobsSnapshot;
  sendJobCommand: (command: JobCommand) => void;
}) {
  return (
    <ul class="wb-jobs">
      <For each={props.snapshot.entries} fallback={<li>No jobs</li>}>
        {(job) => {
          const command = (command: string) =>
            props.sendJobCommand({
              viewId: props.snapshot.viewId,
              jobId: job.id,
              command,
            });
          const progress = () =>
            Number.isFinite(job.fraction)
              ? Math.min(1, Math.max(0, job.fraction))
              : 0;
          return (
            <li class="wb-job">
              <div class="wb-job-heading">
                <strong>{job.label}</strong>
                <Show
                  when={job.running && job.cancellable && !job.cancelled &&
                    !job.finished}
                >
                  <button type="button" onClick={() => command("cancel")}>
                    Cancel
                  </button>
                </Show>
                <Show
                  when={!job.running &&
                    (job.finished || job.cancelled || job.error)}
                >
                  <button type="button" onClick={() => command("dismiss")}>
                    Dismiss
                  </button>
                </Show>
              </div>
              <div>{job.phase}</div>
              <div
                class="wb-job-progress"
                role="progressbar"
                aria-label={job.label}
                aria-valuenow={Math.round(progress() * 100)}
              >
                <div style={{ width: progress() * 100 + "%" }} />
              </div>
              <Show when={job.error}>
                <div class="wb-job-error">{job.error}</div>
              </Show>
            </li>
          );
        }}
      </For>
    </ul>
  );
}
