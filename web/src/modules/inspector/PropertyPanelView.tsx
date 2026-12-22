import {
  createEffect,
  createMemo,
  createSignal,
  createUniqueId,
  For,
  Index,
  Match,
  onCleanup,
  onMount,
  Show,
  Switch,
} from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { field_width, vector_fits } from "../../theme/generated/designScale.ts";
import type {
  ActionPresentation,
  PropertyField,
  PropertyImagePreview,
  PropertyKeyState,
  PropertyPanelPresentation,
} from "../../workbench/types.ts";
import { onElementWindow } from "../../utils/elementWindow.ts";
import { watchSwatchFrame } from "../../workbench/controlFrames.ts";
import { t } from "../../workbench/locale.ts";
import { InspectorAction, InspectorChoice } from "../scene/CollectionInspector.tsx";
import { decodeGuiHistogram, writeRgbPixels } from "./documentGuiModel.ts";

interface PropertyPanelProps {
  fields: readonly PropertyField[];
  presentation?: PropertyPanelPresentation;
  liveDrafts?: boolean;
  selection?: readonly string[];
  objectInspector?: boolean;
  emptyMessage?: string;
  readOnly?: boolean;
  timeUnit?: "frame" | "flicks";
  onFieldChange?: (id: string, value: unknown, draft: string) => void;
  onComponentChange?: (
    id: string,
    index: number,
    value: number | undefined,
    draft: string,
  ) => void;
  onKey?: (id: string, index?: number) => void;
  actionsAt?: (surface: string) => ActionPresentation[];
  onAction?: (id: string) => void;
}

function KeyButton(props: {
  state?: PropertyKeyState;
  label: string;
  disabled: boolean;
  onClick: () => void;
}) {
  const canKey = () => props.state !== undefined && props.state !== "None";
  return (
    <Show when={canKey()}>
      <button
        type="button"
        class="workbench-icon-button workbench-property-key"
        classList={{
          keyed: props.state === "Keyed",
          animated: props.state === "Animated",
        }}
        aria-label={t("Key {label}", { label: props.label })}
        aria-pressed={props.state === "Keyed"}
        title={props.state === "Keyed"
          ? t("Key {label} (Keyed)", { label: props.label })
          : props.state === "Animated"
          ? t("Key {label} (Animated)", { label: props.label })
          : t("Key {label} (Unkeyed)", { label: props.label })}
        disabled={props.disabled}
        onClick={props.onClick}
      >
        <WorkbenchIcon name="diamond" />
      </button>
    </Show>
  );
}

const colorPattern = /^#[0-9a-f]{6}(?:[0-9a-f]{2})?$/i;

