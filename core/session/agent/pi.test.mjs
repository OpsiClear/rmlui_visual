import assert from 'node:assert/strict';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import {
  fauxAssistantMessage, fauxProvider, fauxText, fauxThinking, fauxToolCall, getCurrentTools,
} from '@earendil-works/pi-ai';
import createPi from './pi.mjs';

const rename = {
  name: 'rename_object', description: 'Rename the selection',
  schema: { type: 'object', required: ['name'], properties: { name: { type: 'string' } } },
};
const request = { messages: [{ role: 'user', text: 'Rename the selection' }], tools: [rename] };

function context() {
  const controller = new AbortController();
  const output = [];
  const calls = [];
  const ctx = {
    signal: controller.signal,
    delta: text => output.push(text),
    progress: text => output.push(text),
    async tool(name, args) {
      calls.push({ name, args });
      return 'Renamed selection';
    },
  };
  return { ctx, controller, output, calls };
}

function session(...responses) {
  const model = fauxProvider({
    provider: 'google', models: [{ id: 'text', input: ['text'] }, { id: 'vision' }],
    tokenSize: { min: 1, max: 1 },
  });
  model.setResponses(responses);
  const pi = createPi({ env: { RMLUI_VISUAL_PI_PROVIDER: 'google' }, provider: model.provider });
  return { pi, model, ...context() };
}

test('Pi replays only the requested history, streams visible text and feeds native tool results back', async () => {
  const transcripts = [];
  function reply(content) {
    return ({ messages }) => {
      transcripts.push(messages.slice());
      return fauxAssistantMessage(content);
    };
  }
  const { pi, ctx, output, calls } = session(
    reply([fauxThinking('private reasoning'), fauxToolCall('rename_object', { name: 'Slide' })]),
    reply(fauxText('The slide was renamed.')),
    reply('New session'),
  );
  await pi.run({
    ...request, model: 'vision', messages: [
      { role: 'user', text: 'Select slide' }, { role: 'assistant', text: 'Selected' },
      { ...request.messages[0], images: ['data:image/png;base64,AQID', 'data:image/jpeg;base64,BAUG'] },
    ],
  }, ctx);
  assert.deepEqual(calls, [{ name: 'rename_object', args: { name: 'Slide' } }]);
  assert.equal(output.join(''), 'The slide was renamed.');
  assert.deepEqual(getCurrentTools(transcripts[0]).map(tool => tool.name), ['rename_object']);
  assert.deepEqual(transcripts[0].map(message => message.role), ['system', 'user', 'assistant', 'user']);
  assert.deepEqual(transcripts[0][2].content, [{ type: 'text', text: 'Selected' }]);
  assert.deepEqual(transcripts[0][3].content, [
    { type: 'text', text: 'Rename the selection' },
    { type: 'image', mimeType: 'image/png', data: 'AQID' },
    { type: 'image', mimeType: 'image/jpeg', data: 'BAUG' },
  ]);
  assert.equal(transcripts[1].at(-1).role, 'toolResult');
  assert.deepEqual(transcripts[1].at(-1).content, [{ type: 'text', text: 'Renamed selection' }]);
  await pi.run({ messages: [{ role: 'user', text: 'Start over' }], tools: [] }, ctx);
  assert.deepEqual(getCurrentTools(transcripts[2]), []);
  assert.deepEqual(transcripts[2].map(message => message.role), ['system', 'user']);
});

