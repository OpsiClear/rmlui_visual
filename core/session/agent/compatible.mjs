const defaultUrl = 'http://127.0.0.1:11434/v1';

function endpoint(env) {
  let url;
  try {
    url = new URL(env.RMLUI_VISUAL_AGENT_URL || defaultUrl);
  } catch {
    throw new Error('Invalid RMLUI_VISUAL_AGENT_URL');
  }
  const loopback = url.hostname === 'localhost' || url.hostname === '[::1]' ||
    /^127\.\d+\.\d+\.\d+$/.test(url.hostname);
  if (url.username || url.password || url.href.includes('?') || url.href.includes('#') ||
      !(url.protocol === 'https:' || (loopback && url.protocol === 'http:'))) {
    throw new Error('Set RMLUI_VISUAL_AGENT_URL to an HTTPS or loopback HTTP API base URL without credentials, query or fragment');
  }
  return url.href.replace(/\/+$/, '');
}

async function* eventData(body) {
  let pending = '';
  let trailingCR = false;
  const data = [];
  for await (let chunk of body.pipeThrough(new TextDecoderStream('utf-8', { fatal: true }))) {
    // A CRLF pair may cross a chunk boundary; it still ends just one line.
    if (trailingCR && chunk.startsWith('\n')) chunk = chunk.slice(1);
    trailingCR = chunk.endsWith('\r');
    let start = 0;
    for (const end of chunk.matchAll(/\r\n?|\n/g)) {
      const line = pending + chunk.slice(start, end.index);
      pending = '';
      start = end.index + end[0].length;
      if (line.startsWith('data:')) data.push(line.slice(5).trimStart());
      if (!line && data.length) {
        yield data.join('\n');
        data.length = 0;
      }
    }
    pending += chunk.slice(start);
  }
  if (pending.startsWith('data:')) data.push(pending.slice(5).trimStart());
  if (data.length) yield data.join('\n');
}

async function* packets(response, signal) {
  try {
    if (!response.headers.get('content-type')?.toLowerCase().startsWith('text/event-stream')) {
      yield await response.json();
      return;
    }
    let finished = false;
    for await (const event of eventData(response.body)) {
      signal.throwIfAborted();
      if (event.trim() === '[DONE]') return;
      if (!event.trim()) continue;
      const packet = JSON.parse(event);
      finished ||= Boolean(packet?.choices?.[0]?.finish_reason);
      yield packet;
    }
    if (finished) return;
  } catch {
    signal.throwIfAborted();
    throw new Error('Could not read the compatible endpoint response');
  }
  throw new Error('The compatible endpoint stream ended early');
}

function imagePart(url) {
  return { type: 'image_url', image_url: { url } };
}

function message({ role, text, images }) {
  if (!images?.length) return { role, content: text };
  return { role, content: [
    { type: 'text', text },
    ...images.map(imagePart),
  ] };
}

async function completion(response, tools, ctx) {
  const calls = new Map();
  let content = '';
  // DeepSeek and Gemini require private continuation fields on tool follow-ups only.
  let reasoning_content;
  for await (const packet of packets(response, ctx.signal)) {
    ctx.signal.throwIfAborted();
    if (packet?.error || !Array.isArray(packet?.choices)) {
      throw new Error('The compatible endpoint did not return a completion');
    }
    const choice = packet.choices[0];
    if (!choice) continue; // Usage-only event.
    if (choice.finish_reason && !['stop', 'tool_calls'].includes(choice.finish_reason)) {
      throw new Error('The model stopped before completing its response');
    }
    const part = choice.delta ?? choice.message;
    if (typeof part?.reasoning_content === 'string') {
      reasoning_content = (reasoning_content ?? '') + part.reasoning_content;
    }
    const text = part?.content ?? part?.refusal;
    if (typeof text === 'string' && text) {
      content += text;
      ctx.delta(text);
    }
    const fragments = part?.tool_calls;
    if (fragments == null) continue;
    if (!Array.isArray(fragments)) throw new Error('Invalid compatible endpoint tool list');
    for (const [i, fragment] of fragments.entries()) {
      const index = fragment?.index ?? i;
      const id = fragment?.id ?? '';
      const name = fragment?.function?.name ?? '';
      const args = fragment?.function?.arguments ?? '';
      if (!Number.isSafeInteger(index) || index < 0 || !fragment ||
          (fragment.type != null && fragment.type !== 'function') ||
          typeof id !== 'string' || typeof name !== 'string' || typeof args !== 'string') {
        throw new Error('Invalid compatible endpoint tool call');
      }
      let call = calls.get(index);
      if (!call) {
        call = { id: '', type: 'function', function: { name: '', arguments: '' } };
        calls.set(index, call);
      }
      call.id += id;
      call.function.name += name;
      call.function.arguments += args;
      const signature = fragment.extra_content?.google?.thought_signature;
      if (typeof signature === 'string') {
        call.extra_content = { google: { thought_signature: signature } };
      }
    }
  }
  ctx.signal.throwIfAborted();
  if (!calls.size) {
    if (!content) throw new Error('The compatible endpoint returned an empty completion');
    return;
  }
  const tool_calls = [...calls.keys()].sort((a, b) => a - b).map(index => calls.get(index));
  // Validate the entire batch before any host operation can have side effects.
  const ids = new Set();
  const args = tool_calls.map(call => {
    if (!call.id || ids.has(call.id) || !tools.some(tool => tool.function.name === call.function.name)) {
      throw new Error('The model requested an invalid or unavailable tool');
    }
    ids.add(call.id);
    let value;
    try {
      value = JSON.parse(call.function.arguments);
    } catch {
      throw new Error('The model returned malformed tool arguments');
    }
    if (!value || typeof value !== 'object' || Array.isArray(value)) {
      throw new Error('The model must supply tool arguments as an object');
    }
    return value;
  });
  return { assistant: { role: 'assistant', content: content || null, tool_calls, reasoning_content }, args };
}

