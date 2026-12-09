import {
  createEffect,
  createMemo,
  createSignal,
  For,
  Index,
  onCleanup,
  Show,
} from "solid-js";
import type { BlobCache } from "../../protocol/blobCache.ts";
import type { DocumentBlobValueJson } from "../../protocol/layer1Messages.ts";
import type { ProjectedGuiNode } from "../scene/documentSceneProjection.ts";
import {
  clampGuiRange,
  decodeGuiHistogram,
  decodeGuiScatter,
  type GuiChannelEntry,
  type GuiFilePickerRequest,
  parseGuiChannels,
  projectGuiFilePicker,
  projectGuiRange,
  projectGuiScatter,
} from "./documentGuiModel.ts";

type ControlProps = {
  node: ProjectedGuiNode;
  commit: (property: string, value: unknown) => void;
};

export type GuiFilePickerHandler = (
  request: GuiFilePickerRequest,
) => string | undefined | Promise<string | undefined>;

function numericBlobs(cache: () => BlobCache | null, values: () => unknown[]) {
  const empty: ArrayLike<number | bigint> = [];
  const blobs = createMemo(
    () =>
      values().map((value) => {
        const blob = value as DocumentBlobValueJson | undefined;
        return blob?.$type === "blob" && Array.isArray(blob.shape) &&
            blob.shape.length <= 1
          ? blob
          : undefined;
      }),
    [],
    {
      equals: (previous, next) =>
        previous.length === next.length &&
        previous.every((blob, i) =>
          blob?.hash === next[i]?.hash && blob?.dtype === next[i]?.dtype
        ),
    },
  );
  const [arrays, setArrays] = createSignal<ArrayLike<number | bigint>[]>([]);
  createEffect(() => {
    const source = cache();
    const requested = blobs();
    if (!source || !requested.some(Boolean)) {
      setArrays([]);
      return;
    }
    let active = true;
    onCleanup(() => {
      active = false;
    });
    void Promise.all(
      requested.map((blob) =>
        blob ? source.getTypedArray(blob).catch(() => empty) : empty
      ),
    )
      .then((result) => {
        if (active) setArrays(result);
      });
  });
  return (index: number) => arrays()[index] ?? empty;
}

export function GuiRangeSlider(
  props: ControlProps & { blobCache: BlobCache | null },
) {
  const model = createMemo(() => projectGuiRange(props.node.properties));
  const source = numericBlobs(
    () => props.blobCache,
    () => [props.node.properties.histogram],
  );
  const histogram = createMemo(() => decodeGuiHistogram(source(0)));
  const [active, setActive] = createSignal<number>();
  const [draft, setDraft] = createSignal("");
  function submit(axis: 0 | 1 | 2, raw: string) {
    const value = Number(raw);
    if (raw.trim() && Number.isFinite(value) && !props.node.disabled) {
      const { range, lower, upper } = model();
      const next = [...range] as typeof range;
      next[axis] = axis === 0 ? Math.min(value, range[1]) : value;
      props.commit("range", {
        $type: "vec3",
        value: clampGuiRange(next, lower, upper),
      });
    }
    setActive(undefined);
  }
  const value = (axis: 0 | 1 | 2) =>
    active() === axis ? draft() : model().range[axis];
  const edit = (axis: 0 | 1 | 2, label: string) => (
    <input
      type={axis === 2 ? "number" : "range"}
      aria-label={label}
      min={axis === 2 ? 1e-6 : model().lower}
      max={axis === 2 ? undefined : model().upper}
      step={axis === 2 ? "any" : model().step}
      value={value(axis)}
      classList={{ "gui-range-active": active() === axis }}
      onPointerDown={(event) => {
        setDraft(event.currentTarget.value);
        setActive(axis);
      }}
      onPointerCancel={() => setActive(undefined)}
      onInput={(event) => {
        const input = event.currentTarget;
        const range = model().range;
        if (axis === 0 && input.valueAsNumber > range[1]) {
          input.value = String(
            range[1],
          );
        }
        if (axis === 1 && input.valueAsNumber < range[0]) {
          input.value = String(
            range[0],
          );
        }
        setDraft(input.value);
        setActive(axis);
      }}
      onChange={(event) => submit(axis, event.currentTarget.value)}
      onBlur={() => setActive(undefined)}
    />
  );
  const percent = (axis: 0 | 1) => {
    const { lower, upper } = model();
    return normalized(Number(value(axis)), lower, upper) * 100 + "%";
  };
  return (
    <fieldset
      class="gui-data-control"
      disabled={props.node.disabled}
      title={props.node.hint}
    >
      <legend>{props.node.label}</legend>
      <Show when={histogram().length}>
        <div class="gui-histogram" role="img" aria-label="Histogram">
          <For each={histogram()}>
            {(bin) => <span style={{ height: bin * 100 + "%" }} />}
          </For>
        </div>
      </Show>
      <div
        class="gui-range-track"
        style={{ "--gui-range-min": percent(0), "--gui-range-max": percent(1) }}
      >
        <span class="gui-range-rail" aria-hidden="true" />
        {edit(0, "Minimum")}
        {edit(1, "Maximum")}
      </div>
      <div class="gui-range-readouts">
        <span>Min {Number(Number(value(0)).toPrecision(6))}</span>
        <span>Max {Number(Number(value(1)).toPrecision(6))}</span>
      </div>
      <label class="gui-data-field">Gamma{edit(2, "Gamma")}</label>
    </fieldset>
  );
}

