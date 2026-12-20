import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { once } from 'node:events';
import { test } from 'node:test';
import createCompatible from './compatible.mjs';

const tool = { name: 'measure', description: 'Measure an item', schema: { type: 'object' } };
const input = {
  model: 'chosen', tools: [tool],
  messages: [{ role: 'user', text: 'Measure these' }],
};
const call = (id, args, name = 'measure') => ({ id, type: 'function', function: { name, arguments: args } });
const event = delta => `data: ${JSON.stringify({ choices: [{ delta }] })}\r\n\r\n`;
const streamHeaders = { 'Content-Type': 'text/event-stream; charset=utf-8' };

function context() {
  const controller = new AbortController();
  const output = [];
  const calls = [];
  return {
    controller, signal: controller.signal, output, calls,
    delta: text => output.push(text),
    async tool(name, args) {
      calls.push({ name, args });
      return `result ${args.item}`;
    },
  };
}

async function serverUrl(t, handler) {
  const server = createServer(handler);
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  t.after(() => {
    server.close();
    server.closeAllConnections();
  });
  return `http://127.0.0.1:${server.address().port}/api/v1/`;
}

test('UTF-8 and SSE boundaries preserve interleaved calls, image context and JSON follow-up', async () => {
  const sse = ': heartbeat\r\n\r\ndata: {"choices":\r\ndata: [{"delta":{"content":"測定"}}]}\r\n\r\n' +
    event({ tool_calls: [{ index: 1, ...call('b', '{"item":') }] }) +
    event({ tool_calls: [{ index: 0, ...call('a', '{"item":"α"}') }] }) +
    event({ tool_calls: [{ index: 1, function: { arguments: '"β"}' } }] }) +
    'data: {"choices":[{"finish_reason":"tool_calls"}]}\r\n\r\ndata: [DONE]\r\n\r\n';
  const bytes = new TextEncoder().encode(sse);
  const bodies = [];
  const provider = createCompatible({
    env: { OPENAI_API_KEY: 'unrelated' },
    async fetch(url, init) {
      assert.equal(init.headers.Authorization, undefined);
      if (url === 'http://127.0.0.1:11434/v1/models') return Response.json({ data: [{ id: 'local' }] });
      bodies.push(JSON.parse(init.body));
      if (bodies.length === 1) {
        let offset = 0;
        return new Response(new ReadableStream({
          pull(controller) {
            if (offset === bytes.length) controller.close();
            else {
              controller.enqueue(bytes.subarray(offset, offset + 1));
              ++offset;
            }
          },
        }), { headers: streamHeaders });
      }
      return Response.json({ choices: [{ message: { content: 'complete' } }] });
    },
  });
  const ctx = context();
  const image = 'data:image/png;base64,AA==';
  await provider.run({ ...input, model: '', messages: [
    { role: 'assistant', text: 'Which items?' },
    { ...input.messages[0], images: [image] },
  ] }, ctx);
  assert.deepEqual(ctx.output, ['測定', 'complete']);
  assert.deepEqual(ctx.calls, [
    { name: 'measure', args: { item: 'α' } },
    { name: 'measure', args: { item: 'β' } },
  ]);
  assert.equal(bodies[0].model, 'local');
  assert.equal(bodies[0].stream, true);
  assert.deepEqual(bodies[0].tools[0].function.parameters, tool.schema);
  assert.deepEqual(bodies[1].messages, [
    { role: 'assistant', content: 'Which items?' },
    { role: 'user', content: [{ type: 'text', text: 'Measure these' }, { type: 'image_url', image_url: { url: image } }] },
    { role: 'assistant', content: '測定', tool_calls: [call('a', '{"item":"α"}'), call('b', '{"item":"β"}')] },
    { role: 'tool', tool_call_id: 'a', content: 'result α' },
    { role: 'tool', tool_call_id: 'b', content: 'result β' },
  ]);
});