export function PropertyInput(props: {
  id?: string;
  label: string;
  draft: string;
  numeric?: boolean;
  integer?: boolean;
  color?: boolean;
  min?: number;
  max?: number;
  step?: number;
  placeholder?: string;
  disabled: boolean;
  onCommit: (draft: string) => void;
}) {
  let input!: HTMLInputElement;
  const errorId = createUniqueId();
  const [edit, setEdit] = createSignal<string>();
  onCleanup(() => setEdit(undefined));
  const color = () => {
    const text = (edit() ?? props.draft).trim();
    return colorPattern.test(text) ? text : undefined;
  };
  const range = () => {
    if (props.min !== undefined && props.max !== undefined) {
      return t("Range {min} to {max}", { min: props.min, max: props.max });
    }
    if (props.min !== undefined) return t("Minimum {value}", { value: props.min });
    if (props.max !== undefined) return t("Maximum {value}", { value: props.max });
  };
  const error = createMemo(() => {
    const text = edit();
    if (text === undefined) return;
    if (props.color && !color()) return t("Enter a color as #RRGGBB or #RRGGBBAA");
    if (!props.numeric) return;
    const value = Number(text);
    if (!text || !Number.isFinite(value)) return t("Enter a finite number");
    if (props.integer && (!/^[+-]?\d+$/.test(text) || !Number.isSafeInteger(value))) {
      return t("Enter a whole number");
    }
    if (
      (props.min !== undefined && value < props.min) ||
      (props.max !== undefined && value > props.max)
    ) return range();
  });

  // Writing back a number while typing erases incomplete signs and exponents.
  // A clean control still follows playback, even when it has focus.
  createEffect(() => {
    if (props.disabled) setEdit(undefined);
    if (edit() !== undefined) return;
    const next = props.draft;
    if (input.value === next && !input.validity.badInput) return;
    if (props.numeric || input.ownerDocument.activeElement !== input) {
      input.value = next;
      return;
    }
    const start = input.selectionStart!;
    const end = input.selectionEnd!;
    const all = start === 0 && end === input.value.length && end > 0;
    input.value = next;
    input.setSelectionRange(start, all ? next.length : end);
  });

  function commit() {
    const text = edit();
    if (text === undefined) return;
    if (!props.disabled && !error() && text !== props.draft) {
      props.onCommit(text);
    }
    setEdit(undefined);
  }

  return (
    <>
      <Show when={props.color}>
        <span
          class="workbench-property-swatch"
          style={{ "background-color": color() }}
          ref={(node) => {
            const [mountedView, setMountedView] = createSignal<Window | null>(null);
            createEffect(() => {
              onCleanup(onElementWindow(node, (view) => {
                setMountedView(() => view);
                return () => setMountedView(null);
              }));
            });
            createEffect(() => {
              if (!mountedView()) return;
              const value = color();
              onCleanup(watchSwatchFrame(node, value));
            });
          }}
        >
          <input
            type="color"
            aria-label={t("Choose {label}", { label: props.label })}
            title={t("Choose {label}", { label: props.label })}
            value={color()?.slice(0, 7) ?? ""}
            disabled={props.disabled}
            onChange={(event) => {
              const alpha = color()?.slice(7) ?? "";
              props.onCommit(event.currentTarget.value + alpha);
            }}
          />
        </span>
      </Show>
      <input
        ref={input}
        id={props.id}
        class="workbench-property-input"
        type={props.numeric ? "number" : "text"}
        aria-label={props.label}
        aria-invalid={error() ? true : undefined}
        aria-errormessage={error() ? errorId : undefined}
        title={error() ?? range() ?? (props.draft.length > 40 ? props.draft : undefined)}
        min={props.min}
        max={props.max}
        step={props.numeric ? props.integer ? 1 : props.step ?? "any" : undefined}
        placeholder={props.placeholder}
        disabled={props.disabled}
        onInput={(event) => {
          const { value, validity } = event.currentTarget;
          setEdit(value === props.draft && !validity.badInput ? undefined : value);
        }}
        onBlur={(event) => {
          // Save commands need valid edits, but an incomplete draft must survive a palette round trip.
          const next = event.relatedTarget as HTMLInputElement | null;
          if (error() && next?.matches(".workbench-quick-pick-input") && next.value === ">") return;
          commit();
        }}
        onKeyDown={(event) => {
          if (event.isComposing) return;
          if (event.key === "Enter") {
            event.preventDefault();
            if (!error()) commit();
          } else if (event.key === "Escape" && edit() !== undefined) {
            event.preventDefault();
            event.stopPropagation();
            setEdit(undefined);
          }
        }}
      />
      <Show when={error()}>
        {(message) => <span class="workbench-property-error" role="alert" id={errorId}>{message()}</span>}
      </Show>
    </>
  );
}

// A single-line input silently strips line breaks, even from unedited keys.
 function PropertyTextArea(props: {
   id: string;
   field: PropertyField;
   readOnly: boolean;
   liveDrafts?: boolean;
   onCommit: (draft: string) => void;
 }) {
   const [draft, setDraft] = createSignal<string>();
   let original: string | undefined;
   let published: string | undefined;
   createEffect(() => {
     if (props.readOnly) {
       original = published = undefined;
       setDraft(undefined);
     }
   });
   function input(text: string, composing = false) {
     if (props.readOnly) return;
     setDraft(text);
     if (!props.liveDrafts || composing || text === published) return;
     // The host validates Apply before blur. Older echoes must not move the caret
     // or become the value Escape restores.
     original ??= props.field.draft;
     published = text;
     props.onCommit(text);
   }
   function finish(text?: string) {
     if (text !== undefined && !props.readOnly &&
         (text !== props.field.draft || (published !== undefined && text !== published))) {
       props.onCommit(text);
     }
     original = published = undefined;
     setDraft(undefined);
   }
  return (
    <textarea
      id={props.id}
      class="workbench-property-input"
      aria-label={props.field.label}
      value={draft() ?? props.field.draft}
      rows={(draft() ?? props.field.draft).includes("\n") ? 2 : 1}
      placeholder={props.field.placeholder}
      readOnly={props.readOnly}
       onInput={(event) => input(event.currentTarget.value, event.isComposing)}
       onCompositionEnd={(event) => input(event.currentTarget.value)}
       onKeyDown={(event) => {
         if (event.key !== "Escape" || event.isComposing || draft() === undefined) return;
         event.preventDefault();
         event.stopPropagation();
         finish(original);
       }}
       onBlur={() => finish(draft())}
    />
  );
}

