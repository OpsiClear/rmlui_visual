import {
  assertEquals,
  assertMatch,
  assertRejects,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { fetchVSCodeThemeWithIncludes, parseThemeJson } from "./VSCodeTheme.ts";

Deno.test("parseThemeJson preserves strings while stripping JSONC syntax", () => {
  const theme = parseThemeJson(String.raw`{
    "$schema": "vscode://schemas/color-theme",
    "name": "JSONC Theme",
    "type": "light", // line comment
    /* multi
       line */
    "colors": {
      "url": "https://example.com/a//b",
      "httpUrl": "http://example.com/a//b",
      "note": "/* keep */ \"quoted\",]",
      "brace": ",}", /* trailing object comma */
    },
    "tokenColors": [ { "scope": "comment", }, // trailing array comma
    ], /* trailing root comma */
  }`);

  assertEquals(theme, {
    name: "JSONC Theme",
    type: "light",
    colors: {
      url: "https://example.com/a//b",
      httpUrl: "http://example.com/a//b",
      note: '/* keep */ "quoted",]',
      brace: ",}",
    },
  });
});

Deno.test("parseThemeJson preserves defaults and rejects malformed JSONC", () => {
  assertEquals(parseThemeJson("{/* empty */}"), {
    name: "Imported Theme",
    type: "dark",
    colors: {},
  });
  assertThrows(() => parseThemeJson('{"colors": [,]}'), SyntaxError);
  assertThrows(() => parseThemeJson('{"name": tr/* split */ue}'), SyntaxError);
  assertThrows(() => parseThemeJson("{} /* unfinished"), SyntaxError);
});

async function withThemeResponses(
  responses: Record<string, string>,
  run: (requests: string[], warnings: string[]) => Promise<void>,
): Promise<void> {
  const originalFetch = globalThis.fetch;
  const originalWarn = console.warn;
  const requests: string[] = [];
  const warnings: string[] = [];

  try {
    globalThis.fetch = (input) => {
      const url = String(input);
      requests.push(url);
      const body = responses[url];
      return Promise.resolve(
        body === undefined
          ? new Response(null, { status: 404, statusText: "Not Found" })
          : new Response(body),
      );
    };
    console.warn = (...args: unknown[]) => warnings.push(args.join(" "));
    await run(requests, warnings);
  } finally {
    globalThis.fetch = originalFetch;
    console.warn = originalWarn;
  }
}

Deno.test("loads a relative include chain with the child colors taking precedence", async () => {
  const child = "https://example.com/themes/sub/child.json";
  const parent = "https://example.com/themes/base.json";
  const grandparent = "https://example.com/themes/grandparent.json";

  await withThemeResponses({
    [child]: `{
      "name": "Child", "type": "light",
      "include": "../base.json", // inherit from the parent
      "colors": { "editor.background": "#fff", },
    }`,
    [parent]: `{
      "name": "Parent", "type": "dark", "include": "./grandparent.json",
      "colors": { "editor.background": "#222", "editor.foreground": "#333" }
    }`,
    [grandparent]: `{
      "colors": { "editor.foreground": "#aaa", "focusBorder": "#00f" }
    }`,
  }, async (requests, warnings) => {
    assertEquals(await fetchVSCodeThemeWithIncludes(child), {
      name: "Child",
      type: "light",
      colors: {
        "editor.background": "#fff",
        "editor.foreground": "#333",
        "focusBorder": "#00f",
      },
    });
    assertEquals(requests, [child, parent, grandparent]);
    assertEquals(warnings, []);
  });
});

Deno.test("resolves relative and root-relative theme paths and preserves queries", async () => {
  await withThemeResponses({
    "themes/child.json": '{"include":"base.json"}',
    "themes/base.json": '{"colors":{"focusBorder":"#00f"}}',
    "/themes/sub/child.json": '{"include":"../base.json?version=2"}',
    "/themes/base.json?version=2": '{"colors":{"focusBorder":"#0f0"}}',
  }, async (requests, warnings) => {
    assertEquals(
      (await fetchVSCodeThemeWithIncludes("themes/child.json")).colors,
      { focusBorder: "#00f" },
    );
    assertEquals(
      (await fetchVSCodeThemeWithIncludes("/themes/sub/child.json")).colors,
      { focusBorder: "#0f0" },
    );
    assertEquals(requests, [
      "themes/child.json",
      "themes/base.json",
      "/themes/sub/child.json",
      "/themes/base.json?version=2",
    ]);
    assertEquals(warnings, []);
  });
});

Deno.test("stops cyclic includes before fetching the same theme again", async () => {
  await withThemeResponses({
    "a.json": '{"include":"b.json","colors":{"editor.background":"#111"}}',
    "b.json":
      '{"include":"./sub/../a.json#alias","colors":{"editor.background":"#222","focusBorder":"#00f"}}',
    "self.json": '{"include":"./self.json","colors":{"focusBorder":"#0f0"}}',
  }, async (requests, warnings) => {
    assertEquals((await fetchVSCodeThemeWithIncludes("a.json")).colors, {
      "editor.background": "#111",
      "focusBorder": "#00f",
    });
    assertEquals((await fetchVSCodeThemeWithIncludes("self.json")).colors, {
      focusBorder: "#0f0",
    });
    assertEquals(requests, ["a.json", "b.json", "self.json"]);
    assertEquals(warnings.length, 2);
    assertMatch(warnings[0], /Cyclic theme include: a\.json/);
    assertMatch(warnings[1], /Cyclic theme include: self\.json/);
  });
});

Deno.test("keeps child colors when an include fails and rejects a failed root fetch", async () => {
  await withThemeResponses({
    "child.json": '{"include":"missing.json","colors":{"focusBorder":"#00f"}}',
  }, async (requests, warnings) => {
    assertEquals((await fetchVSCodeThemeWithIncludes("child.json")).colors, {
      focusBorder: "#00f",
    });
    await assertRejects(
      () => fetchVSCodeThemeWithIncludes("missing.json"),
      Error,
      "Failed to fetch theme: 404 Not Found",
    );
    assertEquals(requests, ["child.json", "missing.json", "missing.json"]);
    assertEquals(warnings.length, 1);
    assertMatch(warnings[0], /Failed to fetch theme: 404 Not Found/);
  });
});
