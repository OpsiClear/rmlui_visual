import { createEffect, createMemo, createRoot, createSignal, on } from "solid-js";
import { stripIcons } from "../icons/iconNames.ts";
import {
  type ActionRecorder,
  type ActionStoryCatalog,
  type ActionStoryProgress,
  actionStorySentence,
  type ActionStoryStep,
} from "./actionStories.ts";
import { capitalize, t } from "./locale.ts";
import type { ActionPresentation, CollectionRow, QuickPickItem } from "./types.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";

export interface StoryGuideOptions {
  stories: ActionRecorder & { readonly catalog: ActionStoryCatalog };
  store: Pick<WorkbenchStore, "contextKeys" | "describeAction">;
  /** CSS colors of a finished step's check mark and of the run row's icon. Read for every list of rows. */
  colors: () => { done: string; action: string };
  /** Why an interaction cannot be done on this host, such as in an exported page. */
  unavailable?: (action: string) => string | undefined;
  /** Receives text for screen readers when a step of the open story is done. */
  announce?: (text: string) => void;
  /** Called when `rows` returns something else than before. */
  onChange: () => void;
}

/** The story catalog as picker items, and the open story as the rows of one tree. */
export interface StoryGuide {
  /** The host's stories, for a grouped quick pick. */
  items(): QuickPickItem[];
  /** Follow a story and show its steps. */
  open(story: string): void;
  /** Follow nothing. The story keeps its progress. */
  close(): void;
  story(): string | undefined;
  /** Empty while no story is open. */
  rows(): CollectionRow[];
  /** Handle a click on a row. Returns the command to run, if the row starts one. */
  select(row: string): string | undefined;
  /** The row to focus after `open`. */
  focusRow(): string | undefined;
  dispose(): void;
}

function joined(...parts: (string | false | undefined)[]) {
  return parts.filter(Boolean).join(" · ");
}

