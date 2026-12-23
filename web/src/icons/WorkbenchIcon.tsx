import { createMemo, For, onMount, Show } from "solid-js";
import { iconGlyph, parseIconLabel } from "./iconNames.ts";
import { symbolPath, watchSymbol } from "./symbolPaths.ts";

export type WorkbenchIconSize = "sm" | "md" | "lg" | "search" | "toast";

export interface WorkbenchIconProps {
  name: string;
  size?: WorkbenchIconSize;
  class?: string;
  title?: string;
  "aria-label"?: string;
}

export function WorkbenchIcon(props: WorkbenchIconProps) {
  const path = createMemo(() => symbolPath(props.name));
  const glyph = createMemo(() => path() ? undefined : iconGlyph(props.name));
  return (
    <Show when={path() || glyph()}>
      <span
        class={`workbench-icon workbench-icon--${props.size ?? "sm"} ${
          props.class ?? ""
        }`}
        aria-hidden={props["aria-label"] ? undefined : true}
        aria-label={props["aria-label"]}
        title={props.title}
      >
        <Show when={path()} keyed fallback={glyph()}>
          {(name) => <span class="workbench-symbol" data-symbol={name} ref={(node) => onMount(() => watchSymbol(node, name))} />}
        </Show>
      </span>
    </Show>
  );
}

export interface IconLabelProps {
  text: string;
  iconSize?: WorkbenchIconSize;
  class?: string;
}

export function IconLabel(props: IconLabelProps) {
  // Same text, same elements: a click is lost when its element is replaced between mouse down and up.
  const text = createMemo(() => props.text);
  const segments = createMemo(() => parseIconLabel(text()));
  return (
    <span class={`workbench-icon-label ${props.class ?? ""}`}>
      <For each={segments()}>
        {(segment) => (
          <Show when={segment.icon} fallback={<span>{segment.text}</span>}>
            <WorkbenchIcon name={segment.icon} size={props.iconSize} />
          </Show>
        )}
      </For>
    </span>
  );
}
