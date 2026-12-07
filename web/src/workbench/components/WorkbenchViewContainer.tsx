import { createMemo, For, type JSX, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";

export function WorkbenchViewContainer(props: {
  store: WorkbenchStore;
  containerId: string;
  renderView?: (viewId: string) => JSX.Element;
  showTabs?: boolean;
}) {
  const layout = createMemo(() => props.store.viewLayout());
  const views = createMemo(() => layout().views(props.containerId));
  const selected = () => layout().preferredView(props.containerId);
  const stacked = () => layout().stacked(props.containerId);

  function View(propsView: { id: string }) {
    return (
      <div class="workbench-view-content">
        {props.renderView?.(propsView.id) ?? (
          <IconLabel text={layout().viewTitle(propsView.id)} />
        )}
      </div>
    );
  }

  return (
    <Show when={props.containerId}>
      <div class="workbench-view-container">
        <Show
          when={stacked()}
          fallback={
            <>
              <Show when={props.showTabs !== false && views().length > 1}>
                <div
                  class="workbench-sidebar-header workbench-panel-tabs"
                  role="group"
                  aria-label="Views"
                >
                  <For each={views()}>
                    {(id) => (
                      <button
                        type="button"
                        class="workbench-panel-tab"
                        classList={{ active: selected() === id }}
                        aria-pressed={selected() === id}
                        onClick={() => props.store.revealView(id)}
                      >
                        <IconLabel text={layout().viewTitle(id)} />
                      </button>
                    )}
                  </For>
                </div>
              </Show>
              <Show when={selected()} keyed>{(id) => <View id={id} />}</Show>
            </>
          }
        >
          <For each={views()}>
            {(id) => {
              const expanded = () => !layout().viewCollapsed(id);
              return (
                <section class="workbench-view-section">
                  <button
                    type="button"
                    class="workbench-section-header"
                    aria-expanded={expanded()}
                    onClick={() => props.store.setViewCollapsed(id, expanded())}
                  >
                    <WorkbenchIcon
                      name={expanded() ? "expand_more" : "chevron_right"}
                    />
                    <IconLabel text={layout().viewTitle(id)} />
                  </button>
                  <Show when={expanded()}>
                    <View id={id} />
                  </Show>
                </section>
              );
            }}
          </For>
        </Show>
      </div>
    </Show>
  );
}
