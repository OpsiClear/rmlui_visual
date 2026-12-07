import { createMemo, For, type JSX, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { WorkbenchViewContainer } from "./WorkbenchViewContainer.tsx";

export function WorkbenchPanelArea(
  props: { store: WorkbenchStore; renderView?: (id: string) => JSX.Element },
) {
  const layout = createMemo(() => props.store.viewLayout());
  const containers = createMemo(() => layout().containers("Panel"));
  const selected = () => layout().selectedContainer("Panel");
  const position = () => props.store.panelPosition();
  const maximized = () => props.store.panelExtent().maximized;
  let panel!: HTMLElement;
  let drag: {
    pointerId: number;
    origin: number;
    size: number;
    available: number;
    position: ReturnType<typeof position>;
  } | undefined;

  return (
    <section
      ref={panel}
      aria-label="Panel"
      class={`workbench-panel-area workbench-panel-area--${position().toLowerCase()}`}
    >
      <header class="workbench-panel-header">
        <div class="workbench-panel-tabs" role="group" aria-label="Panel views">
          <For each={containers()} fallback={<span>Panel</span>}>
            {(id) => (
              <button
                type="button"
                class="workbench-panel-tab"
                classList={{ active: id === selected() }}
                aria-pressed={id === selected()}
                onClick={() => props.store.revealContainer("Panel", id)}
              >
                <IconLabel text={layout().containerTitle(id)} />
              </button>
            )}
          </For>
        </div>
        <div class="workbench-header-actions">
          <button
            type="button"
            class="workbench-icon-button"
            aria-label={maximized() ? "Restore Panel" : "Maximize Panel"}
            title={maximized() ? "Restore Panel" : "Maximize Panel"}
            onClick={() => props.store.setPanelMaximized(!maximized())}
          >
            <WorkbenchIcon name={maximized() ? "expand_more" : "expand_less"} />
          </button>
          <button
            type="button"
            class="workbench-icon-button"
            aria-label="Close Panel"
            title="Close Panel"
            onClick={() => props.store.setAreaCollapsed("Panel", true)}
          >
            <WorkbenchIcon name="close" />
          </button>
        </div>
      </header>
      <div class="workbench-panel-content">
        <WorkbenchViewContainer
          store={props.store}
          containerId={selected()}
          renderView={props.renderView}
        />
      </div>
      <Show when={!maximized()}>
        <div
          class={`workbench-sash workbench-panel-sash workbench-sash--${
            position() === "Bottom" ? "horizontal" : "vertical"
          }`}
          aria-hidden="true"
          onPointerDown={(event) => {
            const workspace = panel.parentElement?.parentElement;
            if (event.button !== 0 || !workspace || drag) return;
            const dock = position();
            const bottom = dock === "Bottom";
            drag = {
              pointerId: event.pointerId,
              origin: bottom ? event.clientY : event.clientX,
              size: bottom ? panel.offsetHeight : panel.offsetWidth,
              available: bottom
                ? workspace.clientHeight
                : workspace.clientWidth,
              position: dock,
            };
            event.currentTarget.setPointerCapture(event.pointerId);
            event.preventDefault();
          }}
          onPointerMove={(event) => {
            if (
              drag?.pointerId !== event.pointerId ||
              drag.position !== position()
            ) return;
            const pointer = drag.position === "Bottom"
              ? event.clientY
              : event.clientX;
            const direction = drag.position === "Left" ? 1 : -1;
            props.store.resizePanel(
              drag.size + (pointer - drag.origin) * direction,
              drag.available,
            );
          }}
          onLostPointerCapture={() => {
            drag = undefined;
          }}
        />
      </Show>
    </section>
  );
}
