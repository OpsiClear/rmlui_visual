import { randomUUID } from 'node:crypto';
import { once } from 'node:events';
import { closeSync, lstatSync, mkdirSync, openSync } from 'node:fs';
import { homedir } from 'node:os';
import { isAbsolute, join } from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';
import { runAgentLoopContinue } from '@earendil-works/pi-agent-core';
import {
  createInitialSystemMessage, createModels, defaultProviderAuthContext, ModelsError, toToolDeclaration,
} from '@earendil-works/pi-ai';
import { anthropicProvider } from '@earendil-works/pi-ai/providers/anthropic';
import { googleProvider } from '@earendil-works/pi-ai/providers/google';
import { openaiProvider } from '@earendil-works/pi-ai/providers/openai';
import { imageBlock, toolContent } from './rpc.mjs';

const providers = new Map([
  ['openai', { create: openaiProvider, key: 'OPENAI_API_KEY', model: 'gpt-5.4-mini' }],
  ['google', { create: googleProvider, key: 'GEMINI_API_KEY', model: 'gemini-flash-latest' }],
  ['anthropic', { create: anthropicProvider, key: 'ANTHROPIC_API_KEY', model: 'claude-sonnet-4-6' }],
]);

class PiError extends Error {}
class SignInRequired extends PiError {}

// SDK errors can contain complete HTTP bodies, including OAuth responses.
async function withPi(signal, failure, operation) {
  signal.throwIfAborted();
  try {
    return await operation();
  } catch (error) {
    signal.throwIfAborted();
    if (error instanceof PiError) throw error;
    if (error instanceof ModelsError) {
      if (error.code === 'oauth') throw new Error('Reconnect ChatGPT to renew the Pi session');
      if (error.code === 'auth') throw new Error('Cannot access the local Pi credentials');
    }
    throw new Error(failure);
  }
}

function accountDirectory(env) {
  const root = process.platform === 'win32'
    ? env.LOCALAPPDATA || join(homedir(), 'AppData', 'Local')
    : env.XDG_CONFIG_HOME || join(homedir(), '.config');
  if (!isAbsolute(root)) throw new PiError('Pi requires an absolute user configuration directory');
  return join(root, 'rmlui_visual', 'agent');
}

async function revokeChatGPT(credential, fetch, signal) {
  const deadline = AbortSignal.any([signal, AbortSignal.timeout(6000)]);
  const options = { signal: deadline, redirect: 'error' };
  for (let attempt = 0; attempt < 2; ++attempt) {
    try {
      const metadata = await fetch('https://auth.openai.com/.well-known/openid-configuration', options);
      if (!metadata.ok) throw new Error('Cannot discover revocation endpoint');
      const url = new URL((await metadata.json()).revocation_endpoint);
      if (url.origin !== 'https://auth.openai.com' || url.username || url.password) return false;
      const response = await fetch(url, {
        ...options, method: 'POST', body: new URLSearchParams({
          token: credential.refresh, token_type_hint: 'refresh_token', client_id: credential.clientId,
        }),
      });
      await response.body?.cancel();
      if (response.status < 500) return response.status === 200;
    } catch {
      signal.throwIfAborted();
      if (deadline.aborted) return false;
    }
    if (!attempt) await delay(250, undefined, { signal });
  }
  return false;
}

// Pi refreshes a rotating token inside modify(). A SQLite writer lock covers the
// entire SDK callback, even when two local workbenches share this installation.
class PiCredentials {
  constructor(directory, fetch) {
    this.directory = directory;
    this.file = join(directory, 'pi.sqlite');
    this.fetch = fetch;
  }