type TextTransferOptions = { accept: string; download?: never } | { download: string; accept?: never };

// A plain Text field may opt into a browser-local UTF-8 file/clipboard control.
// Its value describes the control; only the draft carries the payload.
function textTransfer(field: PropertyField): TextTransferOptions | undefined {
  const value = field.value;
  if (field.kind !== "Text" || !value || typeof value !== "object" || !("textTransfer" in value)) return;
  const spec = value.textTransfer;
  if (!spec || typeof spec !== "object") return;
  if ("accept" in spec && typeof spec.accept === "string") return { accept: spec.accept };
  if ("download" in spec && typeof spec.download === "string") return { download: spec.download };
}

// Leave space for the property and editor IDs in the bridge's 16 MiB frame.
const maxTextBytes = 16 * 1024 * 1024 - 4096;

function PropertyTextTransfer(props: {
  id: string;
  field: PropertyField;
  options: TextTransferOptions;
  readOnly: boolean;
  onCommit: (draft: string) => void;
}) {
  let area!: HTMLTextAreaElement;
  let picker!: HTMLInputElement;
  let generation = 0;
  const [edit, setEdit] = createSignal<string>();
  const [notice, setNotice] = createSignal<() => string>();
  const notify = (text?: () => string) => setNotice(() => text);
  const locked = () => props.readOnly || props.field.enabled === false;
  onCleanup(() => { ++generation; });

  function commit(text: string) {
    if (!locked() && text !== props.field.draft) props.onCommit(text);
    setEdit(undefined);
  }

  function finish() {
    const text = edit();
    if (text === undefined) return;
    if (text.length > maxTextBytes || (text.length > maxTextBytes / 3 && new Blob([text]).size > maxTextBytes)) {
      commit("");
      notify(() => t("Text exceeds the 16,380 KiB transfer limit."));
      return;
    }
    commit(text);
  }

  async function openFile(file: File) {
    const current = ++generation;
    commit("");
    if (file.size > maxTextBytes) {
      notify(() => t("File exceeds the 16,380 KiB transfer limit."));
      return;
    }
    notify(() => t("Reading file…"));
    let text: string;
    try {
      const bytes = await file.arrayBuffer();
      if (current !== generation || locked()) return;
      text = new TextDecoder("utf-8", { fatal: true }).decode(bytes);
    } catch {
      if (current === generation) notify(() => t("Cannot read this file as UTF-8 text."));
      return;
    }
    commit(text);
    notify(() => text ? file.name : t("The file is empty."));
  }

  async function copy() {
    const current = ++generation;
    const text = props.field.draft;
    try {
      await area.ownerDocument.defaultView!.navigator.clipboard.writeText(text);
      if (current === generation && props.field.draft === text) notify(() => t("Copied."));
    } catch {
      if (current !== generation || props.field.draft !== text) return;
      area.focus();
      area.select();
      notify(() => t("Clipboard unavailable. Press Ctrl+C or Command+C to copy the selected text."));
    }
  }

  function download() {
    const doc = area.ownerDocument;
    const link = doc.createElement("a");
    link.download = props.options.download!;
    link.href = URL.createObjectURL(new Blob([props.field.draft], { type: "text/plain;charset=utf-8" }));
    doc.body.append(link);
    link.click();
    link.remove();
    URL.revokeObjectURL(link.href);
  }

  return (
    <div class="workbench-inspector-commands workbench-text-transfer">
      <textarea
        ref={area}
        class="workbench-property-input"
        id={props.id}
        aria-label={props.field.label}
        placeholder={props.field.placeholder}
        readOnly={locked() || props.options.download !== undefined}
        spellcheck={false}
        wrap="off"
        value={edit() ?? props.field.draft}
        onInput={(event) => {
          ++generation;
          notify();
          setEdit(event.currentTarget.value);
          if (event.inputType === "insertFromPaste" || event.inputType === "insertFromDrop") finish();
        }}
        onBlur={finish}
        onKeyDown={(event) => {
          if (event.key !== "Escape" || event.isComposing || edit() === undefined) return;
          event.preventDefault();
          event.stopPropagation();
          setEdit(undefined);
        }}
      />
      <Show
        when={props.options.download !== undefined}
        fallback={
          <>
            <input
              ref={picker}
              hidden
              type="file"
              accept={props.options.accept}
              disabled={locked()}
              aria-label={t("Choose file for {label}", { label: props.field.label })}
              onChange={(event) => {
                const file = event.currentTarget.files?.[0];
                event.currentTarget.value = "";
                if (file) void openFile(file);
              }}
            />
            <button type="button" class="workbench-view-action" disabled={locked()} onClick={() => picker.click()}>
              {t("Choose file")}
            </button>
          </>
        }
      >
        <button type="button" class="workbench-view-action" disabled={props.readOnly} onClick={copy}>
          {t("Copy text")}
        </button>
        <button type="button" class="workbench-view-action" disabled={props.readOnly} onClick={download}>
          {t("Download file")}
        </button>
      </Show>
      <Show when={notice()?.()}>{(text) => <small role="status">{text()}</small>}</Show>
    </div>
  );
}

