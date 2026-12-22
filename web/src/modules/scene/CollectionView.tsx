import {
  createEffect,
  createMemo,
  createSelector,
  createSignal,
  createUniqueId,
  For,
  Index,
  type JSX,
  Match,
  onCleanup,
  Show,
  Switch,
} from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { activate_row } from "../../theme/generated/workbenchPolicy.ts";
import type {
  ActionPresentation,
  CollectionSnapshot,
  CollectionThumbnail,
  PropertyField,
  PropertyPanelPresentation,
} from "../../workbench/types.ts";
import { actionMenuItem, ContextMenu } from "../../workbench/views/ContextMenu.tsx";
import { t } from "../../workbench/locale.ts";
import { CollectionInspector, InspectorAction, InspectorChoice } from "./CollectionInspector.tsx";
import { onElementWindow } from "../../utils/elementWindow.ts";
import { stripIcons } from "../../icons/iconNames.ts";

export type CollectionInteraction =
  | { type: "select"; id: string; additive?: boolean; shift?: boolean; range?: string[] }
  | { type: "activate"; id: string; additive?: boolean; shift?: boolean }
  | { type: "expand"; id: string; expanded: boolean }
  | { type: "action"; id: string; item?: string };

function fold(text: string) {
  return text.normalize("NFC").toLowerCase().replaceAll("ß", "ss")
    .replaceAll("ς", "σ").replace(/\p{White_Space}/gu, " ");
}

const thumbnailObservers = new WeakMap<
  Window,
  {
    observer: ResizeObserver;
    options: ResizeObserverOptions;
    listeners: Map<Element, (w: number, h: number) => void>;
    density?: MediaQueryList;
    cleanupDensity: () => void;
  }
>();

function observeThumbnailResize(
  view: Window & typeof globalThis,
  canvas: HTMLCanvasElement,
  onResize: (w: number, h: number) => void,
): () => void {
  if (typeof view.ResizeObserver !== "function") return () => {};
  let entry = thumbnailObservers.get(view);
  if (!entry) {
    const physical = typeof view.ResizeObserverEntry !== "undefined" &&
      "devicePixelContentBoxSize" in view.ResizeObserverEntry.prototype;
    const options: ResizeObserverOptions = { box: physical ? "device-pixel-content-box" : "content-box" };
    const listeners = new Map<Element, (w: number, h: number) => void>();
    const refresh = () => {
      if (!entry) return;
      entry.density = undefined;
      for (const el of listeners.keys()) {
        entry.observer.unobserve(el);
        entry.observer.observe(el, options);
      }
    };
    const observer = new view.ResizeObserver((entries) => {
      for (const item of entries) {
        const cb = listeners.get(item.target);
        if (!cb) continue;
        const box = item.devicePixelContentBoxSize?.[0];
        if (!box && entry && !entry.density && typeof view.matchMedia === "function") {
          const media = view.matchMedia(`(resolution: ${view.devicePixelRatio}dppx)`);
          entry.density = media;
          media.addEventListener("change", refresh, { once: true });
        }
        cb(
          box?.inlineSize ?? Math.round(item.contentRect.width * view.devicePixelRatio),
          box?.blockSize ?? Math.round(item.contentRect.height * view.devicePixelRatio),
        );
      }
    });
    entry = {
      observer,
      options,
      listeners,
      cleanupDensity: () => entry?.density?.removeEventListener("change", refresh),
    };
    thumbnailObservers.set(view, entry);
  }
  entry.listeners.set(canvas, onResize);
  entry.observer.observe(canvas, entry.options);
  return () => {
    const current = thumbnailObservers.get(view);
    if (!current) return;
    current.listeners.delete(canvas);
    current.observer.unobserve(canvas);
    if (!current.listeners.size) {
      current.observer.disconnect();
      current.cleanupDensity();
      thumbnailObservers.delete(view);
    }
  };
}

function drawThumbnail(canvas: HTMLCanvasElement, thumbnail: CollectionThumbnail) {
  const { width, height, rgba } = thumbnail;
  canvas.width = width;
  canvas.height = height;
  const context = canvas.getContext("2d");
  if (!context) return;
  let lastW = 0;
  let lastH = 0;
  // CSS image resampling rounds each axis independently. Instead, match the
  // slide sampler's texel centres, 8-bit weights and single final rounding.
  const paint = (w: number, h: number) => {
    if (!w || !h || (w === lastW && h === lastH)) return;
    lastW = w;
    lastH = h;
    const fit = Math.min(w / width, h / height);
    const dw = Math.max(1, Math.round(width * fit)), dh = Math.max(1, Math.round(height * fit));
    const sx = Math.fround(width / dw), sy = Math.fround(height / dh);
    const image = context.createImageData(dw, dh);
    const dst = image.data;
    for (let y = 0, out = 0; y < dh; y++) {
      const v = Math.round(Math.fround((y + 0.5) * sy) * 256) - 128;
      const y0 = Math.max(0, v >> 8) * width, y1 = Math.min(height - 1, (v >> 8) + 1) * width;
      const fy = v & 255;
      for (let x = 0; x < dw; x++) {
        const u = Math.round(Math.fround((x + 0.5) * sx) * 256) - 128;
        const x0 = Math.max(0, u >> 8), x1 = Math.min(width - 1, (u >> 8) + 1);
        const fx = u & 255;
        for (let c = 0; c < 4; c++) {
          const a = rgba[(y0 + x0) * 4 + c] * (256 - fx) + rgba[(y0 + x1) * 4 + c] * fx;
          const b = rgba[(y1 + x0) * 4 + c] * (256 - fx) + rgba[(y1 + x1) * 4 + c] * fx;
          dst[out++] = (a * (256 - fy) + b * fy + 32768) >> 16;
        }
      }
    }
    canvas.width = w;
    canvas.height = h;
    context.putImageData(image, Math.floor((w - dw) / 2), Math.floor((h - dh) / 2));
  };
  onCleanup(onElementWindow(canvas, (view) => observeThumbnailResize(view, canvas, paint)));
}