test('Pi sends a native image tool result for this turn only and hides capture from text-only models', async () => {
  const render = { name: 'render_project', description: 'Capture the view', schema: { type: 'object', properties: {} } };
  const transcripts = [];
  const reply = ({ messages }) => {
    transcripts.push(messages.slice());
    return fauxAssistantMessage('Done');
  };
  const { pi, ctx, output } = session(fauxAssistantMessage(fauxToolCall(render.name, {})), reply, reply);
  ctx.tool = async () => ({ text: 'Viewport', image: 'data:image/png;base64,iVBORw0KGgo=' });
  const input = { ...request, tools: [render, rename] };
  await pi.run({ ...input, model: 'vision' }, ctx);
  const result = transcripts[0].at(-1);
  assert.equal(result.role, 'toolResult');
  assert.deepEqual(result.content, [
    { type: 'text', text: 'Viewport' },
    { type: 'image', data: 'iVBORw0KGgo=', mimeType: 'image/png' },
  ]);
  assert.equal(result.details, undefined);
  await pi.run({ ...input, model: 'text' }, ctx);
  assert.deepEqual(getCurrentTools(transcripts[1]).map(tool => tool.name), [rename.name]);
  assert.doesNotMatch(JSON.stringify(transcripts[1]), /iVBOR|Viewport/);
  assert.equal(output.join(''), 'DoneDone');
});

test('Pi rejects unavailable models and incompatible attachments before inference', async () => {
  const { pi, model, ctx } = session();
  const images = ['data:image/png;base64,AA=='];
  await assert.rejects(pi.run({ ...request, model: 'missing' }, ctx), /unavailable/);
  await assert.rejects(pi.run({ ...request, model: 'text', messages: [{ ...request.messages[0], images }] }, ctx), /images/);
  await assert.rejects(pi.run({ ...request, model: 'vision', messages: [
    { ...request.messages[0], images: ['https://example.invalid/image'] },
  ] }, ctx), /embedded PNG or JPEG/);
  assert.equal(model.state.callCount, 0);
});

test('undeclared, invalid and truncated Pi tool calls never reach the host', async () => {
  for (const response of [
    fauxAssistantMessage(fauxToolCall('unknown', {})),
    fauxAssistantMessage(fauxToolCall('rename_object', {})),
    fauxAssistantMessage(fauxToolCall('rename_object', { name: 'Cut' }), { stopReason: 'length' }),
  ]) {
    const { pi, ctx, calls } = session(response);
    await assert.rejects(pi.run(request, ctx), /tool request|output limit/);
    assert.deepEqual(calls, []);
  }
});

test('a denied operation stops the rest of the Pi batch without resubmitting the denial', async () => {
  const { pi, model, ctx } = session(fauxAssistantMessage([
    fauxToolCall('rename_object', { name: 'First' }), fauxToolCall('rename_object', { name: 'Second' }),
  ]));
  const names = [];
  ctx.tool = async (_, { name }) => {
    names.push(name);
    throw new Error('private host diagnostic');
  };
  await assert.rejects(pi.run(request, ctx), /denied/);
  assert.deepEqual(names, ['First']);
  assert.equal(model.state.callCount, 1);
});

test('Pi cancellation reaches the provider and prevents later calls and deltas', async () => {
  let providerSignal;
  const { pi, ctx, controller, output, calls } = session((_, options) => {
    providerSignal = options.signal;
    controller.abort();
    return fauxAssistantMessage([fauxText('Too late'), fauxToolCall('rename_object', { name: 'Late' })]);
  });
  await assert.rejects(pi.run(request, ctx), { name: 'AbortError' });
  assert.ok(providerSignal.aborted);
  assert.deepEqual(output, []);
  assert.deepEqual(calls, []);
});

test('Pi reports failed streams without leaking provider diagnostics', async () => {
  const { pi, ctx, output } = session(fauxAssistantMessage([], {
    stopReason: 'error', errorMessage: 'private provider response',
  }));
  await assert.rejects(pi.run(request, ctx), error => /failed/.test(error.message) && !/private/.test(error.message));
  assert.deepEqual(output, []);
});

