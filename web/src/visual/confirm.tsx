import { createEffect, onCleanup, Show } from "solid-js";
import { t } from "../workbench/locale.ts";
import type { DialogResponse } from "../workbench/types.ts";
import { DialogModal } from "../workbench/views/DialogModal.tsx";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";

export interface ConfirmOptions {
  title: string;
  message: string;
  /** Label of the button that goes ahead, such as "Remove All". */
  action: string;
  /** Marks the action as one that loses something, and puts the focus on Cancel. */
  destructive?: boolean;
}

/** A yes-or-no question in the workbench's own dialog, which has to be mounted to be answered. */
export function createConfirm(store: WorkbenchStore) {
  let asked = 0;
  let question: { id: string; settle: (confirmed: boolean) => void } | undefined;

  function confirm({ title, message, action, destructive = false }: ConfirmOptions): Promise<boolean> {
    question?.settle(false);
    const { promise, resolve: settle } = Promise.withResolvers<boolean>();
    const id = `workbench.confirm.${++asked}`;
    question = { id, settle };
    store.setDialog({
      id, kind: "confirm", title, message, revision: 1, open: true,
      actions: [
        { id: "cancel", label: t("Cancel"), primary: false, destructive: false },
        { id: "accept", label: action, primary: !destructive, destructive },
      ],
      promptValue: "", placeholder: "", filters: "", defaultPath: "", fileMode: "openFile",
    });
    return promise;
  }

  function respond({ actionId }: DialogResponse) {
    question?.settle(actionId === "accept");
    store.setDialog(null);
    return true;
  }

  function ConfirmDialog() {
    // The host can close the dialog or open another one before the user answers.
    createEffect(() => {
      const dialog = store.dialog();
      if (!question || (dialog?.open && dialog.id === question.id)) return;
      question.settle(false);
      question = undefined;
    });
    onCleanup(() => question?.settle(false));
    return (
      <Show when={store.dialog()}>
        {(dialog) => <DialogModal dialog={dialog()} respondDialog={respond} />}
      </Show>
    );
  }

  return { confirm, ConfirmDialog };
}
