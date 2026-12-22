import { createMemo, For, Show, useContext } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { TimelineAnimation } from "../../session/animationTimeline.ts";
import { ViewerContext } from "../../session/ViewerContext.tsx";
import { hasOpenKeyboardDialog } from "../../utils/keyboardEventUtils.ts";
import { shortcutFromEvent, shortcutKeys } from "../../workbench/shortcutKeys.ts";
import { t } from "../../workbench/locale.ts";
import { AnimationNumber, AnimationStrip, flicksPerFrame } from "./AnimationStrip.tsx";
import { AnimationTracks } from "./AnimationTracks.tsx";
import { FLICKS_PER_SECOND } from "./layer1TimelineController.ts";
import { useTimelineBarContext } from "./TimelineBarContext.ts";
import "./AnimationEditor.css";

function TransportButton(props: {
  label: string;
  icon: string;
  run: () => void;
  pressed?: boolean;
  disabled?: boolean;
  disabledTitle?: string;
}) {
  return (
    <button
      class="rvis-toolbar-button"
      type="button"
      title={props.disabled
        ? props.disabledTitle ?? t("Playback requires a whole number of flicks per frame")
        : props.label}
      aria-label={props.label}
      aria-pressed={props.pressed}
      data-active={props.pressed || undefined}
      disabled={props.disabled}
      onClick={() => props.run()}
    >
      <WorkbenchIcon name={props.icon} />
    </button>
  );
}

export function AnimationEditor(props: { animation: TimelineAnimation }) {
  const ctx = useTimelineBarContext();
  const store = useContext(ViewerContext)?.workbenchStore;
  const animation = props.animation;
  const inexact = createMemo(() => !Number.isInteger(flicksPerFrame(animation)));
  const playhead = createMemo(() =>
    animation.start() + Math.round(ctx.clampedDisplayTime() * FLICKS_PER_SECOND)
  );
  function seek(time: number) {
    // The exclusive end would wrap to the first frame when looping.
    const offset = Math.min(animation.duration() - 1, Math.max(0, time - animation.start()));
    ctx.seekImmediately(offset / FLICKS_PER_SECOND);
  }

  // Layer 1 leaves keyboard widgets alone. A field owns undo while editing;
  // after committing it, undo belongs to the document again.
  function history(event: KeyboardEvent) {
    if (event.defaultPrevented || event.isComposing || (event.target as Element).closest("[data-editing]")) return;
    const key = shortcutFromEvent(event);
    if (!key || store?.quickPick() || store?.dialog()?.open) return;
    for (const id of ["edit.undo", "edit.redo"]) {
      const action = store?.describeAction(id);
      const matches = store ? store.preferences.matches(id, event, action?.definition.shortcut)
        : shortcutKeys(id, undefined, false).includes(key);
      if (!matches || action?.status.enabled === false) continue;
      if (hasOpenKeyboardDialog(ctx.ownerDocument())) return;
      event.preventDefault();
      event.stopPropagation();
      if (id === "edit.undo") animation.undo();
      else animation.redo();
      return;
    }
  }

  return (
    <div class="rvis-animation-editor" on:keydown={history}>
      <div class="rvis-animation-toolbar" role="group" aria-label={t("Playback and sequence")}>
        <TransportButton label={t("First Frame")} icon="skip_previous" disabled={inexact()} run={() => animation.first()} />
        <TransportButton label={t("Previous Frame")} icon="chevron_left" disabled={inexact()} run={ctx.props.stepBackward} />
        <TransportButton
          label={ctx.displayPlaying() ? t("Pause") : t("Play")}
          icon={ctx.displayPlaying() ? "pause" : "play_arrow"}
          disabled={!ctx.displayPlaying() && !(ctx.props.canPlay?.() ?? !inexact())}
          disabledTitle={inexact() ? undefined : t("Playback is unavailable")}
          run={() => ctx.requestPlayback(!ctx.displayPlaying())}
        />
        <TransportButton label={t("Next Frame")} icon="chevron_right" disabled={inexact()} run={ctx.props.stepForward} />
        <TransportButton label={t("Last Frame")} icon="skip_next" disabled={inexact()} run={() => animation.last()} />
        <Show when={ctx.props.toggleLoop}>
          {(toggle) => (
            <TransportButton label={t("Loop playback")} icon="repeat" pressed={ctx.props.loop()} run={toggle()} />
          )}
        </Show>
        <Show when={animation.sequenceId()} keyed>
          {(_id) => (
            <AnimationNumber
              label={t("Set timeline playhead")}
              readout
              rate={animation}
              value={playhead()}
              commit={seek}
            />
          )}
        </Show>
        <select
          class="rvis-animation-sequence"
          aria-label={t("Sequence")}
          title={t("Sequence")}
          onChange={(event) => animation.chooseSequence(event.currentTarget.value)}
        >
          <For each={animation.sequences()}>
            {(sequence) => (
              <option value={sequence.id} selected={sequence.id === animation.sequenceId()}>{sequence.label}</option>
            )}
          </For>
        </select>
        <TransportButton label={t("Add Sequence")} icon="add" run={() => animation.addSequence()} />
        <button
          type="button"
          class="workbench-view-action workbench-view-action--secondary rvis-animation-add"
          onClick={() => animation.addTrack()}
        >
          {t("Add Track")}
        </button>
        <button
          type="button"
          class="workbench-view-action workbench-view-action--secondary rvis-animation-add"
          title={animation.tracks().length ? undefined : t("Add a track first.")}
          disabled={!animation.tracks().length}
          onClick={() => animation.addClip()}
        >
          {t("Add Clip")}
        </button>
      </div>
      <AnimationTracks animation={animation} />
      <AnimationStrip animation={animation} playhead={playhead()} />
    </div>
  );
}