  async access(write, { signal } = {}, operation) {
    signal?.throwIfAborted();
    if (write) {
      mkdirSync(this.directory, { recursive: true, mode: 0o700 });
      closeSync(openSync(this.file, 'a', 0o600));
    }
    const stat = lstatSync(this.file, { throwIfNoEntry: false });
    if (!stat) return;
    if (!stat.isFile() || (process.platform !== 'win32' && (stat.mode & 0o077))) {
      throw new PiError('Pi credential storage must be a private file');
    }
    const { DatabaseSync } = await import('node:sqlite');
    const db = new DatabaseSync(this.file, { timeout: 100 });
    try {
      db.exec(`PRAGMA trusted_schema=OFF; PRAGMA secure_delete=ON;
        CREATE TABLE IF NOT EXISTS credentials (provider TEXT PRIMARY KEY, type TEXT, value TEXT);
        CREATE TABLE IF NOT EXISTS device (id INTEGER PRIMARY KEY, uuid TEXT);`);
      if (write) {
        const deadline = performance.now() + 20000;
        for (;;) {
          signal?.throwIfAborted();
          try {
            db.exec('BEGIN IMMEDIATE');
            break;
          } catch (error) {
            if (error.errcode !== 5 || performance.now() >= deadline) throw error; // SQLITE_BUSY
            await delay(50, undefined, { signal });
          }
        }
      }
      const result = await operation(db);
      signal?.throwIfAborted();
      if (write) db.exec('COMMIT');
      return result;
    } finally {
      db.close();
    }
  }

  deviceId(options) {
    return this.access(true, options, db => {
      const device = db.prepare('SELECT uuid FROM device WHERE id=1').get();
      if (device) return device.uuid;
      const uuid = randomUUID();
      db.prepare('INSERT INTO device VALUES (1, ?)').run(uuid);
      return uuid;
    });
  }

  current(db, id) {
    const row = db.prepare('SELECT value FROM credentials WHERE provider=?').get(id);
    return row && JSON.parse(row.value);
  }

  read(id, options) {
    return this.access(false, options, db => this.current(db, id));
  }

  async list(options) {
    return await this.access(false, options, db =>
      db.prepare('SELECT provider AS providerId, type FROM credentials').all()) ?? [];
  }

  modify(id, fn, options) {
    return this.access(true, options, async db => {
      const current = this.current(db, id);
      const next = await fn(current);
      if (next === undefined) return current;
      db.prepare('INSERT OR REPLACE INTO credentials VALUES (?, ?, ?)').run(id, next.type, JSON.stringify(next));
      return next;
    });
  }

  delete(id, options) {
    return this.access(true, options, async db => {
      const current = this.current(db, id);
      this.revocationFailed = current?.type === 'oauth' && !await revokeChatGPT(current, this.fetch, options.signal);
      db.prepare('DELETE FROM credentials WHERE provider=?').run(id);
    });
  }
}

async function signIn(models, credentials, ctx) {
  const deviceId = await credentials.deviceId(ctx);
  const browser = new AbortController();
  const signal = AbortSignal.any([ctx.signal, browser.signal]);
  await models.login('openai', 'oauth', {
    signal,
    notify(event) {
      if (event.type !== 'auth_url' || signal.aborted) return;
      ctx.progress('Complete Sign in with ChatGPT in your browser');
      ctx.openUrl(event.url).catch(() => browser.abort(new PiError('Could not open the ChatGPT sign-in page')));
    },
    async prompt(prompt) {
      // Pi races the loopback callback against manual entry. Never solicit or
      // forward a callback code over the workbench protocol.
      if (prompt.type !== 'manual_code') throw new PiError('Pi requested unsupported sign-in input');
      const pending = prompt.signal ?? signal;
      pending.throwIfAborted();
      await once(pending, 'abort');
      throw pending.reason;
    },
  }, { agentName: 'rmlui_visual', getDeviceId: () => deviceId });
}

