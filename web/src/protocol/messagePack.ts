import { encode, type EncoderOptions } from "@msgpack/msgpack";

/**
 * Encodes a value as MessagePack bytes that `WebSocket.send` accepts.
 *
 * The library always writes into an `ArrayBuffer`, but its declared return type
 * also allows a `SharedArrayBuffer`.
 */
export function encodeMessagePack(
  value: unknown,
  options?: EncoderOptions,
): Uint8Array<ArrayBuffer> {
  return encode(value, options) as Uint8Array<ArrayBuffer>;
}
