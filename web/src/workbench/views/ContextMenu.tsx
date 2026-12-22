import { createEffect, createMemo, createSignal, For, onCleanup, Show } from "solid-js";
import { Portal } from "solid-js/web";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import { t } from "../locale.ts";
import { fitOverlay } from "../ui/overlayViewport.ts";
import "./workbenchViews.css";
import { ToolbarPresentation, ActionPresentation } from "../types.ts";
import { shortcutHint } from "../ui/common.tsx";

/** Text is shown as given. `actionMenuItem` translates a command. */
export interface ContextMenuItem {
  id: string;
  label: string;
  enabled?: boolean;
  disabledReason?: string;
  hint?: string;
  toolbar?: ToolbarPresentation;
  checked?: boolean;
  keepOpen?: boolean;
  icon?: string;
  shortcut?: string;
  ariaKeyShortcuts?: string;
  separatorBefore?: boolean;
}

export function actionMenuItem({ definition, status }: ActionPresentation, separatorBefore = false): ContextMenuItem {
  const { id, title, shortcut, toolbar } = definition;
  return {
    id, label: t(title), shortcut, toolbar, separatorBefore,
    enabled: status.enabled,
    disabledReason: status.disabledReason && t(status.disabledReason),
    // Legacy action status includes a default false even on ordinary commands.
    checked: toolbar?.role === "command" ? undefined : toolbar ? status.checked : status.checked || undefined,
  };
}

interface MenuContent {
  items: readonly ContextMenuItem[];
  invokeAction: (id: string) => void;
  close: () => void;
}

const menuRoles = { command: "menuitem", toggle: "menuitemcheckbox", choice: "menuitemradio" } as const;
const enabledSelector = "button:not(:disabled)";

function choiceGroup(item: ContextMenuItem) {
  return item.toolbar?.role === "choice" ? item.toolbar.group : undefined;
}