test('a mixed batch keeps tool replies together and sends ordered images only in the current run', async () => {
  const render = { name: 'render_project', description: 'Capture the view', schema: { type: 'object' } };
  const batch = [call('a', '{}', render.name), call('b', '{}'), call('c', '{}', render.name)];
  const requests = [];
  const provider = createCompatible({ env: {}, fetch(url, init) {
    requests.push(JSON.parse(init.body).messages);
    const message = requests.length === 1 ? { tool_calls: batch } : { content: 'done' };
    return Response.json({ choices: [{ message }] });
  } });
  const ctx = context();
  const images = ['data:image/png;base64,iVBORw0KGgo=', 'data:image/jpeg;base64,/9j/'];
  let index = 0;
  ctx.tool = async name => name === render.name ? { text: 'Viewport', image: images[index++] } : '12 µm';
  await provider.run({ ...input, tools: [render, tool] }, ctx);
  assert.deepEqual(requests[1].slice(1), [
    { role: 'assistant', content: null, tool_calls: batch },
    { role: 'tool', tool_call_id: 'a', content: 'Viewport' },
    { role: 'tool', tool_call_id: 'b', content: '12 µm' },
    { role: 'tool', tool_call_id: 'c', content: 'Viewport' },
    { role: 'user', content: images.map(url => ({ type: 'image_url', image_url: { url } })) },
  ]);
  await provider.run(input, ctx);
  assert.deepEqual(requests[2], [{ role: 'user', content: 'Measure these' }]);
  assert.deepEqual(ctx.output, ['done', 'done']);
});

test('private continuation fields follow their own tool calls only within one run', async () => {
  const signature = { google: { thought_signature: 'opaque-one' } };
  const nextSignature = { google: { thought_signature: 'opaque-two' } };
  const requests = [];
  const provider = createCompatible({ env: {}, fetch(url, init) {
    requests.push(JSON.parse(init.body).messages);
    if (requests.length === 1) {
      const stream = event({ reasoning_content: 'private-' }) +
        event({ reasoning_content: 'one', tool_calls: [call('a', '{}'), call('b', '{}')] }) +
        event({ tool_calls: [{ index: 0, extra_content: signature }] }) +
        'data: [DONE]\n\n';
      return new Response(stream, { headers: streamHeaders });
    }
    if (requests.length === 2) {
      return Response.json({ choices: [{ message: {
        reasoning_content: 'private-two',
        tool_calls: [{ ...call('c', '{}'), extra_content: nextSignature }],
      } }] });
    }
    return Response.json({ choices: [{ message: { content: 'done', reasoning_content: 'private-final' } }] });
  } });
  const ctx = context();
  await provider.run(input, ctx);
  assert.deepEqual(requests[1][1], {
    role: 'assistant', content: null, reasoning_content: 'private-one',
    tool_calls: [{ ...call('a', '{}'), extra_content: signature }, call('b', '{}')],
  });
  assert.deepEqual(requests[2][1], requests[1][1]);
  assert.deepEqual(requests[2][4], {
    role: 'assistant', content: null, reasoning_content: 'private-two',
    tool_calls: [{ ...call('c', '{}'), extra_content: nextSignature }],
  });
  assert.deepEqual(ctx.output, ['done']);
  assert.deepEqual(ctx.calls, Array(3).fill({ name: 'measure', args: {} }));
  await provider.run({ ...input, messages: [
    ...input.messages, { role: 'assistant', text: ctx.output[0] }, { role: 'user', text: 'Again' },
  ] }, ctx);
  assert.deepEqual(requests[3], [
    { role: 'user', content: 'Measure these' },
    { role: 'assistant', content: 'done' },
    { role: 'user', content: 'Again' },
  ]);
});

test('explicit host key stays at the configured endpoint; disconnect persists until reconnect', async () => {
  const requests = [];
  const env = { RMLUI_VISUAL_AGENT_URL: 'https://example.test/service/v1/', RMLUI_VISUAL_AGENT_API_KEY: 'dummy-key' };
  const provider = createCompatible({ env, async fetch(url, init) {
    requests.push([url, init.headers.Authorization]);
    return Response.json({ data: [{ id: 'one' }, { id: 'one' }, { id: 'two' }] });
  } });
  const ctx = context();
  const account = await provider.status(ctx);
  assert.equal(account.connected, true);
  assert.deepEqual(account.models, ['one', 'two']);
  assert.doesNotMatch(JSON.stringify(account), /dummy-key/);
  assert.match((await provider.logout(ctx)).message, /unchanged/);
  assert.equal((await provider.status(ctx)).connected, false);
  await assert.rejects(provider.run(input, ctx), /Reconnect/);
  assert.equal((await provider.login(ctx)).connected, true);
  assert.deepEqual(requests, Array(2).fill(['https://example.test/service/v1/models', 'Bearer dummy-key']));
});

