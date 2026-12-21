import {
  assertEquals,
  assertRejects,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  fetchVSCodeTheme,
  fetchVSCodeThemeWithIncludes,
  loadVSCodeThemeFromFile,
  parseThemeJson,
} from "./VSCodeTheme.ts";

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

Deno.test("standalone JSONC imports normalize VS Code kinds and reject unresolved includes", async () => {
  const file = new File(['\uFEFF{/*palette*/"type":"hc-light","colors":{"foreground":"#123",},}'], "mine.jsonc");
  assertEquals(await loadVSCodeThemeFromFile(file), {
    name: "Imported Theme", type: "hcLight", colors: { foreground: "#123" },
  });
  assertThrows(() => parseThemeJson('{"type":"unsupported"}'), Error, "Unsupported theme type");
  assertThrows(() => parseThemeJson('{"include":false}'), Error, "nonempty path");
  await assertRejects(
    () => loadVSCodeThemeFromFile(new File(['{"include":"base.json"}'], "child.json")),
    Error,
    "without a URL",
  );
});

async function withThemeResponses(
  responses: Record<string, string>,
  run: (requests: string[]) => Promise<void>,
): Promise<void> {
  const originalFetch = globalThis.fetch;
  const requests: string[] = [];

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
    await run(requests);
  } finally {
    globalThis.fetch = originalFetch;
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
      "colors": { "editor.background": "#fff", "input.border": "default", },
    }`,
    [parent]: `{
      "name": "Parent", "type": "dark", "include": "./grandparent.json",
      "colors": { "editor.background": "#222", "editor.foreground": "#333" }
    }`,
    [grandparent]: `{
      "colors": { "editor.foreground": "#aaa", "focusBorder": "#00f", "input.border": "#000" }
    }`,
  }, async (requests) => {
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
  });
});

Deno.test("resolves relative and root-relative theme paths and preserves queries", async () => {
  await withThemeResponses({
    "themes/child.json": '{"include":"base.json"}',
    "themes/base.json": '{"colors":{"focusBorder":"#00f"}}',
    "/themes/sub/child.json": '{"include":"../base.json?version=2"}',
    "/themes/base.json?version=2": '{"colors":{"focusBorder":"#0f0"}}',
  }, async (requests) => {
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
  });
});

Deno.test("stops cyclic includes before fetching the same theme again", async () => {
  await withThemeResponses({
    "a.json": '{"include":"b.json","colors":{"editor.background":"#111"}}',
    "b.json":
      '{"include":"./sub/../a.json#alias","colors":{"editor.background":"#222","focusBorder":"#00f"}}',
    "self.json": '{"include":"./self.json","colors":{"focusBorder":"#0f0"}}',
  }, async (requests) => {
    for (const file of ["a.json", "self.json"]) {
      await assertRejects(() => fetchVSCodeThemeWithIncludes(file), Error, "Cyclic theme include");
    }
    assertEquals(requests, ["a.json", "b.json", "self.json"]);
  });
});

Deno.test("a missing or unsupported include cannot silently apply a partial palette", async () => {
  await withThemeResponses({
    "child.json": '{"include":"missing.json","colors":{"focusBorder":"#00f"}}',
    "unsupported.json": '{"include":"file:///elsewhere.json"}',
  }, async (requests) => {
    await assertRejects(() => fetchVSCodeTheme("child.json"), Error, "without a URL");
    for (const file of ["child.json", "missing.json"]) {
      await assertRejects(() => fetchVSCodeThemeWithIncludes(file), Error, "Failed to fetch theme: 404 Not Found");
    }
    await assertRejects(
      () => fetchVSCodeThemeWithIncludes("unsupported.json"),
      Error,
      "Unsupported theme include URL",
    );
    assertEquals(requests, ["child.json", "child.json", "missing.json", "missing.json", "unsupported.json"]);
  });
});

Deno.test("bounds noncyclic include chains", async () => {
  const files = Object.fromEntries(Array.from({ length: 17 }, (_, index) =>
    [`${index}.json`, JSON.stringify({ include: `${index + 1}.json` })]
  ));
  await withThemeResponses(files, async (requests) => {
    await assertRejects(() => fetchVSCodeThemeWithIncludes("0.json"), Error, "exceed 16 levels");
    assertEquals(requests.at(-1), "16.json");
  });
});
