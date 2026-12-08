import { fileURLToPath } from "node:url";

function assert(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

async function withTimeout<T>(
  operation: Promise<T>,
  description: string,
  milliseconds = 15_000,
): Promise<T> {
  let timer: number | undefined;
  try {
    return await Promise.race([
      operation,
      new Promise<never>((_, reject) => {
        timer = setTimeout(
          () => reject(new Error(`Timed out waiting for ${description}`)),
          milliseconds,
        );
      }),
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function readPort(
  stdout: ReadableStream<Uint8Array<ArrayBuffer>>,
): Promise<number> {
  const reader = stdout.getReader();
  const decoder = new TextDecoder();
  let pending = "";
  try {
    while (true) {
      const { value, done } = await reader.read();
      pending += decoder.decode(value, { stream: !done });
      const lines = pending.split("\n");
      pending = done ? "" : lines.pop()!;
      for (const line of lines) {
        const prefix = "WEB_BRIDGE_PORT=";
        if (!line.startsWith(prefix)) continue;
        const text = line.slice(prefix.length).trimEnd();
        const port = Number(text);
        assert(
          /^\d+$/.test(text) && port > 0 && port <= 65_535,
          `Invalid port in Studio stdout: ${line}`,
        );
        return port;
      }
      assert(!done, "Studio stdout ended before WEB_BRIDGE_PORT was printed");
    }
  } finally {
    await reader.cancel();
  }
}

async function findBrowserBinary(): Promise<string> {
  const fromEnv = Deno.env.get("BROWSER_BIN");
  const candidates = [
    ...(fromEnv ? [fromEnv] : []),
    ...(Deno.build.os === "windows"
      ? [
        "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe",
        "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
        "C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe",
      ]
      : Deno.build.os === "darwin"
      ? [
        "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
        "/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge",
      ]
      : [
        "/usr/bin/google-chrome",
        "/usr/bin/chromium",
        "/usr/bin/chromium-browser",
        "/usr/bin/microsoft-edge",
      ]),
  ];

  for (const path of candidates) {
    try {
      const info = await Deno.stat(path);
      if (info.isFile) return path;
    } catch {
      // Try next browser candidate.
    }
  }
  throw new Error(
    "Could not locate Chrome or Edge binary; set BROWSER_BIN to run browser smoke test.",
  );
}

async function waitForDevToolsPort(userDataDir: string): Promise<number> {
  const portFile = `${userDataDir}${
    Deno.build.os === "windows" ? "\\" : "/"
  }DevToolsActivePort`;
  const deadline = Date.now() + 15_000;
  while (Date.now() < deadline) {
    try {
      const text = await Deno.readTextFile(portFile);
      const firstLine = text.split(/\r?\n/)[0]?.trim() ?? "";
      const port = Number(firstLine);
      if (/^\d+$/.test(firstLine) && port > 0 && port <= 65_535) {
        return port;
      }
    } catch {
      // Browser has not written DevToolsActivePort yet.
    }
    await new Promise((resolve) => setTimeout(resolve, 100));
  }
  throw new Error("Timed out waiting for Chromium DevToolsActivePort");
}

class CdpClient {
  #ws: WebSocket;
  #nextId = 1;
  #pending = new Map<
    number,
    { resolve: (value: unknown) => void; reject: (error: Error) => void }
  >();
  exceptions: string[] = [];

  constructor(ws: WebSocket) {
    this.#ws = ws;
    ws.addEventListener("message", (event) => {
      const msg = JSON.parse(String(event.data));
      if (typeof msg.id === "number") {
        const entry = this.#pending.get(msg.id);
        if (!entry) return;
        this.#pending.delete(msg.id);
        if (msg.error) {
          entry.reject(
            new Error(msg.error.message ?? JSON.stringify(msg.error)),
          );
        } else {
          entry.resolve(msg.result);
        }
        return;
      }
      if (msg.method === "Runtime.exceptionThrown") {
        const details = msg.params?.exceptionDetails;
        const text = details?.exception?.description ??
          details?.text ??
          "Unknown browser exception";
        this.exceptions.push(String(text));
      }
    });
  }

  send<T = unknown>(
    method: string,
    params?: Record<string, unknown>,
  ): Promise<T> {
    const id = this.#nextId++;
    this.#ws.send(JSON.stringify({ id, method, params }));
    return withTimeout(
      new Promise<T>((resolve, reject) => {
        this.#pending.set(id, {
          resolve: resolve as (v: unknown) => void,
          reject,
        });
      }),
      `CDP ${method}`,
    );
  }

  async evalValue<T>(expression: string): Promise<T> {
    const res = await this.send<{
      result?: { value?: T };
      exceptionDetails?: { text?: string; exception?: { description?: string } };
    }>("Runtime.evaluate", {
      expression,
      returnByValue: true,
      awaitPromise: true,
    });
    if (res.exceptionDetails) {
      throw new Error(
        res.exceptionDetails.exception?.description ??
          res.exceptionDetails.text ??
          "Runtime.evaluate threw",
      );
    }
    return res.result?.value as T;
  }

  async waitForCondition(
    description: string,
    expression: string,
    timeoutMs = 15_000,
  ): Promise<void> {
    const deadline = Date.now() + timeoutMs;
    while (Date.now() < deadline) {
      if (this.exceptions.length > 0) {
        throw new Error(
          `Uncaught page exception while waiting for ${description}: ${
            this.exceptions.join(" | ")
          }`,
        );
      }
      const ok = await this.evalValue<boolean>(`Boolean(${expression})`);
      if (ok) return;
      await new Promise((resolve) => setTimeout(resolve, 100));
    }
    throw new Error(`Timed out waiting in browser for: ${description}`);
  }

  close() {
    if (
      this.#ws.readyState === WebSocket.OPEN ||
      this.#ws.readyState === WebSocket.CONNECTING
    ) {
      this.#ws.close(1000);
    }
  }
}

async function runSmoke(studioExecutable: string) {
  const staticDir = fileURLToPath(new URL("../build", import.meta.url));
  const fontPath = fileURLToPath(
    new URL(
      "../../examples/notes/resources/IBMPlexSans-Regular.ttf",
      import.meta.url,
    ),
  );
  const browserBin = await findBrowserBinary();
  const userDataDir = await Deno.makeTempDir({ prefix: "rmlui_studio_smoke_" });

  const studioChild = new Deno.Command(studioExecutable, {
    args: [
      fontPath,
      "--offscreen",
      "--web-bridge",
      "0",
      "--print-port",
      "--web-static",
      staticDir,
      "--max-seconds",
      "45",
    ],
    stdout: "piped",
    stderr: "inherit",
    stdin: "piped",
  }).spawn();

  let studioExited = false;
  const studioStatus = studioChild.status.then((s) => {
    studioExited = true;
    return s;
  });

  let browserChild: Deno.ChildProcess | undefined;
  let browserExited = false;
  let browserStatus: Promise<Deno.CommandStatus> | undefined;
  let cdp: CdpClient | undefined;

  try {
    const bridgePort = await withTimeout(
      readPort(studioChild.stdout),
      "Studio WEB_BRIDGE_PORT",
    );
    const url = `http://127.0.0.1:${bridgePort}/`;

    browserChild = new Deno.Command(browserBin, {
      args: [
        "--headless=new",
        "--remote-debugging-port=0",
        `--user-data-dir=${userDataDir}`,
        "--no-first-run",
        "--no-default-browser-check",
        "--disable-background-networking",
        "--enable-webgl",
        "--ignore-gpu-blocklist",
        "--use-angle=swiftshader",
        "--enable-unsafe-swiftshader",
        "--window-size=1280,800",
        url,
      ],
      stdout: "null",
      stderr: "null",
    }).spawn();
    browserStatus = browserChild.status.then((s) => {
      browserExited = true;
      return s;
    });

    const cdpPort = await waitForDevToolsPort(userDataDir);
    let pageTarget: { webSocketDebuggerUrl?: string; type?: string } | undefined;
    const targetDeadline = Date.now() + 10_000;
    while (Date.now() < targetDeadline) {
      const resp = await fetch(`http://127.0.0.1:${cdpPort}/json/list`);
      const targets = (await resp.json()) as {
        webSocketDebuggerUrl?: string;
        type?: string;
      }[];
      pageTarget = targets.find((t) => t.type === "page") ?? targets[0];
      if (pageTarget?.webSocketDebuggerUrl) break;
      await new Promise((resolve) => setTimeout(resolve, 100));
    }
    assert(
      pageTarget?.webSocketDebuggerUrl,
      "Failed to locate DevTools page WebSocket target",
    );

    const ws = new WebSocket(pageTarget.webSocketDebuggerUrl);
    await withTimeout(
      new Promise<void>((resolve, reject) => {
        ws.addEventListener("open", () => resolve(), { once: true });
        ws.addEventListener(
          "error",
          () => reject(new Error("CDP WebSocket error")),
          { once: true },
        );
      }),
      "CDP WebSocket open",
    );

    cdp = new CdpClient(ws);
    await cdp.send("Runtime.enable");

    await cdp.waitForCondition(
      "Studio workbench shell, WebGL canvas, and status bar",
      `(() => {
        const text = document.body.innerText || "";
        const canvas = document.querySelector("canvas");
        const status = document.querySelector(".workbench-status-bar")?.textContent || "";
        return (document.title.includes("Studio") || text.includes("Studio")) &&
          Boolean(canvas) &&
          canvas.width > 0 &&
          canvas.height > 0 &&
          status.includes("No changes") &&
          !text.includes("Connect a Python script") &&
          Boolean(document.querySelector(".workbench-view-action"));
      })()`,
    ).catch(async (err) => {
      const state = await cdp!.evalValue(`JSON.stringify({
        title: document.title,
        canvas: (() => { const c = document.querySelector("canvas"); return c ? [c.width, c.height] : null; })(),
        status: document.querySelector(".workbench-status-bar")?.textContent || null,
        action: Boolean(document.querySelector(".workbench-view-action")),
        textHead: (document.body.innerText || "").slice(0, 300),
      })`).catch(() => "unavailable");
      throw new Error(`${err instanceof Error ? err.message : String(err)} [DOM: ${state}]`);
    });

    // Click Outliner "Add Cube" empty state button.
    await cdp.evalValue(
      `document.querySelector(".workbench-view-action")?.click()`,
    );
    await cdp.waitForCondition(
      "Outliner row and updated status bar after Add Cube",
      `(() => {
        const row = document.querySelector(".workbench-collection-row");
        const status = document.querySelector(".workbench-status-bar")?.textContent || "";
        return Boolean(row) && status.includes("Add Cube");
      })()`,
    );

    // Select the cube row and wait for Properties fields + Key button.
    await cdp.evalValue(
      `document.querySelector(".workbench-collection-row")?.click()`,
    );
    await cdp.waitForCondition(
      "Properties inputs and Key button for selected cube",
      `document.querySelectorAll(".workbench-property-input").length >= 3 &&
       Boolean(document.querySelector(".workbench-property-key"))`,
    );

    // Click the first key button and confirm TimelineBar mounts.
    await cdp.evalValue(
      `document.querySelector(".workbench-property-key")?.click()`,
    );
    await cdp.waitForCondition(
      "TimelineBar controls after keying transform",
      `Boolean(document.querySelector(".viser-timeline-root [aria-label='Play']"))`,
    );

    // Switch SecondarySideBar tab to Controls, verify inspector.controls renders, then switch back to Properties.
    await cdp.evalValue(
      `Array.from(document.querySelectorAll("[aria-label='Secondary Side Bar'] [role='tab']")).find((el) => el.textContent?.trim() === "Controls")?.click()`,
    );
    await cdp.waitForCondition(
      "SecondarySideBar Controls tab active and inspector.controls mounted",
      `document.querySelector("[aria-label='Secondary Side Bar'] .workbench-panel-tab.active")?.textContent?.trim() === "Controls" &&
       Boolean(document.querySelector("[data-testid='document-gui-empty'], [data-testid='document-gui-panel']"))`,
    );
    await cdp.evalValue(
      `Array.from(document.querySelectorAll("[aria-label='Secondary Side Bar'] [role='tab']")).find((el) => el.textContent?.trim() === "Properties")?.click()`,
    );
    await cdp.waitForCondition(
      "SecondarySideBar Properties tab restored",
      `document.querySelectorAll(".workbench-property-input").length >= 3`,
    );

    // Collapse RightPanel and re-open it via the floating Expand button.
    await cdp.evalValue(
      `document.querySelector(".workbench-sidebar:has([aria-label='Secondary Side Bar']) [aria-label='Collapse']")?.click()`,
    );
    await cdp.waitForCondition(
      "RightPanel collapsed and Expand panel button shown",
      `document.querySelectorAll(".workbench-property-input").length === 0 &&
       Boolean(document.querySelector("[aria-label='Expand panel']"))`,
    );
    await cdp.evalValue(
      `document.querySelector("[aria-label='Expand panel']")?.click()`,
    );
    await cdp.waitForCondition(
      "RightPanel restored via Expand panel button",
      `document.querySelectorAll(".workbench-property-input").length >= 3 &&
       !document.querySelector("[aria-label='Expand panel']")`,
    );

    assert(
      cdp.exceptions.length === 0,
      `Uncaught browser exceptions: ${cdp.exceptions.join(" | ")}`,
    );

    cdp.close();
    await studioChild.stdin.close();
    const result = await withTimeout(studioStatus, "Studio clean exit");
    assert(result.code === 0, `Studio exited with code ${result.code}`);
  } finally {
    cdp?.close();
    if (browserChild && !browserExited) {
      try {
        browserChild.kill("SIGTERM");
      } catch {
        // Ignore if already exited.
      }
      await browserStatus;
    }
    if (!studioExited) {
      try {
        studioChild.kill("SIGKILL");
      } catch {
        // Ignore if already exited.
      }
      await studioStatus;
    }
    await Deno.remove(userDataDir, { recursive: true }).catch(() => {});
  }
}

if (import.meta.main) {
  try {
    const defaultBin = fileURLToPath(
      new URL(
        `../../build-dawn/Release/rmlui_visual_studio${
          Deno.build.os === "windows" ? ".exe" : ""
        }`,
        import.meta.url,
      ),
    );
    await runSmoke(Deno.args[0] ?? defaultBin);
    console.log(
      "Real browser Studio smoke test passed (DOM, WebGL canvas, Outliner, Properties, Status Bar, TimelineBar).",
    );
  } catch (error) {
    console.error("Studio browser smoke test failed:", error);
    Deno.exit(1);
  }
}