test('unsafe URLs, provider failures and malformed responses do not disclose credentials', async () => {
  for (const url of ['http://127.0.0.1.example.test/v1', 'https://user:dummy-key@example.test',
    'https://example.test/v1?key=dummy-key', 'file:///dummy-key', 'dummy-key']) {
    let requested = false;
    const provider = createCompatible({ env: { RMLUI_VISUAL_AGENT_URL: url }, fetch() { requested = true; } });
    const status = await provider.status(context());
    assert.equal(status.connected, false);
    assert.doesNotMatch(status.message, /dummy-key/);
    assert.equal(requested, false);
  }
  const echoed = createCompatible({
    env: { RMLUI_VISUAL_AGENT_API_KEY: 'dummy-key' },
    fetch: () => Response.json({ data: [{ id: 'Bearer dummy-key' }] }),
  });
  assert.doesNotMatch(JSON.stringify(await echoed.status(context())), /dummy-key/);
  for (const fetch of [
    () => { throw new Error('bad header: dummy-key'); },
    () => new Response('dummy-key', { status: 401 }),
    () => new Response('dummy-key'),
    () => Response.json({ error: { message: 'dummy-key' } }),
  ]) {
    const provider = createCompatible({ env: { RMLUI_VISUAL_AGENT_API_KEY: 'dummy-key' }, fetch });
    await assert.rejects(provider.run(input, context()), error => !String(error).includes('dummy-key'));
  }
});

test('refuses even same-origin redirects rather than forwarding messages and authorization', async t => {
  const paths = [];
  const url = await serverUrl(t, (req, res) => {
    paths.push(req.url);
    req.resume();
    if (paths.length === 1) res.writeHead(307, { Location: '/other' });
    res.end();
  });
  const provider = createCompatible({ env: { RMLUI_VISUAL_AGENT_URL: url, RMLUI_VISUAL_AGENT_API_KEY: 'dummy-key' } });
  await assert.rejects(provider.run(input, context()));
  assert.deepEqual(paths, ['/api/v1/chat/completions']);
});

test('stopping a pending stream cancels the HTTP request after the first visible delta', { timeout: 5000 }, async t => {
  const closed = Promise.withResolvers();
  const url = await serverUrl(t, (req, res) => {
    req.resume();
    res.on('close', closed.resolve);
    res.writeHead(200, streamHeaders);
    res.write(event({ content: 'partial' }));
  });
  const ctx = context();
  ctx.delta = text => { ctx.output.push(text); ctx.controller.abort(); };
  const provider = createCompatible({ env: { RMLUI_VISUAL_AGENT_URL: url } });
  await assert.rejects(provider.run(input, ctx), { name: 'AbortError' });
  await closed.promise;
  assert.deepEqual(ctx.output, ['partial']);
});

test('cancelling after a JSON tool call stops remaining calls and follow-up requests', async () => {
  let requests = 0;
  const provider = createCompatible({ env: {}, fetch() {
    ++requests;
    return Response.json({ choices: [{ message: { tool_calls: [call('a', '{}'), call('b', '{}')] } }] });
  } });
  const ctx = context();
  ctx.tool = async name => {
    ctx.calls.push(name);
    ctx.controller.abort();
    return 'done';
  };
  await assert.rejects(provider.run(input, ctx), { name: 'AbortError' });
  assert.deepEqual(ctx.calls, ['measure']);
  assert.equal(requests, 1);
});

test('truncated streams and invalid call batches cannot cause partial host operations', async () => {
  const first = call('a', '{}');
  const batch = second => Response.json({ choices: [{ message: { tool_calls: [first, second] } }] });
  for (const result of [
    new Response(event({ tool_calls: [first] }), { headers: streamHeaders }),
    batch(call('b', '{')), batch(call('b', '[]')), batch(call('a', '{}')),
    batch({ id: 'b', function: { name: 'unavailable', arguments: '{}' } }),
  ]) {
    const ctx = context();
    const provider = createCompatible({ env: {}, fetch: () => result });
    await assert.rejects(provider.run(input, ctx));
    assert.deepEqual(ctx.calls, []);
  }
});
