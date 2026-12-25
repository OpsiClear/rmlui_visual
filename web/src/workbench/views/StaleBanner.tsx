import { Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { STALE_MESSAGE } from "../operationalState.ts";

export function StaleBanner(props: { when: boolean }) {
  return (
    <Show when={props.when}>
      <div class="workbench-stale-banner" role="status">
        <WorkbenchIcon name="warning" />
        {STALE_MESSAGE}
      </div>
    </Show>
  );
}
