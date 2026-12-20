import assert from 'node:assert/strict';
import { dirname } from 'node:path';
import { createInterface } from 'node:readline';
import { fileURLToPath } from 'node:url';
import { execute, readFrames, rpc, writeFrame } from './rpc.mjs';

// Use this file as the child too, so lifecycle tests exercise real pipes on all platforms.
const fixture = [fileURLToPath(import.meta.url), '--agent-child'];
if (process.argv[2] === fixture[1]) {
  const send = message => process.stdout.write(JSON.stringify(message) + '\r\n');
  if (process.argv[3] === 'print') {
    process.stderr.write('private diagnostics');
    send([process.argv[4], process.env.TEST_LABEL, process.cwd()]);
    process.exitCode = Number(process.argv[5]);
  } else {
    let caller;
    for await (const line of createInterface({ input: process.stdin })) {
      const { id, method, params, result, error } = JSON.parse(line);
      if (method === 'notify') send({ method: 'progress', params });
      if (method === 'nested') {
        caller = id;
        send({ jsonrpc: '2.0', id: 'tool', method: 'measure', params });
      }
      if (id === 'tool') send({ id: caller, result: error ?? result });
      if (method === 'echo') send({ id, result: params });
      if (method === 'denied') send({ id, error: { code: -32000, message: 'private', data: 'private' } });
      if (method === 'wait') send({ method: 'started' });
      if (method === 'disconnect') {
        process.stdin.destroy();
        break;
      }
      if (method === 'bad') process.stdout.write('private malformed record\n');
    }
  }
} else {
  const { default: test } = await import('node:test');

  test('fragmented UTF-8 and multiple frames per read preserve text and ordering', () => {
    const events = [];
    const accept = readFrames(event => events.push(event));
    const bytes = Buffer.from('{"text":"µm"}\r\n\n{"id":2}\n');
    const split = bytes.indexOf(0xc2) + 1;
    accept(bytes.subarray(0, split));
    accept(bytes.subarray(split));
    assert.deepEqual(events, [{ text: 'µm' }, { id: 2 }]);
    assert.throws(() => accept(Buffer.from([0xff, 10])), /Invalid agent message/);
  });

  test('frame limit applies to bytes before a newline and to outgoing frames', () => {
    const accept = readFrames(assert.fail);
    const block = Buffer.alloc(64 * 1024, 32);
    for (let i = 0; i < 256; i++) accept(block);
    assert.throws(() => accept(Buffer.from(' ')), /16 MiB/);
    assert.throws(() => writeFrame({ write: assert.fail }, { text: 'µ'.repeat(8 * 1024 * 1024) }), /16 MiB/);
  });

  test('async bidirectional calls allow nested requests, notifications and remote errors', { timeout: 10000 }, async t => {
    const progress = Promise.withResolvers();
    const client = rpc(process.execPath, fixture, {
      async onNotification(method, params) { progress.resolve([method, params]); },
      async onRequest(method, params) {
        if (params.deny) throw new Error('private');
        const value = await client.request('echo', params);
        return { method, value };
      },
    });
    t.after(() => client.close());
    client.notify('notify', { text: 'µm' });
    assert.deepEqual(await progress.promise, ['progress', { text: 'µm' }]);
    assert.deepEqual(await client.request('nested', { n: 7 }), { method: 'measure', value: { n: 7 } });
    assert.deepEqual(await client.request('nested', { deny: true }), { code: -32603, message: 'Client request failed' });
    await assert.rejects(client.request('denied', {}), error => error.code === -32000 && !error.message.includes('private'));
    const pending = client.request('wait');
    client.close();
    await assert.rejects(pending, /closed/);
    await client.done;
    await assert.rejects(client.request('echo', {}), /closed/);
  });

  test('pipe loss or invalid framing rejects all outstanding work without exposing input', { timeout: 10000 }, async () => {
    for (const method of ['disconnect', 'bad']) {
      const client = rpc(process.execPath, fixture);
      const reason = method === 'disconnect' ? /disconnected/ : /^Error: Invalid agent message$/;
      await Promise.all([
        assert.rejects(client.request('wait'), reason),
        assert.rejects(client.request(method), reason),
        assert.rejects(client.done, reason),
      ]);
    }
  });

  test('cancellation stops an active child and rejects pending and future work', { timeout: 10000 }, async () => {
    const started = Promise.withResolvers();
    const controller = new AbortController();
    const client = rpc(process.execPath, fixture, {
      signal: controller.signal, onNotification: started.resolve,
    });
    const result = client.request('wait');
    assert.equal(await started.promise, 'started');
    controller.abort();
    await assert.rejects(result, { name: 'AbortError' });
    await assert.rejects(client.done, { name: 'AbortError' });
    await assert.rejects(client.request('echo'), { name: 'AbortError' });
    await assert.rejects(execute(process.execPath, fixture, { signal: controller.signal }), { name: 'AbortError' });
  });

  test('execute preserves literal arguments, environment and cwd without forwarding stderr', async () => {
    const cwd = dirname(fixture[0]);
    const literal = 'one & two; $three';
    const args = [...fixture, 'print', literal];
    const result = await execute(process.execPath, [...args, '0'], { cwd, env: { TEST_LABEL: 'label' } });
    assert.deepEqual(JSON.parse(result), [literal, 'label', cwd]);
    await assert.rejects(execute(process.execPath, [...args, '1']), error =>
      error.code === 1 && !error.message.includes('private'));
    await assert.rejects(execute(fixture[0] + '.missing', []), { code: 'ENOENT' });
  });
}
