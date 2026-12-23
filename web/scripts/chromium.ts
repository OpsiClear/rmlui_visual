import { setTimeout as delay } from "node:timers/promises";

export async function withTimeout<T>(
  operation: Promise<T>,
  description: string,
  milliseconds = 15_000,
): Promise<T> {
  const timeout = Promise.withResolvers<never>();
  const timer = setTimeout(
    () => timeout.reject(new Error(`Timed out waiting for ${description}`)),
    milliseconds,
  );
  try {
    return await Promise.race([operation, timeout.promise]);
  } finally {
    clearTimeout(timer);
  }
}

async function pageSocket(userDataDir: string): Promise<WebSocket> {
  const portFile = `${userDataDir}/DevToolsActivePort`;
  const deadline = Date.now() + 15_000;
  while (Date.now() < deadline) {
    let port: number | undefined;
    try {
      port = Number((await Deno.readTextFile(portFile)).split("\n")[0]);
    } catch (error) {
      if (!(error instanceof Deno.errors.NotFound)) throw error;
    }
    if (port) {
      const response = await fetch(`http://127.0.0.1:${port}/json/list`);
      const targets = await response.json() as {
        type: string;
        webSocketDebuggerUrl?: string;
      }[];
      const url = targets.find((t) => t.type === "page")?.webSocketDebuggerUrl;
      if (url) {
        const ws = new WebSocket(url);
        const opened = Promise.withResolvers<void>();
        ws.onopen = () => opened.resolve();
        ws.onerror = () => opened.reject(new Error("CDP WebSocket error"));
        await withTimeout(opened.promise, "CDP WebSocket open");
        return ws;
      }
    }
    await delay(100);
  }
  throw new Error("Timed out waiting for Chromium DevTools page target");
}

export class CdpClient {
  #ws: WebSocket;
  #nextId = 1;
  #pending = new Map<
    number,
    { resolve: (value: unknown) => void; reject: (error: Error) => void }
  >();
  exceptions: string[] = [];
  onBinding?: (payload: string, contextId: number) => void;

  static async connect(userDataDir: string) {
    const client = new CdpClient(await pageSocket(userDataDir));
    await client.send("Runtime.enable");
    return client;
  }

  private constructor(ws: WebSocket) {
    this.#ws = ws;
    ws.addEventListener("close", () => {
      for (const entry of this.#pending.values()) {
        entry.reject(new Error("CDP WebSocket closed"));
      }
      this.#pending.clear();
    });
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
      if (msg.method === "Runtime.bindingCalled") {
        this.onBinding?.(msg.params.payload, msg.params.executionContextId);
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
    const result = Promise.withResolvers<unknown>();
    this.#ws.send(JSON.stringify({ id, method, params }));
    this.#pending.set(id, result);
    return withTimeout(result.promise as Promise<T>, `CDP ${method}`);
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
      await delay(100);
    }
    throw new Error(`Timed out waiting in browser for: ${description}`);
  }

  async clickButton(description: string, expression: string): Promise<void> {
    // A programmatic click alone would bypass a drawer covering the control.
    const clicked = await this.evalValue<boolean>(`(() => {
      const button = ${expression};
      if (!button?.checkVisibility() || button.disabled) return false;
      const { x, y, width, height } = button.getBoundingClientRect();
      const target = document.elementFromPoint(x + width / 2, y + height / 2);
      if (!button.contains(target)) return false;
      button.click();
      return true;
    })()`);
    if (!clicked) {
      throw new Error(`Button missing, disabled, or covered: ${description}`);
    }
  }

  close(shutdown = false) {
    // Chromium can close the socket before acknowledging Browser.close.
    // The launcher waits for process exit instead of a protocol reply.
    if (shutdown && this.#ws.readyState === WebSocket.OPEN) {
      this.#ws.send(JSON.stringify({ id: this.#nextId++, method: "Browser.close" }));
    }
    this.#ws.close(1000);
  }
}

export async function withChromium(
  browser: string,
  profile: string,
  args: string[],
  run: (cdp: CdpClient) => Promise<void>,
) {
  const child = new Deno.Command(browser, {
    args: [
      "--headless=new",
      "--remote-debugging-port=0",
      "--force-color-profile=srgb",
      "--lang=en-US",
      "--no-first-run",
      "--no-default-browser-check",
      "--disable-background-networking",
      `--user-data-dir=${profile}`,
      ...args,
    ],
    stdout: "null",
    // CTest waits until every process has closed its pipe. An inherited one would stay open until Chromium has exited.
    stderr: "piped",
  }).spawn();
  (async () => {
    for await (const chunk of child.stderr) await Deno.stderr.write(chunk);
  })();
  let exited = false;
  const status = child.status.then((result) => {
    exited = true;
    return result;
  });
  try {
    const cdp = await CdpClient.connect(profile);
    // After a failure the process is killed below, so a slow exit cannot replace the error.
    await run(cdp);
    cdp.close(true);
    // The check is over, and on a busy machine Chromium can take over a minute to exit. Only a crash counts.
    const exit = await withTimeout(status, "Chromium exit").catch(() => undefined);
    if (exit && !exit.success) throw new Error(`Chromium exited with code ${exit.code}`);
  } finally {
    if (!exited) {
      try {
        child.kill("SIGKILL");
      } catch {
        // Windows refuses this for a process that is already exiting.
      }
      // Let it release its profile, but do not hold the check's own error back for long.
      await withTimeout(status, "Chromium to end").catch(() => {});
    }
    // Nor do its process and output keep Deno running after the check.
    child.unref();
  }
}
