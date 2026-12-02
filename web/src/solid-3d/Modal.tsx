import { createMemo, For, Show } from "solid-js";
import {
  useControlPanelServerActions,
  useControlPanelServerState,
} from "../apps/hooks/index.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";
import { GuiModalMessage } from "../WebsocketMessages.ts";
import GeneratedGuiContainer from "../solid-control-panel/Generated.tsx";
import ViserDialog from "../solid-components/ViserDialog.tsx";

export function ViserModal() {
  const controlPanelState = useControlPanelServerState();

  const modalList = createMemo(() => {
    const modals = controlPanelState()?.modals ?? [];
    return [...modals];
  });

  return (
    <For each={modalList()}>
      {(conf) => <GeneratedModal conf={conf} />}
    </For>
  );
}

function GeneratedModal(props: {
  conf: GuiModalMessage;
}) {
  const sendMessage = useMessageSender();
  const actions = useControlPanelServerActions();

  const handleClose = () => {
    // Optimistic dismiss — remove locally before server round-trip.
    actions.removeModal(props.conf.uuid);
    // Still notify server for cleanup and multi-client broadcast.
    sendMessage({
      type: "GuiCloseModalMessage",
      uuid: props.conf.uuid,
    });
  };

  // Server modals are always "open" when in the list
  // Closing is handled by sending a message to the server
  const handleOpenChange = (open: boolean) => {
    if (!open && props.conf.with_close_button) {
      handleClose();
    }
  };

  return (
    <ViserDialog open onOpenChange={handleOpenChange} size="lg">
      <ViserDialog.Header>
        <ViserDialog.Title>{props.conf.title}</ViserDialog.Title>
        <Show when={props.conf.with_close_button}>
          <ViserDialog.CloseButton />
        </Show>
      </ViserDialog.Header>
      <ViserDialog.Body>
        <GeneratedGuiContainer containerUuid={props.conf.uuid} />
      </ViserDialog.Body>
    </ViserDialog>
  );
}
