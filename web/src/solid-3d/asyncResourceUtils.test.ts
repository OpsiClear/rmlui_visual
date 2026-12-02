import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  replaceAsyncResource,
  shouldCommitAsyncResource,
} from "./asyncResourceUtils.ts";

Deno.test("shouldCommitAsyncResource accepts the latest active request", () => {
  assertEquals(
    shouldCommitAsyncResource({
      cancelled: false,
      latestRequestId: 3,
      requestId: 3,
    }),
    true,
  );
});

Deno.test("shouldCommitAsyncResource rejects cancelled or stale requests", () => {
  assertEquals(
    shouldCommitAsyncResource({
      cancelled: true,
      latestRequestId: 3,
      requestId: 3,
    }),
    false,
  );
  assertEquals(
    shouldCommitAsyncResource({
      cancelled: false,
      latestRequestId: 4,
      requestId: 3,
    }),
    false,
  );
});

Deno.test("replaceAsyncResource disposes the previous resource when it changes", () => {
  const disposed: string[] = [];

  const nextResource = replaceAsyncResource({
    currentResource: "old",
    dispose: (resource) => disposed.push(resource),
    nextResource: "new",
  });

  assertEquals(nextResource, "new");
  assertEquals(disposed, ["old"]);
});

Deno.test("replaceAsyncResource skips disposal when the resource is unchanged", () => {
  const disposed: string[] = [];

  const nextResource = replaceAsyncResource({
    currentResource: "same",
    dispose: (resource) => disposed.push(resource),
    nextResource: "same",
  });

  assertEquals(nextResource, "same");
  assertEquals(disposed, []);
});
