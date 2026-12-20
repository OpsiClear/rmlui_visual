import assert from 'node:assert/strict';
import { mkdtemp, rm, stat } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import createAntigravity from './antigravity.mjs';

const tool = {
  name: 'measure', description: 'Measure an item',
  schema: { type: 'object', properties: { item: { type: 'integer' } }, required: ['item'] },
};
const input = { messages: [{ role: 'user', text: 'Measure it' }], tools: [tool], model: 'fast' };
const protocol = '2026-07-28';

async function post(server, method, params = {}, headers = {}) {
  const response = await fetch(server.url, {
    method: 'POST', headers: {
      'content-type': 'application/json', ...Object.fromEntries(server.headers.map(h => [h.name, h.value])), ...headers,
    },
    body: JSON.stringify({ jsonrpc: '2.0', id: 1, method, params }),
  });
  if (response.status === 403) return response.status;
  return response.json();
}

async function fixture(t) {
  const profile = await mkdtemp(join(tmpdir(), 'rmlui-agy-test-'));
  t.after(() => rm(profile, { recursive: true, force: true }));
  const controller = new AbortController();
  const output = [], calls = [], progress = [];
  const ctx = {
    signal: controller.signal, progress: text => progress.push(text), delta: text => output.push(text),
    async tool(name, args) {
      calls.push({ name, args });
      if (args.item === 2) throw new Error('Request denied');
      return '12 µm';
    },
  };
  const state = { connected: true, version: '1.5.30', statusCode: -32000, output, calls, controller, ctx };
  state.provider = createAntigravity({ profile, start(command, args, transport) {
    const done = Promise.withResolvers();
    const sessionId = 'active';
    return {
      done: done.promise, close: done.resolve,
      notify(method, params) { state.notification = { method, params }; },
      async request(method, params) {
        switch (method) {
          case 'initialize': return {
            protocolVersion: 1, agentInfo: { version: state.version },
            authMethods: [{ id: 'gemini-api-key' }, { id: 'oauth-personal' }],
            agentCapabilities: { auth: { logout: {} }, mcpCapabilities: { http: true }, promptCapabilities: { image: true } },
          };
          case 'authenticate':
            state.connected = params.methodId === 'oauth-personal';
            return {};
          case 'logout':
            state.connected = false;
            return {};
          case 'session/new':
            if (!state.connected) throw Object.assign(new Error('Session unavailable'), { code: state.statusCode });
            state.cwd = params.cwd;
            state.server = params.mcpServers[0];
            return { sessionId, configOptions: [
              { id: 'mode', options: [{ value: 'auto' }] },
              { id: 'model', options: [{ group: 'Google', options: [{ value: 'standard' }, { value: 'fast' }] }] },
            ] };
          case 'session/set_mode':
            state.mode = params.modeId;
            return {};
          case 'session/set_config_option':
            if (params.configId === 'model') state.model = params.value;
            return {};
          case 'session/prompt': return state.prompt(params, transport);
          default: assert.fail(`Unexpected ACP method: ${method}`);
        }
      },
    };
  } });
  return state;
}

test('only explicit Google login authenticates; account state distinguishes sign-out from failure', async t => {
  const f = await fixture(t);
  f.connected = false;
  assert.equal((await f.provider.status(f.ctx)).connected, false);
  f.statusCode = -32603;
  await assert.rejects(f.provider.status(f.ctx), /Session unavailable/);
  const signedIn = await f.provider.login(f.ctx);
  assert.equal(signedIn.connected, true);
  assert.deepEqual(signedIn.models, ['standard', 'fast']);
  assert.match(signedIn.message, /Sign out may affect other Antigravity clients/);
  assert.equal((await f.provider.status(f.ctx)).message, signedIn.message);
  assert.equal((await f.provider.logout(f.ctx)).connected, false);
  assert.equal(f.connected, false);
});

