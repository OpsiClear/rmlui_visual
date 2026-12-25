import { strict as assert } from "node:assert";
import { createSignal } from "solid-js";
import { Assistant } from "../chrome/Assistant.tsx";
import { type AgentCommand, type AgentSnapshot } from "../../protocol/agent.ts";
import { mount } from "../../workbench/views/workbenchViewsHarness.tsx";

Deno.test("Assistant keeps typed drafts and explicit context through streaming and a failed send", () => {
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "remote", model: "", phase: "running", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [{ id: "a", title: "First" }],
    messages: [], approval: null, providers: [{ id: "remote", label: "Remote", login: false }],
  });
  const commands: AgentCommand[] = [];
  let accepting = true;
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { commands.push(command); return accepting; }} />
  ));
  try {
    const input = host.querySelector("textarea")!;
    const key = (key: string, shiftKey = false) =>
      input.dispatchEvent(new KeyboardEvent("keydown", { key, shiftKey, bubbles: true, cancelable: true }));
    input.focus();
    input.value = "Next\nrequest";
    input.dispatchEvent(new Event("input", { bubbles: true }));
    input.setSelectionRange(2, 5);
    setState({ ...state(), revision: 2, messages: [{ role: "assistant", text: "<img src=x>", images: 0 }] });
    assert.equal(document.activeElement, input);
    assert.equal(input.selectionStart, 2);
    assert.equal(input.selectionEnd, 5);
    assert.equal(host.querySelector("img"), null);
    assert.match(host.querySelector('[role="log"]')!.textContent!, /<img src=x>/);
    assert.ok(key("Enter", true));
    key("Enter");
    key("Escape");
    key("Escape");
    assert.deepEqual(commands, [{ op: "cancel" }]);
    setState({ ...state(), revision: 3, phase: "cancelled" });
    const context = host.querySelector<HTMLInputElement>('input[type="checkbox"]')!;
    context.click();
    accepting = false;
    key("Enter");
    assert.equal(input.value, "Next\nrequest");
    assert.ok(context.checked);
    assert.ok(host.querySelector('[role="alert"]'));
    accepting = true;
    key("Enter");
    assert.deepEqual(commands.at(-1), { op: "send", text: "Next\nrequest", selection: true });
    assert.equal(input.value, "");
    assert.equal(context.checked, false);
    assert.equal(host.querySelector('[role="alert"]'), null);
  } finally {
    cleanup();
  }
});

Deno.test("Assistant never reuses an approval button for a new request and permits a refused decision to retry", () => {
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "remote", model: "", phase: "approval", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [{ id: "a", title: "First" }], messages: [],
    approval: { id: "first", name: "rename", arguments: "{}" }, providers: [{ id: "remote", label: "Remote", login: true }],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  try {
    assert.equal(host.querySelector('[aria-label="Tool permissions"]'), null);
    assert.equal(host.querySelector(".wb-agent-approval")!.textContent!.includes("Allow for session"), false);
    const first = host.querySelector<HTMLButtonElement>(".wb-agent-approval .wb-view-primary")!;
    setState({ ...state(), revision: 2, approval: { id: "second", name: "edit_record", arguments: "<button/>" } });
    assert.equal(first.isConnected, false);
    first.click();
    assert.deepEqual(sent, []);
    assert.match(host.querySelector(".wb-agent-approval")!.textContent!, /Edit record/);
    assert.equal(host.querySelector(".wb-agent-operation")!.getAttribute("title"), "edit_record");
    assert.equal(host.querySelector("pre")!.textContent, "<button/>");
    const next = host.querySelector<HTMLButtonElement>(".wb-agent-approval .wb-view-primary")!;
    next.click();
    next.click();
    assert.deepEqual(sent, [{ op: "approve", approval: "second" }]);
    setState({ ...state(), status: "The selection changed" });
    host.querySelector<HTMLButtonElement>(".wb-agent-approval button")!.click();
    assert.deepEqual(sent.at(-1), { op: "reject", approval: "second" });
  } finally {
    cleanup();
  }
});