export function PropertySlider(props: {
  id: string;
  label: string;
  value: number;
  min?: number;
  max?: number;
  integer?: boolean;
  step?: number;
  disabled: boolean;
  change: (value: number, draft: string) => void;
}) {
  let container!: HTMLDivElement;
  const [drag, setDrag] = createSignal<number>();
  const step = () => props.step ?? (props.integer ? 1 : 0.01);
  const value = createMemo(() => drag() ?? props.value);
  const readout = createMemo(() => {
    const current = value();
    const rounded = current.toFixed(props.integer ? 0 : 2);
    return Number(rounded) === current ? rounded : String(current);
  });

  function enterValue(event: Event) {
    event.preventDefault();
    event.stopPropagation();
    const number = container.querySelector<HTMLInputElement>('input[type="number"]')!;
    number.focus();
    number.select();
  }

  return (
    <div class="workbench-inspector-slider" ref={container}>
      <input
        id={props.id}
        type="range"
        aria-label={props.label}
        title={t("Drag or use the arrow keys. Enter or F2 focuses the number.")}
        aria-keyshortcuts="Enter F2"
        min={props.min}
        max={props.max}
        step={step()}
        value={value()}
        disabled={props.disabled || (props.min !== undefined && props.max !== undefined && props.min >= props.max)}
        onKeyDown={(event) => {
          if (event.isComposing) return;
          if (event.key === "Enter" || event.key === "F2") enterValue(event);
          else if (/^(Arrow|Page|Home$|End$)/.test(event.key)) {
            event.stopPropagation();
          }
        }}
        onPointerDown={(event) => {
          if (event.ctrlKey || event.metaKey) enterValue(event);
        }}
        onInput={(event) => {
          const { valueAsNumber, value } = event.currentTarget;
          setDrag(valueAsNumber);
          props.change(valueAsNumber, value);
        }}
        onPointerUp={(event) => {
          if (drag() !== undefined) {
            props.change(event.currentTarget.valueAsNumber, event.currentTarget.value);
            setDrag(undefined);
          }
        }}
        onChange={() => setDrag(undefined)}
        onPointerCancel={() => setDrag(undefined)}
        onBlur={() => setDrag(undefined)}
      />
      <PropertyInput
        label={t("{label} value", { label: props.label })}
        draft={readout()}
        numeric
        integer={props.integer}
        step={step()}
        min={props.min}
        max={props.max}
        disabled={props.disabled}
        onCommit={(draft) => props.change(Number(draft), draft)}
      />
    </div>
  );
}

