import {
  assertEquals,
  assertMatch,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { generateUploadUuid } from "./uploadUuid.ts";

const uuidV4 =
  /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;

Deno.test("generateUploadUuid uses randomUUID when available", () => {
  const expected = "01234567-89ab-4def-8123-456789abcdef";
  const id = generateUploadUuid({
    randomUUID: () => expected,
    getRandomValues() {
      throw new Error("getRandomValues should only run as a fallback");
    },
  });

  assertEquals(id, expected);
  assertMatch(id, uuidV4);
});

Deno.test("generateUploadUuid masks version and variant bits in the fallback", () => {
  const id = generateUploadUuid({
    getRandomValues(bytes) {
      if (!(bytes instanceof Uint8Array)) {
        throw new Error("Expected Uint8Array");
      }
      assertEquals(bytes.length, 16);
      bytes.fill(0xff);
      bytes[0] = 0x01;
      return bytes;
    },
  });

  assertEquals(id, "01ffffff-ffff-4fff-bfff-ffffffffffff");
  assertMatch(id, uuidV4);
});
