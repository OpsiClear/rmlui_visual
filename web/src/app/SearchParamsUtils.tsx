import { getDefaultServerFromUrl, searchParamKey } from "./viewerBootState.ts";

function serverOverride(server: string, page: URL): string | null {
  const defaultServer = getDefaultServerFromUrl(page.href);
  if (server === defaultServer) return null;

  if (!URL.canParse(server, page)) return null;
  const endpoint = new URL(server, page);
  const defaultHref = new URL(defaultServer).href;
  if (endpoint.href === defaultHref) return null;

  // Credentials entered in the connection settings belong to this session.
  if (endpoint.searchParams.has("token") || endpoint.username || endpoint.password) {
    endpoint.searchParams.delete("token");
    endpoint.username = "";
    endpoint.password = "";
    return endpoint.href === defaultHref ? null : endpoint.href;
  }
  return server;
}

export function syncSearchParamServer(
  server: string,
  location: Pick<Location, "href"> = globalThis.location,
  history: Pick<History, "state" | "replaceState"> = globalThis.history,
) {
  const page = new URL(location.href);
  const current = page.searchParams.get(searchParamKey);
  // An explicit websocket parameter also selects websocket boot over config.
  if (current === server) return;

  const override = serverOverride(server, page);
  if (override === current) return;
  if (override === null) {
    page.searchParams.delete(searchParamKey);
  } else {
    page.searchParams.set(searchParamKey, override);
  }
  history.replaceState(history.state, "", page);
}
