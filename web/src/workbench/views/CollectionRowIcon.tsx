import { Show } from "solid-js";
import { IconLabel } from "../../icons/WorkbenchIcon.tsx";
import type { CollectionRow } from "../types.ts";

/** The mark at the start of a row: its icon or, without one, a swatch of its color. Its label joins the row's name. */
export function CollectionRowIcon(props: { row: CollectionRow }) {
  return (
    <Show when={props.row.icon || props.row.color}>
      <span
        class="workbench-collection-icon"
        role={props.row.iconLabel ? "img" : undefined}
        aria-label={props.row.iconLabel}
        aria-hidden={props.row.iconLabel ? undefined : true}
        title={props.row.iconLabel}
        style={{ color: props.row.icon ? props.row.color : undefined }}
      >
        <Show
          when={props.row.icon}
          fallback={<span class="workbench-collection-swatch" style={{ "background-color": props.row.color }} />}
        >
          {(icon) => <IconLabel text={icon()} />}
        </Show>
      </span>
    </Show>
  );
}
