import { type JSX, Show } from "solid-js";
import { describeViewState, type ViewState, type ViewStateView } from "../viewState.ts";
import "./workbenchViews.css";

// Renders any non-ready view state: the text, at most one action, and raw details kept apart.
export function ViewStateNotice(
  props: { view: ViewStateView; state: ViewState; onAction?: (id: string) => void; class?: string },
): JSX.Element {
  const shown = () => describeViewState(props.view, props.state);
  return (
    <Show when={shown().state !== "ready"}>
      <div
        class={`workbench-view-empty workbench-view-state${props.class ? ` ${props.class}` : ""}`}
        data-state={shown().state}
        aria-busy={shown().busy}
      >
        <span role={shown().role}>{shown().text}</span>
        <Show when={shown().action}>
          {(action) => (
            <button
              type="button"
              class="workbench-view-action"
              data-action={action().id}
              disabled={action().enabled === false}
              onClick={() => props.onAction?.(action().id)}
            >
              {action().label}
            </button>
          )}
        </Show>
        <Show when={shown().details}>
          {(details) => (
            <details>
              <summary>Details</summary>
              <code>{details()}</code>
            </details>
          )}
        </Show>
      </div>
    </Show>
  );
}