export function createStoryGuide(options: StoryGuideOptions): StoryGuide {
  const { stories, store, colors, unavailable, announce, onChange } = options;
  const { catalog } = stories;
  const [version, setVersion] = createSignal(0);
  let folded = false;
  /** The step the user opened by hand. */
  let picked: number | undefined;
  /** What the user has seen of the open story. None right after it was opened or started over. */
  let shown: ActionStoryProgress | undefined;

  const findStory = (id: string) => catalog.stories.find((story) => story.id === id)!;
  const findProgress = (id: string) => stories.progress().find(({ story }) => story === id)!;

  function actionTitle(id: string) {
    return store.describeAction(id)?.definition.title ?? catalog.interactions.find((entry) => entry.id === id)!.title;
  }

  function stepTitle({ title, actions }: ActionStoryStep) {
    return stripIcons(t(title ?? actionTitle(actions[0])));
  }

  function progressText({ state, steps }: ActionStoryProgress) {
    if (state === "completed") return t("Completed");
    return state === "active" &&
      t("{count} of {total} done", { count: steps.filter((step) => step === "met").length, total: steps.length });
  }

  /** Whether something has to happen before the story can start. A completed one has that behind it. */
  function unprepared({ story, state }: ActionStoryProgress) {
    return state !== "completed" && !stories.available(story);
  }

  function nextStep({ steps, current }: ActionStoryProgress) {
    return picked !== undefined && steps[picked] !== "met" ? picked : current;
  }

  /** The first command of the step that can run from here, or else why none of its actions is possible now. */
  function control({ actions, triggers }: ActionStoryStep): { command?: ActionPresentation; blocked?: string } {
    let possible = false;
    let blocked = "";
    for (const id of actions) {
      const command = store.describeAction(id);
      const reason = !command ? unavailable?.(id) : command.status.enabled ? undefined : command.status.disabledReason ?? "";
      if (reason !== undefined) {
        blocked ||= t(reason);
        continue;
      }
      possible = true;
      // Without a place in a menu or the palette, a command needs the element it acts on.
      if (command?.definition.placements.length && triggers.includes("click")) return { command };
    }
    return possible ? {} : { blocked };
  }

  function openStep() {
    const id = stories.followed();
    if (id === undefined) return;
    const story = findStory(id);
    const progress = findProgress(id);
    const index = picked ?? progress.current;
    const instruct = !!story.given && (story.when ? unprepared(progress) : progress.state === "idle");
    return { story, progress, index, step: index === undefined ? undefined : story.steps[index], instruct };
  }

  function rows(): CollectionRow[] {
    version();
    const open = openStep();
    if (!open) return [];
    const { story, progress, index, instruct } = open;
    const next = nextStep(progress);
    const list: CollectionRow[] = [{
      id: "story",
      depth: 0,
      expanded: !folded,
      icon: "$(school)",
      title: folded ? capitalize(t(story.want)) : actionStorySentence(story),
      detail: joined(
        progressText(progress),
        folded && next !== undefined && t("Next: {step}", { step: stepTitle(story.steps[next]) }),
      ),
      layout: "Wrapped",
    }];
    if (folded) return list;
    const { done, action } = colors();
    const child = { parent: "story", depth: 1 };
    if (instruct) {
      list.push({
        ...child, id: "story:given", icon: "$(info)", layout: "Wrapped",
        title: t("Before you start: {given}", { given: t(story.given!) }),
      });
    }
    for (const [i, step] of story.steps.entries()) {
      const met = progress.steps[i] === "met";
      const row: CollectionRow = {
        ...child, id: `story:step:${i}`, title: stepTitle(step), layout: "Wrapped",
        icon: met ? "$(check_circle)" : "$(radio_button_unchecked)",
        iconLabel: met ? t("Done") : t("Not done"),
        color: met ? done : undefined,
      };
      list.push(row);
      if (i !== index) continue;
      const { command, blocked } = control(step);
      row.detail = joined(
        step.optional && t("Optional"),
        t(step.result),
        !met && blocked !== undefined &&
          (blocked ? t("Not available yet: {reason}", { reason: blocked }) : t("Not available yet")),
      );
      if (!command) continue;
      const { title, category, shortcut } = command.definition;
      list.push({
        id: "story:run", parent: row.id, depth: 2, icon: "$(play_arrow)", color: action,
        title: joined(category && t(category), stripIcons(t(title))), detail: shortcut,
      });
    }
    if (progress.steps.includes("met")) {
      list.push({ ...child, id: "story:restart", icon: "$(restart_alt)", title: t("Start over") });
    }
    list.push({ ...child, id: "story:close", icon: "$(close)", title: t("Close story") });
    return list;
  }

  function items(): QuickPickItem[] {
    const followed = stories.followed();
    return stories.progress().map((progress) => {
      const { id, group, role, want, given, keywords, steps } = findStory(progress.story);
      const title = t(want);
      const words = new Set<string>();
      for (const text of [
        keywords, group, ...steps.flatMap((step) => [step.title, ...step.actions.map(actionTitle)]),
      ]) {
        if (text) words.add(text).add(t(text));
      }
      return {
        id: `story:${id}`,
        title: capitalize(title),
        alias: title === want ? undefined : want,
        category: group && t(group),
        keywords: [...words].join(" "),
        checked: id === followed,
        detail: unprepared(progress)
          ? t("Before you start: {given}", { given: t(given!) })
          : joined(capitalize(t(role)), progressText(progress)),
      };
    });
  }

  function reset() {
    folded = false;
    picked = shown = undefined;
  }

  function advance(before: ActionStoryProgress, now: ActionStoryProgress) {
    const done = now.steps.findLastIndex((state, step) => state === "met" && before.steps[step] !== "met");
    if (done < 0) return;
    // A step opened to be read gives way to progress. Otherwise the pane would skip the steps before it.
    picked = undefined;
    if (before.state === "completed") return;
    if (now.state === "completed") return announce?.(t("User story completed"));
    const { steps } = findStory(now.story);
    announce?.(t("Done: {step}. Next: {next}", {
      step: stepTitle(steps[done]), next: stepTitle(steps[nextStep(now)!]),
    }));
  }

  const unsubscribe = stories.subscribe(() => {
    const id = stories.followed();
    if (shown?.story !== id) reset();
    const now = id === undefined ? undefined : findProgress(id);
    // What already holds when a story opens is no news.
    if (shown && now) advance(shown, now);
    shown = now;
    setVersion((value) => value + 1);
  });

  function open(id: string) {
    reset();
    stories.follow(id);
  }

  function select(row: string): string | undefined {
    const current = openStep();
    if (!current) return;
    if (row === "story:run") return current.step && control(current.step).command?.definition.id;
    if (row === "story:close") return void stories.follow();
    if (row === "story:restart") {
      reset();
      return void stories.restart(current.story.id);
    }
    const step = /^story:step:(\d+)$/.exec(row);
    if (step) picked = Number(step[1]);
    else if (row === "story") folded = !folded;
    setVersion((value) => value + 1);
  }

  function focusRow() {
    const current = openStep();
    if (!current) return;
    if (folded || (!current.instruct && current.index === undefined)) return "story";
    return current.instruct ? "story:given" : `story:step:${current.index}`;
  }

  // Commands, the context and the language change without the recorder. A story's condition does not track its keys.
  const stop = createRoot((dispose) => {
    const text = createMemo(() => {
      store.contextKeys();
      return JSON.stringify(rows());
    });
    createEffect(on(text, onChange, { defer: true }));
    return dispose;
  });

  return {
    items,
    open,
    close: () => stories.follow(),
    story: stories.followed,
    rows,
    select,
    focusRow,
    dispose() {
      unsubscribe();
      stop();
    },
  };
}