// A read-only vector can carry binned counts and the current window in domain units.
// Its draft remains a useful text alternative even when there is no usable sample.
function PropertyHistogram(props: { field: PropertyField }) {
  const pending = () => {
    const value = props.field.value;
    return isHistogram(value) && value.pending === true;
  };
  const plot = createMemo(() => {
    const { value, min, max } = props.field;
    if (!isHistogram(value)) return;
    const counts = value.histogram;
    if (
      !Array.isArray(counts) || !counts.length ||
      !counts.every((n) => Number.isFinite(n) && n >= 0) || !counts.some((n) => n > 0)
    ) return;
    const bins = decodeGuiHistogram(counts);
    if (
      min === undefined || max === undefined || !Number.isFinite(max - min) || max <= min ||
      !("low" in value) || !("high" in value) ||
      typeof value.low !== "number" || typeof value.high !== "number" ||
      !(min <= value.low && value.low < value.high && value.high <= max)
    ) return { bins, low: undefined, high: undefined };
    return { bins, low: (value.low - min) / (max - min), high: (value.high - min) / (max - min) };
  });
  const [size, setSize] = createSignal({ width: 0, height: 0 });
  let element!: HTMLDivElement;
  onMount(() => {
    onCleanup(onElementWindow(element, (view) => {
      const observer = new view.ResizeObserver(([entry]) => {
        const box = entry.devicePixelContentBoxSize?.[0];
        setSize({
          width: box?.inlineSize ?? Math.round(entry.contentRect.width * view.devicePixelRatio),
          height: box?.blockSize ?? Math.round(entry.contentRect.height * view.devicePixelRatio),
        });
      });
      const physical = typeof view.ResizeObserverEntry !== "undefined" &&
        "devicePixelContentBoxSize" in view.ResizeObserverEntry.prototype;
      observer.observe(element, { box: physical ? "device-pixel-content-box" : "content-box" });
      return () => observer.disconnect();
    }));
  });
  const bars = createMemo(() => {
    const { width, height } = size();
    const bins = plot()?.bins;
    if (!bins || !width || !height) return "";
    let path = "";
    for (let i = 0; i < bins.length; ++i) {
      if (!bins[i]) continue;
      const x = Math.min(width - 1, Math.round(i * width / bins.length));
      const end = Math.round((i + 1) * width / bins.length);
      const top = height - Math.max(1, Math.round(bins[i] * height));
      path += `M${x} ${height}V${top}H${Math.max(x + 1, end)}V${height}Z`;
    }
    return path;
  });
  return (
    <div ref={element} class="workbench-property-histogram" aria-busy={pending()}>
      <Show when={plot()} fallback={props.field.draft}>
        {(data) => (
          <>
            <svg
              role="img"
              aria-label={`${props.field.label}: ${props.field.draft}`}
              preserveAspectRatio="none"
              viewBox={`0 0 ${size().width} ${size().height}`}
              shape-rendering="crispEdges"
            >
              <title>{props.field.draft}</title>
              <path d={bars()} />
            </svg>
            <Show when={data().low !== undefined}>
              <i aria-hidden="true" style={{ "--point": String(data().low) }} />
              <i aria-hidden="true" style={{ "--point": String(data().high) }} />
            </Show>
          </>
        )}
      </Show>
    </div>
  );
}

function PropertyImage(props: { image: PropertyImagePreview }) {
  let canvas!: HTMLCanvasElement;
  createEffect(() => {
    const { width, height, rgb } = props.image;
    if (canvas.width !== width) canvas.width = width;
    if (canvas.height !== height) canvas.height = height;
    const context = canvas.getContext("2d");
    if (!context) return;
    const pixels = context.createImageData(width, height);
    writeRgbPixels(rgb, pixels.data);
    context.putImageData(pixels, 0, 0);
  });
  return (
    <canvas
      class="workbench-property-image"
      ref={canvas}
      role="img"
      aria-label={props.image.alt}
    >
      {props.image.alt}
    </canvas>
  );
}

