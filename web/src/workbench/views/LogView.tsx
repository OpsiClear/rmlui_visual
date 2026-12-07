import { Index } from "solid-js";

export function LogView(props: { lines: readonly string[] }) {
  return (
    <div class="workbench-log-view" role="log" aria-label="Log">
      <Index
        each={props.lines}
        fallback={<span class="workbench-view-empty">No log output.</span>}
      >
        {(line) => <div>{line()}</div>}
      </Index>
    </div>
  );
}
