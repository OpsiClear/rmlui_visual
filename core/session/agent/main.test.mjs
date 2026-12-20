import assert from 'node:assert/strict';
import { EventEmitter, once } from 'node:events';
import { createInterface } from 'node:readline';
import { PassThrough } from 'node:stream';
import test from 'node:test';
import { serve } from './main.mjs';

const request = {
  id: 'turn', provider: 'compatible', op: 'run', model: '',
  messages: [{ role: 'user', text: 'Measure the selection' }],
  tools: [{ name: 'measure', description: 'Measure', schema: { type: 'object' } }],
};

const render = { name: 'render_project', description: 'Capture the view', schema: { type: 'object' } };
const png = 'data:image/png;base64,iVBORw0KGgo=';
const jpeg = 'data:image/jpeg;base64,/9j/';

function session(t, factories, open) {
  const input = new PassThrough();
  const output = new PassThrough();
  const events = createInterface({ input: output })[Symbol.asyncIterator]();
  const done = serve(input, output, { factories, open });
  t.after(async () => {
    input.end();
    await done;
    output.destroy();
  });
  return {
    send(command) { input.write(JSON.stringify(command) + '\n'); },
    async next() { return JSON.parse((await events.next()).value); },
    disconnect() { input.end(); return done; },
  };
}

test('tool approvals are serialized and only the matching command and call can settle them', async t => {
  const { send, next } = session(t, { compatible: () => ({
    async run(_, ctx) {
      const [first, second] = await Promise.allSettled([
        ctx.tool('measure', { index: 1 }), ctx.tool('measure', { index: 2 }),
      ]);
      ctx.delta(`${first.value}; ${second.reason.message}`);
    },
  }) });
  send(request);
  const first = await next();
  assert.deepEqual(first, { id: 'turn', event: 'tool', callId: first.callId, name: 'measure', args: { index: 1 } });
  send({ ...request, id: 'other' });
  assert.deepEqual(await next(), { id: 'other', event: 'error', text: 'Another agent operation is active' });
  const result = { op: 'result', id: 'turn', callId: first.callId, ok: true, text: '42' };
  send({ ...result, id: 'other', text: 'wrong turn' });
  send({ ...result, callId: 'stale', text: 'wrong call' });
  send(result);
  const second = await next();
  assert.deepEqual(second.args, { index: 2 });
  assert.notEqual(second.callId, first.callId);
  send(result);
  send({ ...result, callId: second.callId, ok: false, text: 'Not approved' });
  assert.deepEqual(await next(), { id: 'turn', event: 'delta', text: '42; Not approved' });
  assert.deepEqual(await next(), { id: 'turn', event: 'done' });
});

test('only the matching render result becomes an image; ordinary tool text stays opaque', async t => {
  const results = [];
  const { send, next } = session(t, { compatible: () => ({
    async run(_, ctx) {
      results.push(await ctx.tool('render_project', {}));
      results.push(await ctx.tool('measure', {}));
    },
  }) });
  send({ ...request, tools: [render, ...request.tools] });
  const { callId } = await next();
  const result = { id: 'turn', op: 'result', callId, ok: true, text: 'Project viewport captured' };
  send({ ...result, id: 'old', image: jpeg });
  send({ ...result, callId: 'old', image: jpeg });
  send({ ...result, image: png });
  const second = await next();
  assert.equal(second.name, 'measure');
  const text = JSON.stringify({ text: 'Not a render', image: jpeg });
  send({ ...result, callId: second.callId, text });
  assert.deepEqual(await next(), { id: 'turn', event: 'done' });
  assert.deepEqual(results, [{ text: result.text, image: png }, text]);
});