Deno.test("Assistant edits the selected registration without discarding a draft or retargeting a removed tool", () => {
  const wrapper = {
    id: "host-1", name: "run_action", source: "host", description: "Run a command",
    rule: "default", effective: "ask", alwaysAsk: true,
  } as const;
  const remote = {
    id: "sdk-1", name: "measure", source: "remote", description: "<button>Measure</button>",
    rule: "default", effective: "ask", alwaysAsk: false,
  } as const;
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "local", model: "", phase: "idle", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [{ id: "a", title: "First" }], providers: [],
    messages: [{ role: "assistant", text: "Review the result", images: 0 }], approval: null,
    access: "standard", tools: [wrapper, remote],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  const select = (label: string) => host.querySelector<HTMLSelectElement>(`select[aria-label="${label}"]`)!;
  function choose(control: HTMLSelectElement, value: string) {
    control.focus();
    control.value = value;
    control.dispatchEvent(new Event("change", { bubbles: true }));
  }
  try {
    const input = host.querySelector("textarea")!;
    input.value = "Keep this draft";
    input.dispatchEvent(new Event("input", { bubbles: true }));
    input.setSelectionRange(1, 6);
    host.querySelector<HTMLInputElement>('input[type="checkbox"]')!.click();
    const history = host.querySelector<HTMLElement>('[role="log"]')!;
    history.scrollTop = 37;
    const open = host.querySelector<HTMLButtonElement>('button[aria-label="Tool permissions"]')!;
    open.click();
    assert.ok(input.closest("[hidden]"));
    assert.equal(document.activeElement, select("Tool access"));
    assert.equal(select("Tool access").querySelector('[value="dangerous"]'), null);
    assert.equal(select("Permission").querySelector('[value="allow"]'), null);
    const reset = host.querySelector<HTMLButtonElement>(".wb-agent-permissions .wb-view-action")!;
    assert.ok(reset.disabled);
    reset.click();
    choose(select("Tool access"), "standard");
    choose(select("Permission"), "default");
    assert.deepEqual(sent, []);
    choose(select("Tool"), remote.id);
    const description = host.querySelector('[aria-label="Tool description"]')!;
    assert.equal(description.textContent, remote.description);
    assert.equal(description.querySelector("button"), null);
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /Remote SDK/);
    const rule = select("Permission");
    choose(rule, "allow");
    assert.deepEqual(sent, [{ op: "permission", tool: remote.id, rule: "allow" }]);
    assert.equal(rule.value, "default");
    assert.equal(document.activeElement, rule);
    const allowed = { ...remote, rule: "allow", effective: "allow" } as const;
    setState({ ...state(), revision: 2, tools: [allowed, wrapper] });
    assert.equal(select("Tool").value, remote.id);
    assert.equal(rule.value, "allow");
    assert.ok(!reset.disabled);
    choose(select("Tool access"), "off");
    assert.deepEqual(sent.at(-1), { op: "access", access: "off" });
    setState({ ...state(), revision: 3, access: "off", tools: [{ ...allowed, effective: "deny" }] });
    assert.equal(rule.value, "allow");
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /Effective: Blocked/);
    reset.click();
    assert.deepEqual(sent.at(-1), { op: "resetPermissions" });
    rule.focus();
    setState({ ...state(), revision: 4, access: "standard", tools: [{ ...remote, id: "sdk-2" }] });
    assert.ok(reset.disabled);
    assert.equal(document.activeElement, select("Tool"));
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /no longer registered/);
    choose(select("Tool"), "sdk-2");
    choose(rule, "allow");
    assert.equal(sent.length, 3);
    assert.equal(select("Permission").value, "default");
    setState({ ...state(), revision: 5, phase: "running" });
    assert.ok(select("Permission").disabled && select("Tool access").disabled && reset.disabled);
    select("Tool").dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
    assert.equal(document.activeElement, open);
    assert.equal(sent.length, 3);
    assert.equal(input.closest("[hidden]"), null);
    assert.equal(input.selectionStart, 1);
    assert.equal(input.selectionEnd, 6);
    assert.equal(history.scrollTop, 37);
    setState({ ...state(), revision: 6, phase: "idle" });
    input.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.deepEqual(sent.at(-1), { op: "send", text: "Keep this draft", selection: true });
  } finally {
    cleanup();
  }
});