export function MenuItems(props: MenuContent & { menubar?: boolean }) {
  let prefix = "";
  let lastKey = 0;

  function keyDown(event: KeyboardEvent & { currentTarget: HTMLButtonElement }) {
    if (!isPlainKeyboardShortcut(event, true)) return;
    const button = event.currentTarget;
    const key = event.key;
    if (key === "Enter" || key === " ") {
      event.preventDefault();
      event.stopPropagation();
      if (!event.repeat) button.click();
      return;
    }
    if (key.length !== 1) {
      prefix = "";
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    const letter = key.toLocaleLowerCase();
    const rows = button.parentElement!.querySelectorAll<HTMLButtonElement>(enabledSelector);
    const current = Array.prototype.indexOf.call(rows, button);
    function find(text: string, offset: number) {
      for (let i = 0; i < rows.length; i++) {
        const row = rows[(current + offset + i) % rows.length];
        if (row.getAttribute("aria-label")?.toLocaleLowerCase().startsWith(text)) return row;
      }
    }
    // Repeat an initial to cycle; additional letters refine the current match.
    const extend = prefix && prefix !== letter && event.timeStamp - lastKey < 700;
    const match = extend && find(prefix + letter, 0);
    prefix = match ? prefix + letter : letter;
    lastKey = event.timeStamp;
    (match || find(letter, 1))?.focus();
  }

  return (
    <For each={props.items.map((item) => item.id)}>
      {(id, index) => {
        const item = () => props.items[index()];
        const label = () => accessibleIconName(item().label, item().id);
        const role = () => item().toolbar?.role ?? (item().checked === undefined ? "command" : "toggle");
        const checked = () => role() === "command" ? undefined : !!item().checked;
        const marker = () => {
          if (!checked()) return item().icon;
          return role() === "choice" ? "check_circle" : "check";
        };
        // ARIA menu radio sets are delimited by separators, not focusable headings.
        const separate = () => item().separatorBefore ||
          index() > 0 && choiceGroup(props.items[index() - 1]) !== choiceGroup(item());
        return (
          <>
            <Show when={separate()}>
              <div class="workbench-menu-separator" role="separator" />
            </Show>
            <button
              type="button"
              class={props.menubar ? "workbench-menu-item" : "workbench-menu-item wb-context-menu-item"}
              role={menuRoles[role()]}
              aria-checked={checked()}
              data-choice-group={choiceGroup(item())}
              data-menu-id={id}
              tabIndex={-1}
              title={item().disabledReason || item().hint || (props.menubar ? undefined : label())}
              aria-label={label()}
              aria-description={item().disabledReason || item().hint}
              aria-keyshortcuts={item().ariaKeyShortcuts ?? item().shortcut?.replace("Ctrl+", "Control+")}
              disabled={item().enabled === false}
              onKeyDown={keyDown}
              onMouseMove={(event) => {
                const button = event.currentTarget;
                if (!button.disabled && button.ownerDocument.activeElement !== button) {
                  button.focus({ preventScroll: true });
                }
              }}
              onClick={(event) => {
                if (!event.currentTarget.isConnected || event.currentTarget.disabled) return;
                if (!item().keepOpen) props.close();
                props.invokeAction(id);
              }}
            >
              <Show when={props.menubar || checked() !== undefined || item().icon}>
                <span class="workbench-menu-check">
                  <Show when={marker()}>
                    {(name) => <WorkbenchIcon name={name()} />}
                  </Show>
                </span>
              </Show>
              <IconLabel text={item().label} />
              <Show when={item().shortcut} keyed>{shortcutHint}</Show>
            </button>
          </>
        );
      }}
    </For>
  );
}

type MenuLocation = { x: number; y: number } | { anchor: HTMLElement; above?: boolean };

export function ContextMenu(props: MenuLocation & MenuContent & {
  ownerDocument?: Document;
  label?: string;
}) {
  let menu!: HTMLDivElement;
  const doc = props.ownerDocument ?? ("anchor" in props ? props.anchor.ownerDocument : document);
  const view = doc.defaultView!;
  const anchor = "anchor" in props ? props.anchor : undefined;
  const items = createMemo(() => props.items);
  const [position, setPosition] = createSignal({ x: 0, y: 0 });
  function place() {
    if (!menu?.isConnected) return;
    const viewport = view.visualViewport;
    const offsetX = viewport?.offsetLeft ?? 0;
    const offsetY = viewport?.offsetTop ?? 0;
    const width = viewport?.width ?? view.innerWidth;
    const height = viewport?.height ?? view.innerHeight;
    const menuHeight = menu.offsetHeight;
    const menuWidth = menu.offsetWidth;
    let left: number;
    let top: number;
    if ("anchor" in props) {
      const rect = props.anchor.getBoundingClientRect();
      left = rect.left - offsetX;
      const above = rect.top - offsetY;
      const below = height - (rect.bottom - offsetY);
      const flip = props.above ? above < menuHeight && below > above : below < menuHeight && above > below;
      top = (!!props.above !== flip) ? above - menuHeight : rect.bottom - offsetY;
    } else {
      const rawLeft = props.x - offsetX;
      const rawTop = props.y - offsetY;
      left = rawLeft + menuWidth > width && (rawLeft >= menuWidth || rawLeft > width - rawLeft) ? rawLeft - menuWidth : rawLeft;
      top = rawTop + menuHeight > height && (rawTop >= menuHeight || rawTop > height - rawTop) ? rawTop - menuHeight : rawTop;
    }
    const x = Math.max(0, Math.min(left, width - menuWidth));
    const y = Math.max(0, Math.min(top, height - menuHeight));
    setPosition((old) => old.x === x && old.y === y ? old : { x, y });
  }
  function attach(element: HTMLDivElement) {
    menu = element;
    const previous = doc.activeElement as HTMLElement | null;
    let focusedId: string | undefined;
    const observer = new view.ResizeObserver(place);
    observer.observe(element);
    if (anchor) observer.observe(anchor);
    const onFocus = (event: FocusEvent) => {
      const target = event.target as HTMLElement;
      if (element.contains(target)) {
        focusedId = target.dataset.menuId;
      } else if (target !== anchor && !target.closest(".rvis-dialog-overlay")) {
        props.close();
      }
    };
    if (anchor) doc.addEventListener("scroll", place, true);
    view.addEventListener("blur", props.close);
    view.addEventListener("pagehide", props.close);
    doc.addEventListener("focusin", onFocus);
    createEffect(() => {
      const entries = items();
      if (!entries.length) return;
      place();
      // A live action can move, disappear or become disabled while the menu is open.
      // Don't take focus back while contextual help is reading this menu.
      queueMicrotask(() => {
        if (!element.isConnected || items() !== entries) return;
        const current = doc.activeElement;
        if (!element.contains(current) && current !== previous && current !== doc.body && current !== anchor) return;
        if (current !== element && element.contains(current) && !current?.matches(":disabled")) return;
        const rows = element.querySelectorAll<HTMLButtonElement>(enabledSelector);
        if (focusedId) {
          for (const row of rows) {
            if (row.dataset.menuId === focusedId) return row.focus();
          }
        }
        (rows[0] ?? element).focus();
      });
    });
    onCleanup(() => {
      observer.disconnect();
      if (anchor) doc.removeEventListener("scroll", place, true);
      view.removeEventListener("blur", props.close);
      view.removeEventListener("pagehide", props.close);
      doc.removeEventListener("focusin", onFocus);
      if (element.contains(doc.activeElement) || doc.activeElement === doc.body) {
        const restore = previous?.isConnected && previous !== doc.body &&
            previous.ownerDocument === doc ? previous : anchor;
        restore?.focus({ preventScroll: true });
      }
    });
  }

  function navigate(event: KeyboardEvent) {
    event.stopPropagation();
    if (!isPlainKeyboardShortcut(event, true)) return;
    const key = event.key;
    if (key === "Escape" || key === "Tab") {
      if (key === "Escape") event.preventDefault();
      if (!event.repeat) props.close();
      return;
    }
    if (key !== "ArrowDown" && key !== "ArrowUp" && key !== "Home" && key !== "End") return;
    event.preventDefault();
    const items = menu.querySelectorAll<HTMLButtonElement>(enabledSelector);
    if (!items.length) return;
    const current = Array.prototype.indexOf.call(items, doc.activeElement);
    if (key === "Home" || key === "End" || current < 0) {
      items[key === "Home" || key === "ArrowDown" ? 0 : items.length - 1].focus();
    } else {
      const step = key === "ArrowDown" ? 1 : -1;
      items[(current + step + items.length) % items.length].focus();
    }
  }

  return (
    <Show when={items().length}>
      <Portal mount={doc.body}>
        <div
          class="wb-context-overlay"
          ref={(element) => fitOverlay(element, place)}
          onPointerDown={(event) => {
            if (event.target !== event.currentTarget) return;
            event.stopPropagation();
            event.preventDefault();
            props.close();
          }}
          onContextMenu={(event) => event.preventDefault()}
        >
          <div
            ref={attach}
            class="workbench-menu wb-context-menu"
            role="menu"
            aria-label={props.label || anchor?.getAttribute("aria-label") || anchor?.title || t("Actions")}
            tabIndex={-1}
            style={{ left: position().x + "px", top: position().y + "px" }}
            onKeyDown={navigate}
          >
            <MenuItems items={items()} close={props.close} invokeAction={props.invokeAction} />
          </div>
        </div>
      </Portal>
    </Show>
  );
}
