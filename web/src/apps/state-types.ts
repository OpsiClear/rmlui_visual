/**
 * State definition types for the composition-based app system.
 *
 * Apps define their state ownership model using these types:
 * - ClientState: Local-only state, optionally persisted to localStorage
 * - ServerState: Server is source of truth, reset on disconnect
 * - SyncState: Bidirectional sync with throttling and conflict resolution
 */

import type { Message } from "../WebsocketMessages.ts";

// =============================================================================
// Type Helpers
// =============================================================================

/**
 * Extract a specific message type from the Message union by its type field.
 *
 * This enables type-safe handler signatures by narrowing the message type
 * based on the discriminant field.
 *
 * @example
 * ```typescript
 * type SliderMsg = MessageByType<"GuiSliderMessage">;
 * // SliderMsg = GuiSliderMessage
 * ```
 */
export type MessageByType<T extends Message["type"]> = Extract<
  Message,
  { type: T }
>;

// =============================================================================
// Client State
// =============================================================================

/**
 * Client-only state definition.
 *
 * This state lives entirely in the browser and never syncs with the server.
 * Ideal for UI preferences, collapsed panels, local settings.
 *
 * @template TState The shape of the client state
 *
 * @example
 * ```typescript
 * const clientDef: ClientState<{ collapsed: boolean }> = {
 *   initial: { collapsed: false },
 *   persist: true,
 *   persistKey: 'my-app-prefs',
 * };
 * ```
 */
export interface ClientState<TState> {
  /** Initial state value. */
  initial: TState;
  /** Whether to persist to localStorage. Defaults to false. */
  persist?: boolean;
  /** Key for localStorage. Required if persist is true. */
  persistKey?: string;
}

// =============================================================================
// Server State
// =============================================================================

/**
 * Server-driven state definition.
 *
 * The server is the source of truth. The client receives updates via messages
 * and applies them using colocated handlers. State resets on disconnect.
 *
 * @template TState The shape of the server state
 * @template TMessageType Union of message type strings this state handles
 *
 * @example
 * ```typescript
 * const serverDef: ServerState<{ items: string[] }, "AddItemMessage" | "RemoveItemMessage"> = {
 *   fallback: { items: [] },
 *   handlers: {
 *     AddItemMessage: (state, msg) => { state.items.push(msg.item); },
 *     RemoveItemMessage: (state, msg) => {
 *       state.items = state.items.filter(i => i !== msg.item);
 *     },
 *   },
 * };
 * ```
 */
export interface ServerState<
  TState,
  TMessageType extends string = string,
> {
  /** Default state before connection or after disconnect. */
  fallback: TState;

  /**
   * Message handlers keyed by message type.
   * Each handler receives the current state (mutable) and the message.
   * Use produce-style mutations.
   *
   * Note: Handler signatures use `any` for the message parameter due to TypeScript's
   * contravariant parameter checking - typed handlers (msg: SpecificMessage) can't
   * be assigned to index signatures ([x: string]: (msg: unknown) => void).
   *
   * For type safety in handlers, use MessageByType<K> to extract specific types:
   * ```typescript
   * handlers: {
   *   GuiSliderMessage: (state, msg) => {
   *     const typed = msg as MessageByType<"GuiSliderMessage">;
   *     state.value = typed.value;
   *   },
   * }
   * ```
   */
  handlers: {
    [K in TMessageType]?: (
      state: TState,
      // deno-lint-ignore no-explicit-any
      msg: any,
    ) => void;
  };

  /**
   * Optional custom disconnect behavior.
   * If not provided, state resets to fallback.
   *
   * @param state Current state at disconnect time
   * @returns New state after disconnect
   */
  onDisconnect?: (state: TState) => TState;
}

// =============================================================================
// Synced State
// =============================================================================

/**
 * Conflict resolution strategy for synced state.
 */
export type ConflictStrategy = "server-wins" | "last-write-wins";