Deno.test("Assistant requires fresh consent to skip prompts and restores Standard without resetting tool rules", () => {
  const dispatcher = {
    id: "dispatch", name: "project_action", description: "Run an application command", source: "host",
    rule: "default", effective: "ask", alwaysAsk: true,
  } as const;
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "local", model: "", phase: "idle", status: "", account: "",
    connected: true, canUndo: false, models: [], providers: [], conversations: [], messages: [], approval: null,
    access: "standard", dangerousAvailable: true, tools: [dispatcher],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  const button = (label: string) => Array.from(host.querySelectorAll<HTMLButtonElement>("button"))
    .find((item) => item.textContent?.trim() === label || item.getAttribute("aria-label") === label)!;
  function requestSkip() {
    const access = host.querySelector<HTMLSelectElement>('select[aria-label="Tool access"]')!;
    access.focus();
    access.value = "dangerous";
    access.dispatchEvent(new Event("change", { bubbles: true }));
    assert.equal(access.value, "standard");
    assert.equal(document.activeElement, button("Cancel"));
    return access;
  }
  try {
    button("Tool permissions").click();
    const access = requestSkip();
    assert.match(button("Cancel").getAttribute("aria-description")!, /edit your project or disclose data/);
    button("Cancel").click();
    assert.equal(document.activeElement, access);
    requestSkip();
    button("Cancel").dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
    assert.equal(document.activeElement, access);
    requestSkip();
    const expired = button("Enable without prompts");
    setState({ ...state(), revision: 2, dangerousAvailable: false });
    assert.equal(document.activeElement, access);
    assert.equal(access.querySelector('[value="dangerous"]'), null);
    expired.click();
    setState({ ...state(), revision: 3, dangerousAvailable: true });
    requestSkip();
    const abandoned = button("Enable without prompts");
    button("Back to chat").click();
    button("Tool permissions").click();
    const reopened = requestSkip();
    abandoned.click();
    assert.deepEqual(sent, []);
    const confirm = button("Enable without prompts");
    confirm.click();
    confirm.click();
    assert.deepEqual(sent, [{ op: "dangerouslySkipPermissions" }]);
    assert.equal(reopened.value, "standard");
    setState({ ...state(), revision: 4, access: "dangerous", tools: [{ ...dispatcher, effective: "allow" }] });
    assert.equal(reopened.value, "dangerous");
    assert.ok(!button("Reset permissions").disabled);
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /Effective: Allowed/);
    assert.equal(host.querySelector('select[aria-label="Permission"] option[value="allow"]'), null);
    assert.match(host.querySelector(".wb-agent-danger")!.textContent!, /Approvals skipped/);
    button("Back to chat").click();
    const restore = button("Restore approvals");
    setState({ ...state(), revision: 5, phase: "running" });
    assert.ok(restore.disabled);
    const stop = button("Stop");
    assert.ok(!stop.disabled);
    assert.equal(stop.getAttribute("aria-keyshortcuts"), "Escape");
    assert.ok(stop.querySelector(".workbench-icon"));
    assert.ok(!stop.textContent?.includes("Stop"));
    stop.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    assert.equal(document.querySelector('[role="tooltip"]')?.textContent, "Stop (Escape)");
    setState({ ...state(), revision: 6, phase: "idle" });
    restore.click();
    assert.deepEqual(sent.at(-1), { op: "access", access: "standard" });
    setState({ ...state(), revision: 7, access: "standard", tools: [dispatcher] });
    assert.equal(host.querySelector(".wb-agent-danger"), null);
  } finally {
    cleanup();
  }
});

Deno.test("Assistant surfaces a new review over permissions and grants only the current eligible approval", async () => {
  const tool = {
    id: "py-1", name: "measure_cells", source: "python", description: "Measure cells",
    rule: "default", effective: "ask", alwaysAsk: false,
  } as const;
  const approval = { id: "review-1", name: tool.name, arguments: "{}" };
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "local", model: "", phase: "running", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [], messages: [], approval: null,
    providers: [], access: "ask", tools: [tool],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  const grant = () => Array.from(host.querySelectorAll<HTMLButtonElement>(".wb-agent-approval button"))
    .find((button) => button.textContent === "Allow for session");
  try {
    const toggle = host.querySelector<HTMLButtonElement>('button[aria-label="Tool permissions"]')!;
    toggle.click();
    const back = host.querySelector<HTMLButtonElement>('button[aria-label="Back to chat"]')!;
    assert.equal(document.activeElement, back);
    back.click();
    assert.equal(document.activeElement, toggle);
    toggle.click();
    setState({ ...state(), revision: 2, phase: "approval", approval });
    await Promise.resolve();
    assert.equal(document.activeElement, host.querySelector('[aria-label="Operation arguments"]'));
    assert.equal(grant(), undefined);
    setState({ ...state(), revision: 3, access: "standard", tools: [{ ...tool, alwaysAsk: true }] });
    assert.equal(grant(), undefined);
    setState({ ...state(), revision: 4, tools: [tool] });
    const stale = grant()!;
    setState({ ...state(), revision: 5, approval: { ...approval, id: "review-2" } });
    stale.click();
    assert.deepEqual(sent, []);
    grant()!.click();
    assert.deepEqual(sent, [{ op: "allow", approval: "review-2" }]);
    assert.equal(document.activeElement, host.querySelector("textarea"));
    setState({ ...state(), status: "The active editor changed" });
    assert.match(host.querySelector(".wb-agent-approval")!.textContent!, /active editor changed/);
    grant()!.click();
    assert.equal(sent.length, 2);
  } finally {
    cleanup();
  }
});