interface CollectionProps {
  collection: CollectionSnapshot;
  visibleTitle?: string;
  secondaryEmptyAction?: boolean;
  standalone?: boolean;
  selectedRow?: string | null;
  selectedRows?: ReadonlySet<string>;
  onInteract?: (interaction: CollectionInteraction) => void;
  onPreview?: (id: string) => boolean;
  fields?: readonly PropertyField[];
  readOnly?: boolean;
  onFieldChange?: (id: string, value: unknown, draft: string) => void;
  renderProperties?: (presentation: PropertyPanelPresentation) => JSX.Element;
  actionsAt?: (slot: string) => ActionPresentation[];
  onAction?: (id: string, item?: string) => void;
}

function GalleryCopy(props: { action: ActionPresentation; value: string }) {
  const [failed, setFailed] = createSignal(false);
  async function copy() {
    setFailed(false);
    try {
      await navigator.clipboard.writeText(props.value);
    } catch {
      setFailed(true);
    }
  }
  return (
    <>
      <InspectorAction action={props.action} onAction={copy} />
      <Show when={failed()}>
        <small role="alert">{t("Clipboard unavailable. Select the value and copy it manually.")}</small>
      </Show>
    </>
  );
}

function GalleryFields(props: {
  details: [string, string][];
  actionsAt: CollectionProps["actionsAt"];
}) {
  const disclosure = createMemo(() => {
    if (!props.actionsAt) return;
    const details = props.details;
    // Only a contributed disclosure can fold a full-width caption and the rows after it.
    for (let i = details.length - 2; i >= 0; i--) {
      const [key, title] = details[i];
      if (!key && title && props.actionsAt(`disclosure.${title}`).length) return { index: i, title };
    }
  });
  const render = (detail: [string, string]) => {
    const [key, value] = detail;
    if (!key) return <p>{value}</p>;
    const copyAction = createMemo(() => {
      const action = props.actionsAt?.(`copy.${key}`)[0];
      // A provider can append a canonical field after user-defined fields of the same name.
      if (action && props.details.findLast(([name]) => name === key) === detail) return action;
    });
    return (
      <dl>
        <dt>{key}</dt>
        <dd>
          <span title={copyAction() ? value : undefined}>{value}</span>
          <Show when={copyAction()}>
            {(action) => <GalleryCopy action={action()} value={value} />}
          </Show>
        </dd>
      </dl>
    );
  };
  return (
    <div class="workbench-gallery-fields">
      <For each={disclosure() ? props.details.slice(0, disclosure()!.index) : props.details}>{render}</For>
      <Show when={disclosure()}>
        {(group) => {
          const [open, setOpen] = createSignal(false);
          return (
            <details class="workbench-inspector-section" onToggle={(event) => setOpen(event.currentTarget.open)}>
              <summary>
                <WorkbenchIcon name={open() ? "expand_more" : "chevron_right"} />
                <span title={group().title}>{group().title}</span>
              </summary>
              <div><For each={props.details.slice(group().index + 1)}>{render}</For></div>
            </details>
          );
        }}
      </Show>
    </div>
  );
}

function CollectionChooser(props: {
  label: string;
  keepStatus?: boolean;
  commands: readonly ActionPresentation[];
  invoke: (id: string) => void;
}) {
  const [anchor, setAnchor] = createSignal<HTMLButtonElement>();
  const separator = " · ";
  const status = createMemo(() => props.keepStatus ? props.label.lastIndexOf(separator) : -1);
  return (
    <>
      <InspectorChoice>
        <button
          type="button"
          class="workbench-collection-chooser"
          aria-haspopup="menu"
          aria-expanded={!!anchor()}
          aria-label={props.label}
          title={props.label}
          onClick={(event) => setAnchor(event.currentTarget)}
          onKeyDown={(event) => {
            if (event.key !== "ArrowDown" && event.key !== "ArrowUp") return;
            event.preventDefault();
            setAnchor(event.currentTarget);
          }}
        >
          <span>{status() > 0 ? props.label.slice(0, status()) : props.label}</span>
          <Show when={status() > 0}>
            <span class="workbench-gallery-divider">{separator}</span>
            <span class="workbench-gallery-status">{props.label.slice(status() + separator.length)}</span>
          </Show>
        </button>
      </InspectorChoice>
      <Show when={anchor()} keyed>
        {(button) => (
          <ContextMenu
            anchor={button}
            label={props.label}
            items={props.commands.map((action, index) =>
              actionMenuItem(action, index > 0 && props.commands[index - 1].group !== action.group)
            )}
            invokeAction={props.invoke}
            close={() => setAnchor(undefined)}
          />
        )}
      </Show>
    </>
  );
}