const plotWidth = 300;
const plotHeight = 180;
const plotInset = 8;
type Position = { x: number; y: number };

function normalized(value: number, low: number, high: number) {
  if (low === high) return 0.5;
  const range = high - low;
  return Number.isFinite(range)
    ? (value - low) / range
    : (value / 2 - low / 2) / (high / 2 - low / 2);
}

export function GuiScatter(
  props: ControlProps & { blobCache: BlobCache | null },
) {
  const samples = numericBlobs(() => props.blobCache, () => {
    const { x, y, color_values } = props.node.properties;
    return [x, y, color_values];
  });
  const presentation = createMemo(() =>
    projectGuiScatter(props.node.properties)
  );
  const ids = createMemo(() => presentation().ids, undefined, {
    equals: (previous, next) =>
      previous.length === next.length &&
      previous.every((id, i) => id === next[i]),
  });
  const [marquee, setMarquee] = createSignal<
    { start: Position; end: Position; pointer: number }
  >();
  const selected = createMemo(() =>
    new Set(presentation().selectedIds.filter(Boolean))
  );
  const plot = createMemo(() => {
    const points = decodeGuiScatter(samples(0), samples(1), samples(2), ids());
    let left = Infinity, right = -Infinity, bottom = Infinity, top = -Infinity;
    let low = Infinity, high = -Infinity;
    for (const point of points) {
      left = Math.min(left, point.x);
      right = Math.max(right, point.x);
      bottom = Math.min(bottom, point.y);
      top = Math.max(top, point.y);
      if (point.color !== undefined) {
        low = Math.min(low, point.color);
        high = Math.max(high, point.color);
      }
    }
    return {
      low,
      high,
      points: points.map((point) => ({
        ...point,
        px: plotInset +
          normalized(point.x, left, right) * (plotWidth - 2 * plotInset),
        py: plotInset +
          (1 - normalized(point.y, bottom, top)) * (plotHeight - 2 * plotInset),
        tint: point.color === undefined
          ? undefined
          : normalized(point.color, low, high),
      })),
    };
  });

  function select(ids: string[], additive: boolean, toggle = true) {
    if (props.node.disabled) return;
    const next = additive ? new Set(selected()) : new Set<string>();
    for (const id of ids) {
      if (additive && toggle && next.has(id)) next.delete(id);
      else next.add(id);
    }
    const ordered = new Set(
      plot().points.filter(({ id }) => next.has(id)).map(({ id }) => id),
    );
    props.commit("selected_ids", [...ordered].join(","));
  }

  function position(
    event: PointerEvent & { currentTarget: SVGSVGElement },
  ): Position {
    const box = event.currentTarget.getBoundingClientRect();
    return {
      x: (event.clientX - box.left) * plotWidth / Math.max(1, box.width),
      y: (event.clientY - box.top) * plotHeight / Math.max(1, box.height),
    };
  }
  const bounds = () => {
    const value = marquee();
    if (!value) return undefined;
    const x = Math.min(value.start.x, value.end.x);
    const y = Math.min(value.start.y, value.end.y);
    return {
      x,
      y,
      width: Math.abs(value.start.x - value.end.x),
      height: Math.abs(value.start.y - value.end.y),
    };
  };

  return (
    <figure class="gui-data-control" title={props.node.hint}>
      <figcaption>{props.node.label}</figcaption>
      <svg
        class="gui-scatter"
        viewBox={"0 0 " + plotWidth + " " + plotHeight}
        preserveAspectRatio="none"
        role="group"
        aria-label={props.node.label}
        aria-disabled={props.node.disabled}
        style={{ height: presentation().height + "px" }}
        onClick={(event) => {
          if (
            event.target === event.currentTarget && !event.shiftKey &&
            !event.ctrlKey && !event.metaKey
          ) select([], false);
        }}
        onPointerDown={(event) => {
          if (
            props.node.disabled || !event.shiftKey || event.button !== 0
          ) return;
          const start = position(event);
          setMarquee({ start, end: start, pointer: event.pointerId });
          event.currentTarget.setPointerCapture(event.pointerId);
        }}
        onPointerMove={(event) => {
          const current = marquee();
          if (current?.pointer === event.pointerId) {
            setMarquee({
              ...current,
              end: position(event),
            });
          }
        }}
        onPointerCancel={() => setMarquee(undefined)}
        onPointerUp={(event) => {
          const current = marquee();
          if (current?.pointer !== event.pointerId) return;
          setMarquee({ ...current, end: position(event) });
          const area = bounds()!;
          setMarquee(undefined);
          if (area.width > 2 || area.height > 2) {
            const ids = plot().points.filter(({ px, py }) =>
              px >= area.x && px <= area.x + area.width &&
              py >= area.y && py <= area.y + area.height
            ).map(({ id }) => id);
            if (ids.length) select(ids, true, false);
          } else {
            const x = current.start.x, y = current.start.y;
            const point = plot().points.find(({ px, py }) =>
              Math.hypot(px - x, py - y) <= 5
            );
            if (point) select([point.id], true);
          }
        }}
      >
        <For each={plot().points}>
          {(point) => (
            <circle
              cx={point.px}
              cy={point.py}
              r={selected().has(point.id) ? 5 : 3}
              role="button"
              tabIndex={props.node.disabled ? -1 : 0}
              aria-pressed={selected().has(point.id)}
              aria-label={point.id}
              classList={{ "gui-scatter-selected": selected().has(point.id) }}
              style={{
                "--gui-scatter-tint": point.tint === undefined
                  ? undefined
                  : point.tint * 100 + "%",
              }}
              onClick={(event) => {
                if (!event.shiftKey) {
                  select(
                    [point.id],
                    event.ctrlKey || event.metaKey,
                  );
                }
              }}
              onKeyDown={(event) => {
                if (props.node.disabled) return;
                if (event.key === "ArrowLeft" || event.key === "ArrowRight") {
                  const points = [...event.currentTarget.parentElement!.querySelectorAll<SVGCircleElement>("circle[role=button]")];
                  const index = points.indexOf(event.currentTarget);
                  const step = event.key === "ArrowLeft" ? -1 : 1;
                  points[(index + step + points.length) % points.length]?.focus();
                  event.preventDefault();
                } else if (event.key === "Enter" || event.key === " ") {
                  event.preventDefault();
                  select(
                    [point.id],
                    event.shiftKey || event.ctrlKey || event.metaKey,
                  );
                }
              }}
            >
              <title>{point.id + " (" + point.x + ", " + point.y + ")"}</title>
            </circle>
          )}
        </For>
        <Show when={bounds()}>
          {(area) => (
            <rect
              class="gui-scatter-marquee"
              x={area().x}
              y={area().y}
              width={area().width}
              height={area().height}
            />
          )}
        </Show>
      </svg>
      <Show when={presentation().xLabel || presentation().yLabel}>
        <div>
          {[presentation().xLabel, presentation().yLabel].filter(Boolean).join(
            " / ",
          )}
        </div>
      </Show>
      <Show when={Number.isFinite(plot().low)}>
        <div class="gui-scatter-scale">
          <span>{plot().low}</span>
          <div aria-label="Color scale" />
          <span>{plot().high}</span>
        </div>
      </Show>
    </figure>
  );
}

