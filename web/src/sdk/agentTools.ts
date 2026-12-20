import {
  AGENT_MAX_TEXT_BYTES,
  AGENT_MAX_TOOL_ARGUMENT_BYTES,
  AGENT_MAX_TOOL_DESCRIPTION_BYTES,
  AGENT_MAX_TOOL_SCHEMA_BYTES,
  type AgentToolInfo,
  type AgentToolMessage,
  fitsUtf8,
  isAgentToolName,
  type WorkbenchAgentToolMessage,
} from "../protocol/agent.ts";
import { record } from "../protocol/record.ts";
import type { AgentToolOptions, AgentToolResult } from "./agentApi.ts";

type Acknowledgement = Extract<AgentToolMessage, { op: "registered" | "unregistered" }>;

interface Registration {
  name: string;
  execute: AgentToolOptions["execute"];
  approval: boolean;
  hostId?: string;
  expected: Acknowledgement["op"];
  ack?: Acknowledgement;
  lastCallId?: string;
  calls: Map<string, AbortController>;
}

// JSON.stringify alone silently drops undefined fields and turns non-finite numbers into null.
function toolJson(value: unknown): string {
  return JSON.stringify(value, (_key, item: unknown) => {
    if (item === null || typeof item === "string" || typeof item === "boolean" ||
      Number.isFinite(item) || Array.isArray(item) || record(item)) return item;
    throw new TypeError("Expected finite JSON data");
  });
}

function abortCalls(tool: Registration): void {
  for (const controller of tool.calls.values()) controller.abort();
  tool.calls.clear();
}

export class AgentToolRegistry {
  private tools = new Map<string, Registration>();

  constructor(
    private readonly send: (message: WorkbenchAgentToolMessage) => void,
    private readonly wait: (ready: () => boolean, label: string) => Promise<void>,
    private readonly catalog: () => readonly AgentToolInfo[] | undefined,
  ) {}

  async register(options: AgentToolOptions): Promise<() => Promise<void>> {
    if (!record(options)) throw new TypeError("Expected assistant tool options");
    const { name, description, schema, approval = true, execute } = options;
    if (!isAgentToolName(name)) throw new TypeError("Invalid assistant tool name");
    if (!fitsUtf8(description, AGENT_MAX_TOOL_DESCRIPTION_BYTES) || !/\S/.test(description)) {
      throw new TypeError("Invalid assistant tool description");
    }
    if (typeof approval !== "boolean") throw new TypeError("Tool approval must be a boolean");
    if (typeof execute !== "function") throw new TypeError("Tool execute must be a function");
    if (!record(schema) || schema.type !== "object") {
      throw new TypeError('Tool schema must be a JSON object with type "object"');
    }
    for (const tool of this.tools.values()) {
      if (tool.name === name) throw new Error(`Assistant tool already registered: ${name}`);
    }
    const json = toolJson(schema);
    if (!fitsUtf8(json, AGENT_MAX_TOOL_SCHEMA_BYTES)) throw new TypeError("Tool schema exceeds 64 KiB");
    const catalog = this.catalog();
    const previous = catalog?.find((entry) => entry.name === name)?.id;
    const id = crypto.randomUUID();
    const tool: Registration = { name, execute, approval, expected: "registered", calls: new Map() };
    this.tools.set(id, tool);
    let sent = false;
    try {
      this.send({ type: "WorkbenchAgentToolMessage", op: "register", id, name, description, schema: json, approval });
      sent = true;
      await this.confirm(tool, catalog && ((tools) => {
        const entry = tools.find((info) => info.name === name);
        if (entry?.source !== "remote" || entry.id === previous) return false;
        tool.hostId = entry.id;
        return true;
      }));
    } catch (error) {
      // The host may already have installed the tool when acknowledgement or publication times out.
      if (this.tools.delete(id) && sent && tool.ack?.ok !== false) {
        abortCalls(tool);
        this.send({ type: "WorkbenchAgentToolMessage", op: "unregister", id });
      }
      throw error;
    }
    let disposal: Promise<void> | undefined;
    return () => disposal ??= this.unregister(id);
  }

