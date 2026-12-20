import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { imageBlock, readFrames, writeFrame } from './rpc.mjs';

const providers = {
  codex: async () => (await import('./codex.mjs')).default(),
  antigravity: async () => (await import('./antigravity.mjs')).default(),
  pi: async () => (await import('./pi.mjs')).default(),
  compatible: async () => (await import('./compatible.mjs')).default(),
};

function publicText(text) {
  if (typeof text !== 'string' || !text || text.length > 1024 || /[\r\n]/.test(text)) return;
  if (/https?:\/\/|data:image\/|\b(?:bearer|basic)\s+\S|\b(?:sk-|AIza|eyJ|ghp_|github_pat_|ya29\.)[\w-]+/i.test(text) ||
      /(?:token|key|password|secret|cookie|authorization|credential|code)["']?\s*[:=]\s*\S/i.test(text)) return;
  return text;
}

function accountEvent({ connected, account, models, message }) {
  if (typeof connected !== 'boolean' || !Array.isArray(models) || !models.every(publicText)) {
    throw new Error('Invalid provider account response');
  }
  const label = publicText(account);
  return {
    event: 'account', connected, models, message: publicText(message),
    account: label?.includes('@') ? undefined : label,
  };
}

function object(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';

class TurnImages {
  count = 0;
  bytes = 0;

  add(url) {
    const image = imageBlock(url);
    if (!image) throw new Error('Expected inline PNG or JPEG images');
    const { mimeType, data } = image;
    const padding = data.endsWith('==') ? 2 : data.endsWith('=') ? 1 : 0;
    const bytes = data.length / 4 * 3 - padding;
    if (this.count >= 4 || this.bytes + bytes > 8 * 1024 * 1024) {
      throw new Error('A turn accepts at most four images totalling 8 MiB');
    }
    // Match the host signature and zero pad bits without decoding a second copy of the image.
    const signature = mimeType === 'image/png' ? /^iVBORw0KGg[o-r]/.test(data) : data.startsWith('/9j/');
    if (!signature || data.length % 4 || !/^[A-Za-z0-9+/]+={0,2}$/.test(data) ||
        (padding && (alphabet.indexOf(data.at(-1 - padding)) & ((1 << (2 * padding)) - 1)))) {
      throw new Error('Invalid inline PNG or JPEG image');
    }
    ++this.count;
    this.bytes += bytes;
  }
}

function validateRun({ messages, tools, model = '' }, images) {
  if (typeof model !== 'string' || !Array.isArray(messages) || messages.at(-1)?.role !== 'user' ||
      !Array.isArray(tools)) throw new Error('Invalid agent request');
  for (const message of messages) {
    if (!object(message) || !['user', 'assistant'].includes(message.role) || typeof message.text !== 'string') {
      throw new Error('Invalid agent history');
    }
    if (message.images === undefined) continue;
    if (message.role !== 'user' || !Array.isArray(message.images)) throw new Error('Invalid agent attachments');
    for (const image of message.images) images.add(image);
  }
  for (const tool of tools) {
    if (!object(tool) || typeof tool.name !== 'string' || !/^[A-Za-z0-9_-]{1,64}$/.test(tool.name) ||
        typeof tool.description !== 'string' || !object(tool.schema)) throw new Error('Invalid agent tool');
  }
}

function openBrowser(url) {
  let program = process.platform === 'darwin' ? '/usr/bin/open' : 'xdg-open';
  const args = [url];
  if (process.platform === 'win32') {
    const system = join(process.env.SystemRoot, 'System32');
    program = join(system, 'rundll32.exe');
    args.unshift(join(system, 'url.dll') + ',FileProtocolHandler');
  }
  const opener = spawn(program, args, { windowsHide: true, shell: false, stdio: 'ignore' });
  opener.unref();
  return opener;
}

async function signIn(provider, value, open, controller) {
  const path = provider === 'codex' ? '/oauth/authorize' :
    provider === 'pi' ? '/api/accounts/authorize' : undefined;
  const url = typeof value === 'string' && URL.canParse(value) && new URL(value);
  if (!url || url.origin !== 'https://auth.openai.com' ||
      url.pathname !== path || url.username || url.password || url.hash) {
    throw new Error('Blocked an unexpected sign-in URL');
  }
  const { signal } = controller;
  const failed = () => controller.abort(new Error('Could not open the sign-in page. Check your default browser and try again.'));
  try {
    const opener = open(url.href);
    // xdg-open may wait for the browser to exit. Keep watching for failure
    // during authorization without blocking the callback or closing the browser.
    const detach = () => opener.off('exit', exited);
    function exited(code) {
      signal.removeEventListener('abort', detach);
      if (code !== 0) failed();
    }
    opener.once('exit', exited);
    signal.addEventListener('abort', detach, { once: true });
    await once(opener, 'spawn');
  } catch {
    failed();
    throw signal.reason;
  }
}

function errorEvent(error) {
  return { event: 'error', text: publicText(error?.message) ?? 'Agent provider failed' };
}

export async function serve(input, output, { factories = providers, open = openBrowser } = {}) {
  const instances = new Map();
  const shutdown = Promise.withResolvers();
  let stopped = false;
  let active;
  let queued;
  let serial = 0;

  async function adapter(name) {
    if (typeof name !== 'string' || !Object.hasOwn(factories, name)) throw new Error('Unknown agent provider');
    if (!instances.has(name)) {
      try { instances.set(name, await factories[name]()); }
      catch (error) {
        if (error?.code === 'ERR_MODULE_NOT_FOUND' && name === 'pi') {
          throw new Error('Pi is unavailable. Install the optional Pi runtime packages.');
        }
        throw error;
      }
    }
    return instances.get(name);
  }

  function stop(error) {
    if (stopped) return;
    stopped = true;
    input.destroy();
    active?.controller.abort();
    shutdown.resolve(error);
  }

  async function run(request, state) {
    const { id, op, provider: name } = request;
    const { signal } = state.controller;
    const emit = event => {
      if (!signal.aborted) writeFrame(output, { id, ...event });
    };
    signal.addEventListener('abort', () => state.call?.reject(signal.reason), { once: true });
    let turn = Promise.resolve();
    const images = new TurnImages();
    const ctx = {
      signal,
      delta(text) {
        if (typeof text !== 'string') throw new Error('Invalid provider text');
        emit({ event: 'delta', text });
      },
      progress(text) { emit({ event: 'progress', text: publicText(text) ?? 'Working' }); },
      async openUrl(url) {
        signal.throwIfAborted();
        if (op !== 'login') throw new Error('Sign-in requires a login request');
        await signIn(name, url, open, state.controller);
      },
      async tool(name, args) {
        if (op !== 'run' || !request.tools.some(tool => tool.name === name) || !object(args)) {
          throw new Error('Invalid or unavailable agent tool');
        }
        // A model may issue parallel calls, but the host presents one approval at a time.
        const previous = turn;
        const slot = Promise.withResolvers();
        turn = slot.promise;
        await previous;
        try {
          signal.throwIfAborted();
          const callId = String(++serial);
          state.call = { callId, ...Promise.withResolvers() };
          emit({ event: 'tool', callId, name, args });
          const { text, image } = await state.call.promise;
          signal.throwIfAborted();
          if (image === undefined) return text;
          if (name !== 'render_project') throw new Error('Unexpected image in tool result');
          images.add(image);
          return { text, image };
        } finally {
          state.call = undefined;
          slot.resolve();
        }
      },
    };
    let terminal = { event: 'done' };
    try {
      if (!['run', 'status', 'login', 'logout'].includes(op)) throw new Error('Unknown agent operation');
      if (op === 'run') validateRun(request, images);
      const provider = await adapter(name);
      signal.throwIfAborted();
      if (op === 'run') await provider.run(request, ctx);
      else emit(accountEvent(await provider[op](ctx)));
    } catch (error) {
      terminal = errorEvent(error);
    }
    if (signal.aborted) {
      terminal = signal.reason.name === 'AbortError' ? { event: 'cancelled' } : errorEvent(signal.reason);
    }
    state.controller.abort();
    active = undefined;
    if (stopped) return;
    writeFrame(output, { id, ...terminal });
    if (queued) {
      const next = queued;
      queued = undefined;
      receive(next);
    }
  }

  function receive(request) {
    if (stopped) return;
    const { id, op } = request;
    if (typeof id !== 'string' || !id) throw new Error('Missing agent request ID');
    if (op === 'cancel') {
      if (active?.id === id) active.controller.abort();
      else if (queued?.id === id) {
        queued = undefined;
        writeFrame(output, { id, event: 'cancelled' });
      }
      return;
    }
    if (op === 'result') {
      const call = active?.call;
      if (!call || active.id !== id || call.callId !== request.callId) return;
      if (request.ok === true && typeof request.text === 'string') call.resolve(request);
      else call.reject(new Error(publicText(request.text) ?? 'Tool request denied'));
      return;
    }
    if (active) {
      if (active.controller.signal.aborted && !queued) queued = request;
      else writeFrame(output, { id, event: 'error', text: 'Another agent operation is active' });
      return;
    }
    active = { id, controller: new AbortController() };
    active.task = run(request, active).catch(stop);
  }

  const read = readFrames(receive);
  input.on('data', chunk => {
    try { read(chunk); }
    catch (error) { stop(error); }
  });
  input.once('end', () => stop());
  input.once('close', () => stop());
  input.once('error', stop);
  output.once('close', () => stop());
  output.once('error', stop);
  const error = await shutdown.promise;
  await active?.task;
  await Promise.all(Array.from(instances.values(), provider => provider.dispose?.()));
  if (error) throw error;
}

if (import.meta.main ?? (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href)) {
  for (const signal of ['SIGTERM', 'SIGINT', 'SIGHUP']) process.once(signal, () => process.stdin.destroy());
  try { await serve(process.stdin, process.stdout); }
  catch { process.exitCode = 1; }
}
