import {
  createEffect,
  createMemo,
  createSelector,
  createUniqueId,
  For,
  on,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { Portal } from "solid-js/web";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { suspendEditorWindows } from "../editorDocuments.ts";
import { language, t } from "../locale.ts";
import { restoreWorkbenchFocus } from "../ui/focusRecovery.ts";
import { acquireModalInert } from "../ui/modalInert.ts";
import { quickPickActions, type QuickPickPrefix } from "../quickPickProviders.ts";
import type { QuickPickMatchRange } from "../types.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { shortcutHint } from "../ui/common.tsx";
import { toolHint } from "../ui/HoverTooltip.tsx";

function HighlightedText(
  props: { text: string; matches: readonly QuickPickMatchRange[] },
) {
  // A match can bisect an icon token. Interpret the intact label as native does.
  if (props.text.includes("$(")) return <IconLabel text={props.text} />;
  if (!props.matches.length) return props.text;
  const parts = createMemo(() => {
    const output: { text: string; matched: boolean }[] = [];
    let cursor = 0;
    for (const { start, end } of props.matches) {
      if (start > cursor) {
        output.push({ text: props.text.slice(cursor, start), matched: false });
      }
      output.push({ text: props.text.slice(start, end), matched: true });
      cursor = end;
    }
    if (cursor < props.text.length) {
      output.push({ text: props.text.slice(cursor), matched: false });
    }
    return output;
  });
  return (
    <For each={parts()}>
      {(part) => (
        <Show when={part.matched} fallback={part.text}>
          <span class="workbench-quick-pick-match">{part.text}</span>
        </Show>
      )}
    </For>
  );
}

function QuickPickDialog(props: { store: WorkbenchStore }) {
  const picker = () => props.store.quickPick();
  const menu = createMemo(() => picker()?.prompt.presentation === "Menu");
  const commands = createMemo(() => picker()?.prefix === ">");
  const providers = createMemo(() => picker()?.prefix !== undefined);
  const providerRows = createMemo(() => providers() ? picker()?.results : undefined);
  const help = () => picker()?.prefix === "?";
  const cue = createMemo(() => {
    const current = picker();
    if (!current?.prefix) return t("Type ? to see search providers");
    if (current.prefix === "?") return t("Search providers · Enter to switch");
    return t("{search} · Backspace for Quick Open", { search: current.prompt.placeholder });
  });
  const id = createUniqueId();
  const isSelected = createSelector(() => picker()?.selectedIndex);
  const isMarked = createSelector(
    () => picker()?.marked,
    (itemId: string, markedSet) => markedSet?.has(itemId) ?? false,
  );
  const activeId = () => {
    const index = picker()?.selectedIndex;
    return index == null ? undefined : `${id}-${index}`;
  };
  let backdrop!: HTMLDivElement;
  let input!: HTMLInputElement;
  let results!: HTMLDivElement;
  let footer: HTMLDivElement | undefined;
  const multi = () => !!picker()?.prompt.onAcceptMany;
  const count = () => picker()?.marked?.size ?? 0;
  const showFooter = createMemo(() => providers() && !!(picker()?.error || multi() || picker()?.prompt.onAcceptSide));
  const canSelect = (id: string) => picker()?.prompt.canSelect?.(id) !== false;
  const selectedItem = () => {
    const current = picker();
    return current?.selectedIndex == null ? undefined : current.prompt.items[current.selectedIndex];
  };
  function switchMode(prefix: QuickPickPrefix) {
    props.store.switchQuickPick(prefix);
    input.focus();
    input.setSelectionRange(input.value.length, input.value.length);
  }
  let dismissed = false;
  function dismiss() {
    dismissed = true;
    props.store.dismissQuickPick();
  }

  onMount(() => {
    const doc = backdrop.ownerDocument;
    const previous = doc.activeElement;
    const releaseInert = acquireModalInert(doc);
    onCleanup(releaseInert);
    const resumeEditors = suspendEditorWindows(props.store);
    createEffect(() => {
      if (menu()) results.focus();
      else {
        input.focus();
        input.setSelectionRange(input.value.length, input.value.length);
      }
    });
    // A software keyboard or pinch zoom can shrink the visible viewport
    // without changing the layout viewport used by fixed-position elements.
    const viewport = doc.defaultView?.visualViewport;
    if (viewport) {
      const fit = () => {
        backdrop.style.left = `${viewport.offsetLeft}px`;
        backdrop.style.setProperty("--quick-pick-viewport-top", `${viewport.offsetTop}px`);
        backdrop.style.width = `${viewport.width}px`;
        backdrop.style.setProperty("--quick-pick-viewport-height", `${viewport.height}px`);
      };
      fit();
      viewport.addEventListener("resize", fit);
      viewport.addEventListener("scroll", fit);
      onCleanup(() => {
        viewport.removeEventListener("resize", fit);
        viewport.removeEventListener("scroll", fit);
      });
    }
    const observer = new ResizeObserver(revealSelection);
    observer.observe(results);
    onCleanup(() => observer.disconnect());
    onCleanup(() => {
      releaseInert();
      const restore = !props.store.dialog()?.open &&
        (backdrop.contains(doc.activeElement) || doc.activeElement === doc.body);
      if (resumeEditors?.(restore && dismissed)) return;
      if (restore) {
        if (previous instanceof HTMLElement && previous.isConnected && !previous.closest("[inert]")) {
          previous.focus({ preventScroll: true });
        } else {
          restoreWorkbenchFocus(previous, doc);
        }
        queueMicrotask(() => {
          queueMicrotask(() => {
            if (doc.activeElement === doc.body) restoreWorkbenchFocus(previous, doc);
          });
        });
      }
    });
  });
  createEffect((previous: number | undefined) => {
    const version = commands() ? props.store.actionsVersion() : undefined;
    if (version !== undefined && previous !== undefined && version !== previous) props.store.refreshQuickPick();
    return version;
  });
  createEffect(on(language, () => props.store.refreshQuickPick(), { defer: true }));

  // Fit whole rows from the top, counting their headings, wrapped labels and explanations.
  // The keyboard and wheel still scroll the entire list, including any oversized row.
  function fitProviderRows() {
    results.style.removeProperty("max-height");
    results.style.removeProperty("--quick-pick-scroll-lane");
    if (results.scrollHeight <= results.clientHeight) return;
    // Overlay scrollbars do not reduce clientWidth. Keep the shortcut and
    // selection edge out from under the track even on those platforms.
    if (results.offsetWidth === results.clientWidth) {
      results.style.setProperty("--quick-pick-scroll-lane", "var(--size-scrollbar)");
    }
    const available = results.getBoundingClientRect().height;
    const top = results.firstElementChild!.getBoundingClientRect().top;
    let height = 0;
    for (let row = results.firstElementChild; row; row = row.nextElementSibling) {
      if (!row.hasAttribute("data-option-index")) continue;
      const rect = row.getBoundingClientRect();
      const bottom = rect.bottom - top;
      if (bottom > available) {
        if (height >= rect.height) results.style.maxHeight = `${height}px`;
        break;
      }
      height = bottom;
    }
  }
  createEffect(() => {
    if (!providers()) return;
    const observer = new ResizeObserver(fitProviderRows);
    observer.observe(backdrop);
    observer.observe(input);
    if (showFooter() && footer) observer.observe(footer);
    onCleanup(() => {
      observer.disconnect();
      results.style.removeProperty("max-height");
      results.style.removeProperty("--quick-pick-scroll-lane");
    });
  });
  createEffect(() => {
    if (providerRows()) fitProviderRows();
  });

  function revealSelection() {
    const index = picker()?.selectedIndex;
    if (index != null) {
      if (picker()?.results[0].index === index) results.scrollTop = 0;
      results.querySelector(`[data-option-index="${index}"]`)?.scrollIntoView({
        block: "nearest",
      });
    } else {
      results.scrollTop = 0;
    }
  }
  createEffect(revealSelection);

  let typePrefix = "";
  let lastTypeMs = 0;

  const onKeyDown = (event: KeyboardEvent) => {
    if (event.isComposing) return;
    const ctrl = event.ctrlKey || event.metaKey;
    if (providers() && (ctrl || event.altKey || /^F\d+$/.test(event.key))) {
      for (const [prefix, id] of Object.entries(quickPickActions)) {
        const action = props.store.describeAction(id);
        if (!action?.status.enabled || !props.store.preferences.matches(id, event, action.definition.shortcut)) continue;
        event.preventDefault();
        event.stopPropagation();
        switchMode(prefix as QuickPickPrefix);
        return;
      }
    }
    if (event.target !== input && !menu() && (event.key === " " || event.key === "Enter")) return;
    switch (event.key) {
      case "Backspace":
        if (event.target !== input || !picker()?.prefix || input.value !== picker()?.prefix ||
          input.selectionEnd !== input.value.length) return;
        switchMode("");
        break;
      case "ArrowDown":
      case "ArrowUp":
        if (providers()) input.focus();
        props.store.navigateQuickPick(event.key === "ArrowDown" ? 1 : -1);
        break;
      case "PageUp":
      case "PageDown": {
        const current = picker();
        if (current?.selectedIndex == null) break;
        if (providers()) input.focus();
        const down = event.key === "PageDown";
        const active = results.querySelector<HTMLElement>(`[data-option-index="${current.selectedIndex}"]`)!;
        const edge = active.offsetTop + (down ? results.clientHeight : -results.clientHeight);
        const sibling = down ? "nextElementSibling" : "previousElementSibling";
        let target = active;
        for (let row = active[sibling]; row; row = row[sibling]) {
          if (row.getAttribute("aria-disabled") !== "false") continue;
          target = row as HTMLElement;
          if (down ? target.offsetTop >= edge : target.offsetTop <= edge) break;
        }
        props.store.navigateQuickPick({ index: Number(target.dataset.optionIndex) });
        break;
      }
      case "Home":
      case "End":
        if (!menu() && (!ctrl || event.shiftKey || event.altKey)) return;
        if (providers()) input.focus();
        props.store.navigateQuickPick(event.key === "Home" ? "first" : "last");
        break;
      case " ":
        if (menu()) props.store.acceptQuickPick();
        else if (ctrl && multi()) props.store.toggleQuickPickMark();
        else return;
        break;
      case "Enter":
        props.store.acceptQuickPick(undefined, ctrl && picker()?.prefix === "");
        break;
      case "Escape":
        dismiss();
        break;
      case "Tab": {
        const stops: HTMLElement[] = menu()
          ? [results, ...backdrop.querySelectorAll<HTMLButtonElement>("button:enabled")]
          : [input, ...backdrop.querySelectorAll<HTMLButtonElement>("button:enabled")];
        const index = stops.indexOf(event.target as HTMLElement);
        stops[(index + (event.shiftKey ? -1 : 1) + stops.length) % stops.length].focus();
        break;
      }
      default: {
        if (!menu() || ctrl || event.altKey || event.key.length !== 1 || event.key === " ") return;
        const rows = picker()?.results ?? [];
        if (!rows.length) return;
        const letter = event.key.toLocaleLowerCase();
        const current = picker()?.selectedIndex;
        const currentPos = current === undefined || current === null
          ? -1
          : rows.findIndex((row) => row.index === current);
        const extend = typePrefix && typePrefix !== letter && event.timeStamp - lastTypeMs < 700;
        const find = (query: string, offset: number) => {
          const start = currentPos < 0 ? 0 : currentPos + offset;
          for (let i = 0; i < rows.length; i++) {
            const idx = (start + i) % rows.length;
            if (rows[idx].item.enabled === false) continue;
            const label = accessibleIconName(rows[idx].item.title).toLocaleLowerCase();
            if (label.startsWith(query)) return rows[idx].index;
          }
          return undefined;
        };
        const next = extend ? find(typePrefix + letter, 0) : undefined;
        typePrefix = next !== undefined ? typePrefix + letter : letter;
        lastTypeMs = event.timeStamp;
        const matched = next ?? find(letter, 1);
        if (matched !== undefined) props.store.navigateQuickPick({ index: matched });
        break;
      }
    }
    event.preventDefault();
    event.stopPropagation();
  };

  return (
    <div
      ref={backdrop}
      class="workbench-quick-pick-backdrop"
      classList={{
        "workbench-quick-pick-backdrop--top-providers": providers() && props.store.preferences.values().quickInput === "top",
        "workbench-quick-pick-backdrop--center": !menu() &&
          props.store.preferences.values().quickInput === "center",
      }}
      onPointerDown={(event) => {
        if (event.target === event.currentTarget) {
          event.preventDefault();
          dismiss();
        }
      }}
    >
      <section
        role="dialog"
        aria-modal="true"
        aria-label={picker()?.prompt.title ?? picker()?.prompt.placeholder}
        class="workbench-quick-pick"
        classList={{ "workbench-menu": menu(), "workbench-quick-pick-providers": providers() }}
        onKeyDown={onKeyDown}
        onMouseDown={(event) => {
          if (event.target !== input) event.preventDefault();
        }}
      >
        <div class="workbench-quick-pick-field" hidden={menu()}>
          <input
            ref={input}
            class="workbench-quick-pick-input"
            type="text"
            hidden={menu()}
            autocomplete="off"
            spellcheck={false}
            role="combobox"
            aria-label={picker()?.prompt.placeholder}
            aria-describedby={showFooter() ? `${id}-status` : providers() ? `${id}-hint` : undefined}
            aria-expanded="true"
            aria-autocomplete="list"
            aria-controls={id}
            aria-activedescendant={activeId()}
            placeholder={picker()?.prompt.placeholder}
            value={picker()?.query ?? ""}
            onInput={(event) => props.store.setQuickPickQuery(event.currentTarget.value, "input")}
          />
          <Show when={providers()}>
            <span
              id={`${id}-hint`}
              class="workbench-quick-pick-hint"
              hidden={!picker()?.prefix || picker()?.query !== picker()?.prefix}
            >{cue()}</span>
            <button
              type="button"
              class="workbench-icon-button workbench-quick-pick-help"
              aria-label={t("Quick Open Help")}
              aria-pressed={help()}
              title={help() ? t("Back to Quick Open") : t("Quick Open Help")}
              onClick={() => switchMode(help() ? "" : "?")}
            >?</button>
          </Show>
        </div>
        <div
          ref={results}
          id={id}
          class="workbench-quick-pick-results"
          role={menu() ? "menu" : "listbox"}
          aria-multiselectable={multi() ? true : undefined}
          tabIndex={menu() ? -1 : undefined}
          aria-activedescendant={menu() ? activeId() : undefined}
          aria-label={menu() ? picker()?.prompt.placeholder : t("Results")}
        >
          <For
            each={picker()?.results}
            fallback={
              <div class="workbench-quick-pick-empty" role="status">
                {picker()?.prompt.empty}
              </div>
            }
          >
            {(result, position) => {
              const selected = () => isSelected(result.index);
              const markable = () => multi() && canSelect(result.item.id);
              const marked = () => isMarked(result.item.id);
              const { category } = result.item;
              const detail = () => {
                const { disabledReason, detail: description } = result.item;
                return disabledReason && description && disabledReason !== description
                  ? `${disabledReason} · ${description}`
                  : disabledReason || description;
              };
              const current = picker()!;
              const previous = current.results[position() - 1]?.item;
              const groups = current.prompt.priorityGroups;
              const grouped = groups && (current.results[0].item.priority ?? 0) > 0;
              const recent = (result.item.priority ?? 0) > 0;
              const groupId = grouped ? `${id}-group-${recent ? 0 : 1}` : undefined;
              // Ranking tears the categories apart, so typing puts them back in front of the titles.
              const byCategory = current.prompt.grouped && !menu();
              const headed = byCategory && !current.query.trim();
              const separator = groups
                ? grouped && (!previous || recent !== ((previous.priority ?? 0) > 0))
                : byCategory
                ? headed && category && category !== previous?.category
                : category && previous?.category && category !== previous.category;
              return (
                <>
                  <Show when={separator}>
                    <div
                      id={groupId}
                      class={menu()
                        ? "workbench-menu-separator"
                        : "workbench-quick-pick-separator"}
                      classList={{ "workbench-quick-pick-heading": !!(grouped || headed) }}
                      role={menu() ? "separator" : "presentation"}
                    >
                      {menu() ? null : groups ? groups[recent ? 0 : 1] : category}
                    </div>
                  </Show>
                  <div
                    class="workbench-quick-pick-row"
                    role={!menu()
                      ? "option"
                      : result.item.checked == null
                      ? "menuitem"
                      : "menuitemcheckbox"}
                    id={`${id}-${result.index}`}
                    data-option-index={result.index}
                    aria-describedby={groupId}
                    aria-description={headed ? category : undefined}
                    classList={{ selected: selected() }}
                    aria-selected={menu() ? undefined : multi() ? marked() : selected()}
                    aria-checked={menu() ? result.item.checked : !multi() && result.item.checked ? true : undefined}
                    aria-disabled={result.item.enabled === false}
                    onMouseMove={() => {
                      if (menu() && !selected() && result.item.enabled !== false) {
                        props.store.navigateQuickPick({ index: result.index });
                      }
                    }}
                    onClick={(event) => {
                      if (result.item.enabled === false || picker()?.results[position()] !== result) return;
                      if (markable() && (count() || event.ctrlKey || event.metaKey ||
                        (event.target as Element).closest(".workbench-quick-pick-mark"))) {
                        props.store.toggleQuickPickMark(result.index);
                      } else props.store.acceptQuickPick(result.index);
                    }}
                  >
                    <div class="workbench-quick-pick-caption">
                      <Show when={markable()}>
                        <span class="workbench-quick-pick-mark" aria-hidden="true">
                          <Show when={marked()}><WorkbenchIcon name="check" /></Show>
                        </span>
                      </Show>
                      <Show when={menu() || result.item.checked}>
                        <span class="workbench-menu-check">
                          <Show when={result.item.checked}>
                            <WorkbenchIcon name="check" aria-label={multi() ? t("Current") : undefined} />
                          </Show>
                        </span>
                      </Show>
                      <span class="workbench-quick-pick-label">
                        <Show when={!menu() && !headed && result.item.category}>
                          {(name) => (
                            <span class="workbench-quick-pick-category">
                              <HighlightedText
                                text={name()}
                                matches={result.categoryMatches}
                              />
                              {" · "}
                            </span>
                          )}
                        </Show>
                        <HighlightedText
                          text={result.item.title}
                          matches={result.titleMatches}
                        />
                      </span>
                      <Show when={result.item.shortcut} keyed>{shortcutHint}</Show>
                    </div>
                    <Show when={detail()}>
                      <span class="workbench-quick-pick-detail">{detail()}</span>
                    </Show>
                  </div>
                </>
              );
            }}
          </For>
        </div>
        <Show when={showFooter()}>
          <div class="workbench-quick-pick-footer" ref={footer}>
            <span id={`${id}-status`} role="status">
              {picker()?.error || (count()
                ? t("{count} selected · Enter to open", { count: count() })
                : multi() ? t("Ctrl+Space to select across searches")
                : t("Ctrl+Enter to open to the side"))}
            </span>
            <Show when={count() > 0}>
              <button type="button" onClick={() => props.store.acceptQuickPick()}>{t("Open Selected")}</button>
              <button
                type="button"
                aria-label={t("Clear Selection")}
                title={t("Clear Selection")}
                onClick={() => {
                  props.store.clearQuickPickMarks();
                  input.focus();
                }}
              >
                <WorkbenchIcon name="close" />
              </button>
            </Show>
            <Show when={picker()?.prompt.onAcceptSide}>
              <button
                type="button"
                aria-label={t("Open to the Side")}
                title={toolHint(t("Open to the Side"), "Ctrl+Enter")}
                disabled={!selectedItem() || !canSelect(selectedItem()!.id)}
                onClick={() => props.store.acceptQuickPick(undefined, true)}
              >
                <WorkbenchIcon name="splitscreen" />
              </button>
            </Show>
          </div>
        </Show>
      </section>
    </div>
  );
}

export function WorkbenchQuickPick(props: { store: WorkbenchStore }) {
  return (
    <Show when={props.store.quickPick()}>
      <Portal>
        <QuickPickDialog store={props.store} />
      </Portal>
    </Show>
  );
}
