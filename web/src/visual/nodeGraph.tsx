import { createRenderEffect, createRoot } from "solid-js";
import { Portal, render } from "solid-js/web";
import {
  createNodeGraphViewport as createCanvas,
  type NodeGraphTools,
  type NodeGraphViewport,
  type NodeGraphViewportOptions as CanvasOptions,
} from "../modules/node_graph/index.ts";
import { t } from "../workbench/locale.ts";
import { hoverBlocked, HoverPopup } from "../workbench/ui/HoverTooltip.tsx";
import { ContextMenu, type ContextMenuItem } from "../workbench/views/ContextMenu.tsx";
import "./application.css";

export interface NodeContextAction {
  /** English text, translated when the menu opens. */
  label: string;
  enabled?(id: string): boolean;
  run(id: string): void;
}

export interface NodeGraphViewportOptions extends CanvasOptions {
  /** Delayed original node text on hover, touch or keyboard focus. Additional
   * lines are requested only when the card opens, never during canvas drawing. */
  nodeHelp?: boolean | ((id: string) => readonly string[]);
  /** Offer Zoom to Node on right-click, Menu or Shift+F10. */
  nodeContextMenu?: boolean;
  /** Report or wrap the menu's Zoom to Node. Call `zoom` to move the camera. */
  onZoomToNode?(id: string, zoom: () => void): void;
  /** Host actions receive the contextual node ID, not the current selection. */
  nodeContextAction?: NodeContextAction | readonly NodeContextAction[];
}

/** Mount an independent graph with optional workbench overlays. The plain
 * canvas path doesn't allocate a UI root, install shortcuts or change ARIA. */
export function createNodeGraphViewport(options: NodeGraphViewportOptions): NodeGraphViewport {
  const { canvas, nodeHelp, nodeContextAction } = options;
  const actions = nodeContextAction && ("run" in nodeContextAction ? [nodeContextAction] : nodeContextAction);
  const menu = options.nodeContextMenu ?? !!actions?.length;
  if (!menu && !nodeHelp) return createCanvas(options);

  const doc = canvas.ownerDocument;
  const previous = new Map<string, string | null>();
  function attribute(key: string, value: string, append = false) {
    if (!previous.has(key)) previous.set(key, canvas.getAttribute(key));
    const old = previous.get(key);
    canvas.setAttribute(key, append && old ? `${old} ${value}` : value);
  }
  const named = canvas.hasAttribute("aria-label") || canvas.hasAttribute("aria-labelledby");
  if (!canvas.hasAttribute("role")) attribute("role", "application");
  if (menu) {
    attribute("aria-haspopup", "menu");
    attribute("aria-keyshortcuts", "Shift+F10", true);
  }
  const disposeText = createRoot((dispose) => {
    createRenderEffect(() => {
      if (!named) attribute("aria-label", t("Node graph"));
      const instructions = [t("Use the arrow keys to browse nodes.")];
      if (options.onSelect) instructions.push(t("Space selects."));
      if (options.onActivate) instructions.push(t("Enter activates."));
      if (menu) instructions.push(t("Right-click or press Shift+F10 for Zoom to Node."));
      attribute("aria-description", instructions.join(" "), true);
    });
    return dispose;
  });

  const liveRegion = doc.createElement("div");
  liveRegion.setAttribute("role", "status");
  liveRegion.setAttribute("aria-live", "polite");
  liveRegion.setAttribute("aria-atomic", "true");
  liveRegion.className = "sr-only";
  liveRegion.style.cssText = "position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%);white-space:nowrap;";
  canvas.parentElement?.appendChild(liveRegion);
  const originalOnSelect = options.onSelect;
  const wrappedOptions: NodeGraphViewportOptions = {
    ...options,
    onSelect: (hit) => {
      liveRegion.textContent = hit ? `${t("Selected")}: ${hit.id}` : "";
      originalOnSelect?.(hit);
    },
  };
  let remove: (() => void) | undefined;
  let menuOpen = false;
  function dismiss() {
    const dispose = remove;
    remove = undefined;
    // Keep menuOpen true while the workbench restores focus to the canvas.
    dispose?.();
    menuOpen = false;
  }
  const tools: NodeGraphTools = {
    get menuOpen() { return menuOpen; },
    contains(target) {
      return !!remove && !!(target as Element | null)?.closest?.(".rvis-node-help");
    },
    dismiss,
    dispose() {
      disposeText();
      liveRegion.remove();
      for (const [name, value] of previous) {
        if (value === null) canvas.removeAttribute(name);
        else canvas.setAttribute(name, value);
      }
    },
  };
  if (nodeHelp) {
    tools.preview = (node, bounds, identityVisible, leave) => {
      if (hoverBlocked(canvas)) return;
      const extra = typeof nodeHelp === "function" ? nodeHelp(node.id) : undefined;
      if (identityVisible && !extra?.length && !node.details?.length && !node.rows?.length &&
        !node.lowerRows?.length && !node.hint && !node.tag && !node.badge) return;
      const title = node.label || node.id;
      const rows = new Set<string>();
      for (const lines of [node.details, node.rows, node.lowerRows, extra]) {
        if (lines) for (const line of lines) if (line) rows.add(line);
      }
      if (node.hint) rows.add(node.hint);
      rows.delete(title);
      if (node.subtitle) rows.delete(node.subtitle);
      const metadata = [node.tag, node.badge].filter(Boolean).join(" · ");
      const body = Array.from(rows).join("\n");
      const hint = menu ? t("Right-click or Shift+F10 for Zoom to Node") : "";
      const text = [title, node.subtitle, metadata, body, hint].filter(Boolean).join("\n");
      remove = render(() => (
        <Portal mount={doc.body}>
          <HoverPopup
            anchor={canvas} bounds={bounds} class="rvis-node-help" text={text} hide={leave}
            leave={(event) => {
              const to = event.relatedTarget;
              if (to !== canvas && !tools.contains(to)) leave();
            }}
          >
            <strong>{title}</strong>
            {node.subtitle && <div>{node.subtitle}</div>}
            {metadata && <div class="rvis-node-meta">{metadata}</div>}
            {body && <div class="rvis-node-details">{body}</div>}
            {hint && <div class="rvis-node-hint">{hint}</div>}
          </HoverPopup>
        </Portal>
      ), doc.createDocumentFragment());
    };
  }
  if (menu) {
    tools.menu = (node, point, zoom) => {
      const items: ContextMenuItem[] = [{ id: "zoom", label: t("Zoom to Node") }];
      actions?.forEach((action, index) => {
        items.push({ id: String(index), label: t(action.label), enabled: action.enabled?.(node.id) });
      });
      menuOpen = true;
      remove = render(() => (
        <ContextMenu
          ownerDocument={doc} label={t("Actions for {name}", { name: node.label || node.id })}
          x={point.x} y={point.y} items={items} close={dismiss}
          invokeAction={(id) => {
            if (id === "zoom") return options.onZoomToNode ? options.onZoomToNode(node.id, zoom) : zoom();
            const action = actions![Number(id)];
            if (action.enabled?.(node.id) !== false) action.run(node.id);
          }}
        />
      ), doc.createDocumentFragment());
    };
  }
  return createCanvas(wrappedOptions, tools);
}