export function GuiChannelList(props: ControlProps) {
  const channels = createMemo(() =>
    parseGuiChannels(props.node.properties.channels_json) ?? []
  );
  function update(id: string, patch: Partial<GuiChannelEntry>) {
    const raw = JSON.stringify(
      channels().map((channel) =>
        channel.id === id ? { ...channel, ...patch } : channel
      ),
    );
    const normalized = parseGuiChannels(raw);
    if (normalized && !props.node.disabled) {
      props.commit("channels_json", JSON.stringify(normalized));
    }
  }
  return (
    <fieldset
      class="gui-data-control"
      disabled={props.node.disabled}
      title={props.node.hint}
    >
      <legend>{props.node.label}</legend>
      <Index each={channels()}>
        {(channel) => (
          <div class="gui-channel">
            <label class="gui-channel-title">
              <input
                type="checkbox"
                checked={channel().visible}
                onChange={(event) =>
                  update(channel().id, {
                    visible: event.currentTarget.checked,
                  })}
              />
              <span
                class="gui-channel-swatch"
                style={{
                  "background-color":
                    /^#[\da-f]{6}(?:[\da-f]{2})?$/i.test(channel().color)
                      ? channel().color
                      : undefined,
                }}
              />
              {channel().name}
            </label>
            <div class="gui-channel-fields">
              <For each={["min", "max", "gamma", "opacity"] as const}>
                {(key) => (
                  <label>
                    {key}
                    <input
                      type="number"
                      step="any"
                      value={channel()[key]}
                      onChange={(event) => {
                        const value = event.currentTarget.valueAsNumber;
                        if (Number.isFinite(value)) {
                          update(channel().id, {
                            [key]: value,
                          });
                        }
                      }}
                    />
                  </label>
                )}
              </For>
            </div>
          </div>
        )}
      </Index>
    </fieldset>
  );
}

