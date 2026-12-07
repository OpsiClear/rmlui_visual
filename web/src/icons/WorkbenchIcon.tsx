import { createMemo, For, Show } from "solid-js";
import { iconGlyph, parseIconLabel } from "./iconNames.ts";

export type WorkbenchIconSize = "sm" | "md" | "lg" | "search" | "toast";

export interface WorkbenchIconProps {
  name: string;
  size?: WorkbenchIconSize;
  class?: string;
  title?: string;
  "aria-label"?: string;
}

export function WorkbenchIcon(props: WorkbenchIconProps) {
  const glyph = createMemo(() => iconGlyph(props.name));
  return (
    <Show when={glyph()}>
      <span
        class={`workbench-icon workbench-icon--${props.size ?? "sm"} ${
          props.class ?? ""
        }`}
        aria-hidden={props["aria-label"] ? undefined : true}
        aria-label={props["aria-label"]}
        title={props.title}
      >
        {glyph()}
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
  const segments = createMemo(() => parseIconLabel(props.text));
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
