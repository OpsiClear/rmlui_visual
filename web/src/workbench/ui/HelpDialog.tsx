import { type Component, createMemo, createUniqueId, Index, Show } from "solid-js";

import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";

import WorkbenchDialog from "./WorkbenchDialog.tsx";
import { t } from "../locale.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { helpSections, type TimelineHelp } from "./helpDialog.ts";

interface HelpDialogContentProps {
  close: () => void;
  store: WorkbenchStore;
  live: boolean;
  timeline?: TimelineHelp;
}

const HelpDialog: Component<HelpDialogContentProps> = (props) => {
  let reference!: HTMLDivElement;
  const id = createUniqueId();
  const timeline = createMemo(() => props.timeline);
  const sections = createMemo(() => helpSections(props.store, props.live, timeline()));
  return (
    <WorkbenchDialog
      open
      onOpenAutoFocus={(event) => {
        event.preventDefault();
        reference.focus({ preventScroll: true });
      }}
      onOpenChange={(open) => {
        if (!open) props.close();
      }}
      size="md"
    >
      <WorkbenchDialog.Header>
        <WorkbenchDialog.Title>{t("Keyboard shortcuts")}</WorkbenchDialog.Title>
        <WorkbenchDialog.CloseButton>
          <WorkbenchIcon name="close" aria-label={t("Close")} />
        </WorkbenchDialog.CloseButton>
      </WorkbenchDialog.Header>
      <WorkbenchDialog.Body>
        <div
          ref={reference}
          class="rvis-help-sections"
          role="region"
          aria-label={t("Shortcut reference")}
          tabIndex={0}
        >
          <Index each={sections()}>
            {(section, index) => (
              <section aria-labelledby={`${id}-${index}`}>
                <h3 id={`${id}-${index}`}>{section().title}</h3>
                <dl>
                  <Index each={section().rows}>
                    {(row) => (
                      <>
                        <dt>
                          <Show when={!section().gestures} fallback={row().keys}>
                            <kbd class="workbench-keybinding-chip">{row().keys}</kbd>
                          </Show>
                        </dt>
                        <dd>{row().action}</dd>
                      </>
                    )}
                  </Index>
                </dl>
              </section>
            )}
          </Index>
        </div>
      </WorkbenchDialog.Body>
    </WorkbenchDialog>
  );
};

export default HelpDialog;