// Measure the actual control group, not its pane: embedded forms, folders and
// scrollbars consume different amounts of space. The browser has already
// applied zoom and density, including any local CSS overrides.
export function watchPropertyVector(group: HTMLDivElement) {
  onCleanup(onElementWindow(group, (view) => {
    // Fit on the first paint. Waiting for ResizeObserver's initial delivery
    // and then another frame would briefly expose the unfitted grid.
    let frame = view.requestAnimationFrame(fit);
    function fit() {
      frame = 0;
      const available = group.getBoundingClientRect().width;
      if (!available) return;
      const axis = view.getComputedStyle(group.querySelector(".workbench-property-axis")!);
      const input = view.getComputedStyle(group.querySelector("input")!);
      const target = Number.parseFloat(input.minHeight);
      const key = group.querySelector(".workbench-property-key");
      const gap = Number.parseFloat(view.getComputedStyle(group).columnGap);
      // Only the object inspector puts the axis beside its edit in the wide layout.
      const axisGap = Number.parseFloat(axis.marginInlineEnd);
      const field = field_width(
        axisGap ? Number.parseFloat(axis.minWidth) : 0,
        axisGap,
        Number.parseFloat(input.paddingInlineStart),
        Number.parseFloat(input.borderInlineStartWidth),
        target,
      ) + (key ? target : 0);
      const count = group.childElementCount;
      let columns = Math.min(3, count);
      if (!vector_fits(available, columns, field, gap)) {
        // Keep XYZ triples together, including the three rows of a transform.
        columns = count % 3 && vector_fits(available, 2, field, gap) ? 2 : 1;
      }
      if (group.dataset.axisColumns !== String(columns)) group.dataset.axisColumns = String(columns);
    }
    const observer = new view.ResizeObserver(() => {
      // Changing the grid can resize its inputs; write outside the observer's delivery loop.
      if (!frame) frame = view.requestAnimationFrame(fit);
    });
    observer.observe(group);
    for (const input of group.querySelectorAll("input")) observer.observe(input);
    return () => {
      observer.disconnect();
      if (frame) view.cancelAnimationFrame(frame);
      delete group.dataset.axisColumns;
    };
  }));
}

