import { createMemo, For, Show } from "solid-js";
import { useViewer } from "../context/ViewerContext.tsx";
import { IconLabel } from "../icons/WorkbenchIcon.tsx";
import type { StatusBarItem } from "../workbench/types.ts";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";
import { ConnectionStatus } from "./ConnectionStatus.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import HoverTooltip, {
  useHoverText,
} from "../solid-components/HoverTooltip.tsx";

function StatusItem(props: { item: StatusBarItem; store: WorkbenchStore }) {
  return (
    <HoverTooltip text={props.item.tooltip} popup>
      <Show
        when={props.item.command}
        fallback={
          <span
            class="workbench-status-item"
            classList={{ warning: props.item.warning }}
          >
            <IconLabel text={props.item.text} />
          </span>
        }
      >
        {(command) => (
          <button
            type="button"
            class="workbench-status-item"
            classList={{ warning: props.item.warning }}
            onClick={() => props.store.invokeAction(command())}
          >
            <IconLabel text={props.item.text} />
          </button>
        )}
      </Show>
    </HoverTooltip>
  );
}

export function StatusPanel() {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const hoverText = useHoverText();
  const ordered = createMemo(() =>
    [...store.statusBarItems()].sort((a, b) =>
      (b.priority ?? 0) - (a.priority ?? 0)
    )
  );
  const left = createMemo(() =>
    ordered().filter((item) => item.alignment === "left")
  );
  const right = createMemo(() =>
    ordered().filter((item) => item.alignment === "right")
  );

  return (
    <footer class="workbench-status-bar">
      <Show
        when={viewer.messageSource === "standalone"}
        fallback={
          <>
            <ConnectionStatus />
            <GeneratedGuiContainer
              containerUuid="status_bar"
              orientation="horizontal"
              controlSize="compact-sm"
              controlVariant="subtle"
              controlColor="white"
            />
          </>
        }
      >
        <span class="workbench-status-item">
          <IconLabel text="$(layers) Standalone" />
        </span>
      </Show>
      <For each={left()}>
        {(item) => <StatusItem item={item} store={store} />}
      </For>
      <span class="workbench-status-spacer" />
      <For each={right()}>
        {(item) => <StatusItem item={item} store={store} />}
      </For>
      <Show when={hoverText()}>
        <span class="workbench-status-hover">{hoverText()}</span>
      </Show>
    </footer>
  );
}
