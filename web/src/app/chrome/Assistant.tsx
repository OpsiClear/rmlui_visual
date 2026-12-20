import {
  type Accessor,
  createEffect,
  createMemo,
  createSignal,
  For,
  Index,
  on,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { InspectorChoice } from "../../modules/scene/CollectionInspector.tsx";
import {
  AGENT_MAX_IMAGE_BYTES,
  AGENT_MAX_IMAGES,
  AGENT_MAX_TEXT_BYTES,
  type AgentAccess,
  type AgentCommand,
  type AgentSnapshot,
  type AgentToolRule,
  isAgentCommand,
} from "../../protocol/agent.ts";
import { DESIGN_METRIC_TOKENS } from "../../theme/generated/designTokens.generated.ts";
import { isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import "../../workbench/views/workbenchViews.css";
import "./assistant.css";

const speakers = { user: "You", assistant: "Assistant", tool: "Tool" };
const accessNames = {
  standard: "Standard", ask: "Ask every time", off: "Chat only", dangerous: "Dangerously skip permissions",
};
const accessHelp = {
  standard: "Default uses the permission set when the tool was registered.",
  ask: "Each call needs approval. Blocked tools stay blocked.",
  off: "All tools are blocked. Individual permissions are kept.",
  dangerous: "Eligible tools run without review. Ask and Block rules and host restrictions still apply.",
};
const skipWarning = "The assistant can run current and future eligible tools, including SDK tools, without review. " +
  "They can edit your project or disclose data. This affects all conversations and clients in this session only.";
const MAX_ASSISTANT_DRAFTS = 64;
function writeBoundedDraft(store: Map<string, string>, key: string, value: string) {
  store.delete(key);
  if (!value) return;
  store.set(key, value);
  while (store.size > MAX_ASSISTANT_DRAFTS) {
    const oldest = store.keys().next().value;
    if (oldest === undefined) break;
    store.delete(oldest);
  }
}
const origins = { builtin: "Built-in", host: "Host", python: "Python", remote: "Remote SDK" };
const effectiveNames = { ask: "Ask every time", allow: "Allowed", deny: "Blocked" };
const followDistance = 2 * Number.parseFloat(DESIGN_METRIC_TOKENS["--size-row"]);

function Transcript(props: { state: AgentSnapshot }) {
  let log!: HTMLDivElement;
  let content!: HTMLDivElement;
  const [following, setFollowing] = createSignal(true);
  function latest() {
    setFollowing(true);
    log.scrollTop = log.scrollHeight;
  }
  createEffect(on(() => props.state.conversation, (id, previous) => {
    if (id !== previous) latest();
  }));
  onMount(() => {
    // Both streaming text and a newly expanded approval can move the bottom edge.
    const resize = new ResizeObserver(() => {
      if (following()) latest();
    });
    resize.observe(log);
    resize.observe(content);
    onCleanup(() => resize.disconnect());
  });

  return (
    <div class="wb-agent-history">
      <div
        ref={log}
        class="wb-agent-log"
        role="log"
        aria-label="Conversation history"
        aria-relevant="additions"
        aria-busy={props.state.phase === "running"}
        tabIndex={props.state.messages.length ? 0 : -1}
        onScroll={() => {
          if (log.clientHeight) setFollowing(log.scrollHeight - log.clientHeight - log.scrollTop <= followDistance);
        }}
      >
        <div ref={content} class="wb-agent-messages">
          <Index each={props.state.messages} fallback={
            <div class="wb-agent-empty">What would you like to process?</div>
          }>
            {(message) => (
              <article data-speaker={message().role}>
                <header>{speakers[message().role]}</header>
                <div class="wb-agent-text" dir="auto">{message().text}</div>
                <Show when={message().images > 0}>
                  <div class="wb-agent-image-count">
                    <WorkbenchIcon name="image" />
                    {message().images === 1 ? "1 image" : `${message().images} images`}
                  </div>
                </Show>
              </article>
            )}
          </Index>
        </div>
      </div>
      <Show when={!following()}>
        <button type="button" class="wb-view-action wb-agent-latest" aria-label="Jump to latest"
          title="Jump to latest" onClick={() => { log.focus(); latest(); }}>
          <WorkbenchIcon name="arrow_downward" />
        </button>
      </Show>
    </div>
  );
}

function ToolPermissions(props: {
  state: AgentSnapshot;
  access: AgentAccess;
  selected: string;
  busy: boolean;
  pending: boolean;
  choose: (id: string) => void;
  change: (select: HTMLSelectElement, current: string, command: AgentCommand) => void;
  send: (command: AgentCommand) => boolean;
  back: () => void;
}) {
  let panel!: HTMLElement;
  let back!: HTMLButtonElement;
  let access!: HTMLSelectElement;
  let picker!: HTMLSelectElement;
  let cancel!: HTMLButtonElement;
  const selected = createMemo(() => props.state.tools?.find((tool) => tool.id === props.selected));
  const [confirming, setConfirming] = createSignal(false);
  const canSkip = () => props.state.dangerousAvailable && props.access !== "dangerous" && !props.busy && !props.pending;
  // A no-op reset publishes no snapshot to release the pending command.
  const canReset = createMemo(() => !props.busy && !props.pending &&
    (props.access !== "standard" || props.state.tools?.some((tool) => tool.rule !== "default"))
  );

  // Consent only covers the catalog and session state that the user just saw.
  createEffect(on(() => props.state, () => setConfirming(false)));
  createEffect(on(confirming, (warning, previous) => {
    const doc = panel.ownerDocument;
    if (warning) cancel.focus();
    else if (!previous || panel.contains(doc.activeElement) || doc.activeElement === doc.body) {
      (props.busy ? back : access).focus();
    }
  }));

  function changeAccess(select: HTMLSelectElement) {
    const mode = select.value;
    if (mode === "standard" || mode === "ask" || mode === "off") {
      props.change(select, props.access, { op: "access", access: mode });
    } else {
      select.value = props.access;
      if (mode === "dangerous" && canSkip()) setConfirming(true);
    }
  }

  let accessKeyboardBrowsing = false;
  let ruleKeyboardBrowsing = false;
  const isNavKey = (key: string) =>
    key === "ArrowUp" || key === "ArrowDown" || key === "Home" || key === "End" ||
    key === "PageUp" || key === "PageDown";

  function retainFocus(control: HTMLElement) {
    onCleanup(() => {
      if (control.ownerDocument.activeElement === control) (picker.disabled ? back : picker).focus();
    });
  }
  function changeRule(select: HTMLSelectElement, id: string) {
    // A replacement can have exactly the same name as the removed registration.
    const tool = selected();
    if (tool?.id !== id) return;
    props.change(select, tool.rule, { op: "permission", tool: id, rule: select.value as AgentToolRule });
  }

  return (
    <section ref={panel} class="wb-agent-permissions" aria-label="Tool permissions" aria-busy={props.pending}
      on:keydown={(event) => {
        if (confirming() && event.key === "Escape" && isPlainKeyboardShortcut(event)) {
          event.preventDefault();
          event.stopPropagation();
          if (!event.repeat) setConfirming(false);
        }
      }}
      onFocusOut={(event) => {
        if (!event.relatedTarget && event.target.matches(":disabled")) back.focus();
      }}>
      <div class="wb-agent-row">
        <button ref={back} type="button" class="workbench-icon-button" aria-label="Back to chat"
          title="Back to chat (Escape)" aria-keyshortcuts="Escape" onClick={props.back}>
          <WorkbenchIcon name="arrow_back" />
        </button>
        Tool permissions
      </div>
      <Show when={confirming()}>
        <div class="wb-agent-permission-fields wb-agent-confirm" role="group" aria-label={accessNames.dangerous}>
          <div class="wb-agent-row">
            <WorkbenchIcon name="warning" />
            {accessNames.dangerous}?
          </div>
          <div>{skipWarning}</div>
          <div class="wb-agent-hint">Ask and Block rules and host restrictions still apply.</div>
          <div class="wb-agent-row">
            <button ref={cancel} type="button" class="wb-view-action wb-view-primary" aria-description={skipWarning}
              aria-keyshortcuts="Escape" onClick={() => setConfirming(false)}>Cancel</button>
            <button type="button" class="wb-view-action wb-view-destructive" aria-description={skipWarning} disabled={!canSkip()}
              onClick={({ currentTarget }) => {
                if (!currentTarget.isConnected || !confirming() || !canSkip()) return;
                setConfirming(false);
                props.send({ op: "dangerouslySkipPermissions" });
              }}>
              <WorkbenchIcon name="warning" />
              <span>Enable without prompts</span>
            </button>
          </div>
        </div>
      </Show>
      <div class="wb-agent-permission-fields" hidden={confirming()}>
        <div class="wb-agent-hint">Applies to all conversations and clients in this session only.</div>
        <Show when={props.busy}>
          <div role="status">Finish the current request in chat before changing permissions.</div>
        </Show>
        <label>
          Tool access
          <InspectorChoice>
            <select ref={access} class="workbench-property-select" aria-label="Tool access" disabled={props.busy}
              aria-description={accessHelp[props.access]} title={accessNames[props.access]}
              onPointerDown={() => { accessKeyboardBrowsing = false; }}
              on:keydown={(event) => {
                if (isNavKey(event.key)) { accessKeyboardBrowsing = true; return; }
                if (!accessKeyboardBrowsing) return;
                if (event.key === "Enter") {
                  event.preventDefault();
                  accessKeyboardBrowsing = false;
                  changeAccess(event.currentTarget);
                } else if (event.key === "Escape") {
                  event.preventDefault();
                  event.stopPropagation();
                  accessKeyboardBrowsing = false;
                  event.currentTarget.value = props.access;
                }
              }}
              onBlur={({ currentTarget }) => {
                if (!accessKeyboardBrowsing) return;
                accessKeyboardBrowsing = false;
                changeAccess(currentTarget);
              }}
              onChange={({ currentTarget }) => {
                if (!accessKeyboardBrowsing) changeAccess(currentTarget);
              }}>
              <option value="standard" selected={props.access === "standard"}>{accessNames.standard}</option>
              <option value="ask" selected={props.access === "ask"}>{accessNames.ask}</option>
              <option value="off" selected={props.access === "off"}>{accessNames.off}</option>
              <Show when={props.state.dangerousAvailable}>
                <option value="dangerous" selected={props.access === "dangerous"}>{accessNames.dangerous}</option>
              </Show>
            </select>
          </InspectorChoice>
        </label>
        <div class="wb-agent-hint">{accessHelp[props.access]}</div>
        <label>
          Tool
          <InspectorChoice>
            <select ref={picker} class="workbench-property-select" aria-label="Tool" title={selected()?.name}
              disabled={!props.state.tools?.length} onChange={({ currentTarget }) => props.choose(currentTarget.value)}>
              <Show when={!selected()}>
                <option value="" selected disabled>{props.state.tools?.length ? "Choose a tool" : "No tools registered"}</option>
              </Show>
              <Index each={props.state.tools}>
                {(tool) => <option value={tool().id} selected={tool().id === props.selected}>{tool().name}</option>}
              </Index>
            </select>
          </InspectorChoice>
        </label>
        <Show when={selected()} fallback={
          <Show when={props.selected}><div role="status">This tool is no longer registered.</div></Show>
        }>
          {(tool) => (
            <>
              <div class="wb-agent-hint">{origins[tool().source]} · <bdi>{tool().name}</bdi></div>
              <pre ref={retainFocus} class="wb-agent-description" role="region" aria-label="Tool description" dir="auto"
                tabIndex={0}>{tool().description}</pre>
              <label>
                Permission
                <InspectorChoice>
                  <Show when={tool().id} keyed>
                    {(id) => (
                      <select ref={retainFocus} class="workbench-property-select" aria-label="Permission" disabled={props.busy}
                        aria-description={`Effective: ${effectiveNames[tool().effective]}`}
                        onPointerDown={() => { ruleKeyboardBrowsing = false; }}
                        on:keydown={(event) => {
                          if (isNavKey(event.key)) { ruleKeyboardBrowsing = true; return; }
                          if (!ruleKeyboardBrowsing) return;
                          if (event.key === "Enter") {
                            event.preventDefault();
                            ruleKeyboardBrowsing = false;
                            changeRule(event.currentTarget, id);
                          } else if (event.key === "Escape") {
                            event.preventDefault();
                            event.stopPropagation();
                            ruleKeyboardBrowsing = false;
                            event.currentTarget.value = tool().rule;
                          }
                        }}
                        onBlur={({ currentTarget }) => {
                          if (!ruleKeyboardBrowsing) return;
                          ruleKeyboardBrowsing = false;
                          changeRule(currentTarget, id);
                        }}
                        onChange={({ currentTarget }) => {
                          if (!ruleKeyboardBrowsing) changeRule(currentTarget, id);
                        }}>
                        <option value="default" selected={tool().rule === "default"}>Default</option>
                        <option value="ask" selected={tool().rule === "ask"}>Ask</option>
                        <Show when={!tool().alwaysAsk}>
                          <option value="allow" selected={tool().rule === "allow"}>Allow for session</option>
                        </Show>
                        <option value="deny" selected={tool().rule === "deny"}>Block</option>
                      </select>
                    )}
                  </Show>
                </InspectorChoice>
              </label>
              <div role="status" aria-atomic="true">
                Effective: {effectiveNames[tool().effective]}
                <Show when={tool().effective === "allow"}>
                  <div class="wb-agent-hint">Calls to this tool run without asking.</div>
                </Show>
                <Show when={tool().alwaysAsk}>
                  <div class="wb-agent-hint">This tool cannot receive a session grant.</div>
                </Show>
              </div>
            </>
          )}
        </Show>
        <button type="button" class="wb-view-action" disabled={!canReset()}
          title="Restore Standard access and all tool defaults"
          onClick={() => { if (canReset()) props.send({ op: "resetPermissions" }); }}>
          Reset permissions
        </button>
      </div>
    </section>
  );
}

interface Attachment {
  file: File;
  reader: FileReader;
  url: Accessor<string>;
}

export function Assistant(props: {
  state: AgentSnapshot;
  send: (command: AgentCommand) => boolean;
  drafts?: Map<string, string>;
}) {
  let panel!: HTMLElement;
  let composer!: HTMLTextAreaElement;
  let picker!: HTMLInputElement;
  let settingsButton!: HTMLButtonElement;
  let review!: HTMLPreElement;
  const fallbackDrafts = new Map<string, string>();
  const draftStore = () => props.drafts ?? fallbackDrafts;
  const [permissions, setPermissions] = createSignal(false);
  const [toolId, setToolId] = createSignal("");
  const [draft, setDraftSignal] = createSignal(draftStore().get(props.state.conversation) ?? "");
  const setDraft = (next: string) => {
    writeBoundedDraft(draftStore(), props.state.conversation, next);
    setDraftSignal(next);
  };
  let lastSubmittedDraft: { conversation: string; text: string; messageCount: number } | undefined;
  const [selection, setSelection] = createSignal(false);
  const [images, setImages] = createSignal<Attachment[]>([]);
  const [error, setError] = createSignal("");
  const [pending, setPending] = createSignal(false);
  const busy = createMemo(() => props.state.phase === "running" || props.state.phase === "approval");
  const locked = () => busy() || pending();
  const approvalTool = createMemo(() => {
    const approval = props.state.approval;
    return approval && props.state.tools?.find((tool) => tool.name === approval.name);
  });
  const grantableId = createMemo(() => {
    const tool = approvalTool();
    if (props.state.access === "standard" && tool?.effective === "ask" && !tool.alwaysAsk) return tool.id;
  });
  const canSend = createMemo(() => !locked() && /\S/.test(draft()) && images().every((image) => image.url()));
  const title = createMemo(() =>
    props.state.conversations.find((chat) => chat.id === props.state.conversation)?.title || "New conversation"
  );
  const provider = createMemo(() => props.state.providers.find(({ id }) => id === props.state.provider));
  const accountAction = createMemo<"login" | "logout" | undefined>(() => {
    if (provider()?.login) {
      return props.state.connected ? "logout" : "login";
    }
  });

  function openPermissions() {
    const tools = props.state.tools;
    if (!tools) return;
    const tool = approvalTool() ?? tools.find(({ id }) => id === toolId()) ?? tools[0];
    setToolId(tool?.id ?? "");
    setPermissions(true);
  }
  function backToChat() {
    setPermissions(false);
    settingsButton.focus();
  }
  createEffect(on(() => props.state, (state, previous) => {
    // A refusal is a new snapshot even when the shared revision hasn't advanced.
    setPending(false);
    if (lastSubmittedDraft && lastSubmittedDraft.conversation === state.conversation) {
      if (state.phase === "error" && state.messages.length === lastSubmittedDraft.messageCount && !draft()) {
        setDraft(lastSubmittedDraft.text);
        lastSubmittedDraft = undefined;
      } else if (state.messages.length > lastSubmittedDraft.messageCount || state.phase === "running") {
        lastSubmittedDraft = undefined;
      }
    }
    if (permissions() && (!state.tools || (state.approval && state.approval.id !== previous?.approval?.id))) {
      const focused = panel.contains(panel.ownerDocument.activeElement);
      setPermissions(false);
      if (focused) queueMicrotask(() => {
        if (panel.ownerDocument.activeElement === panel.ownerDocument.body) {
          (review?.isConnected ? review : composer).focus();
        }
      });
    }
  }));
  createEffect(() => {
    if (!pending()) return;
    const timer = globalThis.setTimeout(() => {
      setPending(false);
      if (
        lastSubmittedDraft &&
        lastSubmittedDraft.conversation === props.state.conversation &&
        props.state.messages.length === lastSubmittedDraft.messageCount &&
        !draft()
      ) {
        setDraft(lastSubmittedDraft.text);
        lastSubmittedDraft = undefined;
      }
      setError("No response from the workbench. Check the connection and try again.");
    }, 10000);
    onCleanup(() => globalThis.clearTimeout(timer));
  });

  function send(command: AgentCommand) {
    if (pending()) return false;
    setPending(true);
    if (!props.send(command)) {
      setPending(false);
      setError("Could not send to the workbench. Check the connection and try again.");
      return false;
    }
    setError("");
    if (!permissions() && command.op !== "configure" && command.op !== "switch") composer.focus();
    return true;
  }

  function abortReads() {
    for (const image of images()) image.reader.abort();
  }
  function clearContext() {
    setSelection(false);
    if (!images().length) return;
    abortReads();
    setImages([]);
  }
  onCleanup(abortReads);
  createEffect(on(() => props.state.conversation, (id, previous) => {
    if (previous === undefined || previous === id) return;
    if (draft()) writeBoundedDraft(draftStore(), previous, draft());
    setDraftSignal(draftStore().get(id) ?? "");
    lastSubmittedDraft = undefined;
    clearContext();
    setError("");
  }));

  function removeImage(image: Attachment) {
    image.reader.abort();
    setImages((items) => items.filter((item) => item !== image));
  }
  function attach() {
    const files = Array.from(picker.files ?? []);
    picker.value = "";
    if (!files.length) return;
    if (files.length + images().length > AGENT_MAX_IMAGES) {
      setError(`Attach up to ${AGENT_MAX_IMAGES} images per message.`);
      return;
    }
    if (files.some((file) => file.type !== "image/png" && file.type !== "image/jpeg")) {
      setError("Choose PNG or JPEG images.");
      return;
    }
    const total = images().reduce((bytes, image) => bytes + image.file.size, 0);
    if (files.reduce((bytes, file) => bytes + file.size, total) > AGENT_MAX_IMAGE_BYTES) {
      setError(`Images must total ${AGENT_MAX_IMAGE_BYTES / 1024 / 1024} MiB or less.`);
      return;
    }
    setError("");
    const added = files.map((file) => {
      const reader = new FileReader();
      const [url, setUrl] = createSignal("");
      const image = { file, reader, url };
      reader.onload = () => {
        const data = reader.result as string;
        if (!/^data:image\/(?:png;base64,iVBORw0KGg[o-r]|jpeg;base64,\/9j\/)/.test(data)) {
          removeImage(image);
          setError(`${file.name} is not a PNG or JPEG image.`);
        } else setUrl(data);
      };
      reader.onerror = () => {
        removeImage(image);
        setError(`Could not read ${file.name}.`);
      };
      reader.readAsDataURL(file);
      return image;
    });
    setImages((items) => [...items, ...added]);
    composer.focus();
  }

  function submit() {
    if (!canSend()) return;
    const text = draft();
    const command: AgentCommand = { op: "send", text };
    if (text.length * 3 > AGENT_MAX_TEXT_BYTES && !isAgentCommand(command)) {
      setError(`Shorten your message to ${AGENT_MAX_TEXT_BYTES / 1024} KiB of text or less.`);
      return;
    }
    if (selection()) command.selection = true;
    if (images().length) command.images = images().map((image) => image.url());
    const conversation = props.state.conversation;
    const messageCount = props.state.messages.length;
    if (!send(command)) return;
    lastSubmittedDraft = { conversation, text, messageCount };
    setDraft("");
    clearContext();
  }
  function keyDown(event: KeyboardEvent) {
    if (!isPlainKeyboardShortcut(event)) return;
    if (permissions()) {
      if (event.key === "Escape") {
        event.preventDefault();
        event.stopPropagation();
        if (!event.repeat) backToChat();
      }
    } else if (event.key === "Enter" && event.target === composer) {
      event.preventDefault();
      event.stopPropagation();
      if (!event.repeat) submit();
    } else if (event.key === "Escape" && busy()) {
      event.preventDefault();
      event.stopPropagation();
      if (!event.repeat) send({ op: "cancel" });
    }
  }
  function decide(op: "approve" | "reject" | "allow", approval: string) {
    if (props.state.approval?.id === approval) send({ op, approval });
  }
  function change(select: HTMLSelectElement, current: string, command: AgentCommand) {
    if (select.value === current) return;
    select.value = current;
    if (!locked()) send(command);
  }

  // Keep the transcript, file reads and textarea selection intact while inspecting permissions.
  const chat = (
    <div class="wb-agent-chat" hidden={permissions()}>
      <div class="wb-agent-row wb-agent-heading">
        <InspectorChoice>
          <select class="workbench-property-select" aria-label="Conversation" title={title()} disabled={busy()}
            onChange={({ currentTarget }) => change(currentTarget, props.state.conversation,
              { op: "switch", conversation: currentTarget.value })}>
            <Show when={!props.state.conversation || !props.state.conversations.length}>
              <option value="" selected disabled>New conversation</option>
            </Show>
            <Index each={props.state.conversations}>
              {(conversation) => (
                <option value={conversation().id} selected={conversation().id === props.state.conversation}>
                  {conversation().title || "New conversation"}
                </option>
              )}
            </Index>
          </select>
        </InspectorChoice>
        <button type="button" class="workbench-icon-button" aria-label="New conversation" title="New conversation"
          disabled={locked()} onClick={() => send({ op: "new" })}>
          <WorkbenchIcon name="add" />
        </button>
        <button type="button" class="workbench-icon-button" aria-label="Branch conversation" title="Branch conversation"
          disabled={locked() || !props.state.messages.length} onClick={() => send({ op: "branch" })}>
          <WorkbenchIcon name="account_tree" />
        </button>
        <Show when={props.state.access}>
          {(access) => (
            <button ref={settingsButton} type="button" class="workbench-icon-button wb-agent-policy-button"
              aria-label="Tool permissions" aria-description={`Tool access: ${accessNames[access()]}`}
              title={`Tool permissions — ${accessNames[access()]}`} onClick={openPermissions}>
              <WorkbenchIcon name="tune" />
              <Show when={access() === "ask" || access() === "off"}>{accessNames[access()]}</Show>
            </button>
          )}
        </Show>
      </div>
      <Transcript state={props.state} />
      <Show when={!props.state.approval && (props.state.status || busy() || props.state.canUndo)}>
        <div class="wb-agent-row wb-agent-status" data-phase={props.state.phase}>
          <span role={props.state.phase === "error" ? "alert" : "status"}>
            {props.state.status || (busy() ? "Working…" : "")}
          </span>
          <Show when={props.state.canUndo && !busy()}>
            <button type="button" class="wb-view-action" title="Undo last assistant change" disabled={locked()}
              onClick={() => send({ op: "undo" })}>
              <WorkbenchIcon name="undo" /> Undo
            </button>
          </Show>
        </div>
      </Show>
      <Show when={props.state.approval?.id} keyed>
        {(id) => (
          <section class="wb-agent-approval" aria-label="Approval required">
            <header role="status" aria-atomic="true">
              <div>{props.state.status || "Review this operation"}</div>
              <div class="wb-agent-operation" title={props.state.approval?.name}>
                {props.state.approval?.name.replaceAll("_", " ").replace(/^[a-z]/, (first) => first.toUpperCase())}
              </div>
            </header>
            <Show when={approvalTool()}>
              {(tool) => <div class="wb-agent-hint">{origins[tool().source]} · <bdi>{tool().name}</bdi></div>}
            </Show>
            <pre ref={review} role="region" tabIndex={0} aria-label="Operation arguments">{props.state.approval?.arguments}</pre>
            <Show when={grantableId()}>
              <div class="wb-agent-hint">Approve runs once. Allow for session also approves future calls to this tool.</div>
            </Show>
            <div class="wb-agent-row">
              <button type="button" class="wb-view-action" disabled={pending()} aria-description={props.state.approval?.name}
                onClick={() => decide("reject", id)}>Reject</button>
              <button type="button" class="wb-view-action wb-view-primary" disabled={pending()}
                aria-description={props.state.approval?.name} onClick={() => decide("approve", id)}>Approve</button>
              <Show when={grantableId()} keyed>
                {(tool) => (
                  <button type="button" class="wb-view-action" disabled={pending()}
                    aria-description={`Approve this and future calls to ${props.state.approval?.name} for this session`}
                    onClick={() => { if (tool === grantableId()) decide("allow", id); }}>Allow for session</button>
                )}
              </Show>
            </div>
          </section>
        )}
      </Show>
      <Show when={error()}><div role="alert">{error()}</div></Show>
      <div class="wb-agent-compose">
        <textarea ref={composer} rows={3} aria-label="Message" placeholder="Message the assistant…"
          aria-description="Enter to send. Shift+Enter for a new line. Escape to stop."
          value={draft()} onInput={(event) => setDraft(event.currentTarget.value)} />
        <For each={images()}>
          {(image) => (
            <div class="wb-agent-row wb-agent-file" aria-busy={!image.url()}>
              <span title={image.file.name}>{image.url() ? image.file.name : `Reading ${image.file.name}…`}</span>
              <button type="button" class="workbench-icon-button" aria-label={`Remove ${image.file.name}`} title="Remove image"
                onClick={() => { removeImage(image); composer.focus(); }}>
                <WorkbenchIcon name="close" />
              </button>
            </div>
          )}
        </For>
        <div class="wb-agent-row wb-agent-tools">
          <input ref={picker} type="file" multiple hidden accept="image/png,image/jpeg" onChange={attach} />
          <button type="button" class="workbench-icon-button" title="Attach PNG or JPEG images" aria-label="Attach images"
            disabled={images().length >= AGENT_MAX_IMAGES} onClick={() => picker.click()}>
            <WorkbenchIcon name="image" />
          </button>
          <label title="Include the current selection with this message">
            <input type="checkbox" checked={selection()} aria-label="Include selection"
              onChange={(event) => setSelection(event.currentTarget.checked)} />
            Selection
          </label>
          <Show when={busy()} fallback={
            <button type="button" class="wb-view-action wb-view-primary" disabled={!canSend()} title="Send (Enter)"
              aria-keyshortcuts="Enter" onClick={submit}>
              <WorkbenchIcon name="arrow_upward" /> Send
            </button>
          }>
            <button type="button" class="wb-view-action" title="Stop (Escape)" aria-keyshortcuts="Escape"
              disabled={pending()} onClick={() => send({ op: "cancel" })}>
              <WorkbenchIcon name="stop" /> Stop
            </button>
          </Show>
        </div>
      </div>
      <div class="wb-agent-row wb-agent-models">
        <InspectorChoice>
          <select aria-label="Provider" class="workbench-property-select" disabled={busy()} title={provider()?.label}
            onChange={({ currentTarget }) => change(currentTarget, props.state.provider,
              { op: "configure", provider: currentTarget.value, model: "" })}>
            <Index each={props.state.providers}>
              {(item) => (
                <option value={item().id} selected={item().id === props.state.provider}>{item().label}</option>
              )}
            </Index>
          </select>
        </InspectorChoice>
        <InspectorChoice>
          <select aria-label="Model" class="workbench-property-select" disabled={busy()} title={props.state.model || "Default"}
            onChange={({ currentTarget }) => change(currentTarget, props.state.model,
              { op: "configure", provider: props.state.provider, model: currentTarget.value })}>
            <option value="" selected={!props.state.model}>Default</option>
            <Show when={props.state.model && !props.state.models.includes(props.state.model)}>
              <option value={props.state.model} selected>{props.state.model}</option>
            </Show>
            <For each={props.state.models}>
              {(model) => <option value={model} selected={props.state.model === model}>{model}</option>}
            </For>
          </select>
        </InspectorChoice>
      </div>
      <div class="wb-agent-row wb-agent-account">
        <button type="button" class="workbench-icon-button" aria-label="Refresh"
          aria-description={props.state.account || (props.state.connected ? "Connected" : "Refresh account and models")}
          title={props.state.account ? `${props.state.account} — Refresh account and models` : "Refresh account and models"}
          disabled={locked()} onClick={() => send({ op: "status" })}>
          <WorkbenchIcon name="refresh" />
          <span>{props.state.account || (props.state.connected ? "Connected" : "Refresh models")}</span>
        </button>
        <Show when={accountAction()} keyed>
          {(op) => (
            <button type="button" class="wb-view-action" disabled={locked()} onClick={() => send({ op })}>
              {op === "logout" ? "Sign out" : "Sign in"}
            </button>
          )}
        </Show>
      </div>
    </div>
  );

  return (
    <section ref={panel} class="wb-agent" aria-label="Assistant" on:keydown={keyDown}>
      <Show when={props.state.access === "dangerous"}>
        <div class="wb-agent-row wb-agent-danger">
          <span class="wb-agent-row" role="status" title={accessHelp.dangerous}>
            <WorkbenchIcon name="warning" /> Approvals skipped
          </span>
          <Show when={!permissions()}>
            <button type="button" class="wb-view-action" disabled={locked()}
              title="Return to Standard access and keep individual permissions"
              onClick={() => {
                if (!locked() && props.state.access === "dangerous") send({ op: "access", access: "standard" });
              }}>Restore approvals</button>
          </Show>
        </div>
      </Show>
      {chat}
      <Show when={permissions() && props.state.access}>
        {(access) => (
          <ToolPermissions access={access()} state={props.state} selected={toolId()} choose={setToolId}
            busy={busy()} pending={pending()} change={change} back={backToChat} send={send} />
        )}
      </Show>
      <Show when={permissions() && (error() || (props.state.phase === "error" && props.state.status))}>
        {(message) => <div role="alert">{message()}</div>}
      </Show>
    </section>
  );
}
