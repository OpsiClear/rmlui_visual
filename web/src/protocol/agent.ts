import { record } from "./record.ts";

export const AGENT_MAX_TEXT_BYTES = 64 * 1024;
export const AGENT_MAX_TOOLS = 64;
export const AGENT_MAX_TOOL_SCHEMA_BYTES = 64 * 1024;
export const AGENT_MAX_TOOL_DESCRIPTION_BYTES = 4096;
export const AGENT_MAX_TOOL_ARGUMENT_BYTES = 1024 * 1024;
export const AGENT_MAX_MODEL_BYTES = 256;
export const AGENT_MAX_IMAGES = 4;
export const AGENT_MAX_IMAGE_BYTES = 8 * 1024 * 1024;

const phases = ["idle", "running", "approval", "error", "cancelled"] as const;
const roles = ["user", "assistant", "tool"] as const;
const accessModes = ["standard", "ask", "off"] as const;
const toolSources = ["builtin", "host", "python", "remote"] as const;
const toolEffects = ["ask", "allow", "deny"] as const;
const toolRules = ["default", ...toolEffects] as const;
const operations = [
  "send", "configure", "status", "login", "logout", "cancel",
  "approve", "reject", "new", "branch", "switch", "undo",
  "access", "permission", "resetPermissions", "allow", "dangerouslySkipPermissions",
] as const;

export type AgentPhase = typeof phases[number];
export type AgentAccess = typeof accessModes[number] | "dangerous";
export type AgentToolSource = typeof toolSources[number];
export type AgentToolRule = typeof toolRules[number];

export interface AgentToolInfo {
  /** Host registration ID, replaced even when a name is reused. */
  id: string;
  name: string;
  description: string;
  source: AgentToolSource;
  /** Session override, or "default" to follow the registration's approval setting. */
  rule: AgentToolRule;
  /** Decision after applying the host's restrictions and session access mode. */
  effective: typeof toolEffects[number];
  /** A session grant is forbidden. Use effective to tell whether dangerous mode still requires review. */
  alwaysAsk: boolean;
}

export interface AgentProvider {
  id: string;
  label: string;
  login: boolean;
}

export interface AgentMessage {
  role: typeof roles[number];
  text: string;
  images: number;
}

export interface AgentConversation {
  id: string;
  title: string;
}

export interface AgentApproval {
  id: string;
  name: string;
  arguments: string;
}

export interface AgentSnapshot {
  revision: number;
  conversation: string;
  provider: string;
  model: string;
  phase: AgentPhase;
  status: string;
  account: string;
  connected: boolean;
  canUndo: boolean;
  models: string[];
  conversations: AgentConversation[];
  messages: AgentMessage[];
  approval: AgentApproval | null;
  providers: AgentProvider[];
  /** Hosts without session permissions omit both access and tools. */
  access?: AgentAccess;
  tools?: AgentToolInfo[];
  /** Only true when the host explicitly authorizes trusted clients to skip ordinary review in this session. */
  dangerousAvailable?: boolean;
}

export interface AgentCommand {
  op: typeof operations[number];
  text?: string;
  provider?: string;
  model?: string;
  conversation?: string;
  approval?: string;
  selection?: boolean;
  images?: string[];
  access?: typeof accessModes[number];
  /** Registration ID from AgentToolInfo, not the tool name or SDK callback ID. */
  tool?: string;
  rule?: AgentToolRule;
}

export type WorkbenchAgentToolMessage = { type: "WorkbenchAgentToolMessage"; id: string } & (
  | { op: "register"; name: string; description: string; schema: string; approval: boolean }
  | { op: "unregister" }
  | { op: "result"; callId: string; ok: boolean; text: string }
);

export type AgentToolMessage = { type: "AgentToolMessage"; id: string } & (
  | { op: "registered"; ok: boolean; text: string }
  | { op: "unregistered"; ok: boolean; text: string }
  | { op: "call"; callId: string; arguments: string }
  | { op: "cancel"; callId: string }
);

const id = (value: unknown): value is string => typeof value === "string" && /^[A-Za-z0-9_.-]{1,128}$/.test(value);
const oneOf = (names: readonly string[], value: unknown) => typeof value === "string" && names.includes(value);

function exactSize(value: Record<string, unknown>, size: number): boolean {
  for (const _ in value) if (--size < 0) return false;
  return size === 0;
}