function FieldRow(props: PropertyPanelProps & { field: PropertyField; sectioned: boolean }) {
  const field = () => props.field;
  const disabled = () => !!props.readOnly || field().enabled === false;
  const change = (value: unknown, draft: string) =>
    props.onFieldChange?.(field().id, value, draft);
  const control = createUniqueId();
  const vector = () => field().kind === "Vector";
  const image = () => field().kind === "ImagePreview";
  const histogram = () => vector() && field().enabled === false &&
    !field().components?.length && isHistogram(field().value);
  const time = () => field().kind === "Time";
  const label = () => time()
    ? props.timeUnit === "flicks"
      ? t("{label} (flicks)", { label: field().label })
      : t("{label} (frame)", { label: field().label })
    : field().label;

  let controls!: HTMLDivElement;
  const axes = createMemo(() => vector() && field().components?.length);
  createEffect(() => {
    if (axes()) watchPropertyVector(controls);
  });
  let checkboxRef: HTMLInputElement | undefined;
  createEffect(() => {
    const f = field();
    if (checkboxRef && f.kind === "Boolean") {
      checkboxRef.indeterminate = f.draft === "" &&
        (f.value === undefined || !!f.placeholder);
    }
  });
  const choiceMissing = createMemo(() => {
    const f = field();
    return f.kind === "Choice" &&
      !(f.choices ?? []).some((choice) => choice.value === f.draft);
  });

  return (
    <div class="workbench-property-row">
      <Show when={field().kind !== "Boolean"}>
        <label
          class="workbench-property-label"
          for={histogram() || image() ? undefined : vector() ? `${control}-0` : control}
          title={label()}
        >
          <IconLabel text={label()} />
        </label>
      </Show>
      <div
        ref={controls}
        class="workbench-property-controls"
        classList={{ "workbench-property-controls--vector": vector() }}
        role={vector() && field().components?.length ? "group" : undefined}
        aria-label={vector() && field().components?.length ? label() : undefined}
      >
        <Switch>
          <Match when={field().kind === "Boolean"}>
            <label class="workbench-property-label" for={control} title={label()}>
              <input
                ref={checkboxRef}
                id={control}
                type="checkbox"
                class="workbench-property-checkbox"
                aria-label={field().label}
                checked={field().draft === "true" || field().draft === "1"}
                disabled={disabled()}
                onChange={(event) =>
                  change(
                    event.currentTarget.checked,
                    String(event.currentTarget.checked),
                  )}
              />
              <IconLabel text={label()} />
              <Show when={!field().draft && field().placeholder}>
                <span>{field().placeholder}</span>
              </Show>
            </label>
          </Match>
          <Match when={field().kind === "Choice"}>
            <InspectorChoice>
              <select
                id={control}
                class="workbench-property-select"
                aria-label={field().label}
                value={field().draft}
                disabled={disabled()}
                onChange={(event) =>
                  change(event.currentTarget.value, event.currentTarget.value)}
              >
                <Show when={choiceMissing()}>
                  <option value={field().draft} disabled hidden>
                    {field().placeholder || "—"}
                  </option>
                </Show>
                <For each={field().choices ?? []}>
                  {(choice) => (
                    <option
                      value={choice.value}
                      selected={choice.value === field().draft}
                    >
                      {choice.label}
                    </option>
                  )}
                </For>
              </select>
            </InspectorChoice>
          </Match>
          <Match when={image() && field().image}>
            {(preview) => <PropertyImage image={preview()} />}
          </Match>
          <Match when={histogram()}>
            <PropertyHistogram field={field()} />
          </Match>
          <Match when={vector()}>
            <Index each={field().components}>
              {(component, index) => (
                <div class="workbench-property-component">
                  <label
                    class="workbench-property-axis"
                    for={`${control}-${index}`}
                    title={component().label}
                  >
                    {component().label}
                  </label>
                  <PropertyInput
                    id={`${control}-${index}`}
                    label={field().label + " " + component().label}
                    draft={component().draft}
                    placeholder={component().placeholder}
                    numeric
                    min={field().min}
                    max={field().max}
                    disabled={disabled()}
                    onCommit={(draft) =>
                      props.onComponentChange?.(
                        field().id,
                        index,
                        Number(draft),
                        draft,
                      )}
                  />
                  <KeyButton
                    state={component().key}
                    label={field().label + " " + component().label}
                    disabled={disabled()}
                    onClick={() => props.onKey?.(field().id, index)}
                  />
                </div>
              )}
            </Index>
          </Match>
          <Match
            when={props.sectioned && (field().kind === "Integer" || field().kind === "Real") &&
              field().min !== undefined && field().max !== undefined && field().draft !== ""}
          >
            <PropertySlider
              id={control}
              label={field().label}
              value={Number(field().draft)}
              integer={field().kind === "Integer"}
              min={field().min}
              max={field().max}
              disabled={disabled()}
              change={change}
            />
          </Match>
          <Match when={field().kind === "Integer" || field().kind === "Real" || time()}>
            <PropertyInput
              id={control}
              label={label()}
              draft={field().draft}
              placeholder={field().placeholder}
              numeric
              min={field().min}
              max={field().max}
              integer={field().kind === "Integer" || (time() && props.timeUnit === "flicks")}
              disabled={disabled()}
              onCommit={(draft) => change(Number(draft), draft)}
            />
          </Match>
          <Match when={textTransfer(field())}>
            {(options) => (
              <PropertyTextTransfer
                id={control}
                field={field()}
                options={options()}
                readOnly={!!props.readOnly}
                onCommit={(draft) => change(undefined, draft)}
              />
            )}
          </Match>
          <Match when={props.presentation === "multiline" && field().kind === "Text"}>
             <PropertyTextArea
               field={field()}
               id={control}
               readOnly={disabled()}
               liveDrafts={props.liveDrafts}
               onCommit={(draft) => change(draft, draft)}
            />
          </Match>
          <Match when={field().kind === "Color" || field().kind === "Text"}>
            <PropertyInput
              id={control}
              label={label()}
              draft={field().draft}
              placeholder={field().placeholder}
              disabled={disabled()}
              color={field().kind === "Color"}
              onCommit={(draft) =>
                change(field().kind === "Color" ? draft.trim().toLowerCase() : draft, draft)}
            />
          </Match>
        </Switch>
        <Show when={!vector() && !image()}>
          <KeyButton
            state={field().key}
            label={field().label}
            disabled={disabled()}
            onClick={() => props.onKey?.(field().id)}
          />
        </Show>
      </div>
    </div>
  );
}

function isHistogram(value: unknown): value is { histogram: unknown; pending?: unknown } {
  return value !== null && typeof value === "object" && "histogram" in value;
}

function summary(field: PropertyField) {
  return field.kind === "Text" && field.enabled === false && (!field.key || field.key === "None") &&
    !textTransfer(field);
}

function PropertyReadout(props: { field: PropertyField }) {
  return (
    <dl class="workbench-property-row workbench-property-readout">
      <dt class="workbench-property-label"><IconLabel text={props.field.label} /></dt>
      <dd aria-label={props.field.label}>{props.field.draft}</dd>
    </dl>
  );
}

function sameIds(a: readonly string[], b: readonly string[]) {
  return a.length === b.length && a.every((id, i) => id === b[i]);
}

