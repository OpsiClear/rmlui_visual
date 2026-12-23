import {
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  onMount,
  Show,
  untrack,
} from "solid-js";
import { activeEditorDocument, suspendEditorWindows } from "../editorDocuments.ts";
import { message, t } from "../locale.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { accessibilityCommands, accessibilityHelp, activeDescendantText } from "./accessibilityHelp.ts";
import {
  type AccessibleNotice,
  type Activities,
  type Cue,
  activityChanges,
  collectionActivity,
  createSignalPlayer,
  jobActivity,
  noticeActivity,
  noticeText,
} from "./accessibilitySignals.ts";
import {
  anchorHover,
  currentHover,
  dismissHover,
  type HoverContent,
  useHoverText,
} from "./HoverTooltip.tsx";
import WorkbenchDialog from "./WorkbenchDialog.tsx";

type Page = { kind: "view" | "help"; text: string } | ({ kind: "hover" } & HoverContent);

function LockedHover(props: { content: HoverContent; read: () => void; button: (el: HTMLButtonElement) => void }) {
  let body!: HTMLDivElement;
  onMount(() => {
    const { anchor } = props.content;
    if (anchor.ownerDocument === body.ownerDocument) {
      anchorHover(anchor, body.closest<HTMLElement>(".rvis-dialog-content")!);
    }
  });
  return (
    <div ref={body} class="workbench-locked-hover">
      <WorkbenchDialog.Description class="workbench-locked-text">
        {props.content.text}
      </WorkbenchDialog.Description>
      <button type="button" ref={props.button} class="wb-view-action" onClick={props.read}>
        {t("Open in Accessible View")}
      </button>
    </div>
  );
}

