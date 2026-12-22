import {
  type Accessor,
  createEffect,
  createMemo,
  createSelector,
  createSignal,
  Index,
  on,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type {
  AnimationMarker,
  AnimationProperty,
  AnimationTarget,
  AnimationTrack,
  TimelineAnimation,
} from "../../session/animationTimeline.ts";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import { t } from "../../workbench/locale.ts";
import {
  fitFrames,
  frameAxis,
  frameGrid,
  type FrameView,
  type RulerTick,
  rulerTicks,
  seekTime,
  zoomFrames,
} from "./animationAxis.ts";
import {
  type AnimationDrag,
  clipPreview,
  dragDelta,
  type DragItem,
  itemIds,
  planDrag,
  previewMarkers,
} from "./animationDrag.ts";
import { trackEdges } from "./animationInk.ts";
import { FLICKS_PER_SECOND } from "./layer1TimelineController.ts";
import { useTimelineBarContext } from "./TimelineBarContext.ts";
import "./AnimationTracks.css";

// TimelineScene's vertical coordinates, before TimelineView applies the row scale.
const rowHeight = 20, trackHeight = 28, clipInset = 2;

interface Row {
  track: AnimationTrack;
  target?: AnimationTarget;
  property?: AnimationProperty;
  disclosure?: string;
  top: number;
  height: number;
  // Clip edges, or the shared center of the keys on a target/property row.
  itemTop: number;
  itemBottom: number;
}

interface Modifiers {
  ctrlKey: boolean;
  metaKey: boolean;
  shiftKey: boolean;
}

interface Press {
  pointer: number;
  x: number;
  y: number;
  lastX: number;
  lastY: number;
  modifiers: Modifiers;
  scrub: boolean;
  item?: DragItem;
  expected?: readonly string[];
}

interface Marquee {
  left: number;
  top: number;
  width: number;
  height: number;
}

export function AnimationTracks(props: { animation: TimelineAnimation }) {
  const ctx = useTimelineBarContext();
  const animation = props.animation;
  const sequence = createMemo(animation.sequenceId);
  const tracks = createMemo(animation.tracks);
  const selection = createMemo(animation.selected);
  const selected = createMemo(() => new Set(selection()));
  const isSelected = createSelector(selected, (id: string, sel) => sel.has(id));
  const start = createMemo(animation.start), duration = createMemo(animation.duration);
  const numerator = createMemo(animation.rateNumerator), denominator = createMemo(animation.rateDenominator);
  const grid = createMemo(() => frameGrid(start(), duration(), numerator(), denominator()));
  const playhead = () => grid().start + Math.round(ctx.clampedDisplayTime() * FLICKS_PER_SECOND);
  const frame = (time: number) => time / grid().flicks;
  const frameText = (time: number) => String(Number(frame(time).toFixed(3)));
  const [size, setSize] = createSignal({ width: 0, left: 0, zoom: 1, density: 1 });
  const [rowScale, setRowScale] = createSignal(1);
  const rowDensity = createMemo(() => size().density);
  // Keep the whole sequence in view on resize until the user pans or zooms.
  const [navigation, setView] = createSignal<FrameView>();
  const view = createMemo(() => navigation() ?? fitFrames(grid(), size().width / size().zoom));
  const axis = createMemo(() => frameAxis(view(), size().left, size().zoom, size().density));
  const ticks = createMemo(() => size().width ? rulerTicks(view(), size().width / size().zoom, grid().fps) : []);
  const [collapsed, setCollapsed] = createSignal(new Set<string>());
  const [drag, setDrag] = createSignal<AnimationDrag>();
  const [delta, setDelta] = createSignal(0);
  const [box, setBox] = createSignal<Marquee>();
  let body!: HTMLDivElement;
  let ruler!: HTMLDivElement;
  let rows!: HTMLDivElement;
  let press: Press | undefined;

  const lines = createMemo(() => {
    const lines: Row[] = [];
    // Snap absolute scene positions, not individual heights: otherwise the error
    // accumulates down the stack and marquee selection drifts away from the ink.
    const dpr = rowDensity(), scale = rowScale() * dpr;
    const pixel = (dp: number) => Math.round(dp * scale) / dpr;
    let y = 0, bottom = 0;
    function add(track: AnimationTrack, disclosure?: string, target?: AnimationTarget, property?: AnimationProperty) {
      const top = bottom, height = target ? rowHeight : trackHeight;
      const itemTop = pixel(y + (target ? height / 2 : clipInset));
      y += height;
      bottom = pixel(y);
      lines.push({
        track, disclosure, target, property, top, height: bottom - top,
        itemTop, itemBottom: target ? itemTop : pixel(y - clipInset),
      });
    }
    for (const track of tracks()) {
      const disclosure = track.targets.length ? JSON.stringify([track.id]) : undefined;
      add(track, disclosure);
      if (!disclosure || collapsed().has(disclosure)) continue;
      for (const target of track.targets) {
        const key = JSON.stringify([track.id, target.id]);
        add(track, key, target);
        if (collapsed().has(key)) continue;
        for (const property of target.properties) add(track, undefined, target, property);
      }
    }
    return lines;
  });
  const trim = createMemo(() => {
    const item = drag()?.item;
    if (!item || (item.kind !== "start" && item.kind !== "end")) return;
    return {
      track: tracks().find((track) => track.clips.some((clip) => clip.id === item.clip.id)),
      targets: animation.trimTargets(item.clip.id),
    };
  });

  function choose(ids: readonly string[], event: Modifiers) {
    const toggle = event.ctrlKey || event.metaKey;
    if (!toggle && !event.shiftKey) return animation.select(ids);
    if (!ids.length) return;
    const added = new Set(ids);
    const remaining = selection().filter((id) => !added.has(id));
    if (toggle && ids.every((id) => selected().has(id))) {
      const primary = animation.primary();
      animation.select(remaining, added.has(primary) ? undefined : primary);
    } else animation.select([...remaining, ...added]);
  }

  function boxedItems(rect: Marquee) {
    const ids = new Set<string>();
    const { zoom, density } = size();
    const { pixel } = axis();
    const top = rect.top + rows.scrollTop, bottom = top + rect.height;
    for (const line of lines()) {
      if (line.top > bottom) break;
      const marker = line.property ?? line.target;
      const radius = marker ? 4.5 * zoom : 0;
      if (bottom >= line.itemTop - radius && top <= line.itemBottom + radius) {
        if (marker) {
          for (const group of marker.markers) {
            const cx = pixel(frame(group.time));
            if (cx + radius < rect.left || cx - radius > rect.left + rect.width) continue;
            for (const key of group.keys) ids.add(key.id);
          }
        } else if (line.track.animation) {
          for (const clip of line.track.clips) {
            const left = pixel(frame(clip.start));
            const right = Math.max(left + 1 / density, pixel(frame(clip.start + clip.duration)));
            if (left <= rect.left + rect.width && right >= rect.left) ids.add(clip.id);
          }
        }
      }
    }
    return [...ids];
  }

  function scrub(event: PointerEvent) {
    const time = seekTime(grid(), axis().frame(event.clientX - size().left), event.altKey);
    ctx.scheduleSliderSeek((time - grid().start) / FLICKS_PER_SECOND);
  }

  function begin(event: PointerEvent, item?: DragItem, rulerPress = false) {
    if (event.button !== 0 || press) return;
    const left = ruler.getBoundingClientRect().left;
    if (event.clientX < left) return;
    if (left !== size().left) setSize({ ...size(), left });
    event.preventDefault();
    event.stopPropagation();
    rows.focus({ preventScroll: true });
    body.setPointerCapture(event.pointerId);
    press = {
      pointer: event.pointerId, item, scrub: rulerPress, modifiers: event,
      x: event.clientX, y: event.clientY, lastX: event.clientX, lastY: event.clientY,
    };
    if (rulerPress) {
      ctx.setIsDragging(true);
      scrub(event);
    }
  }

  function move(event: PointerEvent) {
    const down = press;
    if (!down || event.pointerId !== down.pointer) return;
    down.lastX = event.clientX;
    down.lastY = event.clientY;
    if (down.scrub) return scrub(event);
    const dx = event.clientX - down.x, dy = event.clientY - down.y;
    let plan = drag();
    if (!plan && !box() && Math.hypot(dx, dy) <= 3 * size().zoom) return;
    if (!down.item) {
      return setBox({
        left: Math.min(down.x, event.clientX) - size().left,
        top: Math.min(down.y, event.clientY) - rows.getBoundingClientRect().top,
        width: Math.abs(dx), height: Math.abs(dy),
      });
    }
    if (!plan) {
      const ids = itemIds(down.item);
      const held = ids.every((id) => selected().has(id));
      down.expected = held ? selection() : ids;
      plan = planDrag(down.item, down.expected, animation, grid());
      setDrag(plan);
      if (!held) animation.select(ids);
    }
    setDelta(dragDelta(plan, grid(), dx / axis().scale, view().scale, playhead(), event.altKey));
  }

  function cancel() {
    const down = press;
    if (!down) return;
    press = undefined;
    if (body.hasPointerCapture(down.pointer)) body.releasePointerCapture(down.pointer);
    if (down.scrub) {
      ctx.setIsDragging(false);
      ctx.flushSliderSeek();
    }
    setDrag(undefined);
    setDelta(0);
    setBox(undefined);
  }

  function release(event: PointerEvent) {
    const down = press;
    if (!down || down.pointer !== event.pointerId) return;
    // Releasing Alt without moving must commit exactly what the preview showed.
    if (event.clientX !== down.lastX || event.clientY !== down.lastY) move(event);
    const plan = drag(), amount = delta(), rect = box();
    cancel();
    if (down.scrub) return;
    if (!plan) {
      const ids = down.item ? itemIds(down.item) : rect ? boxedItems(rect) : [];
      return choose(ids, down.modifiers);
    }
    if (!amount) return;
    const { item, moving } = plan;
    if (item.kind === "keys") animation.moveKeys([...moving], amount);
    else if (item.kind === "clips") animation.moveClips([...moving], amount);
    else {
      const range = clipPreview(item.clip, item.kind, amount);
      animation.setClipRange(item.clip.id, range.start, range.duration, range.offset);
    }
  }

  function pan(dx: number) {
    const { first, scale } = view();
    setView({ first: first + dx / axis().scale, scale });
  }

  function wheel(event: WheelEvent) {
    const left = ruler.getBoundingClientRect().left;
    const header = event.clientX < left;
    if (header && event.ctrlKey) return;
    event.preventDefault();
    event.stopPropagation();
    if (press) return;
    const zoom = size().zoom;
    const step = event.deltaMode === 1 ? 40 : event.deltaMode === 2 ? rows.clientHeight / zoom : 0.4;
    const dy = event.deltaY * step;
    if (event.ctrlKey) {
      setView(zoomFrames(view(), (event.clientX - left) / zoom, 1.25 ** (-dy / 40)));
    } else {
      const dx = event.deltaX * step + (event.shiftKey ? dy : 0);
      if (dx && !header) pan(dx * zoom);
      if (!event.shiftKey || header) rows.scrollTop += dy * zoom;
    }
  }

  function keydown(event: KeyboardEvent) {
    if (event.defaultPrevented || event.isComposing) return;
    const key = event.key;
    const target = event.target as HTMLElement;
    if (key === "Escape" && press) cancel();
    else if (event.altKey || event.metaKey) return;
    else if (event.ctrlKey) {
      if (!/^(Arrow(Left|Right|Up|Down)|Home|End)$/.test(key)) return;
      const items = rows.querySelectorAll<HTMLButtonElement>("[data-animation-item]");
      const index = Array.prototype.indexOf.call(items, target);
      const direction = key === "ArrowLeft" || key === "ArrowUp" ? -1 : 1;
      let next = key === "End" ? items.length - 1 : index < 0 || key === "Home" ? 0 : index + direction;
      if (index >= 0 && (key === "ArrowDown" || key === "ArrowUp")) {
        while (items[next]?.parentElement === target.parentElement) next += direction;
      }
      items[next]?.focus();
    } else if (key === "Escape") {
      if (!press && selection().length === 0) return;
      if (press) cancel();
      else animation.select([]);
    } else if (key === "Delete" || key === "Backspace") {
      if (!press && !event.repeat && selection().length) animation.remove(selection());
    } else if (key === "Home") animation.first();
    else if (key === "End") animation.last();
    else if (key === "ArrowUp") ctx.props.jumpToNextMarker?.();
    else if (key === "ArrowDown") ctx.props.jumpToPreviousMarker?.();
    else if (target.tagName === "INPUT" && (key === "ArrowLeft" || key === "ArrowRight")) {
      ctx.stepByFrames(key === "ArrowLeft" ? -1 : 1, event.shiftKey ? 10 : 1);
    } else return; // Space and frame stepping on the rows belong to TimelineKeyboard.
    event.preventDefault();
    event.stopPropagation();
  }

  function reveal(target: HTMLElement) {
    if (!target.hasAttribute("data-animation-item")) return;
    const bounds = target.getBoundingClientRect();
    const { width, left } = size();
    const dx = bounds.left < left ? bounds.left - left
      : bounds.width <= width ? Math.max(0, bounds.right - left - width) : 0;
    if (dx) pan(dx);
  }

  onMount(() => {
    onCleanup(onEditorWindow(body, (win) => {
      const style = win.getComputedStyle(body);
      let density = 0;
      const updateInk = () => {
        density = win.devicePixelRatio;
        const zoom = Number(style.getPropertyValue("--workbench-zoom")) || 1;
        // Restore the logical line height before the workbench rounds list rows
        // and reserves at least one CSS pixel per border at reduced zoom.
        const row = Number.parseFloat(style.getPropertyValue("--size-row"));
        const natural = Number.parseFloat(style.getPropertyValue("--workbench-row-height")) || row;
        const inset = (row - Number.parseFloat(style.getPropertyValue("--line-row"))) / Math.max(1, zoom);
        // The native view stores its scale as a float before snapping half-pixel edges.
        setRowScale(Math.fround(Math.max(1, (natural / zoom - inset) / rowHeight)) * zoom);
        trackEdges(body, style, density);
        setSize((prev) => prev.density === density ? prev : { ...prev, density });
      };
      const appearance = new win.MutationObserver(updateInk);
      appearance.observe(win.document.documentElement, { attributes: true, attributeFilter: ["style"] });
      const resize = new win.ResizeObserver(() => {
        const zoom = Number(style.getPropertyValue("--workbench-zoom")) || 1;
        if (body.clientWidth > 0 && body.clientWidth < 400 * zoom) {
          body.style.setProperty("--animation-heading", "min(40%, calc(var(--size-menu-min) + var(--size-icon-m)))");
        } else {
          body.style.removeProperty("--animation-heading");
        }
        const { width, left } = ruler.getBoundingClientRect();
        if (density !== win.devicePixelRatio) updateInk();
        setSize({ width, left, zoom, density });
      });
      const physical = win.ResizeObserverEntry && "devicePixelContentBoxSize" in win.ResizeObserverEntry.prototype;
      resize.observe(ruler, { box: physical ? "device-pixel-content-box" : "content-box" });
      win.addEventListener("blur", cancel);
      return () => {
        cancel();
        appearance.disconnect();
        resize.disconnect();
        win.removeEventListener("blur", cancel);
      };
    }));
  });
  createEffect(on([sequence, grid], () => {
    cancel();
    rows.scrollTop = 0;
    setView(undefined);
  }));
  createEffect(on(tracks, cancel, { defer: true }));
  createEffect(on(selection, (ids) => {
    const expected = press?.expected;
    if (press?.item && (!expected || ids.length !== expected.length || ids.some((id, i) => id !== expected[i]))) cancel();
  }, { defer: true }));

  function tickLabel(tick: RulerTick) {
    const { pixel } = axis();
    const left = pixel(tick.labelStart);
    return { left: `${left - pixel(tick.frame)}px`, width: `${pixel(tick.labelEnd) - left}px` };
  }

  function markers(groups: Accessor<readonly AnimationMarker[]>, row: Accessor<Row>, moving: boolean) {
    return (
      <Index each={groups()}>
        {(group) => {
          const time = () => group().time + (moving && !trim() ? delta() : 0);
          const label = () => row().property
            ? t("Key at frame {frame}", { frame: frameText(time()) })
            : t("Keys at frame {frame}", { frame: frameText(time()) });
          const item = (): DragItem => ({ kind: "keys", marker: group() });
          const shown = () => {
            const pressed = moving && drag()?.item;
            if (!pressed || pressed.kind === "keys" || pressed.kind === "clips") return true;
            const range = clipPreview(pressed.clip, pressed.kind, delta());
            return time() >= range.start && time() < range.start + range.duration;
          };
          return (
            <button
              type="button"
              class="rvis-animation-marker"
              data-animation-item="key"
              hidden={!shown()}
              aria-label={label()}
              aria-pressed={moving || group().keys.every((key) => isSelected(key.id))}
              title={`${label()}: ${group().keys.map((key) => key.caption).join(", ")}`}
              style={{ left: `${axis().pixel(frame(time()))}px` }}
              onPointerDown={(event) => begin(event, item())}
              onClick={(event) => !event.detail && choose(itemIds(item()), event)}
            />
          );
        }}
      </Index>
    );
  }

  return (
    <div
      ref={body}
      class="rvis-animation-tracks"
      data-drag={drag()?.item.kind}
      style={{
        "--animation-pixel": `${1 / size().density}px`,
        "--animation-track": `${trackHeight * rowScale()}px`,
        "--animation-lines-from": `${axis().pixel(frame(start() - duration()))}px`,
        "--animation-lines-to": `${axis().pixel(frame(grid().end + duration()))}px`,
      }}
      on:wheel={wheel}
      on:keydown={keydown}
      onPointerMove={move}
      onPointerUp={release}
      onPointerCancel={(event) => event.pointerId === press?.pointer && cancel()}
      onLostPointerCapture={(event) => event.target === body && event.pointerId === press?.pointer && cancel()}
    >
      <div class="rvis-animation-corner" />
      <div class="rvis-animation-ruler" ref={ruler}>
        <Index each={ticks()}>
          {(tick) => (
            <div
              class="rvis-animation-tick"
              data-major={tick().label !== undefined || undefined}
              aria-hidden="true"
              style={{ left: `${axis().pixel(tick().frame)}px` }}
            >
              <Show when={tick().label !== undefined}>
                <span style={tickLabel(tick())}>{tick().label}</span>
              </Show>
            </div>
          )}
        </Index>
        <input
          type="range"
          data-workbench-focus-target
          aria-label={t("Timeline playhead")}
          aria-valuetext={t("Frame {frame}", { frame: frameText(playhead()) })}
          min={0}
          max={ctx.props.duration()}
          step="any"
          value={ctx.clampedDisplayTime()}
          onPointerDown={(event) => begin(event, undefined, true)}
          onInput={(event) => {
            const time = grid().start + event.currentTarget.valueAsNumber * FLICKS_PER_SECOND;
            ctx.scheduleSliderSeek((seekTime(grid(), frame(time), false) - grid().start) / FLICKS_PER_SECOND);
          }}
          onChange={ctx.flushSliderSeek}
        />
      </div>
      <div
        ref={rows}
        class="rvis-animation-rows"
        data-workbench-focus-target
        role="group"
        aria-label={t("Timeline tracks")}
        tabIndex={0}
        onPointerDown={(event) => begin(event)}
        onFocusIn={(event) => reveal(event.target as HTMLElement)}
        onFocusOut={(event) => event.target === rows && cancel()}
      >
        <Index each={lines()}>
          {(row) => {
            const track = () => row().track;
            const label = () => (row().property ?? row().target ?? track()).label;
            const expanded = () => !collapsed().has(row().disclosure!);
            const disclosure = () => expanded()
              ? t("Collapse {name}", { name: label() })
              : t("Expand {name}", { name: label() });
            const split = createMemo(() => {
              const { target, property, track } = row();
              const preview = trim();
              const extra = preview?.track === track ? preview.targets.find((value) => value.id === target?.id) : undefined;
              const group = property ? extra?.properties.find((p) => p.property === property.property) : extra;
              return previewMarkers((property ?? target)?.markers ?? [], drag(), group?.markers);
            });
            return (
              <div
                class="rvis-animation-row"
                data-level={row().property ? "property" : row().target ? "object" : "track"}
                data-muted={track().muted || undefined}
                style={{
                  height: `${row().height}px`,
                  "--animation-item-top": `${row().itemTop - row().top}px`,
                  "--animation-clip-height": row().target ? undefined : `${row().itemBottom - row().itemTop}px`,
                }}
              >
                <div class="rvis-animation-heading">
                  <Show when={row().disclosure} fallback={<span class="rvis-animation-icon" />}>
                    {(key) => (
                      <button
                        type="button"
                        class="rvis-animation-icon"
                        aria-label={disclosure()}
                        title={disclosure()}
                        aria-expanded={expanded()}
                        onClick={() => {
                          const next = new Set(collapsed());
                          if (!next.delete(key())) next.add(key());
                          setCollapsed(next);
                        }}
                      >
                        <WorkbenchIcon name={expanded() ? "expand_more" : "chevron_right"} />
                      </button>
                    )}
                  </Show>
                  <button
                    type="button"
                    class="rvis-animation-row-label"
                    title={label()}
                    aria-pressed={!row().target ? isSelected(track().id) : undefined}
                    onClick={(event) => row().target
                      ? animation.selectObject(row().target!.id) : choose([track().id], event)}
                  >{label()}</button>
                  <Show when={!row().target}>
                    <button
                      type="button"
                      class="rvis-animation-icon"
                      aria-label={t("Mute Track")}
                      title={track().muted ? t("Unmute {track}", { track: label() }) : t("Mute {track}", { track: label() })}
                      aria-pressed={track().muted}
                      onClick={() => animation.mute(track().id, !track().muted)}
                    >
                      <WorkbenchIcon name={track().muted ? "visibility_off" : "visibility"} />
                    </button>
                  </Show>
                </div>
                <div class="rvis-animation-lane">
                  <Index each={!row().target && track().animation ? track().clips : []}>
                    {(clip) => {
                      const range = createMemo(() => {
                        const plan = drag();
                        if (!plan || plan.item.kind === "keys" || !plan.moving.has(clip().id)) return clip();
                        return clipPreview(clip(), plan.item.kind, delta());
                      });
                      const end = () => range().start + range().duration;
                      const placement = createMemo(() => {
                        const { pixel } = axis();
                        const left = pixel(frame(range().start)), right = pixel(frame(end()));
                        return { left: `${left}px`, width: `${right - left}px` };
                      });
                      return (
                        <button
                          type="button"
                          class="rvis-animation-clip"
                          data-animation-item="clip"
                          aria-roledescription={t("clip")}
                          aria-label={clip().label}
                          title={t("{clip}: frames {start} to {end}", { clip: clip().label, start: frameText(range().start), end: frameText(end()) })}
                          aria-pressed={isSelected(clip().id) || !!drag()?.moving.has(clip().id)}
                          style={placement()}
                          onClick={(event) => !event.detail && choose([clip().id], event)}
                          onPointerDown={(event) => {
                            const edge = (event.target as HTMLElement).dataset.trim;
                            const kind = edge === "start" || edge === "end" ? edge : "clips";
                            begin(event, { kind, clip: clip() });
                          }}
                        >
                          <span class="rvis-animation-clip-label">{clip().label}</span>
                          <span data-trim="start" title={t("Trim start of {clip}", { clip: clip().label })} />
                          <span data-trim="end" title={t("Trim end of {clip}", { clip: clip().label })} />
                        </button>
                      );
                    }}
                  </Index>
                  {markers(() => split().fixed, row, false)}
                  {markers(() => split().moving, row, true)}
                </div>
              </div>
            );
          }}
        </Index>
      </div>
      <div class="rvis-animation-overlay" aria-hidden="true">
        <div class="rvis-animation-playhead" style={{ left: `${axis().pixel(frame(playhead()))}px` }} />
        <Show when={box()}>
          {(rect) => (
            <div class="rvis-animation-box" style={{
              left: `${rect().left}px`, top: `calc(var(--animation-ruler) + ${rect().top}px)`,
              width: `${rect().width}px`, height: `${rect().height}px`,
            }} />
          )}
        </Show>
      </div>
    </div>
  );
}