export default function createCompatible({ env = process.env, fetch = globalThis.fetch } = {}) {
  let disconnected = false;

  async function request(path, signal, body) {
    signal.throwIfAborted();
    const url = endpoint(env) + path;
    const headers = { Accept: body ? 'text/event-stream, application/json' : 'application/json' };
    const key = env.RMLUI_VISUAL_AGENT_API_KEY;
    if (key) headers.Authorization = `Bearer ${key}`;
    if (body) headers['Content-Type'] = 'application/json';
    let response;
    try {
      response = await fetch(url, {
        method: body ? 'POST' : 'GET', headers, redirect: 'error', signal,
        body: body && JSON.stringify(body),
      });
    } catch {
      signal.throwIfAborted();
      throw new Error('Cannot reach the compatible endpoint; check RMLUI_VISUAL_AGENT_URL');
    }
    if (!response.ok) {
      await response.body?.cancel().catch(() => {});
      throw new Error(`Compatible endpoint returned HTTP ${response.status}`);
    }
    return response;
  }

  async function models(signal) {
    const response = await request('/models', signal);
    let data;
    try {
      ({ data } = await response.json());
    } catch {
      signal.throwIfAborted();
    }
    if (!Array.isArray(data)) throw new Error('Invalid model list from the compatible endpoint');
    const ids = new Set();
    const key = env.RMLUI_VISUAL_AGENT_API_KEY;
    for (const model of data) {
      if (typeof model?.id !== 'string' || !model.id.trim()) continue;
      if (key && model.id.includes(key)) throw new Error('Unsafe model list from the compatible endpoint');
      ids.add(model.id);
    }
    return [...ids];
  }

  async function status(ctx) {
    ctx.signal.throwIfAborted();
    if (disconnected) {
      return { connected: false, models: [], message: 'Disconnected for this session. Host environment settings are unchanged.' };
    }
    try {
      const available = await models(AbortSignal.any([ctx.signal, AbortSignal.timeout(15000)]));
      return {
        connected: true, models: available,
        account: env.RMLUI_VISUAL_AGENT_API_KEY ? 'Host API key' : 'Compatible endpoint',
        message: available.length ? 'Connection settings are managed by the host environment.' : 'No models are available on this endpoint.',
      };
    } catch (error) {
      ctx.signal.throwIfAborted();
      return { connected: false, models: [], message: error.message };
    }
  }

  return {
    status,
    async login(ctx) {
      ctx.signal.throwIfAborted();
      disconnected = false;
      return status(ctx);
    },
    async logout(ctx) {
      ctx.signal.throwIfAborted();
      disconnected = true;
      return status(ctx);
    },
    async run(input, ctx) {
      ctx.signal.throwIfAborted();
      if (disconnected) throw new Error('Reconnect the compatible endpoint before sending a message');
      const model = input.model || (await models(ctx.signal))[0];
      if (!model) throw new Error('No model is available on the compatible endpoint');
      const messages = input.messages.map(message);
      const tools = input.tools.map(({ name, description, schema }) => ({
        type: 'function', function: { name, description, parameters: schema },
      }));
      const body = { model, messages, stream: true, tools: tools.length ? tools : undefined };
      for (let turn = 0; ; ++turn) {
        const response = await request('/chat/completions', ctx.signal, body);
        const batch = await completion(response, tools, ctx);
        if (!batch) return;
        const { assistant, args } = batch;
        if (turn >= 32) throw new Error('The model exceeded the tool round limit');
        messages.push(assistant);
        let images;
        for (const [i, call] of assistant.tool_calls.entries()) {
          ctx.signal.throwIfAborted();
          const result = await ctx.tool(call.function.name, args[i]);
          const content = typeof result === 'string' ? result : result.text;
          messages.push({ role: 'tool', tool_call_id: call.id, content });
          if (typeof result !== 'string') (images ??= []).push(imagePart(result.image));
        }
        // Chat Completions requires contiguous text-only tool replies before any user images.
        if (images) messages.push({ role: 'user', content: images });
      }
    },
  };
}
