import {
  createEffect,
  createMemo,
  createSelector,
  createSignal,
  For,
  onCleanup,
  on,
  onMount,
  Show,
} from "solid-js";
import type { BlobCache } from "../../protocol/blobCache.ts";
import type { DocumentBlobValueJson } from "../../protocol/layer1Messages.ts";
import type { ProjectedGuiNode } from "../scene/documentGuiProjection.ts";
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
import { PropertyInput } from "./PropertyPanelView.tsx";
import { message, t } from "../../workbench/locale.ts";

const channelFields = [
  ["min", message("min")],
  ["max", message("max")],
  ["gamma", message("gamma")],
  ["opacity", message("opacity")],
] as const;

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
  const [draggingAxis, setDraggingAxis] = createSignal<number>();
  const [draft, setDraft] = createSignal("");
  const committedForDraft: [boolean, boolean] = [false, false];
  function submit(axis: 0 | 1 | 2, raw: string) {
    setDraggingAxis(undefined);
    if (axis !== 2) {
      if (committedForDraft[axis]) return;
      committedForDraft[axis] = true;
    }
    const value = Number(raw);
    if (raw.trim() && Number.isFinite(value) && !props.node.disabled) {
      const { range, lower, upper } = model();
      const next = [...range] as typeof range;
      next[axis] = axis === 0 ? Math.min(value, range[1]) : value;
      const clamped = clampGuiRange(next, lower, upper);
      if (clamped[0] !== range[0] || clamped[1] !== range[1] || clamped[2] !== range[2]) {
        props.commit("range", {
          $type: "vec3",
          value: clamped,
        });
      }
    }
    setActive(axis);
  }
  const value = (axis: 0 | 1) =>
    draggingAxis() === axis ? draft() : model().range[axis];
  const minOnTop = () => {
    const { lower, upper, range } = model();
    if (active() === 1) return false;
    if (range[0] === range[1] && Number(value(0)) <= lower) return false;
    return Number(value(0)) > (lower + upper) / 2;
  };
  const rangeLocked = () => model().lower >= model().upper;
  const edit = (axis: 0 | 1, label: string) => (
    <input
      type="range"
      aria-label={t(label)}
      min={model().lower}
      max={model().upper}
      step={model().step}
      value={value(axis)}
      disabled={props.node.disabled || rangeLocked()}
      classList={{
        "gui-range-active": active() === axis,
        "gui-range-top": axis === 0 && minOnTop(),
      }}
      onPointerDown={(event) => {
        if (event.button !== 0) return;
        committedForDraft[axis] = false;
        setDraft(event.currentTarget.value);
        setDraggingAxis(axis);
        setActive(axis);
      }}
      onPointerUp={(event) => {
        if (event.button !== 0) return;
        submit(axis, event.currentTarget.value);
      }}
      onPointerCancel={() => {
        committedForDraft[axis] = false;
        setDraggingAxis(undefined);
        setActive(undefined);
      }}
      onInput={(event) => {
        committedForDraft[axis] = false;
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
        setDraggingAxis(axis);
        setActive(axis);
      }}
      onChange={(event) => submit(axis, event.currentTarget.value)}
      onBlur={() => {
        committedForDraft[axis] = false;
        setDraggingAxis(undefined);
        setActive(undefined);
      }}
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
        <div class="gui-histogram" role="img" aria-label={t("Histogram")}>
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
        {edit(0, message("Minimum"))}
        {edit(1, message("Maximum"))}
      </div>
      <div class="gui-range-readouts">
        <span>{t("Min {value}", { value: Number(Number(value(0)).toPrecision(6)) })}</span>
        <span>{t("Max {value}", { value: Number(Number(value(1)).toPrecision(6)) })}</span>
      </div>
      <label class="gui-data-field">
        {t("Gamma")}
        <PropertyInput
          label={t("Gamma")}
          numeric
          min={1e-6}
          disabled={props.node.disabled}
          draft={String(model().range[2])}
          onCommit={(text) => submit(2, text)}
        />
      </label>
    </fieldset>
  );
}