export function WorkbenchAccessibility(props: {
  store: WorkbenchStore;
  history: readonly AccessibleNotice[];
  notifications: readonly AccessibleNotice[];
  /** Receives the function that puts a text into the polite live region. */
  announcer?: (announce: (text: string) => void) => void;
}) {
  const { store } = props;
  const { preferences } = store;
  const [page, setPage] = createSignal<Page>();
  const locked = createMemo(() => {
    const current = page();
    return current?.kind === "hover" ? current : undefined;
  });
  const hover = useHoverText();
  let recentHover: string | undefined;
  createEffect(() => {
    const text = hover();
    if (text) recentHover = text;
  });

  const audible = createMemo(() => preferences.values().signals);
  const play = createSignalPlayer(audible);
  const jobs = createMemo(() => jobActivity(store.jobs()));
  const collections = createMemo(() => collectionActivity(store.collections()));
  const notices = createMemo(() => noticeActivity(props.notifications));
  const [announcement, setAnnouncement] = createSignal<{ text: string }>();
  props.announcer?.((text) => setAnnouncement({ text }));
  type Sources = Record<"jobs" | "collections" | "notices", Activities>;
  createEffect<Sources | undefined>((previous) => {
    const current = { jobs: jobs(), collections: collections(), notices: notices() };
    // Re-enabling audio or leaving Do Not Disturb must not replay a backlog.
    const { signals, doNotDisturb } = untrack(preferences.values);
    const lines: string[] = [];
    let sound: Cue | undefined;
    for (const key of ["jobs", "collections", "notices"] as const) {
      if (current[key] === previous?.[key]) continue;
      const change = activityChanges(previous?.[key], current[key], signals, doNotDisturb);
      if (sound !== "error" && change.sound) sound = change.sound;
      // Toasts already have live regions.
      if (key !== "notices" && change.announcement) lines.push(change.announcement);
    }
    if (sound) play(sound);
    if (lines.length) setAnnouncement({ text: lines.join("\n") });
    else if (previous && (current.jobs.size < previous.jobs.size || current.collections.size < previous.collections.size)) {
      // A host may retire progress without publishing a terminal row.
      setAnnouncement(undefined);
    }
    return current;
  }, undefined);

  let initialFocus: HTMLButtonElement | HTMLTextAreaElement | undefined;
  let invoker: Element | null;
  let resumeEditors: ((restore: boolean) => boolean) | undefined;
  onCleanup(() => resumeEditors?.(false));
  function focusContent() {
    if (!initialFocus?.isConnected) return;
    initialFocus.focus();
    if (initialFocus instanceof HTMLTextAreaElement) {
      initialFocus.setSelectionRange(0, 0);
      initialFocus.scrollTop = 0;
    }
  }
  function open(next: Page) {
    const switching = !!page();
    if (!switching) {
      const doc = activeEditorDocument(store);
      invoker = doc.activeElement;
      // Quick Input already owns the suspension while its help is open.
      if (!store.quickPick()) resumeEditors = suspendEditorWindows(store);
    }
    setPage(next);
    if (switching) queueMicrotask(focusContent);
  }
  function close() {
    setPage(undefined);
    const restored = resumeEditors?.(true);
    resumeEditors = undefined;
    initialFocus = undefined;
    const previous = invoker;
    invoker = null;
    if (!previous) return;
    if (restored) {
      dismissHover(previous);
      return;
    }
    // A toast may expire while its text is being read.
    queueMicrotask(() => {
      if (page()) return;
      if (!previous.isConnected && previous.closest(".workbench-toast")) {
        document.querySelector<HTMLElement>(".workbench-notification-trigger")?.focus();
      } else if (previous.isConnected && previous.ownerDocument === document &&
        "focus" in previous && typeof previous.focus === "function") {
        if (document.activeElement === document.body) previous.focus({ preventScroll: true });
        dismissHover(previous);
      }
    });
  }

  function read() {
    // A stable snapshot lets a reader move through long text while toasts expire
    // or jobs keep reporting progress. Reopening refreshes the snapshot.
    const lines: string[] = [];
    const target = page() ? invoker : activeEditorDocument(store).activeElement;
    const hint = locked()?.text ?? currentHover(target)?.text;
    if (hint) lines.push(t("Hover: {text}", { text: hint }));
    const activeItem = activeDescendantText(target);
    if (activeItem && activeItem !== hint) lines.push(t("Current item: {item}", { item: activeItem }));
    const dialog = store.dialog();
    if (dialog?.open) lines.push(`${dialog.title}\n${dialog.message}`);
    const visible = props.notifications;
    const currentIds = new Set<string>();
    for (let i = visible.length - 1; i >= 0; i--) {
      lines.push(noticeText(visible[i]));
      currentIds.add(visible[i].id);
    }
    const history = props.history;
    for (let i = history.length - 1; i >= 0; i--) {
      if (!currentIds.has(history[i].id)) lines.push(noticeText(history[i]));
    }
    for (const source of [jobs(), collections()]) {
      for (const item of source.values()) lines.push(item.text);
    }
    if (recentHover && recentHover !== hint) lines.push(t("Recent hover: {text}", { text: recentHover }));
    open({ kind: "view", text: lines.join("\n\n") || t("No messages or hover text to read.") });
  }

  function pageTitle({ kind }: Page) {
    return kind === "hover" ? t("Locked Hover") : kind === "help" ? t("Accessibility Help") : t("Accessible View");
  }
  function readerLabel({ kind }: Page) {
    return kind === "help" ? t("Accessibility help text") : t("Accessible view text");
  }

  const commands = accessibilityCommands;
  const category = message("Accessibility");
  const placement = (order: number) => [{ surface: "menubar.help", group: 1, order }];
  onCleanup(store.registerLocalAction(
    { ...commands.help, category, placements: placement(0) },
    () => open({
      kind: "help",
      text: accessibilityHelp(activeEditorDocument(store).activeElement, preferences.shortcut, audible()),
    }),
  ));
  onCleanup(store.registerLocalAction(
    { ...commands.view, category, placements: placement(1) }, read,
  ));
  onCleanup(store.registerLocalAction(
    { ...commands.hover, category, placements: placement(2) },
    () => {
      const content = currentHover(activeEditorDocument(store).activeElement);
      if (content) open({ kind: "hover", ...content });
    },
    () => {
      const enabled = !page() && !!currentHover(activeEditorDocument(store).activeElement);
      return { enabled, disabledReason: enabled ? undefined : message("Focus a control with hover text first") };
    },
  ));
  onCleanup(store.registerLocalAction(
    {
      id: "local.accessibilitySignals",
      title: message("Toggle Accessibility Signals"),
      category,
      keywords: message("sound mute unmute progress errors"),
      placements: placement(3),
    },
    () => {
      preferences.setEffective("signals", !audible());
      setAnnouncement({ text: audible() ? t("Accessibility signals enabled") : t("Accessibility signals muted") });
    },
    () => ({ checked: audible() }),
  ));

  return (
    <>
      <div class="workbench-activity-announcement" role="status" aria-live="polite" aria-atomic="true">
        <Show when={announcement()} keyed>{(notice) => <span>{notice.text}</span>}</Show>
      </div>
      <Show when={page()}>
        {(current) => (
          <WorkbenchDialog
            open
            size="lg"
            onOpenAutoFocus={(event) => {
              event.preventDefault();
              queueMicrotask(focusContent);
            }}
            onOpenChange={(open) => {
              if (!open) close();
            }}
          >
            <WorkbenchDialog.Header>
              <WorkbenchDialog.Title>
                {pageTitle(current())}
              </WorkbenchDialog.Title>
              <WorkbenchDialog.CloseButton />
            </WorkbenchDialog.Header>
            <WorkbenchDialog.Body>
              <Show
                when={locked()}
                fallback={
                  <div class="workbench-reader">
                    <WorkbenchDialog.Description class="workbench-reader-instructions">
                      {t("Use the arrow keys to read. Shift+Arrow selects text. Escape returns to the previous control.")}
                    </WorkbenchDialog.Description>
                    <textarea
                      ref={(element) => initialFocus = element}
                      aria-label={readerLabel(current())}
                      readOnly
                      value={current().text}
                    />
                  </div>
                }
              >
                {(content) => (
                  <LockedHover
                    content={content()}
                    read={read}
                    button={(element) => initialFocus = element}
                  />
                )}
              </Show>
            </WorkbenchDialog.Body>
          </WorkbenchDialog>
        )}
      </Show>
    </>
  );
}