test('forged, denied and malformed image results fail privately without breaking the next turn', async t => {
  const { send, next } = session(t, { compatible: () => ({
    async run({ tools }, ctx) { await ctx.tool(tools[0].name, {}); },
  }) });
  for (const [tool, image, ok = true] of [
    [request.tools[0], png], [render, png, false], [render, null], [render, [png]],
    [render, 'https://example.invalid/image'], [render, 'file:///image.jpg'],
    [render, 'data:image/jpeg;base64,iVBORw0KGgo='], [render, 'data:image/png;base64,iVBORw0KGgs='],
    [render, jpeg + 'A=='], [render, jpeg + 'A!AA'], [render, jpeg + 'AR=='], [render, jpeg + 'AAB='],
  ]) {
    send({ ...request, tools: [tool] });
    const call = await next();
    assert.equal(call.name, tool.name);
    send({ id: 'turn', op: 'result', callId: call.callId, ok, text: ok ? 'capture' : png, image });
    const error = await next();
    assert.equal(error.event, 'error');
    assert.doesNotMatch(error.text, /data:image|iVBOR|\/9j\/|example\.invalid/);
  }
});

test('user attachments and captures share a four-image, 8 MiB decoded budget for one turn only', async t => {
  const { send, next } = session(t, { compatible: () => ({
    async run(_, ctx) { await ctx.tool('render_project', {}); },
  }) });
  const full = jpeg + 'AAAA'.repeat(Math.floor(8 * 1024 * 1024 / 3) - 1) + 'AAA=';
  for (const images of [Array(4).fill(png), [full], [jpeg, png, jpeg]]) {
    send({ ...request, tools: [render], messages: [{ ...request.messages[0], images }] });
    const call = await next();
    assert.equal(call.name, render.name);
    send({ id: 'turn', op: 'result', callId: call.callId, ok: true, text: 'capture', image: png });
    const result = await next();
    if (images.length === 3) assert.deepEqual(result, { id: 'turn', event: 'done' });
    else assert.match(result.text, /four images.*8 MiB/);
  }
});

test('cancellation drains pending calls before starting the next command and suppresses late output', async t => {
  let running = false;
  const { send, next } = session(t, { compatible: () => ({
    async run(_, ctx) {
      running = true;
      try { await Promise.all([ctx.tool('measure', {}), ctx.tool('measure', {})]); }
      finally { ctx.delta('late'); running = false; }
    },
    async status() { return { connected: !running, models: [] }; },
  }) });
  send(request);
  const call = await next();
  send({ id: 'turn', op: 'cancel' });
  send({ id: 'check', op: 'status', provider: 'compatible' });
  send({ id: 'turn', op: 'result', callId: call.callId, ok: true, text: 'late' });
  assert.deepEqual(await next(), { id: 'turn', event: 'cancelled' });
  assert.deepEqual(await next(), { id: 'check', event: 'account', connected: true, models: [] });
  assert.deepEqual(await next(), { id: 'check', event: 'done' });
});

test('stdin EOF aborts a blocked tool and disposes the provider after it unwinds', async t => {
  const effects = [];
  const { send, next, disconnect } = session(t, { compatible: () => ({
    async run(_, ctx) {
      try { await ctx.tool('measure', {}); }
      finally { if (ctx.signal.aborted) effects.push('aborted'); }
    },
    dispose() { effects.push('disposed'); },
  }) });
  send(request);
  assert.equal((await next()).event, 'tool');
  await disconnect();
  assert.deepEqual(effects, ['aborted', 'disposed']);
});

test('a missing optional backend does not affect other providers; account and error fields are private', async t => {
  const { send, next } = session(t, {
    pi() { throw Object.assign(new Error('module path'), { code: 'ERR_MODULE_NOT_FOUND' }); },
    compatible: () => ({
      async status() {
        return { connected: true, account: 'a@example.invalid', models: ['local'], token: 'private', message: 'Bearer private' };
      },
      async run() { throw new Error('Unable to connect: api_key=private'); },
    }),
  });
  send({ id: 'p', op: 'status', provider: 'pi' });
  assert.match((await next()).text, /optional Pi/);
  send({ id: 's', op: 'status', provider: 'compatible' });
  assert.deepEqual(await next(), { id: 's', event: 'account', connected: true, models: ['local'] });
  assert.equal((await next()).event, 'done');
  send(request);
  assert.deepEqual(await next(), { id: 'turn', event: 'error', text: 'Agent provider failed' });
});

