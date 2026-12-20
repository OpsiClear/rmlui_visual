import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import { syncSearchParamServer } from "./SearchParamsUtils.tsx";
import { getDefaultServerFromUrl, getInitialViewerUrlState } from "./viewerBootState.ts";

Deno.test("a live viewer uses only its own bridge's initial color scheme", async () => {
  const browser = new BrowserWindow({ url: "https://viewer.test/" });
  try {
    const view = browser as unknown as Window & typeof globalThis;
    const mode = () => getInitialViewerUrlState(view).fallbackMode;
    const platform = view.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
    const hint = platform === "dark" ? "light" : "dark";
    const meta = view.document.createElement("meta");
    meta.id = "rmlui-color-scheme";
    meta.name = "color-scheme";
    meta.content = "light dark";
    view.document.head.append(meta);
    assertEquals(mode(), platform);
    meta.content = hint;
    assertEquals(mode(), hint);
    view.history.replaceState(null, "", "?websocket=wss://viewer.test/live");
    assertEquals(mode(), hint);
    view.history.replaceState(null, "", "?websocket=wss://viewer.test:8443/live");
    assertEquals(mode(), platform);
    view.history.replaceState(null, "", "?standalone=1");
    assertEquals(mode(), undefined);
  } finally {
    await browser.happyDOM.close();
  }
});

function pageAt(href: string) {
  const page = new URL(href);
  const writes: string[] = [];
  const state = { tab: "slide" };
  const history: Pick<History, "state" | "replaceState"> = {
    state,
    replaceState(data, _title, url) {
      assertStrictEquals(data, state);
      page.href = new URL(String(url), page).href;
      writes.push(page.href);
    },
  };
  return {
    page,
    writes,
    connect: (server: string) => syncSearchParamServer(server, page, history),
  };
}

Deno.test("startup leaves both implicit and explicit socket links untouched", () => {
  const { page, writes, connect } = pageAt(
    "https://viewer.test:8443/tools/?token=a%2Bb%26c&label=a%20b#slide",
  );
  const server = getDefaultServerFromUrl(page.href);
  assertEquals(server, "wss://viewer.test:8443/tools?token=a%2Bb%26c");
  connect(server);
  page.searchParams.set("config", "local.json");
  page.searchParams.set("websocket", server);
  connect(server);
  assertEquals(writes, []);
});

Deno.test("same-host socket overrides round trip without changing the deep link", () => {
  const { page, writes, connect } = pageAt(
    "https://viewer.test:8443/tools/?label=a%26b&label=c%2Bd&token=abc#slide?x=1",
  );
  const defaultServer = getDefaultServerFromUrl(page.href);
  const nested = "wss://viewer.test:8443/live?name=a%26b&route=x+y&mode=2";
  connect(nested);
  assertEquals(page.searchParams.get("websocket"), nested);
  assertEquals(page.searchParams.has("route"), false);
  connect(nested);
  assertEquals(writes.length, 1);

  const insecure = "ws://viewer.test:8443/tools";
  connect(insecure);
  assertEquals(page.searchParams.get("websocket"), insecure);
  connect(defaultServer);
  assertEquals(page.pathname, "/tools/");
  assertEquals(page.hash, "#slide?x=1");
  assertEquals([...page.searchParams], [
    ["label", "a&b"],
    ["label", "c+d"],
    ["token", "abc"],
  ]);
  assertEquals(getDefaultServerFromUrl(page.href), defaultServer);
});

Deno.test("changing servers does not copy connection credentials into history", () => {
  const { page, connect } = pageAt("http://viewer.test/#slide");
  connect("ws://other.test:8888/live?token=private&channel=one");
  assertEquals(page.searchParams.get("websocket"), "ws://other.test:8888/live?channel=one");
  connect("ws://viewer.test/");
  assertEquals(page.href, "http://viewer.test/#slide");
});