function validToolInfo(tool: unknown, access: unknown): tool is AgentToolInfo {
  if (!record(tool) || !exactSize(tool, 7) || !id(tool.id) || !isAgentToolName(tool.name) ||
    !fitsUtf8(tool.description, AGENT_MAX_TOOL_DESCRIPTION_BYTES) || !/\S/.test(tool.description) ||
    !oneOf(toolSources, tool.source) || !oneOf(toolRules, tool.rule) || !oneOf(toolEffects, tool.effective) ||
    typeof tool.alwaysAsk !== "boolean" || (tool.alwaysAsk && tool.rule === "allow")) return false;
  if (access === "off" || tool.rule === "deny") return tool.effective === "deny";
  if (access === "ask" || tool.rule === "ask") return tool.effective === "ask";
  if (access === "dangerous") return tool.effective === "allow" || (tool.alwaysAsk && tool.effective === "ask");
  if (tool.alwaysAsk) return tool.effective === "ask";
  return tool.rule === "default" ? tool.effective !== "deny" : tool.effective === tool.rule;
}

function validPermissions(state: Record<string, unknown>, pending: string | undefined): boolean {
  if (!("access" in state || "tools" in state || "dangerousAvailable" in state)) return true;
  const { access, tools, dangerousAvailable } = state;
  if ("dangerousAvailable" in state && typeof dangerousAvailable !== "boolean") return false;
  if (access === "dangerous" ? dangerousAvailable !== true : !oneOf(accessModes, access)) return false;
  if (!Array.isArray(tools) || tools.length > AGENT_MAX_TOOLS) return false;
  if (!tools.length) return pending === undefined;
  const ids = new Set<string>();
  const names = new Set<string>();
  for (const tool of tools) {
    if (!validToolInfo(tool, access) || ids.has(tool.id) || names.has(tool.name)) return false;
    ids.add(tool.id);
    names.add(tool.name);
    if (tool.name === pending && tool.effective === "ask") pending = undefined;
  }
  return pending === undefined;
}

export function isAgentSnapshot(value: unknown): value is AgentSnapshot {
  if (!record(value) || typeof value.revision !== "number" || !Number.isSafeInteger(value.revision) ||
    value.revision < 0 || (value.conversation !== "" && !id(value.conversation)) || !id(value.provider) ||
    typeof value.model !== "string" || !oneOf(phases, value.phase) || typeof value.status !== "string" ||
    typeof value.account !== "string" || typeof value.connected !== "boolean" || typeof value.canUndo !== "boolean") {
    return false;
  }
  const approval = value.approval;
  let pending: string | undefined;
  if (value.phase === "approval") {
    if (!record(approval) || !id(approval.id) || typeof approval.name !== "string" || !approval.name ||
      !fitsUtf8(approval.arguments, AGENT_MAX_TEXT_BYTES)) return false;
    pending = approval.name;
  } else if (approval !== null) return false;
  if (!validPermissions(value, pending)) return false;
  return Array.isArray(value.providers) && value.providers.every((provider) =>
    record(provider) && id(provider.id) && typeof provider.label === "string" && typeof provider.login === "boolean"
  ) && Array.isArray(value.models) && value.models.every((model) => typeof model === "string") &&
    Array.isArray(value.conversations) && value.conversations.every((entry) =>
      record(entry) && id(entry.id) && typeof entry.title === "string"
    ) && Array.isArray(value.messages) && value.messages.every((message) =>
      record(message) && oneOf(roles, message.role) && typeof message.text === "string" &&
      typeof message.images === "number" && Number.isInteger(message.images) &&
      message.images >= 0 && message.images <= AGENT_MAX_IMAGES
    );
}

export function fitsUtf8(value: unknown, limit: number): value is string {
  if (typeof value !== "string" || value.length > limit) return false;
  if (value.length * 3 <= limit) return true;
  let bytes = 0;
  for (let i = 0; i < value.length; i++) {
    const point = value.codePointAt(i)!;
    bytes += point < 0x80 ? 1 : point < 0x800 ? 2 : point < 0x10000 ? 3 : 4;
    if (bytes > limit) return false;
    if (point >= 0x10000) i++;
  }
  return true;
}

export function isAgentToolName(value: unknown): value is string {
  return typeof value === "string" && /^[A-Za-z0-9_-]{1,64}$/.test(value);
}