function GalleryBody(props: {
  listId: string;
  list: JSX.Element;
  rows: number;
  hasDetails: boolean;
  preferred?: number;
  resize: (fraction?: number) => void;
  children: JSX.Element;
}) {
  let body!: HTMLDivElement;
  let drag: { pointerId: number; y: number; start: number; height: number; prior?: number; sash: HTMLDivElement } | undefined;
  let dragCleanup: (() => void) | undefined;
  function clearGalleryDrag(revert = false) {
    dragCleanup?.();
    dragCleanup = undefined;
    if (!drag) return;
    const { pointerId, prior, sash } = drag;
    drag = undefined;
    if (sash.hasPointerCapture?.(pointerId)) sash.releasePointerCapture(pointerId);
    if (revert) props.resize(prior);
  }
  onCleanup(() => clearGalleryDrag(false));
  const [bounds, setBounds] = createSignal({ min: 0, max: 1, current: 0 });
  const clamp = (value: number) => Math.max(bounds().min, Math.min(bounds().max, value));
  const fraction = () => props.preferred === undefined ? bounds().current : clamp(props.preferred);
  const automatic = createMemo(() => props.preferred === undefined);
  const rowCount = createMemo(() => props.hasDetails ? Math.min(props.rows, 2) : undefined);

  createEffect(() => {
    const rows = rowCount();
    if (rows === undefined) {
      clearGalleryDrag(false);
      return;
    }
    const list = body.firstElementChild!;
    const observer = new ResizeObserver(() => {
      const height = body.getBoundingClientRect().height;
      if (!height) return;
      const style = getComputedStyle(body);
      const px = (name: string) => Number.parseFloat(style.getPropertyValue(name));
      const minimumList = rows
        ? rows * list.firstElementChild!.getBoundingClientRect().height + (rows - 1) * px("--space-2")
        : px("--line-body") + 2 * px("--space-3");
      // Keep up to two rows and four controls visible, without locking short panes.
      setBounds({
        min: Math.max(0.02, Math.min(0.45, minimumList / height)),
        max: 1 - Math.max(0.2, Math.min(0.45, 4 * px("--size-input") / height)),
        current: list.getBoundingClientRect().height / height,
      });
    });
    observer.observe(body);
    if (rows) observer.observe(list.firstElementChild!);
    if (automatic()) observer.observe(list);
    onCleanup(() => observer.disconnect());
  });

  function keyboard(event: KeyboardEvent) {
    if (drag || event.isComposing || event.altKey || event.ctrlKey || event.metaKey) return;
    switch (event.key) {
      case "ArrowUp":
      case "ArrowDown": {
        const current = automatic()
          ? body.firstElementChild!.getBoundingClientRect().height / body.getBoundingClientRect().height
          : fraction();
        const step = event.shiftKey ? 0.01 : 0.05;
        props.resize(clamp(current + (event.key === "ArrowUp" ? -step : step)));
        break;
      }
      case "Home": props.resize(bounds().min); break;
      case "End": props.resize(bounds().max); break;
      case "Enter": props.resize(); break;
      default: return;
    }
    event.preventDefault();
    event.stopPropagation();
  }

  return (
    <div
      ref={body}
      class="workbench-gallery-body"
      style={{
        "--gallery-list-height": props.hasDetails && !automatic() ? `${fraction() * 100}%` : undefined,
      }}
    >
      {props.list}
      <Show when={props.hasDetails}>
        <div
          class="workbench-sash workbench-sash--horizontal workbench-gallery-sash"
          role="separator"
          aria-label={t("Resize Gallery Details")}
          aria-controls={props.listId}
          aria-orientation="horizontal"
          aria-valuemin={Math.round(bounds().min * 100)}
          aria-valuemax={Math.round(bounds().max * 100)}
          aria-valuenow={Math.round(fraction() * 100)}
          title={t("Drag to resize. Double-click or press Enter to restore automatic sizing.")}
          tabIndex={0}
          onKeyDown={(event) => {
            if (event.key === "Escape" && drag) {
              event.preventDefault();
              event.stopPropagation();
              clearGalleryDrag(true);
              return;
            }
            keyboard(event);
          }}
          onDblClick={() => props.resize()}
          onPointerDown={(event) => {
            if (event.button !== 0 || drag) return;
            // Short lists can end well before the preferred split. Grab at the visible edge.
            const height = body.getBoundingClientRect().height;
            if (height <= 0) return;
            const start = body.firstElementChild!.getBoundingClientRect().height;
            const sashEl = event.currentTarget;
            drag = { pointerId: event.pointerId, y: event.clientY, start, height, prior: props.preferred, sash: sashEl };
            const view = sashEl.ownerDocument.defaultView;
            const onBlur = () => clearGalleryDrag(true);
            const onEsc = (keyEvent: KeyboardEvent) => {
              if (keyEvent.key !== "Escape" || !drag) return;
              keyEvent.preventDefault();
              keyEvent.stopPropagation();
              clearGalleryDrag(true);
            };
            view?.addEventListener("blur", onBlur);
            view?.addEventListener("keydown", onEsc, true);
            dragCleanup = () => {
              view?.removeEventListener("blur", onBlur);
              view?.removeEventListener("keydown", onEsc, true);
            };
            sashEl.focus({ preventScroll: true });
            sashEl.setPointerCapture(event.pointerId);
            event.preventDefault();
          }}
          onPointerMove={(event) => {
            if (drag?.pointerId !== event.pointerId) return;
            const delta = event.clientY - drag.y;
            props.resize(delta ? clamp((drag.start + delta) / drag.height) : drag.prior);
          }}
          onPointerUp={(event) => {
            if (drag?.pointerId === event.pointerId) clearGalleryDrag(false);
          }}
          onPointerCancel={(event) => {
            if (drag?.pointerId === event.pointerId) clearGalleryDrag(true);
          }}
          onLostPointerCapture={() => clearGalleryDrag(false)}
        />
        {props.children}
      </Show>
    </div>
  );
}