  private async confirm(tool: Registration, published?: (tools: readonly AgentToolInfo[]) => boolean): Promise<void> {
    const action = tool.expected === "registered" ? "registration" : "unregistration";
    // The private acknowledgement and the shared catalog can arrive in different frames, in either order.
    await this.wait(() => {
      if (!tool.ack) return false;
      if (!tool.ack.ok || !published) return true;
      const tools = this.catalog();
      return !!tools && published(tools);
    }, `assistant tool ${action}`);
    if (!tool.ack?.ok) throw new Error(tool.ack?.text || `Assistant tool ${action} refused`);
  }

  private async unregister(id: string): Promise<void> {
    const tool = this.tools.get(id);
    if (!tool || tool.expected === "unregistered") return;
    tool.expected = "unregistered";
    tool.ack = undefined;
    abortCalls(tool);
    if (!this.tools.has(id)) return;
    try {
      this.send({ type: "WorkbenchAgentToolMessage", op: "unregister", id });
      await this.confirm(tool, tool.hostId ? (tools) => !tools.some((entry) => entry.id === tool.hostId) : undefined);
    } finally {
      this.tools.delete(id);
    }
  }

  clear(): void {
    if (!this.tools.size) return;
    // Abort listeners can synchronously dispose any registration on this connection.
    const detached = this.tools;
    this.tools = new Map();
    for (const tool of detached.values()) abortCalls(tool);
  }

  receive(message: AgentToolMessage): void {
    const tool = this.tools.get(message.id);
    if (!tool) return;
    switch (message.op) {
      case "registered":
      case "unregistered":
        if (tool.expected === message.op && !tool.ack) tool.ack = message;
        break;
      case "cancel":
        tool.calls.get(message.callId)?.abort();
        tool.calls.delete(message.callId);
        break;
      case "call": {
        if (tool.expected !== "registered" || !tool.ack?.ok ||
          tool.lastCallId === message.callId || tool.calls.has(message.callId)) return;
        const controller = new AbortController();
        tool.lastCallId = message.callId;
        tool.calls.set(message.callId, controller);
        void this.invoke(tool, message, controller.signal);
        break;
      }
    }
  }

  private async invoke(
    tool: Registration,
    message: Extract<AgentToolMessage, { op: "call" }>,
    signal: AbortSignal,
  ): Promise<void> {
    // Apply the entire incoming batch, including any cancellation, before entering user code.
    await Promise.resolve();
    if (signal.aborted) return;
    const { id, callId } = message;
    const respond = (ok: boolean, text: string) => {
      if (signal.aborted) return;
      tool.calls.delete(callId);
      this.send({ type: "WorkbenchAgentToolMessage", op: "result", id, callId, ok, text });
    };
    const review = tool.approval ||
      (tool.hostId && this.catalog()?.find((entry) => entry.id === tool.hostId)?.effective === "ask");
    if (!fitsUtf8(message.arguments, review ? AGENT_MAX_TEXT_BYTES : AGENT_MAX_TOOL_ARGUMENT_BYTES)) {
      return respond(false, "Tool arguments are too large");
    }
    let args: unknown;
    try {
      args = JSON.parse(message.arguments);
    } catch {
      return respond(false, "Invalid tool arguments");
    }
    if (!record(args)) return respond(false, "Tool arguments must be a JSON object");
    let result: AgentToolResult;
    try {
      const { execute } = tool;
      result = await execute(args, signal);
    } catch {
      return respond(false, "Tool callback failed");
    }
    if (signal.aborted) return;
    let text: string;
    try {
      text = typeof result === "string" ? result : toolJson(result);
    } catch {
      return respond(false, "Tool result must be finite JSON data");
    }
    if (!fitsUtf8(text, AGENT_MAX_TEXT_BYTES)) return respond(false, "Tool result exceeds 64 KiB");
    respond(true, text);
  }
}
