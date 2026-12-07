import {
  createEffect,
  createMemo,
  createUniqueId,
  For,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { Portal } from "solid-js/web";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { isEditableKeyboardContext } from "../../utils/keyboardEventUtils.ts";
import type { QuickPickMatchRange } from "../types.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";

function HighlightedText(
  props: { text: string; matches: readonly QuickPickMatchRange[] },
) {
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
  const id = createUniqueId();
  let input!: HTMLInputElement;
  let results!: HTMLDivElement;

  onMount(() => {
    const previous = document.activeElement;
    input.focus();
    onCleanup(() => {
      if (
        previous instanceof HTMLElement &&
        (document.activeElement === input ||
          document.activeElement === document.body)
      ) {
        previous.focus();
      }
    });
  });
  createEffect(() => {
    const index = picker()?.selectedIndex;
    if (index != null) {
      results.querySelector(`[data-option-index="${index}"]`)?.scrollIntoView({
        block: "nearest",
      });
    }
  });

  const onKeyDown = (event: KeyboardEvent) => {
    if (event.isComposing) return;
    switch (event.key) {
      case "ArrowDown":
        props.store.navigateQuickPick(1);
        break;
      case "ArrowUp":
        props.store.navigateQuickPick(-1);
        break;
      case "Enter":
        props.store.acceptQuickPick();
        break;
      case "Escape":
        props.store.dismissQuickPick();
        break;
      case "Tab":
        break;
      default:
        return;
    }
    event.preventDefault();
    event.stopPropagation();
  };

  return (
    <div
      class="workbench-quick-pick-backdrop"
      onPointerDown={(event) => {
        if (event.target === event.currentTarget) {
          props.store
            .dismissQuickPick();
        }
      }}
    >
      <section
        role="dialog"
        aria-modal="true"
        aria-label={picker()?.prompt.title ?? picker()?.prompt.placeholder}
        class="workbench-quick-pick"
        onKeyDown={onKeyDown}
      >
        <input
          ref={input}
          class="workbench-quick-pick-input"
          type="text"
          role="combobox"
          aria-label={picker()?.prompt.placeholder}
          aria-expanded="true"
          aria-autocomplete="list"
          aria-controls={id}
          aria-activedescendant={picker()?.selectedIndex != null
            ? `${id}-${picker()?.selectedIndex}`
            : undefined}
          placeholder={picker()?.prompt.placeholder}
          value={picker()?.query ?? ""}
          onInput={(event) =>
            props.store.setQuickPickQuery(event.currentTarget.value)}
        />
        <div
          ref={results}
          id={id}
          class="workbench-quick-pick-results"
          role="listbox"
          aria-label="Results"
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
              const selected = () => picker()?.selectedIndex === result.index;
              const detail = () =>
                [result.item.disabledReason, result.item.detail].filter(Boolean)
                  .join(" · ");
              return (
                <>
                  <Show
                    when={result.item.category &&
                      result.item.category !==
                        picker()?.results[position() - 1]?.item.category}
                  >
                    <div
                      class="workbench-quick-pick-separator"
                      role="presentation"
                    >
                      <HighlightedText
                        text={result.item.category!}
                        matches={result.categoryMatches}
                      />
                    </div>
                  </Show>
                  <div
                    class="workbench-quick-pick-row"
                    role="option"
                    id={`${id}-${result.index}`}
                    data-option-index={result.index}
                    classList={{
                      selected: selected(),
                      "has-detail": !!detail(),
                    }}
                    aria-selected={selected()}
                    aria-disabled={result.item.enabled === false}
                    onMouseDown={(event) => event.preventDefault()}
                    onClick={() => props.store.acceptQuickPick(result.index)}
                  >
                    <div class="workbench-quick-pick-caption">
                      <Show when={result.item.checked}>
                        <WorkbenchIcon name="check" />
                      </Show>
                      <span class="workbench-quick-pick-label">
                        <HighlightedText
                          text={result.item.title}
                          matches={result.titleMatches}
                        />
                      </span>
                      <Show when={result.item.shortcut}>
                        <kbd class="workbench-keybinding-chip">
                          {result.item.shortcut}
                        </kbd>
                      </Show>
                    </div>
                    <Show when={detail()}>
                      <span
                        class="workbench-quick-pick-detail"
                        title={detail()}
                      >
                        {detail()}
                      </span>
                    </Show>
                  </div>
                </>
              );
            }}
          </For>
        </div>
      </section>
    </div>
  );
}

export function WorkbenchQuickPick(props: { store: WorkbenchStore }) {
  onMount(() => {
    const keydown = (event: KeyboardEvent) => {
      if (
        event.defaultPrevented || event.repeat || event.isComposing ||
        props.store.quickPick()
      ) return;
      if (
        event.key !== "F1" &&
        !(event.ctrlKey && event.shiftKey && event.code === "KeyP")
      ) return;
      if (
        isEditableKeyboardContext({
          activeElement: document.activeElement as HTMLElement | null,
          target: event.target as HTMLElement | null,
        })
      ) return;
      if (props.store.invokeAction("workbench.action.showCommands")) {
        event.preventDefault();
      }
    };
    globalThis.addEventListener("keydown", keydown);
    onCleanup(() => globalThis.removeEventListener("keydown", keydown));
  });

  return (
    <Show when={props.store.quickPick()}>
      <Portal>
        <QuickPickDialog store={props.store} />
      </Portal>
    </Show>
  );
}
