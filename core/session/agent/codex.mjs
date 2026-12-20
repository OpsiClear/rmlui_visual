import { mkdir, mkdtemp, realpath, rm } from 'node:fs/promises';
import { homedir, tmpdir } from 'node:os';
import { isAbsolute, join, relative } from 'node:path';
import { rpc } from './rpc.mjs';

// A built-in read-only sandbox still permits reading the rest of the machine.
const profile = 'rmlui_visual';
const options = [
  'model_provider="openai"', `default_permissions="${profile}"`,
  `permissions.${profile}={filesystem={":workspace_roots"="read"},network={enabled=false}}`,
  'approval_policy="never"', 'approvals_reviewer="user"', 'shell_environment_policy.inherit="none"',
  'history.persistence="none"', 'notify=[]', 'project_doc_max_bytes=0', 'web_search="disabled"',
  'agents.enabled=false', 'features.multi_agent_v2.enabled=false', 'features.multi_agent_v2.disable_native_tools=true',
  'skills.bundled.enabled=false', 'skills.include_instructions=false', 'features.skip_host_skill_discovery=true',
  'tools.experimental_request_user_input.enabled=false',
  ...['shell_tool', 'shell_snapshot', 'view_image', 'image_generation', 'code_mode', 'code_mode_host',
    'js_repl', 'multi_agent', 'apps', 'plugins', 'remote_plugin', 'hooks', 'browser_use', 'computer_use',
    'memories', 'memory_tool', 'skill_mcp_dependency_install', 'skill_search', 'config_tools', 'goals']
    .map(feature => `features.${feature}=false`),
];
const args = ['app-server', '--listen', 'stdio://', ...options.flatMap(option => ['-c', option])];

function environment(home, parent) {
  // Codex owns this persistent sign-in. Do not inherit CLI credentials, API keys or endpoint overrides.
  const env = { CODEX_HOME: home, HOME: home, USERPROFILE: home };
  for (const key of ['PATH', 'PATHEXT', 'SystemRoot', 'WINDIR', 'APPDATA', 'LOCALAPPDATA', 'TEMP',
    'TMP', 'TMPDIR', 'LANG', 'LC_ALL', 'SSL_CERT_FILE', 'SSL_CERT_DIR']) {
    if (parent[key]) env[key] = parent[key];
  }
  return env;
}

function decline(method) {
  switch (method) {
    case 'item/commandExecution/requestApproval':
    case 'item/fileChange/requestApproval': return { decision: 'decline' };
    case 'execCommandApproval':
    case 'applyPatchApproval': return { decision: 'abort' };
    case 'item/permissions/requestApproval': return { permissions: {}, scope: 'turn' };
    case 'mcpServer/elicitation/request': return { action: 'decline', content: null, _meta: null };
    case 'item/tool/requestUserInput': return { answers: {} };
    default: throw new Error('Unsupported Codex request');
  }
}

// Notifications can arrive in the same read as the RPC reply containing their correlation ID.
async function subscribe(client, events, method, params, receive) {
  const pending = [];
  events.notify = (name, data) => pending.push([name, data]);
  const reply = await client.request(method, params);
  events.notify = (name, data) => receive(reply, name, data);
  for (const [name, data] of pending) events.notify(name, data);
  return reply;
}

async function signedIn(client) {
  const { account } = await client.request('account/read', { refreshToken: false });
  if (account && account.type !== 'chatgpt') {
    throw new Error('The workbench Codex profile requires a ChatGPT account');
  }
  return !!account;
}

