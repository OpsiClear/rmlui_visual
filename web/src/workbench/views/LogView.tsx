import { Index } from "solid-js";
import { t } from "../locale.ts";

export function LogView(props: { lines: readonly string[] }) {
  return (
    <div class="workbench-log-view" role="log" aria-label={t("Log")}>
      <Index
        each={props.lines}
        fallback={<span class="workbench-view-empty">{t("No log output.")}</span>}
      >
        {(line) => <div>{line()}</div>}
      </Index>
    </div>
  );
}