test('only the configured API key is used, and session logout does not alter the environment', async () => {
  const { ctx } = context();
  const env = { RMLUI_VISUAL_PI_PROVIDER: 'google', OPENAI_API_KEY: 'not-a-google-key' };
  const pi = createPi({ env });
  const missing = await pi.login(ctx);
  assert.equal(missing.connected, false);
  assert.match(missing.message, /GEMINI_API_KEY/);
  env.GEMINI_API_KEY = 'private-fixture';
  const account = await pi.status(ctx);
  assert.equal(account.connected, true);
  assert.ok(account.models.some(id => id.startsWith('gemini-')));
  assert.doesNotMatch(JSON.stringify(account), /private-fixture/);
  assert.equal((await pi.logout(ctx)).connected, false);
  await assert.rejects(pi.run(request, ctx), /Disconnected/);
  assert.equal((await pi.login(ctx)).connected, true);
  assert.throws(() => createPi({ env: { RMLUI_VISUAL_PI_PROVIDER: 'google-ai-ultra' } }), /RMLUI_VISUAL_PI_PROVIDER/);
});

function installation(t) {
  const home = mkdtempSync(join(tmpdir(), 'rmlui-visual-pi-'));
  t.after(() => rmSync(home, { recursive: true, force: true }));
  const env = { LOCALAPPDATA: home, XDG_CONFIG_HOME: home };
  const hosts = [];
  const opened = [];
  const network = [];
  const { ctx, controller, output } = context();
  ctx.openUrl = async url => opened.push(url);
  const { provider } = fauxProvider({ provider: 'openai', models: [{ id: 'shown' }, { id: 'hidden' }] });
  const oauth = {
    name: 'Test sign-in',
    async login(interaction, options) {
      hosts.push(options.getDeviceId());
      interaction.notify({ type: 'auth_url', url: 'https://auth.openai.com/api/accounts/authorize?state=fixture' });
      interaction.notify({ type: 'progress', message: 'private response' });
      return { type: 'oauth', access: 'expired', refresh: 'old', clientId: 'local', expires: 0 };
    },
    async refresh(current) {
      return { ...current, access: 'private-access', refresh: 'private-refresh', expires: Date.now() + 3600000 };
    },
    async toAuth(current) { return { apiKey: current.access }; },
  };
  const options = {
    env, provider: { ...provider, auth: { oauth } },
    async fetch(url, init) {
      network.push(String(url));
      switch (String(url)) {
        case 'https://api.openai.com/v1/models':
          if (init.headers.Authorization !== 'Bearer private-access') return new Response(null, { status: 401 });
          return Response.json({ models: [
            { slug: 'hidden', visibility: 'hide' }, { slug: 'unknown', visibility: 'list' },
            { slug: 'shown', visibility: 'list' },
          ] });
        case 'https://auth.openai.com/.well-known/openid-configuration':
          return Response.json({ revocation_endpoint: 'https://auth.openai.com/revoke' });
        case 'https://auth.openai.com/revoke':
          return new Response(null, { status: init.body.get('token') === 'private-refresh' ? 200 : 400 });
        default: throw new Error('Unexpected network request');
      }
    },
  };
  return { options, oauth, ctx, controller, output, hosts, opened, network };
}

test('Pi persists rotated credentials and the host ID separately and lists only authorized ChatGPT models', async t => {
  const { ctx, options, hosts, opened, network, output } = installation(t);
  const pi = createPi(options);
  assert.equal((await pi.status(ctx)).connected, false);
  assert.deepEqual(network, []);
  const account = await pi.login(ctx);
  assert.deepEqual(account, { connected: true, account: 'ChatGPT', models: ['shown'] });
  assert.doesNotMatch(output.join(''), /private/);
  assert.deepEqual(opened, ['https://auth.openai.com/api/accounts/authorize?state=fixture']);
  const restarted = createPi(options);
  assert.deepEqual(await restarted.status(ctx), account);
  const signedOut = await restarted.logout(ctx);
  assert.equal(signedOut.connected, false);
  assert.doesNotMatch(signedOut.message, /not confirmed/);
  assert.equal(network.at(-1), 'https://auth.openai.com/revoke');
  assert.equal((await pi.status(ctx)).connected, false);
  await pi.login(ctx);
  assert.match(hosts[0], /^[0-9a-f-]{36}$/);
  assert.equal(hosts[0], hosts[1]);
});

