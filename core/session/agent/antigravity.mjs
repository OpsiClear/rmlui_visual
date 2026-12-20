import { mkdir, mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import { homedir, tmpdir } from 'node:os';
import { join } from 'node:path';
import { imageBlock, rpc } from './rpc.mjs';
import { openTools } from './agy-mcp.mjs';

const cliDir = 'antigravity-cli';
const deny = ['command(*)', 'read_file(*)', 'write_file(*)', 'read_url(*)', 'execute_url(*)'];
const settings = {
  agentMode: '', toolPermission: 'strict', useG1Credits: false,
  permissions: { deny, ask: ['mcp(*)'] },
};
const instructions = 'You are the processing assistant in the workbench. Answer the last user message using the supplied conversation and attachments. Use only the workbench MCP tools for actions. Never use shell, files, web, subagents or other tools. Do not claim an action succeeded unless the workbench confirmed it.';

// ACP 1.5.30 reads policy from the CLI profile, not from --settings. Leave the
// provider's account settings intact; never inherit a user's command grants or hooks.
async function prepareProfile(profile) {
  const dir = join(profile, cliDir);
  const path = join(dir, 'settings.json');
  await mkdir(dir, { recursive: true, mode: 0o700 });
  try {
    await writeFile(path, JSON.stringify(settings), { flag: 'wx', mode: 0o600 });
  } catch (error) {
    if (error.code !== 'EEXIST') throw error;
    let policy;
    try {
      policy = JSON.parse(await readFile(path, 'utf8'));
    } catch {
      throw new Error('Cannot read the workbench Antigravity policy');
    }
    const rules = policy?.permissions?.deny;
    if (policy?.toolPermission !== 'strict' || !Array.isArray(rules) || !deny.every(rule => rules.includes(rule))) {
      throw new Error('The workbench Antigravity profile must restrict native tools');
    }
  }
}

function environment() {
  const env = {};
  for (const key of [
    'PATH', 'HOME', 'USERPROFILE', 'TMPDIR', 'TMP', 'TEMP', 'LANG', 'LC_ALL',
    'SystemRoot', 'WINDIR', 'PATHEXT', 'LOCALAPPDATA', 'APPDATA',
    'DISPLAY', 'XAUTHORITY', 'WAYLAND_DISPLAY', 'XDG_RUNTIME_DIR', 'DBUS_SESSION_BUS_ADDRESS',
  ]) {
    if (process.env[key] !== undefined) env[key] = process.env[key];
  }
  return env;
}

function promptBlocks(messages, capabilities) {
  const prompt = [];
  for (const { role, text, images } of messages) {
    // Prefix even the first message so user text cannot become an agy slash command.
    prompt.push({ type: 'text', text: `${role}:\n${text}\n\n` });
    for (const image of images ?? []) {
      if (!capabilities.promptCapabilities?.image) throw new Error('Antigravity does not support images');
      const block = imageBlock(image);
      if (!block) throw new Error('Antigravity accepts only embedded PNG or JPEG images');
      prompt.push(block);
    }
  }
  return prompt;
}

function models(session) {
  const option = session.configOptions?.find(item => item.id === 'model');
  const choices = option?.options?.flatMap(item => item.options ?? item) ?? [];
  return choices.map(item => item.value).filter(value => typeof value === 'string' && value);
}

async function interact(client, op, request, ctx, cwd, tools, turn) {
  const { protocolVersion, agentInfo, agentCapabilities, authMethods } = await client.request('initialize', {
    protocolVersion: 1, clientCapabilities: {}, clientInfo: { name: 'rmlui_visual', version: '1.0.0' },
  });
  // Older builds ignored permissions.deny in ACP sessions.
  const [major, minor, patch] = agentInfo?.version?.split('.').map(Number) ?? [];
  if (protocolVersion !== 1 || !(major > 1 || major === 1 && (minor > 5 || minor === 5 && patch >= 30))) {
    throw new Error('Antigravity CLI 1.5.30 or later with ACP v1 is required');
  }
  if (op === 'logout') {
    if (!agentCapabilities.auth?.logout) throw new Error('Antigravity does not support signing out');
    await client.request('logout', {});
    return { connected: false, models: [] };
  }
  if (op === 'login') {
    if (!authMethods?.some(method => method.id === 'oauth-personal' && (method.type ?? 'agent') === 'agent')) {
      throw new Error('Google sign-in is not available in this Antigravity installation');
    }
    ctx.progress('Complete Google sign-in in the browser opened by Antigravity');
    await client.request('authenticate', { methodId: 'oauth-personal' });
  }
  if (tools && !agentCapabilities.mcpCapabilities?.http) {
    throw new Error('Antigravity requires HTTP MCP support for workbench tools');
  }
  const session = await client.request('session/new', {
    cwd, mcpServers: tools ? [tools.server] : [],
    _meta: { antigravity: {
      systemPrompt: { append: instructions }, eagerMcpServers: tools ? [tools.server.name] : [],
    } },
  });
  const { sessionId } = session;
  if (!sessionId) throw new Error('Antigravity did not open a session');
  const available = models(session);
  if (op === 'run') {
    const prompt = promptBlocks(request.messages, agentCapabilities);
    if (request.model && !available.includes(request.model)) throw new Error('Selected Antigravity model is unavailable');
    await client.request('session/set_mode', { sessionId, modeId: 'default' });
    if (request.model) {
      await client.request('session/set_config_option', { sessionId, configId: 'model', value: request.model });
    }
    ctx.signal.throwIfAborted();
    turn.sessionId = sessionId;
    const result = await client.request('session/prompt', { sessionId, prompt });
    turn.sessionId = undefined;
    ctx.signal.throwIfAborted();
    if (result.stopReason !== 'end_turn') {
      const reasons = {
        max_tokens: 'Antigravity reached the response limit',
        max_turn_requests: 'Antigravity reached the turn limit',
        refusal: 'Antigravity declined this request',
        cancelled: 'Antigravity cancelled this request',
      };
      throw new Error(reasons[result.stopReason] ?? 'Antigravity stopped before completing the request');
    }
    if (tools && !tools.discovered) throw new Error('Antigravity could not load the workbench tools');
  }
  if (agentCapabilities.sessionCapabilities?.close) {
    try {
      await client.request('session/close', { sessionId });
    } catch (error) {
      if (error.code !== -32002) throw error; // Already closed.
    }
  }
  if (op !== 'run') {
    return {
      connected: true, account: 'Google · Antigravity', models: available,
      message: 'Sign out may affect other Antigravity clients.',
    };
  }
}

export default function createAntigravity({ start = rpc, profile = join(homedir(), '.rmlui_visual', 'antigravity') } = {}) {
  async function perform(op, ctx, request) {
    const { signal } = ctx;
    signal.throwIfAborted();
    await prepareProfile(profile);
    const cwd = await mkdtemp(join(tmpdir(), 'rmlui-agy-'));
    const turn = {};
    let tools, client;
    function cancel() {
      if (turn.sessionId) client.notify('session/cancel', { sessionId: turn.sessionId });
    }
    try {
      if (request?.tools.length) tools = await openTools(request.tools, ctx, turn);
      signal.throwIfAborted();
      // Send ACP cancellation before the transport's abort handler closes stdin.
      signal.addEventListener('abort', cancel, { once: true });
      client = start('agy', [
        'acp', '--gemini-dir', profile, '--app-data-dir', cliDir,
        '--sandbox', '--disable-telemetry', '--include-default-customizations=false',
      ], {
        cwd, env: environment(), signal,
        onNotification(method, params) {
          if (signal.aborted || !turn.sessionId || method !== 'session/update' || params.sessionId !== turn.sessionId) return;
          const { sessionUpdate, content } = params.update;
          if (sessionUpdate === 'agent_message_chunk' && content.type === 'text') ctx.delta(content.text);
        },
        onRequest(method, params) {
          if (method !== 'session/request_permission') {
            throw Object.assign(new Error('Unsupported Antigravity request'), { code: -32601 });
          }
          if (signal.aborted || !turn.sessionId || params.sessionId !== turn.sessionId) return { outcome: { outcome: 'cancelled' } };
          const kind = tools?.owns(params.toolCall) ? 'allow_once' : 'reject_once';
          const choice = params.options.find(option => option.kind === kind);
          return { outcome: choice ? { outcome: 'selected', optionId: choice.optionId } : { outcome: 'cancelled' } };
        },
      });
      try {
        return await interact(client, op, request, ctx, cwd, tools, turn);
      } finally {
        turn.sessionId = undefined;
        signal.removeEventListener('abort', cancel);
        client.close();
        await client.done;
      }
    } catch (error) {
      signal.throwIfAborted();
      if (error.code !== -32000) throw error;
      if (op === 'status') return { connected: false, models: [] };
      throw new Error('Sign in to Antigravity with your Google account');
    } finally {
      tools?.close();
      await rm(cwd, { recursive: true, force: true });
    }
  }
  return {
    status: ctx => perform('status', ctx),
    login: ctx => perform('login', ctx),
    logout: ctx => perform('logout', ctx),
    run: (request, ctx) => perform('run', ctx, request),
  };
}
