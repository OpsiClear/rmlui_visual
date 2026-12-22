import { createEffect, createMemo, createSignal, createUniqueId, For, onCleanup, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { dialog_can_retry, dialog_can_submit, dialog_retry_ms } from "../../theme/generated/workbenchPolicy.ts";
import { t } from "../locale.ts";
import type { DialogResponse, DialogState } from "../types.ts";
import { WorkbenchDialog } from "../ui/WorkbenchDialog.tsx";
import "./workbenchViews.css";

export function DialogModal(props: {
  dialog: DialogState;
  respondDialog: (response: DialogResponse) => boolean;
}) {
  let form!: HTMLFormElement;
  const hintId = createUniqueId();
  const dialog = createMemo<DialogState>((previous) => {
    const next = props.dialog;
    if (previous?.id === next.id) {
      if ((next.open || next.id) && next.revision < previous.revision) return previous;
      if (next.revision === previous.revision && next.open === previous.open) return previous;
    } else if (!next.open && next.id && previous?.open) return previous;
    return next;
  });
  const filters = createMemo(() => dialog().kind === "file" ? dialog().filters : "");
  const [result, setResult] = createSignal<"sending" | "sent" | "failed">();
  const pending = createMemo(() => result() === "sending" || result() === "sent");
  const disabled = createMemo(() => result() === "sent");
  // Closing and reopening the same revision creates a new set of controls and callbacks.
  const identity = createMemo(() => dialog().open ? { dialog: dialog() } : undefined);
  createEffect(() => {
    const key = identity();
    setResult(undefined);
    if (!key) return;
    queueMicrotask(() => {
      if (key !== identity() || result() || !form.isConnected) return;
      const input = form.querySelector("input");
      const primary = form.querySelector<HTMLButtonElement>(".wb-view-primary:not(.wb-view-destructive)");
      (input ?? primary ?? form.querySelector<HTMLButtonElement>(".wb-view-action:not(.wb-view-destructive)") ?? form).focus();
      input?.select();
    });
  });
  let sentAt = 0;
  function checkDeadline() {
    if (result() !== "sent") return;
    const elapsed = performance.now() - sentAt;
    if (!dialog_can_retry(pending(), elapsed)) return Math.ceil(dialog_retry_ms - elapsed);
    setResult("failed");
    (form.querySelector("input") ?? form).focus({ preventScroll: true });
  }
  createEffect(() => {
    const key = identity();
    if (!key || result() !== "sent") return;
    let cancelled = false;
    const expire = () => {
      if (cancelled || key !== identity()) return;
      const remaining = checkDeadline();
      if (remaining !== undefined) timer = setTimeout(expire, remaining);
    };
    let timer = setTimeout(expire, dialog_retry_ms);
    onCleanup(() => {
      cancelled = true;
      clearTimeout(timer);
    });
  });
  const actions = createMemo(() =>
    dialog().actions.length ? dialog().actions : [
      ...(dialog().kind === "info" ? [] : [{
        id: "cancel",
        label: t("Cancel"),
        primary: false,
        destructive: false,
      }]),
      { id: "ok", label: t("OK"), primary: true, destructive: false },
    ]
  );
  function respond(actionId?: string, implicit = false, repeated = false) {
    checkDeadline();
    const key = identity();
    if (!key || !form.isConnected || !dialog_can_submit(pending(), repeated, result() === "failed", implicit)) return;
    const { dialog } = key;
    const input = form.querySelector("input");
    const response: DialogResponse = {
      dialogId: dialog.id,
      revision: dialog.revision,
      actionId,
      cancelled: !actionId || actionId === "cancel",
      inputText: dialog.kind === "prompt" ? input?.value ?? dialog.promptValue : undefined,
      selectedPath: dialog.kind === "file" ? input?.value ?? dialog.defaultPath : undefined,
    };
    // Block reentry now, but keep the focused control enabled until the host accepts delivery.
    setResult("sending");
    let sent = false;
    try {
      sent = props.respondDialog(response);
      if (sent && form.isConnected && key === identity()) form.focus({ preventScroll: true });
    } finally {
      if (form.isConnected && key === identity()) {
        if (sent) sentAt = performance.now();
        setResult(sent ? "sent" : "failed");
      }
    }
  }

  function submitPrimary(repeated = false) {
    const primary = actions().find((action) => action.primary && !action.destructive);
    if (primary?.id) respond(primary.id, true, repeated);
  }

  return (
    <WorkbenchDialog
      open={dialog().open}
      onOpenAutoFocus={(event) => event.preventDefault()}
      onOpenChange={(open) => {
        if (!open) respond();
      }}
    >
      <form
        ref={form}
        class="wb-dialog-form"
        tabIndex={-1}
        aria-busy={pending()}
        onSubmit={(event) => {
          event.preventDefault();
          submitPrimary();
        }}
        onKeyDown={(event) => {
          if (event.isComposing) return;
          checkDeadline();
          const button = event.target instanceof HTMLButtonElement ? event.target : undefined;
          if (event.key !== "Enter" && !(button && event.key === " ") && !(pending() && event.key === "Tab")) return;
          event.preventDefault();
          event.stopPropagation();
          if (pending()) return;
          if (!button) submitPrimary(event.repeat);
          else if (!event.repeat) button.click();
        }}
      >
        <WorkbenchDialog.Header>
          <WorkbenchDialog.Title>
            <span title={dialog().title}>{dialog().title}</span>
          </WorkbenchDialog.Title>
          <WorkbenchDialog.CloseButton disabled={disabled()} />
        </WorkbenchDialog.Header>
        <WorkbenchDialog.Body>
          <WorkbenchDialog.Description
            class="wb-dialog-message"
            role="status"
            aria-label={dialog().message}
            aria-live="polite"
            aria-atomic="true"
          >
            {dialog().message}
          </WorkbenchDialog.Description>
          <Show when={dialog().kind === "prompt" || dialog().kind === "file"}>
            <Show when={identity()} keyed>
              {(key) => (
                <input
                  data-dialog-revision={key.dialog.revision}
                  disabled={disabled()}
                  readOnly={disabled()}
                  class="wb-dialog-input"
                  aria-describedby={filters() ? hintId : undefined}
                  aria-label={key.dialog.kind === "file" ? t("Path") : t("Response")}
                  placeholder={key.dialog.placeholder}
                  value={key.dialog.kind === "file" ? key.dialog.defaultPath : key.dialog.promptValue}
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
              {t("Could not confirm the response. Try again.")}
            </div>
          </Show>
          <Show when={identity()} keyed>
            {(key) => (
              <For each={actions()}>
                {(action) => (
                  <button
                    type="button"
                    class="wb-view-action"
                    disabled={disabled()}
                    aria-description={action.destructive ? t("Destructive action") : undefined}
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