function launcher() {
  const child = new EventEmitter();
  queueMicrotask(() => child.emit('spawn'));
  return child;
}

test('only explicit login opens the exact provider authorization endpoint', async t => {
  const opened = [];
  let url;
  async function authorize(ctx) { await ctx.openUrl(url); return { connected: true, models: [] }; }
  const factory = () => ({ status: authorize, login: authorize });
  const { send, next } = session(t, { codex: factory, pi: factory }, value => {
    opened.push(value);
    return launcher();
  });
  const login = { id: 'a', op: 'login', provider: 'codex' };
  const valid = 'https://auth.openai.com/oauth/authorize?state=example';
  url = valid;
  send({ ...login, op: 'status' });
  assert.equal((await next()).event, 'error');
  for (url of ['http://auth.openai.com/oauth/authorize', 'https://auth.openai.com.example.invalid/oauth/authorize',
    'https://user@auth.openai.com/oauth/authorize', 'https://auth.openai.com:8080/oauth/authorize',
    'https://auth.openai.com/redirect', 'file:///oauth/authorize', valid + '#fragment']) {
    send(login);
    assert.equal((await next()).event, 'error');
  }
  assert.deepEqual(opened, []);
  for (const provider of ['codex', 'pi']) {
    url = provider === 'codex' ? valid : 'https://auth.openai.com/api/accounts/authorize?state=example';
    send({ ...login, provider });
    assert.equal((await next()).event, 'account');
    assert.equal((await next()).event, 'done');
    assert.equal(opened.at(-1), url);
  }
});

test('launcher failures end pending login, but cancellation never waits for a running browser', { timeout: 5000 }, async t => {
  let child;
  const { send, next } = session(t, { pi: () => ({
    async login(ctx) {
      await ctx.openUrl('https://auth.openai.com/api/accounts/authorize?state=example');
      ctx.progress('Waiting for callback');
      await once(ctx.signal, 'abort');
      throw ctx.signal.reason;
    },
  }) }, () => {
    child = launcher();
    return child;
  });
  const login = { provider: 'pi', op: 'login' };
  send({ ...login, id: 'failed' });
  assert.equal((await next()).event, 'progress');
  child.emit('exit', 3);
  const failure = await next();
  assert.equal(failure.event, 'error');
  assert.match(failure.text, /default browser/);

  send({ ...login, id: 'long-running' });
  assert.equal((await next()).event, 'progress');
  send({ id: 'long-running', op: 'cancel' });
  assert.deepEqual(await next(), { id: 'long-running', event: 'cancelled' });
});

test('launcher startup errors hide the authorization URL', async t => {
  const { send, next } = session(t, { codex: () => ({
    async login(ctx) { await ctx.openUrl('https://auth.openai.com/oauth/authorize?state=example'); },
  }) }, url => {
    const child = new EventEmitter();
    queueMicrotask(() => child.emit('error', new Error(`Cannot launch ${url}`)));
    return child;
  });
  send({ id: 'login', op: 'login', provider: 'codex' });
  const failure = await next();
  assert.equal(failure.event, 'error');
  assert.match(failure.text, /default browser/);
  assert.doesNotMatch(failure.text, /example/);
});

test('undeclared tools, untrusted provider paths and non-inline images fail closed', async t => {
  const { send, next } = session(t, { compatible: () => ({
    async run(_, ctx) { await ctx.tool('other', {}); },
  }) });
  send({ ...request, provider: '../compatible' });
  assert.match((await next()).text, /Unknown agent provider/);
  send({ ...request, messages: [{ role: 'user', text: 'open', images: ['file:///image.png'] }] });
  assert.match((await next()).text, /inline PNG or JPEG/);
  send(request);
  assert.match((await next()).text, /unavailable agent tool/);
});