export function GuiFilePicker(
  props: ControlProps & { browse?: GuiFilePickerHandler },
) {
  const model = createMemo(() =>
    projectGuiFilePicker(props.node.id, props.node.properties)
  );
  const [draft, setDraft] = createSignal<string>();
  let pathInput!: HTMLInputElement;
  const [pending, setPending] = createSignal(false);
  const [failed, setFailed] = createSignal(false);
  let active = true;
  onCleanup(() => {
    active = false;
  });
  async function browse() {
    const request = {
      ...model().request,
      path: draft() ?? model().request.path,
    };
    if (!props.browse) {
      pathInput.focus();
      pathInput.select();
      return;
    }
    setPending(true);
    setFailed(false);
    try {
      const path = await props.browse(request);
      if (active && path !== undefined && !props.node.disabled) {
        props.commit("path", path);
      }
    } catch {
      if (active) setFailed(true);
    } finally {
      if (active) setPending(false);
    }
  }
  return (
    <fieldset
      class="gui-data-control"
      disabled={props.node.disabled}
      title={props.node.hint}
    >
      <legend>{props.node.label}</legend>
      <div class="gui-file-row">
        <input
          type="text"
          ref={pathInput}
          aria-label={props.node.label}
          placeholder={model().placeholder}
          value={draft() ?? model().request.path}
          onInput={(event) => setDraft(event.currentTarget.value)}
          onChange={(event) => {
            props.commit("path", event.currentTarget.value);
            setDraft(undefined);
          }}
          onBlur={() => setDraft(undefined)}
          onKeyDown={(event) => {
            if (event.key === "Enter") event.currentTarget.blur();
          }}
        />
        <button type="button" disabled={pending()} onClick={browse}>
          Browse
        </button>
      </div>
      <Show when={failed()}>
        <div role="alert">The file picker could not open.</div>
      </Show>
    </fieldset>
  );
}