export function PropertyPanelView(props: PropertyPanelProps) {
  // Field IDs are shared by different objects. Keep edits across value
  // refreshes, never across a change of the objects being edited.
  const selection = createMemo<readonly string[]>(
    () => props.selection ?? [],
    [],
    { equals: sameIds },
  );
  const byId = createMemo(() => {
    const fields = new Map<string, PropertyField>();
    for (const field of props.fields) fields.set(field.id, field);
    return fields;
  });
  const ids = createMemo<readonly string[]>(() => [...byId().keys()], [], { equals: sameIds });
  // A multiline editor can temporarily lock a real field, even when its value
  // is blank. Only an explicit heading or title command makes it a caption.
  const readout = (field: PropertyField) =>
    props.presentation !== "multiline" && summary(field) && !field.placeholder;
  // A new slider sample shouldn't re-resolve all the actions in the panel.
  const captions = createMemo(() => {
    const rows: { id: string; heading: boolean }[] = [];
    for (const field of props.fields) {
      if (summary(field)) rows.push({ id: field.id, heading: readout(field) && !field.draft });
    }
    return rows;
  }, [], {
    equals: (a, b) => a.length === b.length && a.every(({ id, heading }, i) =>
      id === b[i].id && heading === b[i].heading),
  });
  const sections = createMemo(() => {
    if (!captions().length) return;
    const headings = new Map<string, ActionPresentation[]>();
    for (const { id, heading } of captions()) {
      const actions = props.actionsAt?.(`title.${id}`) ?? [];
      if (heading || actions.length || props.actionsAt?.(`heading.${id}`).length) {
        headings.set(id, actions);
      }
    }
    return headings.size ? headings : undefined;
  });
  // A title with actions but no fields after it closes the preceding form.
  // Keep its commands with the edited values, in their original tab order.
  const groups = createMemo(() => {
    const headings = sections();
    if (props.presentation || !headings || headings.size < 2) return;
    const order = ids();
    const columns = new Map<string, string[]>();
    let group: string[] | undefined;
    let hasFooter = false;
    for (let i = 0; i < order.length; i++) {
      const id = order[i];
      const actions = headings.get(id);
      const footer = !!actions?.length && i > 0 && !headings.has(order[i - 1]) &&
        (i + 1 === order.length || headings.has(order[i + 1]));
      if (footer) hasFooter = true;
      if (!group || (actions && !footer)) {
        group = [];
        columns.set(id, group);
      }
      group.push(id);
    }
    return hasFooter ? columns : undefined;
  });
  const renderField = (id: string) => (
    <Show
      when={sections()?.get(id)}
      fallback={
        <Show
          when={readout(byId().get(id)!)}
          fallback={<FieldRow {...props} field={byId().get(id)!} sectioned={!!sections()} />}
        >
          <PropertyReadout field={byId().get(id)!} />
        </Show>
      }
    >
      {(actions) => (
        <section class="workbench-property-section">
          <div class="workbench-inspector-heading">
            <h3 class="workbench-collection-heading">{byId().get(id)!.label}</h3>
            <Index each={actions()}>
              {(action) => <InspectorAction action={action()} onAction={props.readOnly ? undefined : props.onAction} />}
            </Index>
          </div>
          <Show when={byId().get(id)!.draft}>
            {(value) => <div class="workbench-inspector-caption">{value()}</div>}
          </Show>
        </section>
      )}
    </Show>
  );
  return (
    <div
      class="workbench-property-panel"
      classList={{
        "workbench-property-panel--object": props.objectInspector && !props.presentation && !sections(),
        "workbench-inspector": !!props.presentation || !!sections(),
        "workbench-inspector--embedded": !!props.presentation,
        "workbench-inspector--stacked": props.presentation === "multiline" || (!!props.presentation && !sections()),
      }}
    >
      <Show when={selection()} keyed>
        {(_selected) => (
          <Show
            when={groups()}
            fallback={
              <For
                each={ids()}
                fallback={
                  <div class="workbench-view-empty" role="status">
                    {props.emptyMessage ?? t("No properties.")}
                  </div>
                }
              >
                {renderField}
              </For>
            }
          >
            {(columns) => (
              <For each={[...columns().keys()]}>
                {(id) => (
                  <div class="workbench-property-group">
                    <For each={columns().get(id)}>{renderField}</For>
                  </div>
                )}
              </For>
            )}
          </Show>
        )}
      </Show>
    </div>
  );
}
