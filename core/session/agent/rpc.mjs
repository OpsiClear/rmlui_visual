import { spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import { basename, delimiter, isAbsolute, join } from 'node:path';

const maxBytes = 16 * 1024 * 1024;

export function imageBlock(url) {
  const header = typeof url === 'string' && /^data:(image\/(?:png|jpeg));base64,/.exec(url);
  if (header) return { type: 'image', mimeType: header[1], data: url.slice(header[0].length) };
}

// The Pi SDK and MCP use the same content blocks. Tool text is never parsed as an image.
export function toolContent(result) {
  if (typeof result === 'string') return [{ type: 'text', text: result }];
  return [{ type: 'text', text: result.text }, imageBlock(result.image)];
}

// readline buffers an entire line before handing it to the caller. Count bytes
// first, including when a UTF-8 code point straddles two pipe reads.
export function readFrames(receive) {
  const decoder = new TextDecoder('utf-8', { fatal: true });
  let bytes = 0;
  let text = '';
  return chunk => {
    for (let start = 0; start < chunk.length;) {
      const lf = chunk.indexOf(10, start);
      const end = lf < 0 ? chunk.length : lf;
      bytes += end - start;
      if (bytes > maxBytes) throw new Error('Agent message exceeds 16 MiB');
      let message;
      try {
        text += decoder.decode(chunk.subarray(start, end), { stream: lf < 0 });
        if (lf < 0) return;
        if (text && text !== '\r') message = JSON.parse(text);
      } catch {
        // SyntaxError can contain a fragment of a private response.
        throw new Error('Invalid agent message');
      }
      text = '';
      bytes = 0;
      start = lf + 1;
      if (message === undefined) continue;
      if (!message || typeof message !== 'object' || Array.isArray(message)) {
        throw new Error('Expected an agent message object');
      }
      receive(message);
    }
  };
}

export function writeFrame(output, message) {
  const line = JSON.stringify(message) + '\n';
  if (Buffer.byteLength(line) > maxBytes + 1) throw new Error('Agent message exceeds 16 MiB');
  if (!output.writable || output.writableLength > maxBytes) throw new Error('Agent pipe is not draining');
  output.write(line);
}

function failure(message, code) {
  return Object.assign(new Error(message), { code });
}

function launch(command, args, { cwd, env = process.env }, interactive) {
  const windows = process.platform === 'win32';
  if (windows && (command === 'codex' || command === 'agy')) {
    // Do not let CreateProcess search the workspace, or use cmd.exe to run npm shims.
    const path = env.PATH ?? env.Path ?? '';
    for (const entry of path.split(delimiter)) {
      const dir = entry.replace(/^"|"$/g, '');
      if (!isAbsolute(dir)) continue;
      const exe = join(dir, command + '.exe');
      if (existsSync(exe)) {
        command = exe;
        break;
      }
      if (command !== 'codex' || !existsSync(join(dir, 'codex.cmd'))) continue;
      const root = basename(dir) === '.bin' ? '..' : 'node_modules';
      const script = join(dir, root, '@openai', 'codex', 'bin', 'codex.js');
      if (existsSync(script)) {
        command = process.execPath;
        args = [script, ...args];
        break;
      }
    }
    if (!isAbsolute(command)) throw failure('CLI is not installed', 'ENOENT');
  }
  return spawn(command, args, {
    cwd, env, windowsHide: true, shell: false,
    stdio: [interactive ? 'pipe' : 'ignore', 'pipe', 'ignore'],
  });
}

function terminate(child) {
  if (!child.pid || child.exitCode !== null || child.signalCode !== null) return;
  if (process.platform === 'win32') {
    // The npm launcher delegates to a native child and does not forward signals on Windows.
    const killer = spawn(join(process.env.SystemRoot, 'System32', 'taskkill.exe'),
      ['/PID', String(child.pid), '/T', '/F'], { windowsHide: true, stdio: 'ignore' });
    killer.once('error', () => child.kill());
    killer.once('exit', code => { if (code !== 0) child.kill(); });
  } else {
    // Stay in the process group owned by the native host for teardown.
    child.stdin?.destroy();
    child.kill('SIGTERM');
    const timer = setTimeout(() => child.kill('SIGKILL'), 200);
    child.once('close', () => clearTimeout(timer));
  }
}

function start(command, args, options, receive, disconnect) {
  const { signal } = options;
  const label = command === 'codex' ? 'Codex' : command === 'agy' ? 'Antigravity (agy)' : 'Provider command';
  const completion = Promise.withResolvers();
  let child;
  let stopped = false;
  let error;

  function stop(reason) {
    if (stopped) return;
    stopped = true;
    error = reason;
    signal?.removeEventListener('abort', abort);
    disconnect?.(error ?? new Error('Provider connection closed'));
    if (child) terminate(child);
  }
  function abort() { stop(new DOMException('Operation cancelled', 'AbortError')); }
  function failed(cause) {
    const hint = cause.code === 'ENOENT' ? ' Install the CLI and check PATH.' : '';
    stop(failure(`Cannot start ${label}.${hint}`, cause.code));
  }
  function finish(code) {
    if (!stopped) {
      const reason = code === 0 && !disconnect ? undefined :
        failure(`${label} exited unexpectedly${code === null ? '' : ` (status ${code})`}`, code);
      stop(reason);
    }
    if (error) completion.reject(error);
    else completion.resolve();
  }

  if (signal?.aborted) abort();
  else {
    try { child = launch(command, args, options, !!disconnect); }
    catch (cause) { failed(cause); }
  }
  if (!child) finish();
  else {
    signal?.addEventListener('abort', abort, { once: true });
    child.once('error', failed);
    child.once('close', finish);
    child.stdin?.on('error', () => stop(new Error(`${label} stopped accepting messages`)));
    child.stdout.on('error', () => stop(new Error(`Cannot read from ${label}`)));
    if (disconnect) child.stdout.once('end', () => stop(new Error(`${label} disconnected`)));
    child.stdout.on('data', chunk => {
      if (stopped) return;
      try { receive(chunk); }
      catch (reason) { stop(reason); }
    });
  }
  return { input: child?.stdin, stop, done: completion.promise };
}

export async function execute(command, args, options = {}) {
  let bytes = 0;
  let text = '';
  const decoder = new TextDecoder();
  await start(command, args, options, chunk => {
    bytes += chunk.length;
    if (bytes > maxBytes) throw new Error('Provider output exceeds 16 MiB');
    text += decoder.decode(chunk, { stream: true });
  }).done;
  return text + decoder.decode();
}

export function rpc(command, args, options = {}) {
  const { onRequest, onNotification } = options;
  const pending = new Map();
  let serial = 0;
  let closed;
  const transport = start(command, args, options, readFrames(receive), reason => {
    closed = reason;
    for (const call of pending.values()) call.reject(reason);
    pending.clear();
  });
  // A disconnect can also reject a request. Keep done observable in the
  // caller's finally block, even if it hasn't started awaiting it yet.
  transport.done.catch(() => {});

  function send(message) {
    if (closed) throw closed;
    writeFrame(transport.input, { jsonrpc: '2.0', ...message });
  }
  async function reply({ id, method, params }) {
    let response;
    if (!onRequest) response = { error: { code: -32601, message: 'Method not found' } };
    else {
      try { response = { result: (await onRequest(method, params)) ?? null }; }
      catch (error) {
        const code = Number.isInteger(error?.code) ? error.code : -32603;
        response = { error: { code, message: 'Client request failed' } };
      }
    }
    if (!closed) send({ id, ...response });
  }
  function receive(message) {
    if (closed) return;
    const { jsonrpc, id, method, params, result, error } = message;
    // Codex uses the JSON-RPC envelope without the jsonrpc field.
    if (jsonrpc !== undefined && jsonrpc !== '2.0') throw new Error('Unsupported RPC version');
    if (typeof method === 'string') {
      if (id !== undefined) reply(message).catch(transport.stop);
      else if (onNotification) Promise.resolve(onNotification(method, params)).catch(transport.stop);
      return;
    }
    if (id === undefined || (error === undefined) === (result === undefined)) {
      throw new Error('Invalid provider response');
    }
    const call = pending.get(id);
    if (!call) return;
    pending.delete(id);
    if (error !== undefined) {
      const code = Number.isInteger(error?.code) ? error.code : -32603;
      call.reject(failure(`Provider request failed (RPC ${code})`, code));
    } else call.resolve(result);
  }
  return {
    request(method, params) {
      const id = ++serial;
      return new Promise((resolve, reject) => {
        send({ id, method, params });
        pending.set(id, { resolve, reject });
      });
    },
    notify(method, params) {
      if (closed) return;
      try { send({ method, params }); }
      catch (error) { transport.stop(error); }
    },
    close() { transport.stop(); },
    done: transport.done,
  };
}
