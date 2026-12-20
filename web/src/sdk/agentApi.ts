import type { AgentAccess, AgentCommand, AgentSnapshot, AgentToolInfo, AgentToolRule } from "../protocol/agent.ts";

export type AgentListener = (state: AgentSnapshot | null) => void;

export interface AgentSendOptions {
  /** Include the host's current selection for this turn only. */
  selection?: boolean;
  /** Base64 PNG or JPEG data URLs, never file paths. */
  images?: string[];
}

export type AgentToolResult =
  | null
  | boolean
  | number
  | string
  | readonly AgentToolResult[]
  | { readonly [key: string]: AgentToolResult };

export interface AgentToolOptions {
  name: string;
  description: string;
  /** JSON Schema with type "object". Validate the tool-specific fields in execute. */
  schema: Readonly<Record<string, unknown>>;
  /** Ask by default unless session permissions override it. Set false only for trusted, read-only callbacks. */
  approval?: boolean;
  /** Return text or finite JSON data up to 64 KiB. Stop work when the signal aborts. */
  execute: (
    args: Record<string, unknown>,
    signal: AbortSignal,
  ) => AgentToolResult | Promise<AgentToolResult>;
}

/** Commands are asynchronous on the host. Observe their results through snapshots. */
export class AgentApi {
  constructor(
    private readonly dispatch: (command: AgentCommand) => void,
    private readonly read: () => AgentSnapshot | null,
    private readonly listeners: Set<AgentListener>,
    private readonly register?: (options: AgentToolOptions) => Promise<() => Promise<void>>,
  ) {}

  /**
   * Register a callback for this connection on a host that permits assistant tools.
   * Resolves after host acknowledgement and, on hosts with session permissions, publication
   * in snapshot().tools. You can then call setToolPermission(name, rule) immediately.
   * Await the returned function to unregister. Grants do not carry over to a new registration.
   */
  async registerTool(options: AgentToolOptions): Promise<() => Promise<void>> {
    if (!this.register) throw new Error("Assistant tool registration is unavailable");
    return await this.register(options);
  }

  /** Null until the host shares an assistant, and after disconnect. */
  snapshot(): AgentSnapshot | null {
    const state = this.read();
    return state && structuredClone(state);
  }

  /** Listen for changes, including resets to null. Returns an unsubscribe function. */
  subscribe(listener: AgentListener): () => void {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }

  private editableTools(access?: AgentAccess): AgentToolInfo[] {
    const state = this.read();
    if (!state?.tools) throw new Error("Assistant tool permissions unavailable on this host");
    if (access === "dangerous" && state.dangerousAvailable !== true) {
      throw new Error("Dangerous assistant access unavailable on this host");
    }
    if (state.phase === "running" || state.phase === "approval") {
      throw new Error("Cannot change tool permissions during an assistant request");
    }
    return state.tools;
  }

  /** Restore standard access, ask for each allowed call, or turn all tools off without clearing rules. */
  setAccess(access: Exclude<AgentAccess, "dangerous">): void {
    this.editableTools();
    this.dispatch({ op: "access", access });
  }

  /**
   * Skip ordinary approval for current and future eligible tools, including SDK callbacks.
   * They may edit or disclose data without review. Applies to all conversations and trusted clients
   * in this session only, and requires host opt-in. Explicit ask/block rules and host limits remain.
   * Use setAccess("standard") to restore ordinary approval.
   */
  dangerouslySkipPermissions(): void {
    this.editableTools("dangerous");
    this.dispatch({ op: "dangerouslySkipPermissions" });
  }

  /** Set a rule for the current registration in this shared session. Use "default" to remove the override. */
  setToolPermission(name: string, rule: AgentToolRule): void {
    const tool = this.editableTools().find((entry) => entry.name === name);
    if (!tool) throw new Error(`Unknown assistant tool: ${name}`);
    if (tool.alwaysAsk && rule === "allow") throw new Error("This tool cannot receive a session grant");
    this.dispatch({ op: "permission", tool: tool.id, rule });
  }

  /** Restore standard access and the registration defaults for all tools in this session. */
  resetPermissions(): void {
    this.editableTools();
    this.dispatch({ op: "resetPermissions" });
  }

  /** Choose a provider from snapshot().providers. Omit model for its default. */
  configure(provider: string, model = ""): void {
    this.dispatch({ op: "configure", provider, model });
  }

  /** Refresh connection status and available models. */
  status(): void {
    this.dispatch({ op: "status" });
  }

  login(): void {
    this.dispatch({ op: "login" });
  }

  logout(): void {
    this.dispatch({ op: "logout" });
  }

  send(text: string, options?: AgentSendOptions): void {
    this.dispatch({ op: "send", text, selection: options?.selection, images: options?.images });
  }

  cancel(): void {
    this.dispatch({ op: "cancel" });
  }

  approve(approvalId: string): void {
    this.dispatch({ op: "approve", approval: approvalId });
  }

  /** Approve the pending call and allow this registration for the session, in standard mode only. */
  allowForSession(approvalId: string): void {
    const state = this.read();
    const approval = state?.approval;
    if (state?.access !== "standard" || !approval || approval.id !== approvalId ||
      !state.tools?.some((tool) => tool.name === approval.name && !tool.alwaysAsk)) {
      throw new Error("Session approval unavailable for this request");
    }
    this.dispatch({ op: "allow", approval: approvalId });
  }

  reject(approvalId: string): void {
    this.dispatch({ op: "reject", approval: approvalId });
  }

  newConversation(): void {
    this.dispatch({ op: "new" });
  }

  branch(): void {
    this.dispatch({ op: "branch" });
  }

  switchConversation(conversationId: string): void {
    this.dispatch({ op: "switch", conversation: conversationId });
  }

  /** Undo only the last eligible assistant edit, not an unrelated user action. */
  undo(): void {
    this.dispatch({ op: "undo" });
  }
}
