import os from 'node:os';
import path from 'node:path';

function envInt(name, fallback) {
  const raw = process.env[name];
  if (raw === undefined || raw === '') {
    return fallback;
  }
  const value = Number.parseInt(raw, 10);
  return Number.isFinite(value) ? value : fallback;
}

export const config = {
  host: process.env.CLOUDPOS_HOST ?? '0.0.0.0',
  port: envInt('CLOUDPOS_PORT', 9100),
  httpHost: process.env.CLOUDPOS_HTTP_HOST ?? '0.0.0.0',
  httpPort: envInt('CLOUDPOS_HTTP_PORT', 9101),
  logDir: path.resolve(process.env.CLOUDPOS_LOG_DIR ?? 'data/prints'),
  webDir: path.resolve(process.env.CLOUDPOS_WEB_DIR ?? 'web'),
  printerModel: process.env.CLOUDPOS_PRINTER_MODEL ?? 'TM-m30III',
  printerName: process.env.CLOUDPOS_PRINTER_NAME ?? 'Epson TM-m30III',
};

export function localIPv4Addresses() {
  const addresses = [];
  for (const nets of Object.values(os.networkInterfaces())) {
    for (const net of nets ?? []) {
      if (net.family === 'IPv4' && !net.internal) {
        addresses.push(net.address);
      }
    }
  }
  return addresses.length > 0 ? addresses : ['127.0.0.1'];
}