async function account(client, events, ctx, action) {
  let connected = await signedIn(client);
  if (action === 'login' && !connected) {
    const completed = Promise.withResolvers();
    const login = await subscribe(client, events, 'account/login/start', { type: 'chatgpt' },
      (reply, method, data) => {
        if (method === 'account/login/completed' && data.loginId === reply.loginId) completed.resolve(data);
      });
    if (login.type !== 'chatgpt' || !login.loginId || !login.authUrl) throw new Error('Invalid Codex login response');
    ctx.signal.throwIfAborted();
    ctx.progress('Complete ChatGPT sign-in in your browser');
    await ctx.openUrl(login.authUrl);
    if (!(await completed.promise).success || !await signedIn(client)) throw new Error('ChatGPT sign-in failed');
    connected = true;
  } else if (action === 'logout' && connected) {
    await client.request('account/logout');
    connected = await signedIn(client);
    if (connected) throw new Error('Codex did not sign out');
  }
  if (!connected) return { connected, models: [], message: 'Sign in to ChatGPT for this workbench' };

  const models = new Set();
  let cursor;
  do {
    const page = await client.request('model/list', { modelProvider: 'openai', includeHidden: false, cursor });
    for (const entry of page.data) if (!entry.hidden) models.add(entry.model);
    cursor = page.nextCursor;
  } while (cursor);
  return { connected, account: 'ChatGPT', models: [...models] };
}

function history({ role, text, images }) {
  const content = [{ type: role === 'assistant' ? 'output_text' : 'input_text', text }];
  for (const image_url of images ?? []) content.push({ type: 'input_image', image_url });
  return { type: 'message', role, content };
}

function toolResult(success, result) {
  const contentItems = [{ type: 'inputText', text: typeof result === 'string' ? result : result.text }];
  if (typeof result !== 'string') contentItems.push({ type: 'inputImage', imageUrl: result.image });
  return { success, contentItems };
}

function turnFailure(turn) {
  if (turn.status === 'interrupted') return 'Codex was interrupted';
  // Raw server diagnostics may contain private request data.
  switch (turn.error?.codexErrorInfo) {
    case 'unauthorized': return 'Sign in to ChatGPT again';
    case 'contextWindowExceeded': return 'This conversation exceeds the Codex context window';
    case 'usageLimitExceeded': return 'ChatGPT usage limit reached';
    case 'rateLimitExceeded': return 'Codex rate limit reached';
    case 'modelNotFound': return 'The selected Codex model is unavailable';
    case 'sandboxError': return 'Codex could not enforce the workbench sandbox';
    default: return 'Codex could not complete the turn';
  }
}

async function run(client, events, cwd, { model, messages, tools }, ctx) {
  if (!await signedIn(client)) throw new Error('Sign in to ChatGPT before using Codex');
  // An empty mcp_servers override merges with, rather than clears, configured servers.
  const { config } = await client.request('config/read', { includeLayers: false, cwd });
  if (Object.values(config.mcp_servers ?? {}).some(server => server.enabled !== false)) {
    throw new Error('External MCP servers must be disabled in the workbench Codex profile');
  }

  const scope = { cwd, environments: [], permissions: profile, approvalPolicy: 'never', approvalsReviewer: 'user' };
  const session = await client.request('thread/start', {
    ...scope, ephemeral: true, runtimeWorkspaceRoots: [cwd], modelProvider: 'openai', model: model || undefined,
    baseInstructions: 'You are a processing assistant in a visual workbench. Use only the supplied workbench tools for operations. Report results accurately and ask the user when required information is missing.',
    dynamicTools: tools.length ? [{
      type: 'namespace', name: 'workbench', description: 'Operations provided and authorized by the host workbench',
      tools: tools.map(({ name, description, schema }) => ({ type: 'function', name, description, inputSchema: schema })),
    }] : [],
  });
  const { thread, sandbox, activePermissionProfile } = session;
  if (!thread.ephemeral || thread.environments?.length !== 0 || relative(cwd, session.cwd) ||
      session.modelProvider !== 'openai' || session.approvalPolicy !== 'never' ||
      activePermissionProfile?.id !== profile || sandbox.type !== 'readOnly' || sandbox.networkAccess !== false) {
    throw new Error('Codex did not apply the isolated workbench sandbox');
  }
  const threadId = thread.id;
  if (messages.length > 1) {
    const items = [];
    for (let i = 0; i < messages.length - 1; ++i) items.push(history(messages[i]));
    await client.request('thread/inject_items', { threadId, items });
  }
  const { text, images } = messages.at(-1);
  const input = [{ type: 'text', text, text_elements: [] }];
  for (const url of images ?? []) input.push({ type: 'image', url });

  const completed = Promise.withResolvers();
  const calls = new Set();
  const lengths = new Map();
  let lastItem;
  function append(id, chunk) {
    if (!chunk) return;
    if (lastItem && id !== lastItem) ctx.delta('\n\n');
    ctx.delta(chunk);
    lastItem = id;
    lengths.set(id, (lengths.get(id) ?? 0) + chunk.length);
  }
  function finish(item) {
    if (item.type === 'agentMessage') append(item.id, item.text.slice(lengths.get(item.id) ?? 0));
  }
  let finished = false;
  const starting = subscribe(client, events, 'turn/start', { ...scope, threadId, input },
    ({ turn }, method, data) => {
      if (finished || data?.threadId !== threadId || (data.turnId ?? data.turn?.id) !== turn.id) return;
      if (method === 'item/agentMessage/delta') append(data.itemId, data.delta);
      if (method === 'item/completed') finish(data.item);
      if (method === 'error' && data.willRetry) ctx.progress('Codex is retrying the request');
      if (method === 'turn/completed') {
        finished = true;
        completed.resolve(data.turn);
      }
    });
  events.tool = async data => {
    const { turn } = await starting;
    const { callId, tool, arguments: values } = data;
    if (ctx.signal.aborted || finished || turn.status !== 'inProgress' || data.threadId !== threadId ||
        data.turnId !== turn.id || data.namespace !== 'workbench' || !tools.some(entry => entry.name === tool) ||
        typeof callId !== 'string' || !callId || calls.has(callId) ||
        !values || typeof values !== 'object' || Array.isArray(values)) {
      return toolResult(false, 'Invalid workbench tool call');
    }
    calls.add(callId);
    try {
      return toolResult(true, await ctx.tool(tool, values));
    } catch {
      return toolResult(false, 'The workbench denied the operation or could not complete it');
    }
  };
  const { turn } = await starting;
  const result = turn.status === 'inProgress' ? await completed.promise : turn;
  if (result.status !== 'completed') throw new Error(turnFailure(result));
  for (const item of result.items) finish(item);
}

