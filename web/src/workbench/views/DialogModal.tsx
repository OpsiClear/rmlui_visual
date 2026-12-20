import { createEffect, createMemo, createSignal, createUniqueId, For, onCleanup, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { DialogResponse, DialogState } from "../types.ts";
import { WorkbenchDialog } from "../ui/WorkbenchDialog.tsx";
import "./workbenchViews.css";

export function DialogModal(props: {
  dialog: DialogState;
  respondDialog: (response: DialogResponse) => boolean;
}) {
  let form!: HTMLFormElement;
  const hintId = createUniqueId();
  const filters = createMemo(() => props.dialog.kind === "file" ? props.dialog.filters : "");
  const [result, setResult] = createSignal<"sent" | "failed">();
  const identity = createMemo(() =>
    props.dialog.open ? JSON.stringify([props.dialog.id, props.dialog.revision]) : ""
  );
  createEffect(() => {
    const key = identity();
    setResult(undefined);
    if (!key) return;
    queueMicrotask(() => {
      if (key !== identity() || !form.isConnected) return;
      const input = form.querySelector("input");
      const primary = form.querySelector<HTMLButtonElement>(".wb-view-primary:not(.wb-view-destructive)");
      (input ?? primary ?? form.querySelector<HTMLButtonElement>(".wb-view-action:not(.wb-view-destructive)") ?? form).focus();
      input?.select();
    });
  });
  createEffect(() => {
    const key = identity();
    if (!key || result() !== "sent") return;
    const timer = setTimeout(() => {
      if (key === identity() && result() === "sent") setResult("failed");
    }, 5000);
    onCleanup(() => clearTimeout(timer));
  });
  const actions = createMemo(() =>
    props.dialog.actions.length ? props.dialog.actions : [
      ...(props.dialog.kind === "info" ? [] : [{
        id: "cancel",
        label: "Cancel",
        primary: false,
        destructive: false,
      }]),
      { id: "ok", label: "OK", primary: true, destructive: false },
    ]
  );
  function respond(actionId?: string) {
    const dialog = props.dialog;
    const key = identity();
    if (!dialog.open || result() === "sent") return;
    const input = form.querySelector("input");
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
    if (key !== identity()) return;
    // Disabling a focused action must not drop keyboard focus behind the modal.
    if (sent && form.contains(document.activeElement) && document.activeElement !== input) {
      form.focus({ preventScroll: true });
    }
    setResult(sent ? "sent" : "failed");
  }

  function submitPrimary() {
    // Intentional button activation is required even for a destructive primary.
    const primary = actions().find((action) => action.primary && !action.destructive);
    if (primary) respond(primary.id);
  }

  return (
    <WorkbenchDialog
      open={props.dialog.open}
      onOpenAutoFocus={(event) => event.preventDefault()}
      onOpenChange={(open) => {
        if (!open) respond();
      }}
    >
      <form
        ref={form}
        class="wb-dialog-form"
        tabIndex={-1}
        aria-busy={result() === "sent"}
        onSubmit={(event) => {
          event.preventDefault();
          submitPrimary();
        }}
        onKeyDown={(event) => {
          if (event.key !== "Enter" || event.isComposing) return;
          event.preventDefault();
          event.stopPropagation();
          if (event.repeat) return;
          if (event.target instanceof HTMLButtonElement) event.target.click();
          else submitPrimary();
        }}
      >
        <WorkbenchDialog.Header>
          <WorkbenchDialog.Title>
            <span title={props.dialog.title}>{props.dialog.title}</span>
          </WorkbenchDialog.Title>
          <WorkbenchDialog.CloseButton disabled={result() === "sent"} />
        </WorkbenchDialog.Header>
        <WorkbenchDialog.Body>
          <WorkbenchDialog.Description
            class="wb-dialog-message"
            role="status"
            aria-label={props.dialog.message}
            aria-live="polite"
            aria-atomic="true"
          >
            {props.dialog.message}
          </WorkbenchDialog.Description>
          <Show
            when={props.dialog.kind === "prompt" ||
              props.dialog.kind === "file"}
          >
            <Show when={identity()} keyed>
              {(key) => (
                <input
                  data-dialog-revision={key}
                  readOnly={result() === "sent"}
                  class="wb-dialog-input"
                  aria-describedby={filters() ? hintId : undefined}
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
            <Show when={filters()}>
              <WorkbenchDialog.Hint id={hintId}>
                {filters()}
              </WorkbenchDialog.Hint>
            </Show>
          </Show>
        </WorkbenchDialog.Body>
        <WorkbenchDialog.Footer>
          <Show when={result() === "failed"}>
            <div class="wb-dialog-error" role="alert">
              <WorkbenchIcon name="error" />
              Could not send the response. Try again.
            </div>
          </Show>
          <Show when={identity()} keyed>
            {(key) => (
              <For each={actions()}>
                {(action) => (
                  <button
                    type="button"
                    class="wb-view-action"
                    disabled={result() === "sent"}
                    aria-description={action.destructive ? "Destructive action" : undefined}
                    classList={{
                      "wb-view-primary": action.primary,
                      "wb-view-destructive": action.destructive,
                    }}
                    onClick={() => {
                      if (key === identity()) respond(action.id);
                    }}
                  >
                    <Show when={action.destructive}>
                      <WorkbenchIcon name="warning" />
                    </Show>
                    <span>{action.label}</span>
                  </button>
                )}
              </For>
            )}
          </Show>
        </WorkbenchDialog.Footer>
      </form>
    </WorkbenchDialog>
  );
}
