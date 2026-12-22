import { createEffect, createMemo, createSignal, For, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { AnimationClip, AnimationKey, TimelineAnimation } from "../../session/animationTimeline.ts";
import { isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import { ContextMenu, type ContextMenuItem } from "../../workbench/views/ContextMenu.tsx";
import { message, t } from "../../workbench/locale.ts";
import { FLICKS_PER_SECOND } from "./layer1TimelineController.ts";
import { useTimelineBarContext } from "./TimelineBarContext.ts";

export function flicksPerFrame(rate: TimelineAnimation) {
  return FLICKS_PER_SECOND * rate.rateDenominator() / rate.rateNumerator();
}

function parseNumber(draft: string, rate?: TimelineAnimation) {
  const text = draft.trim();
  if (rate && text.length > 100) return;
  const parts = /^([+-]?)(\d+\.?\d*|\.\d+)(?:e([+-]?\d+))?$/i.exec(text);
  if (!parts || !Number.isFinite(Number(text))) return;
  if (!rate) return Number(text);

  // PropertyKind::Time accepts decimal frames and takes the first flick at
  // or after the exact value. Rounding via a floating-point second can add a flick.
  const [whole, fraction = ""] = parts[2].split(".");
  const digits = BigInt(whole + fraction);
  if (!digits) return 0;
  const negative = parts[1] === "-";
  if (Number(text) === 0) return negative ? 0 : 1;
  const exponent = Number(parts[3] ?? 0) - fraction.length;
  let top = digits * BigInt(FLICKS_PER_SECOND) * BigInt(rate.rateDenominator());
  let bottom = BigInt(rate.rateNumerator());
  if (exponent > 0) top *= 10n ** BigInt(exponent);
  if (exponent < 0) bottom *= 10n ** BigInt(-exponent);
  const result = Number(negative ? -top / bottom : (top + bottom - 1n) / bottom);
  return Number.isSafeInteger(result) ? result : undefined;
}

function frameLabel(frames: number) {
  return String(Math.sign(frames) * Math.round(Math.abs(frames) * 1000) / 1000);
}

export function AnimationNumber(props: {
  label: string;
  value: number;
  rate?: TimelineAnimation;
  readout?: boolean;
  clip?: AnimationClip;
  commit: (value: number) => void;
  ref?: (input: HTMLInputElement) => void;
}) {
  const [draft, setDraft] = createSignal<string>();
  const shown = createMemo(() => {
    if (!props.rate) return String(props.value);
    const period = flicksPerFrame(props.rate);
    const frames = props.value / period;
    if (props.readout) return Number.isInteger(period) ? String(Math.floor(frames)) : frames.toFixed(3);
    return frameLabel(frames);
  });
  const parsed = createMemo(() => {
    const text = draft();
    if (text !== undefined) return parseNumber(text, props.rate);
  });
  const error = () => {
    if (draft() === undefined) return;
    const value = parsed();
    if (value === undefined) return t("Enter a finite number");
    const clip = props.clip;
    if (clip && (value < clip.start || value >= clip.start + clip.duration)) {
      return t("The time must lie inside the key's clip.");
    }
  };
  function commit() {
    const value = parsed();
    if (value !== undefined && !error() && value !== props.value) props.commit(value);
    setDraft(undefined);
  }
  return (
    <input
      ref={(input) => props.ref?.(input)}
      class={props.readout ? "rvis-animation-frame" : "rvis-animation-input"}
      type="text"
      inputMode="decimal"
      spellcheck={false}
      aria-label={props.label}
      aria-invalid={error() ? true : undefined}
      aria-description={error()}
      title={error() ?? (props.rate ? t("{label} (frames)", { label: props.label }) : props.label)}
      data-editing={draft() !== undefined || undefined}
      value={draft() ?? shown()}
      onInput={(event) => {
        const text = event.currentTarget.value;
        setDraft(text === shown() ? undefined : text);
      }}
      onBlur={commit}
      on:keydown={(event) => {
        if (!isPlainKeyboardShortcut(event)) return;
        if (event.key === "Enter") {
          event.preventDefault();
          if (error()) return;
          commit();
          if (props.readout) event.currentTarget.blur();
        } else if (event.key === "Escape" && (draft() !== undefined || props.readout)) {
          event.preventDefault();
          event.stopPropagation();
          setDraft(undefined);
          if (props.readout) event.currentTarget.blur();
        }
      }}
    />
  );
}

const handles = [
  ["leftTime", message("In time"), message("Left Handle Time")],
  ["leftValue", message("In value"), message("Left Handle Value")],
  ["rightTime", message("Out time"), message("Right Handle Time")],
  ["rightValue", message("Out value"), message("Right Handle Value")],
] as const;

function KeyFields(props: {
  animation: TimelineAnimation;
  id: string;
  valueRef: (input: HTMLInputElement) => void;
}) {
  const animation = props.animation;
  const key = () => animation.key(props.id)!;
  return (
    <div class="rvis-animation-fields">
      <label>
        <span title={t("Time")}>{t("Time")}</span>
        <AnimationNumber label={t("Key time")} value={key().time} clip={key().clip} rate={animation}
          commit={(value) => animation.setKeyTime(props.id, value)} />
      </label>
      <label>
        <span title={t("Value")}>{t("Value")}</span>
        <AnimationNumber label={t("Key value")} value={key().value} ref={props.valueRef}
          commit={(value) => animation.setKeyValue(props.id, value)} />
      </label>
      <label class="rvis-animation-interpolation">
        <span title={t("Interpolation")}>{t("Interpolation")}</span>
        <select aria-label={t("Set keyframe interpolation")} title={t("Interpolation")}
          onChange={(event) => animation.setKeyInterpolation(props.id, event.currentTarget.value)}>
          <option value="constant" selected={key().interpolation === "constant"}>{t("Constant")}</option>
          <option value="linear" selected={key().interpolation === "linear"}>{t("Linear")}</option>
          <option value="bezier" selected={key().interpolation === "bezier"}>{t("Bezier")}</option>
        </select>
      </label>
      <Show when={key().interpolation === "bezier"}>
        <div class="rvis-animation-handles">
          <For each={handles}>
            {([field, caption, label]) => (
              <label title={t(label)}>
                <span>{t(caption)}</span>
                <AnimationNumber label={t(label)} value={key()[field]}
                  rate={field.endsWith("Time") ? animation : undefined}
                  commit={(value) => animation.setKeyHandle(props.id, field, value)} />
              </label>
            )}
          </For>
        </div>
      </Show>
    </div>
  );
}

function position(index: number, count: number) {
  return count > 1 ? ` · ${t("{index} of {count}", { index, count })}` : "";
}

interface KeyAction extends ContextMenuItem {
  run(): void;
}

export function AnimationStrip(props: { animation: TimelineAnimation; playhead: number }) {
  const ctx = useTimelineBarContext();
  const controller = ctx.props;
  const animation = props.animation;
  const [anchor, setAnchor] = createSignal<HTMLButtonElement>();
  const [focusKey, setFocusKey] = createSignal<string>();
  let caption!: HTMLButtonElement;
  let valueField!: HTMLInputElement;

  const choice = createMemo(() => {
    const selected = animation.selected();
    let key = animation.key(animation.primary());
    for (let i = selected.length - 1; i >= 0 && !key; i--) key = animation.key(selected[i]);
    if (!key) return;
    const group = animation.keyGroup(key.id);
    // Selecting a property diamond edits its first selected channel, not
    // whichever channel happened to be made primary by the selection gesture.
    const index = group.findIndex((item) => selected.includes(item.id));
    if (index >= 0) key = group[index];
    return { key, group, caption: key.caption + position(index + 1, group.length) };
  });
  const clipCaption = createMemo(() => {
    const selected = animation.selected();
    if (choice() || !selected.length) return;
    const tracks = animation.tracks();
    let id = selected[0], suffix = "";
    if (selected.length > 1) {
      // No key is selected. Ignore tracks but keep the order clips were chosen in.
      const clips = new Set(selected);
      for (const track of tracks) clips.delete(track.id);
      if (!clips.size) return;
      const primary = animation.primary();
      let index = 0;
      for (id of clips) {
        ++index;
        if (id === primary) break;
      }
      suffix = position(index, clips.size);
    }
    for (const track of tracks) {
      const clip = track.clips.find((clip) => clip.id === id);
      if (clip) return `${track.label} · ${clip.label}${suffix}`;
    }
  });
  const quickKey = createMemo(() =>
    !choice() && props.playhead === animation.time() ? animation.keyAtPlayhead() : undefined
  );
  const summary = createMemo(() =>
    choice()?.caption ?? clipCaption() ?? (quickKey() ? t("Key at playhead") : t("No key selected."))
  );
  function edit(key: AnimationKey) {
    caption.focus({ preventScroll: true });
    setFocusKey(key.id);
    animation.select([key.id]);
  }
  createEffect(() => {
    const pending = focusKey();
    if (!pending || choice()?.key.id !== pending) return;
    setFocusKey(undefined);
    if (caption.ownerDocument.activeElement === caption) {
      valueField.focus();
      valueField.select();
    }
  });
  function clear() {
    caption.focus({ preventScroll: true });
    animation.select([]);
  }

  // Keep channel navigation and authoring together at the caption, without
  // drawing a second set of tracks for the same document.
  const hasMenu = createMemo(() => !!(choice() || controller.jumpToPreviousMarker || controller.jumpToNextMarker ||
    controller.addKey || ctx.hasBindingRowSections()));
  function keyActions() {
    const items: KeyAction[] = [];
    const current = choice();
    if (current) {
      // An object summary can select diamonds on several property rows at once.
      const candidates = new Map<string, AnimationKey>();
      for (const key of current.group) candidates.set(key.id, key);
      for (const id of animation.selected()) {
        const key = animation.key(id);
        if (key) candidates.set(id, key);
      }
      if (candidates.size > 1) {
        const period = flicksPerFrame(animation);
        for (const key of candidates.values()) {
          items.push({ id: `key:${key.id}`, label: `${key.caption} · ${key.clip.label} · ${frameLabel(key.time / period)}`,
            toolbar: { role: "choice", group: "diamond" }, checked: key.id === current.key.id, run: () => edit(key) });
        }
      }
      items.push({ id: "clear", label: t("Clear key selection"), shortcut: "Escape", run: clear });
      items.push({ id: "delete", label: t("Delete {channel} key", { channel: current.key.label }), icon: "delete",
        run: () => animation.remove([current.key.id]) });
    }
    if (controller.jumpToPreviousMarker) items.push({ id: "previous", label: t("Previous key"), run: controller.jumpToPreviousMarker });
    if (controller.jumpToNextMarker) items.push({ id: "next", label: t("Next key"), run: controller.jumpToNextMarker });
    if (controller.addKey) items.push({ id: "add", label: t("Add key at playhead"), icon: "add",
      enabled: controller.canAddKey?.(), run: controller.addKey });
    for (const section of ctx.bindingRowSections()) {
      for (const row of section.items) {
        const id = row.id;
        const label = `${section.label} · ${row.label}`;
        items.push({ id: `channel:${id}`, label, enabled: row.selectable && !!controller.selectBindingOption,
          toolbar: { role: "choice", group: "channels" }, checked: row.selected, keepOpen: true,
          run: () => controller.selectBindingOption?.(id) });
        if (!row.selected) continue;
        const channel = row.label;
        const key = animation.keyAtPlayhead(id);
        if (controller.jumpToPreviousBindingMarker) items.push({ id: "channel-previous", label: t("Previous {channel} key", { channel }),
          enabled: row.canJumpToPreviousKey, run: () => controller.jumpToPreviousBindingMarker?.(id) });
        if (controller.jumpToNextBindingMarker) items.push({ id: "channel-next", label: t("Next {channel} key", { channel }),
          enabled: row.canJumpToNextKey, run: () => controller.jumpToNextBindingMarker?.(id) });
        if (key && current?.key.id !== key.id) {
          items.push({ id: "channel-edit", label: t("Edit {channel} key at playhead", { channel }), icon: "edit", run: () => edit(key) });
          items.push({ id: "channel-delete", label: t("Delete {channel} key at playhead", { channel }), icon: "delete",
            enabled: row.canDeleteKey, run: () => animation.remove([key.id]) });
        }
        if (key && controller.overwriteBindingKey) items.push({ id: "channel-overwrite", label: t("Overwrite {channel} key at playhead", { channel }),
          enabled: row.canOverwriteKey, run: () => controller.overwriteBindingKey?.(id) });
        if (!row.hasKeyAtCurrentTime && controller.addBindingKey) items.push({ id: "channel-add", label: t("Add {channel} key at playhead", { channel }),
          enabled: row.canAddKey, run: () => controller.addBindingKey?.(id) });
      }
    }
    return items;
  }

  return (
    <div class="rvis-animation-strip" role="group" data-key={choice()?.key.id}
      aria-label={choice() ? t("Key: {key}", { key: summary() })
        : clipCaption() ? t("Clip: {clip}", { clip: summary() }) : summary()}
      on:keydown={(event) => {
        if (!event.defaultPrevented && event.key === "Escape" && choice() && isPlainKeyboardShortcut(event)) {
          event.preventDefault();
          event.stopPropagation();
          clear();
        }
      }}>
      <button
        ref={caption}
        type="button"
        class="rvis-animation-caption"
        aria-label={t("Select animation target")}
        aria-description={summary()}
        aria-haspopup={hasMenu() ? "menu" : undefined}
        aria-expanded={!!anchor()}
        disabled={!hasMenu()}
        title={choice() || clipCaption()
          ? t("{selection} — Choose a key or channel", { selection: summary() })
          : t("Animation channels and key actions")}
        onClick={() => setAnchor(caption)}
        onBlur={() => setFocusKey(undefined)}
        onKeyDown={(event) => {
          if (!isPlainKeyboardShortcut(event)) return;
          if (event.key === "ArrowDown") {
            event.preventDefault();
            setAnchor(caption);
          } else if ((event.key === "Delete" || event.key === "Backspace") && choice()) {
            event.preventDefault();
            if (event.repeat) return;
            if (animation.selected().length === 1) animation.remove([choice()!.key.id]);
            else setAnchor(caption);
          }
        }}
      >
        {summary()}
      </button>
      <Show when={anchor()} keyed>
        {(button) => {
          const actions = createMemo(keyActions);
          return (
            <ContextMenu anchor={button} above items={actions()} label={t("Animation channels and key actions")}
              invokeAction={(id) => actions().find((item) => item.id === id)?.run()} close={() => setAnchor(undefined)} />
          );
        }}
      </Show>
      <Show when={quickKey()} keyed>
        {(key) => (
          <>
            <button class="rvis-toolbar-button" type="button" aria-label={t("Edit key at playhead")}
              title={t("Edit key at playhead")} onClick={() => edit(key)}>
              <WorkbenchIcon name="edit" />
            </button>
            <button class="rvis-toolbar-button" type="button" aria-label={t("Delete key at playhead")}
              title={t("Delete key at playhead")} onClick={() => animation.remove([key.id])}>
              <WorkbenchIcon name="delete" />
            </button>
          </>
        )}
      </Show>
      <Show when={choice()?.key.id} keyed>
        {(id) => <KeyFields animation={animation} id={id} valueRef={(input) => valueField = input} />}
      </Show>
    </div>
  );
}