export function isAgentToolMessage(value: unknown): value is AgentToolMessage {
  if (!record(value) || value.type !== "AgentToolMessage" || !isAgentToolName(value.id)) return false;
  if (value.op === "registered" || value.op === "unregistered") {
    return typeof value.ok === "boolean" && fitsUtf8(value.text, AGENT_MAX_TEXT_BYTES);
  }
  if (typeof value.callId !== "string" || !value.callId) return false;
  // The SDK must be able to reply to a call even when its argument JSON is invalid.
  return value.op === "cancel" || (value.op === "call" && typeof value.arguments === "string");
}

export function isWorkbenchAgentToolMessage(value: unknown): value is WorkbenchAgentToolMessage {
  if (!record(value) || value.type !== "WorkbenchAgentToolMessage" || !isAgentToolName(value.id)) return false;
  switch (value.op) {
    case "register":
      return exactSize(value, 7) && isAgentToolName(value.name) && typeof value.approval === "boolean" &&
        fitsUtf8(value.description, AGENT_MAX_TOOL_DESCRIPTION_BYTES) && /\S/.test(value.description) &&
        fitsUtf8(value.schema, AGENT_MAX_TOOL_SCHEMA_BYTES) && value.schema.length > 0;
    case "unregister":
      return exactSize(value, 3);
    case "result":
      return exactSize(value, 6) && typeof value.callId === "string" && value.callId.length > 0 &&
        typeof value.ok === "boolean" && fitsUtf8(value.text, AGENT_MAX_TEXT_BYTES);
    default:
      return false;
  }
}

// Check the PNG/JPEG signatures, padding bits and combined size without decoding a second copy.
const imageUrl = /^data:image\/(?:png;base64,iVBORw0KGg[o-r]|jpeg;base64,\/9j\/)[A-Za-z0-9+/]*={0,2}$/;

function validImages(images: unknown): boolean {
  if (!Array.isArray(images) || images.length > AGENT_MAX_IMAGES) return false;
  let bytes = 0;
  for (const image of images) {
    if (typeof image !== "string") return false;
    const length = image.length - image.indexOf(",") - 1;
    const padding = image.endsWith("==") ? 2 : image.endsWith("=") ? 1 : 0;
    bytes += length / 4 * 3 - padding;
    if (length % 4 || bytes > AGENT_MAX_IMAGE_BYTES || !imageUrl.test(image) ||
      (padding === 1 && !/[AEIMQUYcgkosw048]=$/.test(image)) ||
      (padding === 2 && !/[AQgw]==$/.test(image))) return false;
  }
  return true;
}

const legacyFields: Record<Exclude<keyof AgentCommand, "access" | "tool" | "rule">, true> = {
  op: true, text: true, provider: true, model: true, conversation: true, approval: true, selection: true, images: true,
};

export function isAgentCommand(value: unknown): value is AgentCommand {
  if (!record(value) || !oneOf(operations, value.op)) return false;
  switch (value.op) {
    case "access":
      return exactSize(value, 2) && oneOf(accessModes, value.access);
    case "permission":
      return exactSize(value, 3) && id(value.tool) && oneOf(toolRules, value.rule);
    case "resetPermissions":
    case "dangerouslySkipPermissions":
      return exactSize(value, 1);
    case "allow":
      return exactSize(value, 2) && id(value.approval);
  }
  for (const field in value) if (!Object.hasOwn(legacyFields, field)) return false;
  const { op, text = "", provider = "", model = "", conversation = "", approval = "", selection = false, images } = value;
  if (op === "send") {
    if (!fitsUtf8(text, AGENT_MAX_TEXT_BYTES) || !/\S/.test(text) || typeof selection !== "boolean" ||
      (images !== undefined && !validImages(images))) return false;
  } else if (text !== "" || selection !== false ||
    (images !== undefined && (!Array.isArray(images) || images.length !== 0))) return false;
  if (op === "configure") {
    if (!id(provider) || !fitsUtf8(model, AGENT_MAX_MODEL_BYTES) || /\p{Cc}/u.test(model)) return false;
  } else if (provider !== "" || model !== "") return false;
  if (op === "switch" ? !id(conversation) : conversation !== "") return false;
  return op === "approve" || op === "reject" ? id(approval) : approval === "";
}