async function chatGPTModels(models, fetch, signal) {
  const resolved = await models.getAuth('openai', { signal });
  if (!resolved || resolved.source !== 'OAuth') throw new PiError('Reconnect ChatGPT before continuing');
  const response = await fetch('https://api.openai.com/v1/models', {
    signal: AbortSignal.any([signal, AbortSignal.timeout(15000)]), redirect: 'error',
    headers: { Authorization: `Bearer ${resolved.auth.apiKey}` },
  });
  if (!response.ok) {
    await response.body?.cancel();
    if (response.status === 401) throw new SignInRequired('ChatGPT authorization failed (HTTP 401). Sign in again.');
    throw new PiError(`Cannot list ChatGPT models (HTTP ${response.status}). Check your connection and account.`);
  }
  const catalog = await response.json();
  const ids = [];
  for (const entry of catalog.models) {
    if (entry.visibility === 'list' && models.getModel('openai', entry.slug)) ids.push(entry.slug);
  }
  if (!ids.length) throw new PiError('No ChatGPT models on this account are supported by the installed Pi version');
  return ids;
}

const historyUsage = {
  input: 0, output: 0, cacheRead: 0, cacheWrite: 0, totalTokens: 0,
  cost: { input: 0, output: 0, cacheRead: 0, cacheWrite: 0, total: 0 },
};

function message({ role, text, images }, model) {
  const timestamp = Date.now();
  if (role === 'assistant') {
    return {
      role, timestamp, content: [{ type: 'text', text }], api: model.api, provider: model.provider,
      model: model.id, usage: historyUsage, stopReason: 'stop',
    };
  }
  if (!images?.length) return { role: 'user', timestamp, content: text };
  if (!model.input.includes('image')) throw new PiError('Choose a Pi model that supports images');
  const content = [{ type: 'text', text }];
  for (const url of images) {
    const block = imageBlock(url);
    if (!block) throw new PiError('Pi accepts only embedded PNG or JPEG images');
    content.push(block);
  }
  return { role: 'user', timestamp, content };
}

async function run(models, model, input, ctx) {
  const tools = [];
  for (const { name, description, schema } of input.tools) {
    if (name === 'render_project' && !model.input.includes('image')) continue;
    tools.push({
      name, label: name, description, parameters: schema,
      async execute(_id, args) {
        ctx.signal.throwIfAborted();
        return { content: toolContent(await ctx.tool(name, args)), details: undefined };
      },
    });
  }
  const messages = [createInitialSystemMessage(
    'You are a workbench processing assistant. Use only the provided tools and report their actual results.',
    tools.map(toToolDeclaration),
  )];
  for (const item of input.messages) messages.push(message(item, model));

  let httpStatus;
  let rounds = 0;
  let streamed = false;
  const config = {
    model, convertToLlm: messages => messages, toolExecution: 'sequential', maxRetries: 0,
    identity: { attribution: null, userAgent: { custom: 'rmlui_visual' } },
    onResponse({ status }) { httpStatus = status; },
  };
  function emit(event) {
    ctx.signal.throwIfAborted();
    if (event.type === 'message_update' && event.assistantMessageEvent.type === 'text_delta') {
      streamed = true;
      ctx.delta(event.assistantMessageEvent.delta);
    } else if (event.type === 'tool_execution_end' && event.isError) {
      throw new PiError('The Pi tool request was invalid, denied or failed');
    } else if (event.type === 'message_end' && event.message.role === 'assistant') {
      const { stopReason, content } = event.message;
      if (stopReason === 'length') throw new PiError('Pi reached the model output limit');
      if (stopReason !== 'stop' && stopReason !== 'toolUse') {
        const status = httpStatus >= 400 ? ` (HTTP ${httpStatus})` : '';
        throw new PiError(`Pi request failed${status}. Check the selected model, connection and account.`);
      }
      if (content.some(block => block.type === 'toolCall')) {
        if (++rounds > 32) throw new PiError('The model exceeded the tool round limit');
      } else if (!streamed) {
        throw new PiError('Pi returned no assistant text');
      }
      streamed = false;
    }
  }
  await runAgentLoopContinue({ messages, tools }, config, emit, ctx.signal, models.streamSimple.bind(models));
}

