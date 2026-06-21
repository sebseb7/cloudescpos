import fs from 'node:fs';
import path from 'node:path';
import { randomBytes } from 'node:crypto';
import { renderSessionToPng } from './escpos/index.js';
import { broadcastReceipt, createReceiptFromSession } from './http.js';

function formatTimestamp(date = new Date()) {
  const pad = (n, len = 2) => String(n).padStart(len, '0');
  return [
    date.getFullYear(),
    pad(date.getMonth() + 1),
    pad(date.getDate()),
    '_',
    pad(date.getHours()),
    pad(date.getMinutes()),
    pad(date.getSeconds()),
    pad(date.getMilliseconds(), 3),
  ].join('');
}

function safeRemote(remoteAddress, remotePort) {
  const host = (remoteAddress ?? 'unknown').replaceAll(':', '-');
  return `${host}_${remotePort ?? 0}`;
}

export class SessionLogger {
  #logDir;
  #remoteAddress;
  #remotePort;
  #connectMeta;
  #sessionId;
  #sessionDir;
  #rawFd;
  #eventsFd;
  #bytesWritten = 0;
  #chunkCount = 0;
  #startedAt;
  #closed = false;
  #opened = false;

  constructor({ logDir, remoteAddress, remotePort, connectMeta = {} }) {
    this.#logDir = logDir;
    this.#remoteAddress = remoteAddress;
    this.#remotePort = remotePort;
    this.#connectMeta = connectMeta;
    this.#startedAt = new Date();
    this.#sessionId = randomBytes(4).toString('hex');
  }

  get sessionDir() {
    return this.#sessionDir;
  }

  get sessionId() {
    return this.#sessionId;
  }

  get bytesWritten() {
    return this.#bytesWritten;
  }

  #open() {
    if (this.#opened) {
      return;
    }
    this.#opened = true;
    this.#startedAt = new Date();

    const dirName = `${formatTimestamp(this.#startedAt)}_${safeRemote(this.#remoteAddress, this.#remotePort)}_${this.#sessionId}`;
    this.#sessionDir = path.join(this.#logDir, dirName);
    fs.mkdirSync(this.#sessionDir, { recursive: true });

    this.#rawFd = fs.openSync(path.join(this.#sessionDir, 'raw.bin'), 'a');
    this.#eventsFd = fs.openSync(path.join(this.#sessionDir, 'events.jsonl'), 'a');

    this.logEvent('connect', this.#connectMeta);
  }

  logEvent(type, details = {}) {
    const event = {
      ts: new Date().toISOString(),
      type,
      bytesWritten: this.#bytesWritten,
      chunkCount: this.#chunkCount,
      ...details,
    };
    fs.writeSync(this.#eventsFd, `${JSON.stringify(event)}\n`);
    return event;
  }

  writeRaw(chunk) {
    if (this.#closed || chunk.length === 0) {
      return { bytesWritten: this.#bytesWritten, chunkCount: this.#chunkCount };
    }

    this.#open();
    fs.writeSync(this.#rawFd, chunk);
    this.#bytesWritten += chunk.length;
    this.#chunkCount += 1;

    return this.logEvent('data', {
      chunkBytes: chunk.length,
      chunkIndex: this.#chunkCount,
      offset: this.#bytesWritten - chunk.length,
    });
  }

  close(reason, errorMessage) {
    if (this.#closed) {
      return false;
    }
    this.#closed = true;

    if (!this.#opened || this.#bytesWritten === 0) {
      return false;
    }

    this.logEvent('close', {
      reason,
      error: errorMessage ?? null,
      totalBytes: this.#bytesWritten,
      durationMs: Date.now() - this.#startedAt.getTime(),
    });

    const meta = {
      sessionId: this.#sessionId,
      startedAt: this.#startedAt.toISOString(),
      closedAt: new Date().toISOString(),
      reason,
      error: errorMessage ?? null,
      totalBytes: this.#bytesWritten,
      chunkCount: this.#chunkCount,
      durationMs: Date.now() - this.#startedAt.getTime(),
    };
    fs.writeFileSync(path.join(this.#sessionDir, 'meta.json'), `${JSON.stringify(meta, null, 2)}\n`);

    fs.closeSync(this.#rawFd);
    fs.closeSync(this.#eventsFd);

    try {
      const pngPath = renderSessionToPng(this.#sessionDir);
      console.log(`[printer] rendered ${pngPath}`);
      broadcastReceipt(createReceiptFromSession(this.#sessionDir, meta));
    } catch (err) {
      console.error(`[printer] render failed for ${this.#sessionDir}: ${err.message}`);
    }

    return true;
  }
}