/**
 * Bidirectional synced state definition.
 *
 * Both client and server can update this state. Client changes are sent
 * to the server (with optional throttling), and server messages update
 * the client state.
 *
 * @template TState The shape of the synced state
 * @template TOutMessage Message type sent to server
 * @template TMessageType Union of message type strings from server
 *
 * @example
 * ```typescript
 * const syncDef: SyncState<
 *   { value: number },
 *   { type: "UpdateValueMessage"; value: number },
 *   "SetValueMessage"
 * > = {
 *   initial: { value: 0 },
 *   toServer: (state, prev) => ({
 *     type: "UpdateValueMessage",
 *     value: state.value,
 *   }),
 *   handlers: {
 *     SetValueMessage: (state, msg) => { state.value = msg.value; },
 *   },
 *   throttleMs: 50,
 *   conflictStrategy: 'server-wins',
 * };
 * ```
 */
export interface SyncState<
  TState,
  TOutMessage = unknown,
  TMessageType extends string = string,
> {
  /** Initial state value. */
  initial: TState;

  /**
   * Transform state change to server message.
   *
   * @param state Current state after update
   * @param prev Previous state before update
   * @returns Message to send to server
   */
  toServer: (state: TState, prev: TState) => TOutMessage;

  /**
   * Message handlers for server -> client updates.
   * Same pattern as ServerState handlers - uses `any` for message parameter.
   *
   * Use MessageByType<K> for type-safe access to message properties.
   */
  handlers: {
    [K in TMessageType]?: (
      state: TState,
      // deno-lint-ignore no-explicit-any
      msg: any,
    ) => void;
  };

  /**
   * Minimum milliseconds between client -> server updates.
   * Defaults to 0 (no throttling).
   */
  throttleMs?: number;

  /**
   * How to resolve conflicts when server and client update simultaneously.
   *
   * - "server-wins": Server state always takes precedence (recommended).
   *   Any server update immediately overwrites client state.
   *
   * - "last-write-wins": Client update takes precedence ONLY if it hasn't
   *   been sent yet (pending in throttle queue). Once the client update is
   *   transmitted, subsequent server responses will apply normally.
   *   Note: This is NOT true last-write-wins (requires server timestamps).
   *   Use with caution - may cause inconsistent state.
   *
   * Defaults to "server-wins".
   */
  conflictStrategy?: ConflictStrategy;
}

// =============================================================================
// State Store Interfaces (Runtime)
// =============================================================================

/**
 * Runtime store for client state.
 */
export interface ClientStateStore<TState> {
  /** Current state (reactive). */
  readonly state: TState;
  /** Update a single key. */
  set<K extends keyof TState>(key: K, value: TState[K]): void;
  /** Update multiple keys. */
  update(partial: Partial<TState>): void;
  /** Reset to initial state. */
  reset(): void;
}

/**
 * Runtime store for server state.
 */
export interface ServerStateStore<TState> {
  /** Current state (reactive). */
  readonly state: TState;
  /** Message types this store handles. */
  readonly handles: readonly string[];
  /**
   * Apply a local optimistic mutation to server-owned state.
   * Use sparingly for UI responsiveness when the server will echo the same
   * change back over the transport.
   */
  mutateLocal(mutator: (state: TState) => void): void;
  /** Apply a message from the server. Returns true if a handler processed it. */
  applyMessage(msg: Message): boolean;
  /** Handle disconnect (reset or custom behavior). */
  handleDisconnect(): void;
  /** Reset to fallback state. */
  reset(): void;
}

/**
 * Runtime store for synced state.
 */
export interface SyncedStateStore<TState> {
  /** Current state (reactive). */
  readonly state: TState;
  /** Message types this store handles. */
  readonly handles: readonly string[];
  /** Update state from client side (triggers server sync). */
  setFromClient(updates: Partial<TState>): void;
  /** Apply a message from the server. Returns true if a handler processed it. */
  applyFromServer(msg: Message): boolean;
  /** Clear any pending throttled updates. */
  clearPending(): void;
  /** Reset to initial state. */
  reset(): void;
}