export default function createCodex({ connect = rpc, env = process.env } = {}) {
  const root = process.platform === 'win32'
    ? env.LOCALAPPDATA || join(homedir(), 'AppData', 'Local')
    : env.XDG_CONFIG_HOME || join(homedir(), '.config');
  if (!isAbsolute(root)) throw new Error('Codex requires an absolute user configuration directory');
  const home = join(root, 'rmlui_visual', 'agent', 'codex');
  const childEnv = environment(home, env);

  async function withServer(ctx, operation) {
    ctx.signal.throwIfAborted();
    await mkdir(home, { recursive: true, mode: 0o700 });
    const cwd = await mkdtemp(join(await realpath(tmpdir()), 'rmlui-visual-codex-'));
    try {
      const events = {};
      const client = connect('codex', args, {
        cwd, env: childEnv, signal: ctx.signal,
        onNotification: (method, data) => {
          if (!ctx.signal.aborted) events.notify?.(method, data);
        },
        onRequest: (method, data) => method === 'item/tool/call' && events.tool ? events.tool(data) : decline(method),
      });
      async function start() {
        await client.request('initialize', {
          clientInfo: { name: 'rmlui_visual', title: 'RmlUi Visual', version: '0.1.0' },
          capabilities: { experimentalApi: true, requestAttestation: false, explicitGatewayOauth: true },
        });
        client.notify('initialized');
        return operation(client, events, cwd);
      }
      try {
        return await Promise.race([start(), client.done]);
      } finally {
        events.tool = events.notify = undefined;
        client.close();
        await client.done;
      }
    } finally {
      await rm(cwd, { recursive: true, force: true, maxRetries: 3 });
    }
  }
  return {
    status: ctx => withServer(ctx, (client, events) => account(client, events, ctx, 'status')),
    login: ctx => withServer(ctx, (client, events) => account(client, events, ctx, 'login')),
    logout: ctx => withServer(ctx, (client, events) => account(client, events, ctx, 'logout')),
    run: (request, ctx) => withServer(ctx, (client, events, cwd) => run(client, events, cwd, request, ctx)),
  };
}
