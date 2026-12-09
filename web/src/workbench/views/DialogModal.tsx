import { createEffect, createMemo, For, Show } from "solid-js";
import type { DialogResponse, DialogState } from "../types.ts";
import { WorkbenchDialog } from "../ui/WorkbenchDialog.tsx";
import "./workbenchViews.css";

export function DialogModal(props: {
  dialog: DialogState;
  respondDialog: (response: DialogResponse) => boolean;
}) {
  let answeredKey = "";
  let input: HTMLInputElement | undefined;
  const identity = createMemo(() =>
    JSON.stringify([props.dialog.id, props.dialog.revision])
  );
  createEffect(() => {
    if (!props.dialog.open) answeredKey = "";
  });
  const actions = () =>
    props.dialog.actions.length ? props.dialog.actions : [
      ...(props.dialog.kind === "info" ? [] : [{
        id: "cancel",
        label: "Cancel",
        primary: false,
        destructive: false,
      }]),
      { id: "ok", label: "OK", primary: true, destructive: false },
    ];
  function respond(actionId?: string) {
    const dialog = props.dialog;
    const key = identity();
    if (!dialog.open || answeredKey === key) return;
    const sent = props.respondDialog({
      dialogId: dialog.id,
      revision: dialog.revision,
      actionId,
      cancelled: actionId === undefined || actionId === "cancel",
      inputText: dialog.kind === "prompt"
        ? input?.value ?? dialog.promptValue
        : undefined,
      selectedPath: dialog.kind === "file"
        ? input?.value ?? dialog.defaultPath
        : undefined,
    });
    if (sent) answeredKey = key;
  }
  return (
    <WorkbenchDialog
      open={props.dialog.open}
      onOpenChange={(open) => {
        if (!open) respond();
      }}
    >
      <form
        onSubmit={(event) => {
          event.preventDefault();
          const primary = actions().find((action) => action.primary);
          if (primary) respond(primary.id);
        }}
        onKeyDown={(event) => {
          if (event.key === "Enter" && !event.isComposing) {
            event.preventDefault();
            const focused = event.target;
            if (focused instanceof HTMLButtonElement) {
              focused.click();
              return;
            }
            const primary = actions().find((action) => action.primary);
            if (primary) respond(primary.id);
          }
        }}
      >
        <WorkbenchDialog.Header>
          <WorkbenchDialog.Title>{props.dialog.title}</WorkbenchDialog.Title>
          <WorkbenchDialog.CloseButton />
        </WorkbenchDialog.Header>
        <WorkbenchDialog.Body>
          <p class="wb-dialog-message">{props.dialog.message}</p>
          <Show
            when={props.dialog.kind === "prompt" ||
              props.dialog.kind === "file"}
          >
            <Show when={identity()} keyed>
              {(key) => (
                <input
                  ref={(element) => {
                    input = element;
                  }}
                  data-dialog-revision={key}
                  class="wb-dialog-input"
                  aria-label={props.dialog.kind === "file"
                    ? "Path"
                    : "Response"}
                  placeholder={props.dialog.placeholder}
                  value={props.dialog.kind === "file"
                    ? props.dialog.defaultPath
                    : props.dialog.promptValue}
                />
              )}
            </Show>
            <Show when={props.dialog.kind === "file" && props.dialog.filters}>
              <WorkbenchDialog.Hint>
                {props.dialog.filters}
              </WorkbenchDialog.Hint>
            </Show>
          </Show>
        </WorkbenchDialog.Body>
        <WorkbenchDialog.Footer>
          <For each={actions()}>
            {(action) => (
              <button
                type="button"
                class="wb-view-action"
                classList={{
                  "wb-view-primary": action.primary,
                  "wb-view-destructive": action.destructive,
                }}
                onClick={() => respond(action.id)}
              >
                {action.label}
              </button>
            )}
          </For>
        </WorkbenchDialog.Footer>
      </form>
    </WorkbenchDialog>
  );
}