export function CollectionView(props: CollectionProps) {
  const [localSelection, setLocalSelection] = createSignal<ReadonlySet<string>>();
  const [focused, setFocused] = createSignal<string>();
  const [expansion, setExpansion] = createSignal<ReadonlyMap<string, boolean>>(
    new Map(),
  );
  const elements = new Map<string, HTMLDivElement>();
  const [query, setQuery] = createSignal("");
  const [gallerySplit, setGallerySplit] = createSignal<number>();
  // A tree inspector uses the gallery for selection details, but its fields drive host filtering.
  const inspecting = createMemo(() => !!props.collection.tree && !!props.fields?.length);
  const searching = createMemo(() => !inspecting() && query().trim() ? props.collection.gallery : undefined);
  const filtering = () => props.collection.filtering || !!searching();
  const searchIndex = createMemo(() => {
    const gallery = searching();
    if (!gallery) return;
    const terms = new Map(gallery.search);
    return props.collection.rows.map((row) =>
      fold([row.title, row.detail, row.badge, terms.get(row.id)].join(" "))
    );
  });
  const thumbnails = createMemo(() => {
    const images = props.collection.gallery?.thumbnails;
    if (!images?.length || images.length > 64) return;
    const previews = new Map<string, CollectionThumbnail>();
    for (const image of images) {
      const { width, height, rgba } = image;
      if (
        Number.isInteger(width) && width > 0 && width <= 64 &&
        Number.isInteger(height) && height > 0 && height <= 64 &&
        rgba instanceof Uint8Array && rgba.byteLength === width * height * 4
      ) previews.set(image.row, image);
    }
    return previews;
  });
  const byId = createMemo(() => {
    const rows = new Map<string, CollectionSnapshot["rows"][number]>();
    for (const row of props.collection.rows) rows.set(row.id, row);
    return rows;
  });
  const expanded = (id: string) => {
    const branch = byId().get(id)?.expanded;
    if (branch === undefined || !props.standalone || filtering()) return branch;
    return expansion().get(id) ?? branch;
  };
  const visible = createMemo(() => {
    const { rows, tree } = props.collection;
    const index = searchIndex();
    if (index) {
      const needle = fold(query().trim());
      const ids: string[] = [];
      const paths = tree ? new Set<string>() : undefined;
      for (let i = 0; i < rows.length; i++) {
        if (!index[i].includes(needle)) continue;
        if (!paths) {
          ids.push(rows[i].id);
          continue;
        }
        // Keep matching descendants reachable without changing expansion.
        let id: string | undefined = rows[i].id;
        while (id && !paths.has(id)) {
          paths.add(id);
          id = byId().get(id)?.parent;
        }
      }
      if (paths) {
        for (const row of rows) if (paths.has(row.id)) ids.push(row.id);
      }
      return ids;
    }
    if (!tree || props.collection.filtering || !rows.some((row) => expanded(row.id) === false)) {
      return rows.map((row) => row.id);
    }
    // A provider can send children before their parents. Cache each path once.
    const hidesChildren = new Map<string, boolean>();
    const path = new Set<string>();
    const ids: string[] = [];
    for (const row of rows) {
      let parent = row.parent;
      while (parent && !hidesChildren.has(parent) && !path.has(parent)) {
        if (expanded(parent) === false) {
          hidesChildren.set(parent, true);
          break;
        }
        path.add(parent);
        parent = byId().get(parent)?.parent;
      }
      const hidden = !!parent && hidesChildren.get(parent) === true;
      if (path.size) {
        for (const ancestor of path) hidesChildren.set(ancestor, hidden);
        path.clear();
      }
      if (!hidden) ids.push(row.id);
    }
    return ids;
  });
  const primary = () => props.selectedRow !== undefined
    ? props.selectedRow
    : props.collection.primaryId || props.collection.selectedIds?.at(-1);
  const suppliedSelection = createMemo(() => {
    const supplied = props.selectedRows;
    if (supplied !== undefined) return supplied;
    const row = props.selectedRow;
    if (row !== undefined) return new Set(row ? [row] : []);
    if (props.standalone) return;
    if (props.collection.selectedIds) return new Set(props.collection.selectedIds);
    if (props.collection.primaryId) return new Set([props.collection.primaryId]);
  });
  const selected = createMemo(() => {
    const supplied = suppliedSelection();
    if (supplied !== undefined) return supplied;
    const snapshot = props.collection;
    const local = localSelection();
    if (local) {
      const [first] = local;
      if (snapshot.tree || snapshot.multiple || byId().has(first)) return local;
    }
    if (snapshot.selectedIds) return new Set(snapshot.selectedIds);
    if (snapshot.primaryId) return new Set([snapshot.primaryId]);
    return new Set(!snapshot.gallery && !snapshot.multiple && snapshot.rows.length
      ? [snapshot.rows[0].id]
      : []);
  });
  const detailsOwner = createMemo(() => {
    const { gallery, state, primaryId, selectedIds } = props.collection;
    if (!gallery?.details.length || state !== "Ready") return;
    const owner = primaryId || selectedIds?.at(-1);
    // Filtering doesn't change the inspected item; removing or deselecting it does.
    if (!owner) return true;
    if (primary() === owner && selected().has(owner) && byId().has(owner)) return owner;
  });
  const tabStop = createMemo(() => {
    const rows = visible();
    const current = focused();
    if (current && rows.includes(current)) return current;
    const active = primary();
    if (active && rows.includes(active)) return active;
    const selection = selected();
    return rows.find((id) => selection.has(id)) ?? rows[0];
  });
  const isTabStop = createSelector(tabStop);
  const isSelected = createSelector(selected, (id: string, sel) => sel.has(id));

  let anchor: string | undefined;
  let lastPrimary: string | null | undefined;
  let firstClick: HTMLDivElement | undefined;
  let viewId = props.collection.id;
  let scope = props.collection.scope;
  createEffect(() => {
    const snapshot = props.collection;
    const changed = snapshot.id !== viewId || snapshot.scope !== scope;
    if (changed || !snapshot.rowActivation) firstClick = undefined;
    if (changed || !snapshot.gallery) {
      setQuery("");
      setGallerySplit(undefined);
    }
    if (!changed) return;
    viewId = snapshot.id;
    scope = snapshot.scope;
    anchor = lastPrimary = undefined;
    setFocused(undefined);
    setLocalSelection(undefined);
    setExpansion(new Map());
  });
  function activate(id: string, event: MouseEvent | KeyboardEvent, doubleOrEnter: boolean) {
    if (!activate_row(props.collection.rowActivation === true, doubleOrEnter)) return false;
    if (!props.readOnly && !byId().get(id)?.disabledReason) {
      props.onInteract?.({
        type: "activate",
        id,
        ...(event.ctrlKey || event.metaKey ? { additive: true } : {}),
        ...(event.shiftKey ? { shift: true } : {}),
      });
    }
    return true;
  }

  function select(id: string, additive: boolean, shift = false) {
    if (byId().get(id)?.disabledReason) return;
    const multiple = props.collection.multiple;
    const active = primary();
    if (active !== lastPrimary && (!lastPrimary || byId().has(lastPrimary))) {
      anchor = active ?? undefined;
    }
    let range: string[] | undefined;
    const rows = visible();
    const from = multiple && shift && !additive && anchor ? rows.indexOf(anchor) : -1;
    if (from !== -1) {
      // Outliner ranges follow the visible order, from the anchor to the new primary.
      const to = rows.indexOf(id);
      range = from <= to ? rows.slice(from, to + 1) : rows.slice(to, from + 1).reverse();
      range = range.filter((item) => !byId().get(item)?.disabledReason);
    } else {
      anchor = id;
    }
    if (suppliedSelection() === undefined) {
      if (multiple && additive) {
        const next = new Set(selected());
        if (!next.delete(id)) next.add(id);
        setLocalSelection(next);
      } else {
        setLocalSelection(new Set(range ?? [id]));
      }
    }
    props.onInteract?.({
      type: "select",
      id,
      ...(additive ? { additive: true } : {}),
      ...(shift ? { shift: true } : {}),
      ...(range ? { range } : {}),
    });
    lastPrimary = primary();
  }

  function disclose(id: string, next: boolean) {
    if (filtering() || byId().get(id)?.disabledReason) return;
    props.onInteract?.({ type: "expand", id, expanded: next });
    if (props.standalone) {
      const matchesSnapshot = byId().get(id)?.expanded === next;
      if (matchesSnapshot && !expansion().has(id)) return;
      const overrides = new Map(expansion());
      if (matchesSnapshot) overrides.delete(id);
      else overrides.set(id, next);
      setExpansion(overrides);
    }
  }

  const galleryList = () => !!props.collection.gallery && !props.collection.tree;
  const inspectAction = createMemo(() =>
    galleryList() && !props.collection.multiple ? props.actionsAt?.("inspect")[0] : undefined
  );
  const canInspect = createMemo(() => !props.readOnly && !!inspectAction()?.status.enabled);
  function inspect(id: string) {
    const action = inspectAction();
    if (!action) return false;
    // Browsing is distinct from opening. A disabled inspection must never fall through to Open.
    if (canInspect()) invoke(action.definition.id, id);
    return true;
  }

  function filterKey(event: KeyboardEvent) {
    if (event.isComposing || event.altKey || event.ctrlKey || event.metaKey) return;
    if (event.key === "Escape" && query()) {
      setQuery("");
    } else if (event.key === "Enter" || event.key === "ArrowDown") {
      const id = tabStop();
      elements.get(id)?.focus();
      if (id && event.key === "ArrowDown") inspect(id);
    } else return;
    event.preventDefault();
    event.stopPropagation();
  }

  function navigate(event: KeyboardEvent, id: string) {
    if (event.isComposing) return;
    firstClick = undefined;
    const rows = visible();
    const index = rows.indexOf(id);
    if (index < 0) return;
    let target: string | undefined;
    switch (event.key) {
      case "ArrowUp":
        target = rows[index - 1];
        break;
      case "ArrowDown":
        target = rows[index + 1];
        break;
      case "Home":
        target = rows[0];
        break;
      case "End":
        target = rows.at(-1);
        break;
      case "ArrowRight":
        if (!props.collection.tree) return;
        if (!filtering() && expanded(id) === false) disclose(id, true);
        else if (byId().get(rows[index + 1])?.parent === id) {
          target = rows[index + 1];
        }
        break;
      case "ArrowLeft":
        if (!props.collection.tree) return;
        if (!filtering() && expanded(id) === true) disclose(id, false);
        else target = byId().get(id)?.parent;
        break;
      case "Enter":
      case " ":
        if (event.repeat && (props.collection.gallery || props.collection.rowActivation)) break;
        if (event.key === " " && inspect(id)) break;
        if (activate(id, event, event.key === "Enter")) break;
        select(
          id,
          event.ctrlKey || event.metaKey ||
            (event.key === " " && !event.shiftKey && !!props.collection.multiple),
          event.shiftKey,
        );
        break;
      default:
        return;
    }
    event.preventDefault();
    if (target !== undefined) {
      elements.get(target)?.focus();
      if (target !== id && !event.altKey && !event.ctrlKey && !event.metaKey && !event.shiftKey) inspect(target);
    }
  }

  const message = () =>
    props.collection.message || (
      props.collection.state === "Loading"
        ? t("Loading…")
        : props.collection.state === "Error"
        ? t("Could not load items.")
        : t("No items.")
    );
  const hasReadyRows = () =>
    props.collection.state === "Ready" && visible().length > 0;
  const noMatches = createMemo(() =>
    !!searching() && props.collection.state === "Ready" &&
    props.collection.rows.length > 0 && !visible().length
  );
  const menu = createMemo(() => props.collection.tree ? [] : props.actionsAt?.("menu") ?? []);
  const task = createMemo(() => props.collection.state === "Empty" && !props.collection.gallery && menu().length > 0);
  const invoke = (id: string, item?: string) => {
    if (props.onInteract) props.onInteract(item === undefined ? { type: "action", id } : { type: "action", id, item });
    else props.onAction?.(id, item);
  };
  // The companion placement marks intent without changing the slot's order or adding another button.
  const actions = (slot: string) => (
    <Index each={props.actionsAt?.(slot)}>
      {(action) => (
        <InspectorAction
          action={action()}
          primary={action().definition.placements.some(({ surface }) =>
            surface === `collection.${props.collection.id}.${slot}.primary`
          )}
          onAction={props.readOnly || !(props.onInteract || props.onAction) ? undefined : invoke}
        />
      )}
    </Index>
  );
  const emptyAction = () => noMatches() ? undefined : props.collection.emptyAction;
  const inspectorAction = createMemo(() =>
    !!emptyAction() && inspecting() && !props.collection.primaryId && !props.collection.selectedIds?.length &&
    !!props.collection.gallery?.details?.length && (props.collection.state === "Empty" || props.collection.state === "Ready")
  );
  const emptyButton = () => (
    <Show when={emptyAction()}>
      {(action) => (
        <button
          type="button"
          class="workbench-view-action"
          classList={{ "workbench-view-action--secondary": task() || inspectorAction() || props.secondaryEmptyAction }}
          disabled={!action().enabled}
          onClick={() => invoke(action().id)}
        >
          <IconLabel text={action().label} />
        </button>
      )}
    </Show>
  );
  const compactEmpty = createMemo(() => {
    const { state, gallery, label } = props.collection;
    if (state !== "Empty" || gallery || task() || props.secondaryEmptyAction || !props.visibleTitle) return false;
    const title = stripIcons(props.visibleTitle).trim();
    return !!title && title === stripIcons(label).trim();
  });
  const emptyCaption = () => {
    const { label, gallery } = props.collection;
    if (!compactEmpty() && !task() && emptyAction() && label !== message() && !gallery?.title && label !== gallery?.section) {
      return label;
    }
  };

  const items = (listId?: string) => (
    <Show
      when={hasReadyRows()}
      fallback={
        <div
          id={listId}
          class="workbench-view-empty"
          classList={{ "workbench-view-empty--compact": compactEmpty() }}
          role="region"
          aria-label={stripIcons(props.collection.label) || props.collection.id}
          aria-busy={props.collection.state === "Loading"}
        >
          <Show when={emptyCaption()}>
            {(label) => (
              <h3 class="workbench-collection-heading"><IconLabel text={label()} /></h3>
            )}
          </Show>
          <span
            role={props.collection.state === "Error" ? "alert" : "status"}
            tabIndex={emptyAction()?.enabled ? -1 : 0}
          >
            {noMatches() ? t("No matching items.") : message()}
          </span>
          <Show when={!inspectorAction()}>{emptyButton()}</Show>
        </div>
      }
    >
      <div
        id={listId}
        class="workbench-list"
        role={props.collection.tree ? "tree" : "listbox"}
        aria-label={props.collection.label}
        aria-multiselectable={props.collection.multiple || undefined}
      >
        <For each={visible()}>
          {(id, index) => {
            const row = () => byId().get(id)!;
            const description = () => {
              const { detail, badge, disabledReason } = row();
              if (!galleryList()) return disabledReason || undefined;
              const summary = detail && badge ? `${detail} · ${badge}` : detail || badge;
              return summary && disabledReason && summary !== disabledReason
                ? `${summary} · ${disabledReason}` : summary || disabledReason || undefined;
            };
            onCleanup(() => {
              const current = elements.get(id);
              if (current === firstClick) firstClick = undefined;
              const doc = current?.ownerDocument;
              if (doc && current === doc.activeElement) {
                queueMicrotask(() => {
                  if (elements.size && doc.activeElement === doc.body) {
                    elements.get(tabStop())?.focus();
                  }
                });
              }
              elements.delete(id);
            });
            return (
              <div
                ref={(element) => {
                  elements.set(id, element);
                }}
                class="workbench-list-row workbench-collection-row"
                classList={{ selected: isSelected(id) }}
                data-row-layout={row().layout === "Inline" ? undefined : row().layout}
                role={props.collection.tree ? "treeitem" : "option"}
                aria-selected={isSelected(id)}
                aria-label={galleryList() ? row().title : undefined}
                aria-disabled={row().disabledReason && !canInspect() ? true : undefined}
                aria-description={description()}
                aria-keyshortcuts={canInspect() ? (row().disabledReason ? "Space" : "Space Enter")
                  : props.collection.rowActivation && !row().disabledReason && !props.readOnly ? "Enter" : undefined}
                title={row().disabledReason || undefined}
                aria-expanded={props.collection.tree && !filtering()
                  ? expanded(id)
                  : undefined}
                aria-level={props.collection.tree ? row().depth + 1 : undefined}
                aria-posinset={props.collection.tree ? undefined : index() + 1}
                aria-setsize={props.collection.tree ? undefined : visible().length}
                tabIndex={isTabStop(id) ? 0 : -1}
                onFocus={() => setFocused(id)}
                onKeyDown={(event) => navigate(event, id)}
                onClick={(event) => {
                  event.currentTarget.focus();
                  if (row().disabledReason) {
                    firstClick = undefined;
                    inspect(id);
                    return;
                  }
                  // Replace the second click, not the following dblclick. A provider
                  // may confirm selection between clicks, but not retarget the gesture.
                  const double = event.detail === 2 && firstClick === event.currentTarget;
                  firstClick = event.detail === 1 && props.collection.rowActivation ? event.currentTarget : undefined;
                  if (activate(id, event, double)) return;
                  if (event.detail === 1 && !event.ctrlKey && !event.metaKey && !event.shiftKey &&
                    props.onPreview?.(id)) return;
                  select(id, event.ctrlKey || event.metaKey, event.shiftKey);
                }}
              >
                <Show when={props.collection.tree}>
                  <span
                    class="workbench-collection-disclosure"
                    aria-hidden="true"
                    style={{ "--collection-depth": Math.min(32, row().depth) }}
                    title={filtering() || expanded(id) === undefined
                      ? undefined
                      : expanded(id) ? t("Collapse") : t("Expand")}
                    onClick={(event) => {
                      const current = expanded(id);
                      if (current === undefined) return;
                      event.stopPropagation();
                      firstClick = undefined;
                      elements.get(id)?.focus();
                      disclose(id, !current);
                    }}
                  >
                    <Show when={!filtering() && expanded(id) !== undefined}>
                      <WorkbenchIcon
                        name={expanded(id) ? "expand_more" : "chevron_right"}
                      />
                    </Show>
                  </span>
                </Show>
                <Show when={thumbnails()?.get(id)} keyed>
                  {(image) => (
                    <canvas
                      class="workbench-gallery-thumbnail"
                      aria-hidden="true"
                      ref={(canvas) => drawThumbnail(canvas, image)}
                    />
                  )}
                </Show>
                <Show when={row().color}>
                  {(color) => (
                    <span class="workbench-collection-icon" aria-hidden="true">
                      <span
                        class="workbench-collection-swatch"
                        style={{ "background-color": color() }}
                      />
                    </span>
                  )}
                </Show>
                <span class="workbench-collection-label">
                  <span class="workbench-collection-title" title={row().title}>
                    <Show when={galleryList()} fallback={<IconLabel text={row().title} />}>{row().title}</Show>
                  </span>
                  <Show when={row().detail}>
                    <span class="workbench-collection-detail" title={row().detail}>
                      {row().detail}
                    </span>
                  </Show>
                </span>
                <Show when={row().badge}>
                  <span class="workbench-collection-badge" title={row().badge}>
                    {row().badge}
                  </span>
                </Show>
                <Show when={row().progress}>
                  {(progress) => (
                    <span
                      class="workbench-collection-progress"
                      role="progressbar"
                      aria-label={t("{name} progress", { name: row().title })}
                      aria-valuenow={progress().total ? progress().completed : undefined}
                      aria-valuemax={progress().total || undefined}
                    >
                      <span
                        style={{
                          width: progress().total
                            ? `${Math.min(1, progress().completed / progress().total) * 100}%`
                            : undefined,
                        }}
                      />
                    </span>
                  )}
                </Show>
              </div>
            );
          }}
        </For>
      </div>
    </Show>
  );

  return (
    <Switch fallback={items()}>
      <Match when={inspecting()}>
        <CollectionInspector {...props} idleAction={inspectorAction() ? emptyButton() : null}>
          {items()}
        </CollectionInspector>
      </Match>
      <Match when={task()}>
        <div class="workbench-collection-task">
          <CollectionChooser label={props.collection.label} commands={menu()} invoke={invoke} />
          <Show when={props.fields?.length} fallback={items()}>
            {props.renderProperties?.("embedded")}
          </Show>
        </div>
      </Match>
      <Match when={props.collection.gallery}>{(gallery) => {
        const listId = createUniqueId();
        return (
          <div class="workbench-gallery" classList={{ "workbench-gallery--previews": !!thumbnails()?.size }}>
            <Show when={gallery().title}>
              <div class="workbench-inspector-heading">
                <Show
                  when={menu().length}
                  fallback={
                    <div class="workbench-gallery-name" title={gallery().title}>
                      {gallery().title}
                    </div>
                  }
                >
                  <CollectionChooser label={gallery().title} keepStatus commands={menu()} invoke={invoke} />
                </Show>
                {actions("title")}
              </div>
            </Show>
            <input
              type="search"
              class="workbench-gallery-filter"
              aria-label={gallery().filterHint || t("Search")}
              aria-controls={listId}
              placeholder={gallery().filterHint || t("Search")}
              title={gallery().filterHint}
              value={query()}
              onInput={(event) => setQuery(event.currentTarget.value)}
              onFocus={() => setFocused(undefined)}
              onKeyDown={filterKey}
            />
            <Show when={gallery().section}>
              <div class="workbench-inspector-heading">
                <h3 class="workbench-collection-heading" aria-live="polite">
                  {gallery().section}{galleryList() && (props.collection.state === "Ready" || props.collection.state === "Empty")
                    ? ` (${searching() ? `${visible().length}/` : ""}${props.collection.rows.length})`
                    : ""}
                </h3>
                {actions("section")}
              </div>
            </Show>
            <GalleryBody
              listId={listId}
              list={items(listId)}
              rows={visible().length}
              hasDetails={!!detailsOwner()}
              preferred={gallerySplit()}
              resize={setGallerySplit}
            >
              <Show when={detailsOwner()} keyed>
                <section class="workbench-gallery-details" aria-label={gallery().detailsTitle}>
                  <Show when={gallery().detailsTitle}>
                    <div class="workbench-inspector-heading">
                      <h3 class="workbench-collection-heading">{gallery().detailsTitle}</h3>
                      {actions("details")}
                    </div>
                  </Show>
                  <Show when={props.collection.scope || props.collection.id} keyed>
                    {(_scope) => (
                      <Show
                        when={props.fields?.length}
                        fallback={<GalleryFields details={gallery().details} actionsAt={props.actionsAt} />}
                      >
                        <div class="workbench-gallery-editor">
                          <Show when={gallery().details[0]?.[0] ? undefined : gallery().details[0]?.[1]}>
                            {(target) => <h4 class="workbench-collection-heading" title={target()}>{target()}</h4>}
                          </Show>
                           <div
                             class="workbench-gallery-form"
                             onFocusIn={(event) => {
                               const control = event.target as HTMLElement;
                               const row = control.closest<HTMLElement>(".workbench-property-row, .workbench-inspector-commands");
                               // Keep the label with the input, unless the control alone needs the available height.
                               const target = row && row.offsetHeight <= event.currentTarget.clientHeight ? row : control;
                               target.scrollIntoView({ block: "nearest", inline: "nearest" });
                             }}
                           >
                             {props.renderProperties?.("multiline")}
                             <div class="workbench-inspector-commands">{actions("editor")}</div>
                           </div>
                        </div>
                      </Show>
                    )}
                  </Show>
                </section>
              </Show>
            </GalleryBody>
          </div>
        );
      }}</Match>
    </Switch>
  );
}