export default function createPi({ env = process.env, fetch = globalThis.fetch, provider } = {}) {
  const id = env.RMLUI_VISUAL_PI_PROVIDER || 'openai';
  const settings = providers.get(id);
  if (!settings) throw new PiError('Set RMLUI_VISUAL_PI_PROVIDER to openai, google or anthropic');
  const credentials = id === 'openai' ? new PiCredentials(accountDirectory(env), fetch) : undefined;
  const models = createModels({
    credentials,
    authContext: {
      ...defaultProviderAuthContext(),
      async env(name) { return name === settings.key ? env[name]?.trim() || undefined : undefined; },
    },
  });
  models.setProvider(provider ?? settings.create());
  let disconnected = false;

  async function account(ctx) {
    const auth = !disconnected && await models.checkAuth(id, ctx);
    if (!auth) {
      const action = id === 'openai' ? 'Sign in with ChatGPT or set' : 'Set';
      const message = disconnected ? 'Disconnected for this session. Host environment settings are unchanged.'
        : `${action} ${settings.key} on the host to use Pi.`;
      return { connected: false, models: [], message };
    }
    if (auth.type === 'oauth') {
      try {
        return { connected: true, account: 'ChatGPT', models: await chatGPTModels(models, fetch, ctx.signal) };
      } catch (error) {
        ctx.signal.throwIfAborted();
        const renewalFailed = error instanceof ModelsError && error.code === 'oauth';
        if (!(error instanceof SignInRequired) && !renewalFailed) throw error;
        // Keep the saved account available for explicit sign-out. Pi cannot distinguish
        // all transient refresh failures from an expired grant.
        return {
          connected: true, account: 'ChatGPT (saved)', models: [],
          message: 'ChatGPT authorization failed. Refresh to retry, or sign out and sign in again.',
        };
      }
    }
    const ids = models.getModels(id).map(model => model.id);
    const preferred = ids.indexOf(settings.model);
    if (preferred > 0) ids.unshift(...ids.splice(preferred, 1));
    return { connected: true, account: `${models.getProvider(id).name} API key`, models: ids };
  }

  return {
    status(ctx) {
      return withPi(ctx.signal, 'Cannot list Pi models. Check your connection and account.', () => account(ctx));
    },
    login(ctx) {
      return withPi(ctx.signal, 'ChatGPT sign-in failed. Check your connection and loopback port 1455.', async () => {
        disconnected = false;
        // Pi 1.10 registers a new client for every browser login. Prefer SDK renewal.
        const existing = await account(ctx);
        if (existing.connected || !credentials) return existing;
        if (env.PI_OAUTH_CALLBACK_HOST && env.PI_OAUTH_CALLBACK_HOST !== '127.0.0.1') {
          throw new PiError('Pi sign-in requires a local loopback callback');
        }
        await signIn(models, credentials, ctx);
        return account(ctx);
      });
    },
    logout(ctx) {
      return withPi(ctx.signal, 'Could not remove the local Pi credentials', async () => {
        if (credentials && (await models.checkAuth(id, ctx))?.type === 'oauth') await models.logout(id, ctx);
        disconnected = true;
        const result = await account(ctx);
        if (credentials?.revocationFailed) {
          result.message = 'Signed out locally. Remote revocation was not confirmed; disconnect this app in ChatGPT Settings.';
        }
        return result;
      });
    },
    run(input, ctx) {
      return withPi(ctx.signal, 'Pi request failed. Check your connection and account.', async () => {
        const state = await account(ctx);
        if (!state.connected || !state.models.length) throw new PiError(state.message || 'No Pi models are available');
        const selected = input.model || state.models[0];
        if (!state.models.includes(selected)) throw new PiError('The selected Pi model is unavailable for this account');
        await run(models, models.getModel(id, selected), input, ctx);
      });
    },
  };
}