const defaultPlotWidth = 300;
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
  const presentation = createMemo(
    () => projectGuiScatter(props.node.properties),
    undefined,
    {
      equals: (prev, next) =>
        prev.height === next.height &&
        prev.xLabel === next.xLabel &&
        prev.yLabel === next.yLabel &&
        prev.ids.length === next.ids.length &&
        prev.ids.every((id, i) => id === next.ids[i]) &&
        prev.selectedIds.length === next.selectedIds.length &&
        prev.selectedIds.every((id, i) => id === next.selectedIds[i]),
    },
  );
  const ids = createMemo(() => presentation().ids, undefined, {
    equals: (previous, next) =>
      previous.length === next.length &&
      previous.every((id, i) => id === next[i]),
  });
  const [marquee, setMarquee] = createSignal<
    { start: Position; end: Position; pointer: number }
  >();
  const [plotWidth, setPlotWidth] = createSignal(defaultPlotWidth);
  let svg!: SVGSVGElement;
  onMount(() => {
    const syncWidth = () => {
      if (svg?.clientWidth > 0) {
        setPlotWidth(Math.max(120, Math.round(svg.clientWidth)));
      }
    };
    syncWidth();
    if (typeof ResizeObserver === "undefined") return;
    const observer = new ResizeObserver(syncWidth);
    observer.observe(svg);
    onCleanup(() => observer.disconnect());
  });
  createEffect(on(() => marquee()?.pointer, (pointer) => {
    const view = svg?.ownerDocument.defaultView;
    if (pointer === undefined || !view) return;
    const cancelMarquee = () => {
      if (svg.hasPointerCapture?.(pointer)) svg.releasePointerCapture(pointer);
      setMarquee(undefined);
    };
    const onKeyDown = (event: KeyboardEvent) => {
      if (event.key !== "Escape") return;
      event.preventDefault();
      event.stopPropagation();
      cancelMarquee();
    };
    view.addEventListener("keydown", onKeyDown, true);
    view.addEventListener("blur", cancelMarquee);
    onCleanup(() => {
      view.removeEventListener("keydown", onKeyDown, true);
      view.removeEventListener("blur", cancelMarquee);
    });
  }));
  const selected = createMemo(
    () => new Set(presentation().selectedIds.filter(Boolean)),
    undefined,
    {
      equals: (prev, next) => {
        if (prev.size !== next.size) return false;
        for (const id of prev) {
          if (!next.has(id)) return false;
        }
        return true;
      },
    },
  );
  const isSelected = createSelector(
    selected,
    (id: string, set: Set<string>) => set.has(id),
  );
  const [cursor, setCursor] = createSignal(0);
  const plotData = createMemo(() => {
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
        nx: normalized(point.x, left, right),
        ny: normalized(point.y, bottom, top),
        tint: point.color === undefined
          ? undefined
          : normalized(point.color, low, high),
      })),
    };
  });
  const pointX = (nx: number) => plotInset + nx * (plotWidth() - 2 * plotInset);
  const pointY = (ny: number) => plotInset + (1 - ny) * (plotHeight - 2 * plotInset);

  const isTabStop = createSelector(() => Math.min(cursor(), plotData().points.length - 1));

  function select(ids: string[], additive: boolean, toggle = true) {
    if (props.node.disabled) return;
    const next = additive ? new Set(selected()) : new Set<string>();
    for (const id of ids) {
      if (additive && toggle && next.has(id)) next.delete(id);
      else next.add(id);
    }
    const ordered = new Set(
      plotData().points.filter(({ id }) => next.has(id)).map(({ id }) => id),
    );
    props.commit("selected_ids", [...ordered].join(","));
  }

  function position(
    event: PointerEvent & { currentTarget: SVGSVGElement },
  ): Position {
    const box = event.currentTarget.getBoundingClientRect();
    return {
      x: (event.clientX - box.left) * plotWidth() / Math.max(1, box.width),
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

  let suppressClick = false;
  return (
    <figure class="gui-data-control" title={props.node.hint}>
      <figcaption>{props.node.label}</figcaption>
      <svg
        ref={svg}
        class="gui-scatter"
        viewBox={"0 0 " + plotWidth() + " " + plotHeight}
        role="group"
        aria-label={props.node.label}
        aria-disabled={props.node.disabled}
        style={{ height: presentation().height + "px" }}
        onClick={(event) => {
          if (suppressClick) {
            suppressClick = false;
            return;
          }
          if (
            event.target === event.currentTarget && !event.shiftKey &&
            !event.ctrlKey && !event.metaKey
          ) select([], false);
        }}
        onPointerDown={(event) => {
          suppressClick = false;
          if (
            props.node.disabled || !event.shiftKey || event.button !== 0 ||
            marquee()
          ) return;
          event.preventDefault();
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
        onLostPointerCapture={() => setMarquee(undefined)}
        onBlur={() => setMarquee(undefined)}
        onKeyDown={(event) => {
          if (event.key === "Escape" && marquee()) {
            event.preventDefault();
            event.stopPropagation();
            setMarquee(undefined);
          }
        }}
        onPointerUp={(event) => {
          const current = marquee();
          if (current?.pointer !== event.pointerId) return;
          setMarquee({ ...current, end: position(event) });
          const area = bounds()!;
          setMarquee(undefined);
          suppressClick = true;
          if (area.width > 2 || area.height > 2) {
            const ids = plotData().points.filter(({ nx, ny }) => {
              const px = pointX(nx);
              const py = pointY(ny);
              return px >= area.x && px <= area.x + area.width &&
                py >= area.y && py <= area.y + area.height;
            }).map(({ id }) => id);
            if (ids.length) select(ids, true, false);
          } else {
            const x = current.start.x, y = current.start.y;
            let best: ReturnType<typeof plotData>["points"][number] | undefined = undefined;
            let bestDist = 5;
            for (const candidate of plotData().points) {
              const dist = Math.hypot(pointX(candidate.nx) - x, pointY(candidate.ny) - y);
              if (dist <= bestDist) {
                bestDist = dist;
                best = candidate;
              }
            }
            if (best) select([best.id], true);
          }
        }}
      >
        <For each={plotData().points}>
          {(point, index) => (
            <circle
              cx={pointX(point.nx)}
              cy={pointY(point.ny)}
              r={isSelected(point.id) ? 5 : 3}
              role="button"
              tabIndex={!props.node.disabled && isTabStop(index()) ? 0 : -1}
              onFocus={() => setCursor(index())}
              aria-pressed={isSelected(point.id)}
              aria-label={point.id}
              classList={{ "gui-scatter-selected": isSelected(point.id) }}
              style={{
                "--gui-scatter-tint": point.tint === undefined
                  ? undefined
                  : point.tint * 100 + "%",
              }}
              onClick={(event) => {
                if (suppressClick) {
                  suppressClick = false;
                  return;
                }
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
                  const count = plotData().points.length;
                  const step = event.key === "ArrowLeft" ? -1 : 1;
                  const next = (index() + step + count) % count;
                  (event.currentTarget.parentElement!.children[next] as SVGCircleElement).focus();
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
      <Show when={Number.isFinite(plotData().low)}>
        <div class="gui-scatter-scale">
          <span>{plotData().low}</span>
          <div aria-label={t("Color scale")} />
          <span>{plotData().high}</span>
        </div>
      </Show>
    </figure>
  );
}

export function GuiChannelList(props: ControlProps) {
  const source = createMemo(() => props.node.properties.channels_json);
  const channels = createMemo(() => parseGuiChannels(source()) ?? []);
  function update(id: string, patch: Partial<GuiChannelEntry>) {
    const raw = JSON.stringify(
      channels().map((channel) => {
        if (channel.id !== id) return channel;
        const next = { ...channel, ...patch };
        if ("max" in patch && patch.max !== undefined && next.max < next.min) {
          next.min = next.max;
        }
        return next;
      }),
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
      <For each={channels().map((channel) => channel.id)}>
        {(id, index) => {
          const channel = () => channels()[index()];
          return (
            <div class="gui-channel">
              <label class="gui-channel-title">
                <input
                  class="workbench-property-checkbox"
                  type="checkbox"
                  checked={channel().visible}
                  onChange={(event) => update(id, { visible: event.currentTarget.checked })}
                />
                <span
                  class="workbench-property-swatch"
                  aria-hidden="true"
                  style={{
                    "background-color": /^#[\da-f]{6}(?:[\da-f]{2})?$/i.test(channel().color)
                      ? channel().color
                      : undefined,
                  }}
                />
                {channel().name}
              </label>
              <div class="gui-channel-fields">
                <For each={channelFields}>
                  {([key, label]) => (
                    <label>
                      <span class="workbench-property-axis">{t(label)}</span>
                      <PropertyInput
                        label={`${channel().name} ${t(label)}`}
                        numeric
                        draft={String(channel()[key])}
                        disabled={props.node.disabled}
                        onCommit={(draft) => update(id, { [key]: Number(draft) })}
                      />
                    </label>
                  )}
                </For>
              </div>
            </div>
          );
        }}
      </For>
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
          class="workbench-property-input"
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
        <button class="workbench-view-action" type="button" disabled={pending()} onClick={browse}>
          {t("Browse")}
        </button>
      </div>
      <Show when={model().request.filters}>
        <div class="rvis-setting-hint">{model().request.filters}</div>
      </Show>
      <Show when={failed()}>
        <div role="alert">{t("The file picker could not open.")}</div>
      </Show>
    </fieldset>
  );
}
