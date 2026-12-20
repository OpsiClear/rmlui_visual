import { deepStrictEqual, ok as assert } from "node:assert/strict";
import { basename, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import {
  type AgentSnapshot,
  connect,
  type RmluiVisualClient,
} from "../src/sdk/index.ts";
import { withTimeout } from "./chromium.ts";

const model = "local-review";
const cubeName = "Review cube";
const prompt = `Analyze 2, 3, 8, 11 and add a cube named ${cubeName}.`;
const rectangleTool = {
  name: "rectangle_metrics",
  description: "Compute the area and perimeter of a rectangle.",
  schema: {
    type: "object",
    properties: { width: { type: "number" }, height: { type: "number" } },
    required: ["width", "height"],
    additionalProperties: false,
  },
};
const small = { width: 3, height: 4 };
const large = { width: 7, height: 11 };
const unavailable = "Rectangle tool unavailable.";

function measure({ width, height }: typeof small) {
  return `Measure a ${width} by ${height} rectangle.`;
}

interface Results {
  requests: number;
  stats?: { count: number; min: number; max: number; mean: number };
  edit?: { changed: boolean; created: string[] };
  rectangleDefinition?: unknown;
  measurements: unknown[];
}

function completion(delta: object, finish_reason = "stop") {
  const choices = [{ index: 0, delta: { role: "assistant", ...delta }, finish_reason }];
  return new Response(`data: ${JSON.stringify({ choices })}\n\ndata: [DONE]\n\n`, {
    headers: { "Content-Type": "text/event-stream" },
  });
}

function call(name: string, args: object) {
  const tool_calls = [{
    index: 0,
    id: `call_${name}`,
    type: "function",
    function: { name, arguments: JSON.stringify(args) },
  }];
  return completion({ tool_calls }, "tool_calls");
}

function serveProvider(results: Results) {
  return Deno.serve({ hostname: "127.0.0.1", port: 0 }, async (request) => {
    results.requests++;
    const path = new URL(request.url).pathname;
    if (request.method === "GET" && path === "/v1/models") {
      return Response.json({ object: "list", data: [{ id: model }] });
    }
    if (request.method === "POST" && path === "/v1/chat/completions") {
      const body = await request.json();
      if (body.model !== model) return new Response(null, { status: 404 });
      const last = body.messages.at(-1);
      if (last.role === "user" && last.content === prompt) {
        return call("numeric_statistics", { values: [2, 3, 8, 11] });
      }
      if (last.role === "user") {
        const rectangle = [small, large].find((args) => last.content === measure(args));
        if (rectangle) {
          results.rectangleDefinition = body.tools.find(
            (tool: { function: { name: string } }) => tool.function.name === rectangleTool.name,
          )?.function;
          return results.rectangleDefinition
            ? call(rectangleTool.name, rectangle)
            : completion({ content: unavailable });
        }
      }
      if (last.role === "tool" && last.tool_call_id === `call_${rectangleTool.name}`) {
        const metrics = JSON.parse(last.content);
        results.measurements.push(metrics);
        return completion({ content: `Area ${metrics.area}. Perimeter ${metrics.perimeter}.` });
      }
      if (last.role === "tool" && last.tool_call_id === "call_numeric_statistics") {
        results.stats = JSON.parse(last.content);
        return call("add_cube", { name: cubeName });
      }
      if (last.role === "tool" && last.tool_call_id === "call_add_cube") {
        results.edit = JSON.parse(last.content);
        return completion({
          content: `Mean ${results.stats?.mean}. Created ${results.edit?.created[0]}.`,
        });
      }
    }
    return new Response(null, { status: 400 });
  });
}

async function waitFor(
  client: RmluiVisualClient,
  description: string,
  ready: (state: AgentSnapshot) => boolean = (s) => s.phase === "idle",
  afterRevision = -1,
) {
  const pending = Promise.withResolvers<AgentSnapshot>();
  const observe = (state: AgentSnapshot | null) => {
    if (!state || state.revision <= afterRevision) return;
    if (state.phase !== "error" && ready(state)) pending.resolve(state);
    else if (state.phase === "error" || state.phase === "cancelled") {
      pending.reject(new Error(`${description}: ${state.status}`));
    }
  };
  // Document patches and assistant snapshots may arrive in separate frames.
  const unsubscribe = client.subscribe(({ agent }) => observe(agent));
  try {
    observe(client.agent.snapshot());
    return await withTimeout(pending.promise, description);
  } finally {
    unsubscribe();
  }
}

async function verifyTools(
  owner: RmluiVisualClient,
  client: RmluiVisualClient,
  results: Results,
  openClient: () => Promise<RmluiVisualClient>,
) {
  await waitFor(owner, "tool owner assistant state");
  type Invocation = { signal: AbortSignal; finish: () => void };
  let started = Promise.withResolvers<Invocation>();
  const calls: Record<string, unknown>[] = [];
  const tool = (state: AgentSnapshot) => state.tools?.find((entry) => entry.name === rectangleTool.name);
  const definition = {
    ...rectangleTool,
    async execute(args: Record<string, unknown>, signal: AbortSignal) {
      calls.push(args);
      const resume = Promise.withResolvers<void>();
      started.resolve({ signal, finish: resume.resolve });
      await resume.promise;
      const { width, height } = args;
      assert(typeof width === "number" && typeof height === "number");
      return { area: width * height, perimeter: 2 * (width + height) };
    },
  };

  async function register(host: RmluiVisualClient, previousId?: string) {
    const unregister = await host.agent.registerTool(definition);
    const published = host.agent.snapshot();
    assert(published);
    const entry = tool(published);
    assert(entry?.source === "remote" && entry.id !== previousId, "Missing new host registration");
    assert(entry.rule === "default" && entry.effective === "ask", "Unexpected rectangle permission");
    const visible = await waitFor(client, "shared rectangle registration", (s) => tool(s)?.id === entry.id);
    deepStrictEqual(tool(visible), entry);
    return { id: entry.id, unregister };
  }

  async function request(rectangle: typeof small, registration?: string) {
    const prior = client.agent.snapshot();
    assert(prior?.tools && tool(prior)?.id === registration, "Wrong rectangle registration before send");
    const text = measure(rectangle);
    client.agent.send(text);
    // Catalog revisions can be idle, and earlier turns can have exactly the same prompt.
    const state = await waitFor(client, text, (s) => {
      const input = s.messages[prior.messages.length];
      return s.conversation === prior.conversation && input?.role === "user" && input.text === text &&
        (s.phase === "approval" || s.phase === "idle");
    }, prior.revision);
    assert(state.tools && tool(state)?.id === registration, "Rectangle registration changed during request");
    return state;
  }

  async function pendingApproval(rectangle: typeof small, registration: string) {
    const count = calls.length;
    const { approval } = await request(rectangle, registration);
    assert(approval?.name === rectangleTool.name, "Expected rectangle approval on the other client");
    deepStrictEqual(JSON.parse(approval.arguments), rectangle);
    assert(calls.length === count, "Tool ran before approval");
    return approval;
  }

  async function approve(rectangle: typeof small, registration: string) {
    const approval = await pendingApproval(rectangle, registration);
    client.agent.approve(approval.id);
    const invocation = await withTimeout(started.promise, "tool invocation on owner");
    started = Promise.withResolvers<Invocation>();
    assert(!invocation.signal.aborted, "New tool call was already cancelled");
    return invocation;
  }

  async function verifyRemoved(phase: "idle" | "cancelled") {
    await waitFor(client, "rectangle removal", (s) =>
      s.phase === phase && !!s.tools && !tool(s) && !s.approval
    );
    const state = await request(large);
    const answer = state.messages.at(-1);
    assert(
      state.phase === "idle" && answer?.role === "assistant" && answer.text === unavailable &&
        results.rectangleDefinition === undefined,
      "Provider still advertised the removed tool",
    );
  }

  const original = await register(owner);
  const first = await approve(small, original.id);
  const { name, description, schema } = rectangleTool;
  deepStrictEqual(results.rectangleDefinition, { name, description, parameters: schema });
  const aborted = Promise.withResolvers<void>();
  first.signal.addEventListener("abort", () => aborted.resolve(), { once: true });
  client.agent.cancel();
  await waitFor(client, "cancelled tool request", (s) => s.phase === "cancelled");
  await withTimeout(aborted.promise, "tool cancellation on owner");

  // Complete the cancelled callback first while a new call on the same registration is pending.
  const second = await approve(large, original.id);
  first.finish();
  second.finish();
  const done = await waitFor(client, "rectangle result");
  assert(done.messages.at(-1)?.text === "Area 77. Perimeter 36.", "Wrong rectangle answer");
  await original.unregister();
  const removed = owner.agent.snapshot();
  assert(removed?.tools && !tool(removed), "Owner retained the unregistered tool");
  await verifyRemoved("idle");

  const replacement = await register(owner, original.id);
  const pending = await pendingApproval(small, replacement.id);
  const requests = results.requests;
  const replay = await openClient();
  try {
    const snapshot = await waitFor(replay, "pending approval replay", (s) => s.phase === "approval");
    deepStrictEqual(snapshot.approval, pending);
    deepStrictEqual(snapshot.tools, client.agent.snapshot()?.tools);
    assert(results.requests === requests && calls.length === 2, "Replay repeated pending work");
    owner.close();
    await verifyRemoved("cancelled");
    assert(calls.length === 2, "Disconnect executed a pending approval");

    // The replaying client now owns a fresh registration. Disconnect it during execution too.
    const latest = await register(replay, replacement.id);
    const interrupted = await approve(small, latest.id);
    replay.close();
    assert(interrupted.signal.aborted, "Disconnect left the tool callback running");
    interrupted.finish();
    await verifyRemoved("cancelled");
  } finally {
    replay.close();
  }
  deepStrictEqual(calls, [small, large, small]);
  deepStrictEqual(results.measurements, [{ area: 77, perimeter: 36 }]);
}

async function verifySession(origin: string, token: string, results: Results) {
  const openClient = () => connect(origin, { token });
  let client = await openClient();
  try {
    await waitFor(client, "initial assistant state");
    client.agent.configure("compatible", model);
    const configured = await waitFor(client, "local provider", (s) =>
      s.provider === "compatible" && s.model === model && s.phase === "idle"
    );
    client.agent.status();
    const status = await waitFor(client, "model discovery", (s) =>
      s.revision > configured.revision && s.phase === "idle"
    );
    assert(status.connected && status.models.includes(model), status.status);

    const revision = client.documentRevision();
    client.agent.send(prompt);
    const pending = await waitFor(client, "cube approval", (s) => s.phase === "approval");
    const stats = results.stats;
    assert(
      stats?.count === 4 && stats.min === 2 && stats.max === 11 && stats.mean === 6,
      `Incorrect statistics returned to provider: ${JSON.stringify(stats)}`,
    );
    const approval = pending.approval;
    assert(approval?.name === "add_cube", "Expected add_cube approval");
    deepStrictEqual(JSON.parse(approval.arguments), { name: cubeName });
    assert(
      client.documentRevision() === revision && !pending.canUndo,
      "Document changed before approval",
    );
    const before = client.objects();
    client.agent.approve(approval.id);
    const done = await waitFor(client, "approved cube", (s) =>
      s.phase === "idle" && client.documentRevision() > revision
    );
    const edit = results.edit;
    assert(
      edit?.changed === true && Array.isArray(edit.created) && edit.created.length === 1,
      `Incorrect edit result returned to provider: ${JSON.stringify(edit)}`,
    );
    const [id] = edit.created;
    assert(
      !Object.hasOwn(before, id) && client.typeOf(id) === "cube" &&
        client.effectiveProperty(id, "name") === cubeName,
      "Reported cube was not created as approved",
    );
    const answer = done.messages.at(-1);
    assert(
      done.canUndo && answer?.role === "assistant" &&
        answer.text === `Mean 6. Created ${id}.`,
      "Missing processing answer or undo",
    );

    const requests = results.requests;
    client.close();
    client = await openClient();
    const replay = await waitFor(client, "assistant replay");
    assert(
      replay.conversation === done.conversation && replay.canUndo && client.contains(id),
      "Reconnect lost the conversation, cube or undo",
    );
    deepStrictEqual(replay.messages, done.messages);
    deepStrictEqual(replay.tools, done.tools);
    assert(replay.access === done.access, "Reconnect changed tool access");
    client.agent.undo();
    await waitFor(client, "remote undo", (s) => !s.canUndo && !client.contains(id));
    assert(Object.keys(before).every((key) => client.contains(key)), "Undo removed prior objects");
    assert(results.requests === requests, "Reconnect or undo repeated provider work");

    const owner = await openClient();
    try {
      await verifyTools(owner, client, results, openClient);
    } finally {
      owner.close();
    }
  } finally {
    client.close();
  }
}

async function readPort(stdout: ReadableStream<Uint8Array>) {
  const decoder = new TextDecoder();
  let pending = "";
  for await (const chunk of stdout) {
    pending += decoder.decode(chunk, { stream: true });
    const match = /^WEB_BRIDGE_PORT=(\d+)\r?\n/m.exec(pending);
    if (match) {
      const port = Number(match[1]);
      assert(port > 0 && port <= 65_535, "Invalid WEB_BRIDGE_PORT");
      return port;
    }
    pending = pending.slice(pending.lastIndexOf("\n") + 1);
  }
  throw new Error("Host exited before printing WEB_BRIDGE_PORT");
}

async function verify(executable: string) {
  const results: Results = { requests: 0, measurements: [] };
  await using provider = serveProvider(results);
  const home = await Deno.makeTempDir({ prefix: "rvis-agent-" });
  const token = crypto.randomUUID();
  const headless = /^rmlui_visual_web_bridge_headless(?:\.exe)?$/i.test(basename(executable));
  const args = headless ? ["--port", "0"] : [
    fileURLToPath(new URL("../../examples/notes/resources/IBMPlexSans-Regular.ttf", import.meta.url)),
    "--offscreen", "--web-bridge", "0",
  ];
  args.push("--agent", "--agent-tools", "--web-token", token, "--print-port", "--max-seconds", "35");
  let child: Deno.ChildProcess | undefined;
  let exited = false;
  try {
    // No inherited provider credentials, proxy settings, runtime overrides or saved profile.
    const env: Record<string, string> = {
      HOME: home, USERPROFILE: home, APPDATA: home, LOCALAPPDATA: home,
      XDG_CONFIG_HOME: home, TMPDIR: home, TMP: home, TEMP: home,
      RMLUI_VISUAL_AGENT_URL: `http://127.0.0.1:${provider.addr.port}/v1`,
    };
    const inherit = ["PATH", "SystemRoot"];
    if (!headless) inherit.push("DISPLAY", "XAUTHORITY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR");
    for (const key of inherit) {
      const value = Deno.env.get(key);
      if (value) env[key] = value;
    }
    child = new Deno.Command(resolve(executable), {
      args, cwd: home, clearEnv: true, env,
      stdout: "piped", stderr: "inherit", stdin: "piped",
    }).spawn();
    const status = child.status.then((result) => {
      exited = true;
      return result;
    });
    const port = await withTimeout(readPort(child.stdout), "WEB_BRIDGE_PORT");
    await verifySession(`http://127.0.0.1:${port}`, token, results);
    await child.stdin.close();
    const result = await withTimeout(status, "host shutdown");
    assert(result.code === 0, `Host exited with code ${result.code}`);
  } finally {
    if (child && !exited) {
      child.kill("SIGKILL");
      await child.status;
    }
    await Deno.remove(home, { recursive: true });
  }
}

if (import.meta.main) {
  assert(
    Deno.args.length === 1,
    "Usage: deno run --allow-net=127.0.0.1 --allow-run --allow-read --allow-write --allow-env " +
      "scripts/verifyAgentE2E.ts <path-to-rmlui_visual_studio-or-rmlui_visual_web_bridge_headless>",
  );
  await verify(Deno.args[0]);
  console.log("Assistant E2E passed (statistics, approval, cube, replay, undo, SDK tool lifecycle).");
}
