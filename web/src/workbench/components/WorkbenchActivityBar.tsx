import { createMemo, For, type JSX, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { isValidIconName } from "../../icons/iconNames.ts";
import { iconNameToSvg } from "../../utils/iconResolver.ts";
import type { ActivityDestination, ViewArea } from "../types.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";

const sidebarAreas: ViewArea[] = ["PrimarySideBar", "SecondarySideBar"];

export function WorkbenchActivityBar(
  props: {
    store: WorkbenchStore;
    children?: JSX.Element;
    onReveal?: (area: ViewArea) => void;
  },
) {
  const destinations = createMemo(() => {
    const explicit = props.store.activityDestinations();
    const layout = props.store.viewLayout();
    const implicit = sidebarAreas.flatMap((area) =>
      layout.containers(area)
        .filter((id) =>
          !explicit.some((item) => item.id === id && item.area === area)
        )
        .map((id): ActivityDestination => ({
          id,
          title: layout.containerTitle(id),
          area,
        }))
    );
    return [...explicit, ...implicit].sort((a, b) =>
      (a.order ?? 0) - (b.order ?? 0)
    );
  });
  const position = () => props.store.activityBarPosition();

  return (
    <Show when={position() !== "Hidden"}>
      <nav
        class="workbench-activity-bar"
        aria-label="Activity Bar"
        classList={{
          "workbench-activity-bar--top": position() === "Top",
          "workbench-activity-bar--right": position() === "Side" &&
            props.store.sideBarPosition() === "Right",
        }}
      >
        <For each={destinations()}>
          {(item) => {
            const active = () =>
              props.store.selectedContainer(item.area) === item.id;
            const name = item.icon || "view_sidebar";
            const activate = () => {
              if (active() && sidebarAreas.includes(item.area)) {
                props.store.toggleArea(item.area);
              } else if (props.store.revealContainer(item.area, item.id)) {
                props.onReveal?.(item.area);
              }
            };
            return (
              <button
                type="button"
                class="workbench-activity-item"
                classList={{ active: active() }}
                aria-label={item.title}
                aria-pressed={active()}
                title={item.title}
                onClick={activate}
              >
                <span class="workbench-activity-indicator" />
                <Show
                  when={isValidIconName(name)}
                  fallback={
                    <span
                      class="workbench-activity-svg"
                      aria-hidden="true"
                      innerHTML={iconNameToSvg(name) ?? ""}
                    />
                  }
                >
                  <WorkbenchIcon name={name} size="lg" />
                </Show>
                <Show when={item.badge}>
                  <span
                    class="workbench-activity-badge"
                    classList={{ alert: item.alert }}
                  >
                    {item.badge}
                  </span>
                </Show>
              </button>
            );
          }}
        </For>
        {props.children}
      </nav>
    </Show>
  );
}
