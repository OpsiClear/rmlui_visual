import assert from 'node:assert/strict';
import { existsSync } from 'node:fs';
import { mkdtemp, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import createCodex from './codex.mjs';

const chatgpt = { type: 'chatgpt', email: 'private@example.invalid', workspaceName: 'Personal' };
const authUrl = 'https://auth.openai.com/oauth/authorize?state=private';
const input = { model: '', tools: [], messages: [{ role: 'user', text: 'Summarize' }] };
const active = { id: 'turn', status: 'inProgress', items: [] };
const scope = { threadId: 'thread', turnId: 'turn' };

function thread(params) {
  return {
    cwd: params.cwd, modelProvider: params.modelProvider, approvalPolicy: params.approvalPolicy,
    thread: { id: 'thread', ephemeral: params.ephemeral, environments: params.environments },
    activePermissionProfile: { id: params.permissions }, sandbox: { type: 'readOnly', networkAccess: false },
  };
}

async function fixture(t, handlers) {
  const root = await mkdtemp(join(tmpdir(), 'codex-profile-'));
  t.after(() => rm(root, { recursive: true, force: true }));
  const children = [];
  const controller = new AbortController();
  const deltas = [];
  const progress = [];
  const ctx = {
    signal: controller.signal, delta: text => deltas.push(text), progress: text => progress.push(text),
    openUrl: () => assert.fail('Unexpected browser launch'), tool: () => assert.fail('Unexpected host operation'),
  };
  function connect(command, args, options) {
    const done = Promise.withResolvers();
    const abort = () => done.reject(options.signal.reason);
    options.signal.addEventListener('abort', abort, { once: true });
    const child = { ...options, args, calls: [], disconnect: done.reject };
    children.push(child);
    return {
      request(method, params) {
        child.calls.push({ method, params });
        if (handlers[method]) return handlers[method](params, child);
        switch (method) {
          case 'initialize': return {};
          case 'account/read': return { account: chatgpt };
          case 'config/read': return { config: {} };
          case 'thread/start': return thread(params);
          case 'thread/inject_items': return {};
          default: assert.fail(`Unexpected ${command} request: ${method}`);
        }
      },
      notify(method) { assert.equal(method, 'initialized'); },
      close() {
        options.signal.removeEventListener('abort', abort);
        done.resolve();
      },
      done: done.promise,
    };
  }
  const provider = createCodex({ connect, env: {
    XDG_CONFIG_HOME: root, LOCALAPPDATA: root, CODEX_HOME: join(root, 'unrelated'),
    OPENAI_API_KEY: 'ambient', CODEX_API_KEY: 'ambient', OPENAI_BASE_URL: 'https://unrelated.invalid',
  } });
  return { root, provider, children, ctx, controller, deltas, progress };
}

test('explicit managed login correlates its callback, lists visible models and signs out of only the app profile', async t => {
  let account = null;
  let complete;
  const { root, provider, children, ctx, progress } = await fixture(t, {
    'account/read': () => ({ account }),
    'account/login/start': (params, child) => {
      assert.deepEqual(params, { type: 'chatgpt' });
      child.onNotification('account/login/completed', { loginId: 'other', success: false });
      complete = () => child.onNotification('account/login/completed', { loginId: 'current', success: true });
      return { type: 'chatgpt', loginId: 'current', authUrl };
    },
    'model/list': ({ cursor }) => cursor
      ? { data: [{ model: 'b' }, { model: 'a' }], nextCursor: null }
      : { data: [{ model: 'a' }, { model: 'hidden', hidden: true }], nextCursor: 'more' },
    'account/logout': () => { account = null; return {}; },
  });
  assert.equal((await provider.status(ctx)).connected, false);
  await assert.rejects(provider.run(input, ctx), /Sign in/);
  ctx.openUrl = async url => {
    assert.equal(url, authUrl);
    account = chatgpt;
    complete();
  };
  const info = { connected: true, account: 'ChatGPT', models: ['a', 'b'] };
  assert.deepEqual(await provider.login(ctx), info);
  assert.deepEqual(await provider.status(ctx), info);
  assert.equal((await provider.logout(ctx)).connected, false);
  assert.doesNotMatch(progress.join(''), /private/);
  assert.equal(new Set(children.map(child => child.cwd)).size, children.length);
  for (const { cwd, env } of children) {
    assert.equal(env.CODEX_HOME, join(root, 'rmlui_visual', 'agent', 'codex'));
    assert.equal(existsSync(env.CODEX_HOME), true);
    for (const key of ['OPENAI_API_KEY', 'CODEX_API_KEY', 'OPENAI_BASE_URL']) assert.equal(env[key], undefined);
    assert.equal(existsSync(cwd), false);
  }
});

test('a different authentication mode cannot be billed, overwritten, or signed out', async t => {
  const { provider, ctx } = await fixture(t, { 'account/read': () => ({ account: { type: 'apiKey' } }) });
  for (const op of ['login', 'logout']) await assert.rejects(provider[op](ctx), /ChatGPT account/);
  await assert.rejects(provider.run(input, ctx), /ChatGPT account/);
});

test('cancelling browser login closes the active session and removes its workspace', async t => {
  const { provider, children, ctx, controller } = await fixture(t, {
    'account/read': () => ({ account: null }),
    'account/login/start': () => ({ type: 'chatgpt', loginId: 'current', authUrl }),
  });
  ctx.openUrl = async () => controller.abort();
  await assert.rejects(provider.login(ctx), { name: 'AbortError' });
  assert.equal(existsSync(children[0].cwd), false);
});

test('fresh isolated threads carry history roles, inline images and selected model; only answer text streams once', async t => {
  const old = 'data:image/png;base64,AA==';
  const current = 'data:image/jpeg;base64,AQ==';
  const { provider, children, ctx, deltas, progress } = await fixture(t, {
    'turn/start': (params, child) => {
      assert.equal(params.cwd, child.cwd);
      assert.deepEqual(params.input, [{ type: 'text', text: 'Now?', text_elements: [] }, { type: 'image', url: current }]);
      const event = (method, data) => child.onNotification(method, { ...scope, ...data });
      event('item/reasoning/textDelta', { delta: 'private' });
      event('item/agentMessage/delta', { threadId: 'other', itemId: 'x', delta: 'private' });
      event('turn/completed', { turnId: 'other', turn: { id: 'other', status: 'failed' } });
      event('error', { willRetry: true, error: { message: 'private' } });
      event('item/agentMessage/delta', { itemId: 'a', delta: 'Fir' });
      const a = { id: 'a', type: 'agentMessage', text: 'First' };
      const b = { id: 'b', type: 'agentMessage', text: 'Second' };
      event('item/completed', { item: a });
      child.onNotification('turn/completed', { threadId: 'thread', turn: { ...active, status: 'completed', items: [a, b] } });
      return { turn: active };
    },
  });
  await provider.run({ ...input, model: 'selected', messages: [
    { role: 'user', text: 'Before?', images: [old] }, { role: 'assistant', text: 'Before.' },
    { role: 'user', text: 'Now?', images: [current] },
  ] }, ctx);
  const { cwd, calls, args } = children[0];
  assert.notEqual(cwd, process.cwd());
  assert.ok(args.includes('features.shell_tool=false') && args.includes('features.hooks=false'));
  const started = calls.find(call => call.method === 'thread/start').params;
  assert.deepEqual(started.runtimeWorkspaceRoots, [cwd]);
  assert.deepEqual(started.environments, []);
  assert.equal(started.model, 'selected');
  assert.deepEqual(started.dynamicTools, []);
  assert.deepEqual(calls.find(call => call.method === 'thread/inject_items').params.items, [
    { type: 'message', role: 'user', content: [{ type: 'input_text', text: 'Before?' }, { type: 'input_image', image_url: old }] },
    { type: 'message', role: 'assistant', content: [{ type: 'output_text', text: 'Before.' }] },
  ]);
  assert.equal(deltas.join(''), 'First\n\nSecond');
  assert.doesNotMatch(progress.join(''), /private/);
  assert.equal(existsSync(cwd), false);
});

test('only advertised native tool calls reach the host, once each; all other permissions are denied', async t => {
  const ready = Promise.withResolvers();
  const { provider, ctx } = await fixture(t, {
    'turn/start': (_, child) => { ready.resolve(child); return { turn: active }; },
  });
  const tool = { name: 'add_cube', description: 'Add cube', schema: { type: 'object' } };
  const calls = [];
  ctx.tool = async (name, args) => {
    calls.push([name, args]);
    if (args.deny) throw new Error('private reason');
    return 'Added';
  };
  const running = provider.run({ ...input, tools: [tool] }, ctx);
  const { onRequest, onNotification, calls: requests } = await ready.promise;
  const { dynamicTools, model } = requests.find(entry => entry.method === 'thread/start').params;
  assert.equal(model, undefined);
  assert.deepEqual(dynamicTools[0].tools, [
    { type: 'function', name: tool.name, description: tool.description, inputSchema: tool.schema },
  ]);
  const call = values => onRequest('item/tool/call', {
    ...scope, namespace: dynamicTools[0].name, tool: tool.name, callId: 'one', arguments: { size: 4 }, ...values,
  });
  for (const invalid of [{ threadId: 'stale' }, { turnId: 'stale' }, { namespace: null },
    { tool: 'exec_command' }, { arguments: [] }, { arguments: null }]) {
    assert.equal((await call(invalid)).success, false);
  }
  assert.deepEqual(await call({}), { success: true, contentItems: [{ type: 'inputText', text: 'Added' }] });
  assert.equal((await call({})).success, false);
  const denied = await call({ callId: 'two', arguments: { deny: true } });
  assert.equal(denied.success, false);
  assert.doesNotMatch(JSON.stringify(denied), /private/);
  assert.deepEqual(calls, [['add_cube', { size: 4 }], ['add_cube', { deny: true }]]);
  for (const kind of ['commandExecution', 'fileChange']) {
    assert.deepEqual(await onRequest(`item/${kind}/requestApproval`, {}), { decision: 'decline' });
  }
  assert.deepEqual(await onRequest('item/permissions/requestApproval', { network: true }), { permissions: {}, scope: 'turn' });
  assert.equal((await onRequest('mcpServer/elicitation/request', {})).action, 'decline');
  await assert.rejects(async () => onRequest('account/chatgptAuthTokens/refresh', {}), /Unsupported/);
  onNotification('turn/completed', { threadId: 'thread', turn: { ...active, status: 'completed' } });
  await running;
});

test('Codex receives a render as a dynamic inputImage, not text or an assistant delta', async t => {
  const ready = Promise.withResolvers();
  const { provider, ctx, deltas } = await fixture(t, {
    'turn/start': (_, child) => { ready.resolve(child); return { turn: active }; },
  });
  const render = { name: 'render_project', description: 'Capture the view', schema: { type: 'object' } };
  const image = 'data:image/jpeg;base64,/9j/';
  ctx.tool = async () => ({ text: 'Viewport', image });
  const running = provider.run({ ...input, tools: [render] }, ctx);
  const { onRequest, onNotification } = await ready.promise;
  const result = await onRequest('item/tool/call', {
    ...scope, namespace: 'workbench', tool: render.name, callId: 'view', arguments: {},
  });
  assert.deepEqual(result, { success: true, contentItems: [
    { type: 'inputText', text: 'Viewport' }, { type: 'inputImage', imageUrl: image },
  ] });
  onNotification('turn/completed', { threadId: 'thread', turn: { ...active, status: 'completed' } });
  await running;
  assert.deepEqual(deltas, []);
});

test('external servers and relaxed sandbox settings stop the run before the prompt is sent', async t => {
  const { provider, ctx } = await fixture(t, {
    'config/read': () => ({ config: { mcp_servers: { filesystem: {} } } }),
  });
  await assert.rejects(provider.run(input, ctx), /External MCP/);
  const relaxed = await fixture(t, {
    'thread/start': params => ({ ...thread(params), sandbox: { type: 'readOnly', networkAccess: true } }),
  });
  await assert.rejects(relaxed.provider.run(input, relaxed.ctx), /sandbox/);
});

test('failed, aborted and disconnected turns never publish server diagnostics or leave files behind', async t => {
  for (const reason of ['failed', 'abort', 'disconnect']) {
    const { provider, ctx, controller, children } = await fixture(t, {
      'turn/start': async (_, child) => {
        await writeFile(join(child.cwd, 'session-data'), 'temporary');
        if (reason === 'abort') controller.abort();
        if (reason === 'disconnect') child.disconnect(new Error('Codex disconnected'));
        return { turn: reason === 'failed' ? {
          ...active, status: 'failed', error: { message: 'private', codexErrorInfo: 'usageLimitExceeded' },
        } : active };
      },
    });
    const expected = reason === 'abort' ? { name: 'AbortError' } : reason === 'failed'
      ? { message: 'ChatGPT usage limit reached' } : /disconnected/;
    await assert.rejects(provider.run(input, ctx), expected);
    assert.equal(existsSync(children[0].cwd), false);
  }
});
