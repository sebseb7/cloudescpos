import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { broadcastReceipt, subscribe } from './events.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const projectRoot = path.resolve(__dirname, '..');

function contentType(filePath) {
  if (filePath.endsWith('.html')) return 'text/html; charset=utf-8';
  if (filePath.endsWith('.png')) return 'image/png';
  if (filePath.endsWith('.json')) return 'application/json; charset=utf-8';
  return 'application/octet-stream';
}

function sessionIdFromDir(name) {
  const parts = name.split('_');
  return parts.length > 0 ? parts[parts.length - 1] : name;
}

function listReceipts(logDir, limit = 1) {
  if (!fs.existsSync(logDir)) {
    return [];
  }

  const entries = fs
    .readdirSync(logDir, { withFileTypes: true })
    .filter((d) => d.isDirectory())
    .map((d) => {
      const dirPath = path.join(logDir, d.name);
      const pngPath = path.join(dirPath, 'receipt.png');
      const metaPath = path.join(dirPath, 'meta.json');
      if (!fs.existsSync(pngPath)) {
        return null;
      }
      let meta = {};
      try {
        meta = JSON.parse(fs.readFileSync(metaPath, 'utf8'));
      } catch {
        meta = {};
      }
      const stat = fs.statSync(pngPath);
      return {
        id: d.name,
        sessionId: meta.sessionId ?? sessionIdFromDir(d.name),
        pngUrl: `/receipts/${encodeURIComponent(d.name)}/receipt.png`,
        startedAt: meta.startedAt ?? null,
        closedAt: meta.closedAt ?? null,
        totalBytes: meta.totalBytes ?? null,
        mtime: stat.mtimeMs,
      };
    })
    .filter(Boolean)
    .sort((a, b) => b.mtime - a.mtime)
    .slice(0, limit);

  return entries.map(({ mtime, ...rest }) => rest);
}

function sendJson(res, status, data) {
  const body = JSON.stringify(data);
  res.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': Buffer.byteLength(body),
  });
  res.end(body);
}

function sendFile(res, filePath) {
  const data = fs.readFileSync(filePath);
  res.writeHead(200, {
    'Content-Type': contentType(filePath),
    'Content-Length': data.length,
    'Cache-Control': 'no-cache',
  });
  res.end(data);
}

export function createReceiptFromSession(sessionDir, meta = {}) {
  const id = path.basename(sessionDir);
  return {
    id,
    sessionId: meta.sessionId ?? sessionIdFromDir(id),
    pngUrl: `/receipts/${encodeURIComponent(id)}/receipt.png`,
    startedAt: meta.startedAt ?? null,
    closedAt: meta.closedAt ?? null,
    totalBytes: meta.totalBytes ?? null,
  };
}

export function startHttpServer({ httpHost, httpPort, logDir, webDir }) {
  const resolvedWebDir = path.resolve(webDir);
  const resolvedLogDir = path.resolve(logDir);
  const indexPath = path.join(resolvedWebDir, 'index.html');

  const server = http.createServer((req, res) => {
    const url = new URL(req.url ?? '/', `http://${req.headers.host ?? 'localhost'}`);

    if (req.method === 'GET' && url.pathname === '/events') {
      subscribe(res);
      return;
    }

    if (req.method === 'GET' && url.pathname === '/api/receipts') {
      sendJson(res, 200, listReceipts(resolvedLogDir));
      return;
    }

    if (req.method === 'GET' && (url.pathname === '/' || url.pathname === '/index.html')) {
      if (!fs.existsSync(indexPath)) {
        res.writeHead(404);
        res.end('index.html not found');
        return;
      }
      sendFile(res, indexPath);
      return;
    }

    const receiptMatch = url.pathname.match(/^\/receipts\/([^/]+)\/receipt\.png$/);
    if (req.method === 'GET' && receiptMatch) {
      const sessionId = decodeURIComponent(receiptMatch[1]);
      const pngPath = path.join(resolvedLogDir, sessionId, 'receipt.png');
      if (!pngPath.startsWith(resolvedLogDir) || !fs.existsSync(pngPath)) {
        res.writeHead(404);
        res.end('not found');
        return;
      }
      sendFile(res, pngPath);
      return;
    }

    res.writeHead(404);
    res.end('not found');
  });

  return new Promise((resolve, reject) => {
    server.on('error', reject);
    server.listen(httpPort, httpHost, () => {
      console.log(`[http] receipt viewer http://${httpHost}:${httpPort}`);
      resolve(server);
    });
  });
}

export { broadcastReceipt };