test('only active, registered MCP tools reach host approval, with real schemas and typed results', async t => {
  const f = await fixture(t);
  f.prompt = async ({ sessionId }, { onRequest }) => {
    const { server } = f;
    const options = [{ kind: 'allow_always', optionId: 'always' }, { kind: 'allow_once', optionId: 'once' }, { kind: 'reject_once', optionId: 'deny' }];
    const permit = (toolCall, session = sessionId) => onRequest('session/request_permission', { sessionId: session, options, toolCall }).outcome;
    const name = `mcp_${server.name}_measure`;
    const rawInput = { ServerName: server.name, ToolName: 'measure', Arguments: { item: 1 } };
    assert.equal(permit({ name }).optionId, 'once');
    assert.equal(permit({ name: 'call_mcp_tool', rawInput }).optionId, 'once');
    assert.equal(permit({ name }, 'stale').outcome, 'cancelled');
    assert.equal(permit({ name: 'run_command', title: `Run ${name}`, rawInput }).optionId, 'deny');
    assert.equal(permit({ name: 'call_mcp_tool', rawInput: { ...rawInput, ServerName: 'other' } }).optionId, 'deny');
    assert.equal(permit({ name: `${name}_extra` }).optionId, 'deny');
    assert.throws(() => onRequest('terminal/create', { sessionId }));
    assert.equal(await post(server, 'tools/list', {}, { Origin: 'https://example.org' }), 403);
    assert.equal(await post(server, 'tools/list', {}, { Authorization: 'wrong' }), 403);
    const init = await post(server, 'initialize', { protocolVersion: '2025-11-25' });
    assert.deepEqual(init.result.capabilities.tools, {});
    const list = await post(server, 'tools/list');
    assert.deepEqual(list.result.tools, [{ name: 'measure', description: tool.description, inputSchema: tool.schema }]);
    const call = (name, args) => post(server, 'tools/call', { name, arguments: args });
    assert.equal((await call('run_command', {})).error.code, -32602);
    assert.equal((await call('measure', [1])).error.code, -32602);
    assert.deepEqual((await call('measure', { item: 1 })).result.content, [{ type: 'text', text: '12 µm' }]);
    assert.deepEqual((await call('measure', { item: 2 })).result, {
      isError: true, content: [{ type: 'text', text: 'Request denied' }],
    });
    return { stopReason: 'end_turn' };
  };
  await f.provider.run(input, f.ctx);
  assert.deepEqual(f.calls, [{ name: 'measure', args: { item: 1 } }, { name: 'measure', args: { item: 2 } }]);
  await assert.rejects(stat(f.cwd), { code: 'ENOENT' });
});

test('Antigravity receives a typed MIME image from the authenticated MCP render call', async t => {
  const f = await fixture(t);
  const render = { name: 'render_project', description: 'Capture the view', schema: { type: 'object' } };
  f.ctx.tool = async () => ({ text: 'Viewport', image: 'data:image/jpeg;base64,/9j/' });
  f.prompt = async () => {
    await post(f.server, 'tools/list');
    const response = await post(f.server, 'tools/call', {
      name: render.name, arguments: {}, _meta: { 'io.modelcontextprotocol/protocolVersion': protocol },
    }, { 'mcp-protocol-version': protocol, 'mcp-method': 'tools/call', 'mcp-name': render.name });
    assert.deepEqual(response.result, { resultType: 'complete', content: [
      { type: 'text', text: 'Viewport' }, { type: 'image', mimeType: 'image/jpeg', data: '/9j/' },
    ] });
    return { stopReason: 'end_turn' };
  };
  await f.provider.run({ ...input, tools: [render] }, f.ctx);
  assert.deepEqual(f.output, []);
});

test('history and images reach the selected model, while thought and cross-session chunks stay private', async t => {
  const f = await fixture(t);
  f.prompt = async ({ sessionId, prompt }, { onNotification }) => {
    assert.equal(f.mode, 'default');
    assert.equal(f.model, 'fast');
    assert.match(prompt[0].text, /assistant.*Which item/s);
    assert.match(prompt[1].text, /user.*\/measure/s);
    assert.deepEqual(prompt[2], { type: 'image', mimeType: 'image/jpeg', data: '/9j/' });
    const chunk = (id, sessionUpdate, text) => onNotification('session/update', {
      sessionId: id, update: { sessionUpdate, content: { type: 'text', text } },
    });
    chunk('old', 'agent_message_chunk', 'unrelated');
    chunk(sessionId, 'agent_thought_chunk', 'hidden');
    chunk(sessionId, 'agent_message_chunk', 'visible');
    return { stopReason: 'max_tokens' };
  };
  const messages = [
    { role: 'assistant', text: 'Which item?' },
    { role: 'user', text: '/measure', images: ['data:image/jpeg;base64,/9j/'] },
  ];
  await assert.rejects(f.provider.run({ ...input, messages, tools: [] }, f.ctx), /response limit/);
  assert.deepEqual(f.output, ['visible']);
});

test('aborting a turn cancels the right ACP session and revokes stateless MCP access', async t => {
  const f = await fixture(t);
  f.prompt = async () => {
    const params = { _meta: { 'io.modelcontextprotocol/protocolVersion': protocol } };
    const send = method => post(f.server, method, params, { 'mcp-protocol-version': protocol, 'mcp-method': method });
    assert.equal((await send('server/discover')).result.resultType, 'complete');
    assert.equal((await send('tools/list')).result.tools[0].name, 'measure');
    f.controller.abort();
    return { stopReason: 'cancelled' };
  };
  await assert.rejects(f.provider.run(input, f.ctx), { name: 'AbortError' });
  assert.deepEqual(f.notification, { method: 'session/cancel', params: { sessionId: 'active' } });
  await assert.rejects(post(f.server, 'tools/list'), TypeError);
});

test('unsafe CLI versions and stale model choices fail before prompting', async t => {
  const f = await fixture(t);
  f.version = '1.5.29';
  await assert.rejects(f.provider.run(input, f.ctx), /1\.5\.30/);
  f.version = '1.5.30';
  await assert.rejects(f.provider.run({ ...input, model: 'missing' }, f.ctx), /unavailable/);
});
