import { randomBytes } from 'node:crypto';
import { once } from 'node:events';
import { createServer } from 'node:http';
import { toolContent } from './rpc.mjs';

const capabilities = { tools: {} };
const stateless = '2026-07-28';
const maxBytes = 16 * 1024 * 1024;

async function readMessage(req, res) {
  let body = '', bytes = 0;
  req.setEncoding('utf8');
  for await (const chunk of req) {
    bytes += Buffer.byteLength(chunk);
    if (bytes > maxBytes) {
      res.writeHead(413).end();
      return;
    }
    body += chunk;
  }
  return JSON.parse(body);
}

// One authenticated loopback endpoint per turn. The key travels only in the
// ACP server descriptor, never in a URL, command line, file or model prompt.
export async function openTools(tools, ctx, turn) {
  const names = new Set(tools.map(tool => tool.name));
  const serverInfo = { name: `rmlui${randomBytes(6).toString('hex')}`, version: '1.0.0' };
  const key = `Bearer ${randomBytes(32).toString('base64url')}`;
  let discovered = false;
  const http = createServer(async (req, res) => {
    if (req.headers.host !== host || req.headers.origin !== undefined || req.headers.authorization !== key) {
      return res.writeHead(403).end();
    }
    if (req.url !== '/mcp') return res.writeHead(404).end();
    if (req.method !== 'POST') return res.writeHead(405, { Allow: 'POST' }).end();
    if (Number(req.headers['content-length']) > maxBytes) return res.writeHead(413).end();
    let message;
    try {
      message = await readMessage(req, res);
    } catch {
      return res.writeHead(400).end();
    }
    if (res.writableEnded || res.destroyed) return;
    if (message?.jsonrpc !== '2.0' || typeof message.method !== 'string') return res.writeHead(400).end();
    const { id, method, params } = message;
    if (id === undefined) return res.writeHead(202).end();
    if (typeof id !== 'string' && !Number.isInteger(id)) return res.writeHead(400).end();
    const send = (status, response) => {
      if (res.destroyed) return;
      res.writeHead(status, { 'Content-Type': 'application/json' })
        .end(JSON.stringify({ jsonrpc: '2.0', id, ...response }));
    };
    const fail = (code, message, status = 200) => send(status, { error: { code, message } });
    const modern = req.headers['mcp-protocol-version'] === stateless;
    if (modern && (params?._meta?.['io.modelcontextprotocol/protocolVersion'] !== stateless ||
        req.headers['mcp-method'] !== method || (method === 'tools/call' && req.headers['mcp-name'] !== params.name))) {
      return fail(-32020, 'MCP headers do not match request', 400);
    }
    const reply = result => send(200, { result: modern ? { resultType: 'complete', ...result } : result });
    switch (method) {
      case 'server/discover':
        return reply({
          supportedVersions: [stateless, '2025-11-25'], capabilities,
          _meta: { 'io.modelcontextprotocol/serverInfo': serverInfo },
        });
      case 'initialize':
        return reply({ protocolVersion: '2025-11-25', serverInfo, capabilities });
      case 'ping':
        return reply({});
      case 'tools/list':
        discovered = true;
        return reply({ tools: tools.map(({ name, description, schema }) => ({ name, description, inputSchema: schema })) });
      case 'tools/call': {
        const { name, arguments: args = {} } = params ?? {};
        if (!names.has(name) || !args || typeof args !== 'object' || Array.isArray(args)) {
          return fail(-32602, 'Unknown workbench tool or invalid arguments');
        }
        if (!discovered || !turn.sessionId || ctx.signal.aborted) return fail(-32600, 'No active workbench turn');
        let result;
        try {
          result = await ctx.tool(name, args);
        } catch (error) {
          return reply({ isError: true, content: [{ type: 'text', text: error.message }] });
        }
        if (!turn.sessionId || ctx.signal.aborted) return fail(-32600, 'No active workbench turn');
        return reply({ content: toolContent(result) });
      }
      default:
        return fail(-32601, 'Method not found', modern ? 404 : 200);
    }
  });
  http.listen(0, '127.0.0.1');
  await once(http, 'listening');
  const host = `127.0.0.1:${http.address().port}`;
  return {
    server: {
      name: serverInfo.name, type: 'http', url: `http://${host}/mcp`,
      headers: [{ name: 'Authorization', value: key }],
    },
    get discovered() { return discovered; },
    owns({ name, rawInput }) {
      if (name === 'call_mcp_tool') return rawInput?.ServerName === serverInfo.name && names.has(rawInput.ToolName);
      const prefix = `mcp_${serverInfo.name}_`;
      return typeof name === 'string' && name.startsWith(prefix) && names.has(name.slice(prefix.length));
    },
    close() {
      http.close();
      http.closeAllConnections();
    },
  };
}