test('Sign in after restart reuses the stored Pi registration without opening the browser again', async t => {
  const { ctx, options, hosts, opened, network } = installation(t);
  const account = await createPi(options).login(ctx);
  const restarted = createPi(options);
  assert.deepEqual(await restarted.login(ctx), account);
  assert.deepEqual(opened, ['https://auth.openai.com/api/accounts/authorize?state=fixture']);
  assert.equal(hosts.length, 1);
  assert.deepEqual(network, ['https://api.openai.com/v1/models', 'https://api.openai.com/v1/models']);
});

test('a temporary model catalog failure does not replace the Pi registration', async t => {
  const { ctx, options, opened } = installation(t);
  const account = await createPi(options).login(ctx);
  const offline = createPi({ ...options, fetch: async () => new Response(null, { status: 503 }) });
  await assert.rejects(offline.login(ctx), /HTTP 503/);
  assert.deepEqual(await createPi(options).status(ctx), account);
  assert.equal(opened.length, 1);
});

test('a failed Pi token renewal preserves the profile for retry without a new grant', async t => {
  const { ctx, options, oauth, opened, network } = installation(t);
  const refresh = oauth.refresh;
  oauth.refresh = async () => { throw new Error('temporary, private response'); };
  const pi = createPi(options);
  const saved = await pi.login(ctx);
  assert.match(saved.message, /Refresh to retry/);
  assert.doesNotMatch(saved.message, /private/);
  assert.deepEqual(saved.models, []);
  await assert.rejects(pi.run(request, ctx), /sign out and sign in again/);
  assert.deepEqual(network, []);
  oauth.refresh = refresh;
  const restored = await createPi(options).login(ctx);
  assert.deepEqual(restored.models, ['shown']);
  assert.equal(opened.length, 1);
});

test('a cancelled Pi account lookup cannot revoke or replace a saved sign-in', async t => {
  const { ctx, controller, options, opened, network } = installation(t);
  const account = await createPi(options).login(ctx);
  const restarted = createPi({
    ...options,
    async fetch() {
      controller.abort();
      throw controller.signal.reason;
    },
  });
  await assert.rejects(restarted.login(ctx), { name: 'AbortError' });
  assert.deepEqual(await createPi(options).status(context().ctx), account);
  assert.equal(opened.length, 1);
  assert.ok(!network.some(url => url.endsWith('/revoke')));
});

test('a failed browser launch aborts the manual-code race without creating a session', async t => {
  const { ctx, options, oauth, network } = installation(t);
  oauth.login = async interaction => {
    interaction.notify({ type: 'auth_url', url: 'https://auth.openai.com/api/accounts/authorize' });
    return interaction.prompt({ type: 'manual_code', signal: interaction.signal });
  };
  ctx.openUrl = async () => { throw new Error('private URL'); };
  const pi = createPi(options);
  await assert.rejects(pi.login(ctx), /Could not open/);
  assert.equal((await pi.status(ctx)).connected, false);
  assert.deepEqual(network, []);
});

test('untrusted revocation discovery cannot receive credentials and does not prevent local sign-out', async t => {
  const { ctx, options } = installation(t);
  await createPi(options).login(ctx);
  const urls = [];
  const pi = createPi({
    ...options,
    async fetch(url) {
      urls.push(String(url));
      return Response.json({ revocation_endpoint: 'https://example.invalid/revoke' });
    },
  });
  const result = await pi.logout(ctx);
  assert.match(result.message, /not confirmed/);
  assert.deepEqual(urls, ['https://auth.openai.com/.well-known/openid-configuration']);
  assert.equal((await createPi(options).status(ctx)).connected, false);
});
