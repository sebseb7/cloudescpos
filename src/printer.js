import net from 'node:net';
import fs from 'node:fs';
import { SessionLogger } from './session-logger.js';

export function startPrinterServer({ host, port, logDir, printerModel, printerName }) {
  fs.mkdirSync(logDir, { recursive: true });

  const server = net.createServer((socket) => {
    const remote = `${socket.remoteAddress}:${socket.remotePort}`;
    const session = new SessionLogger({
      logDir,
      remoteAddress: socket.remoteAddress,
      remotePort: socket.remotePort,
      connectMeta: {
        remote,
        local: `${socket.localAddress}:${socket.localPort}`,
        printerModel,
        printerName,
      },
    });

    socket.on('data', (chunk) => {
      const wasEmpty = session.bytesWritten === 0;
      const event = session.writeRaw(chunk);
      if (wasEmpty) {
        console.log(`[printer] print ${remote} -> ${session.sessionDir}`);
      }
      console.log(
        `[printer] ${remote} +${chunk.length} bytes (session ${session.sessionId}, total ${event.bytesWritten})`,
      );
    });

    socket.on('end', () => {
      if (session.close('end')) {
        console.log(`[printer] disconnect ${remote} (end)`);
      }
    });

    socket.on('close', (hadError) => {
      if (hadError) {
        return;
      }
      session.close('close');
    });

    socket.on('error', (err) => {
      console.error(`[printer] socket error ${remote}: ${err.message}`);
      session.close('error', err.message);
    });
  });

  server.on('error', (err) => {
    if (err.code === 'EADDRINUSE') {
      console.error(`[printer] port ${port} is already in use — stop the other process or set CLOUDPOS_PORT`);
      process.exit(1);
    }
    console.error(`[printer] server error: ${err.message}`);
    process.exit(1);
  });

  return new Promise((resolve) => {
    server.listen(port, host, () => {
      console.log(`[printer] ${printerName} (${printerModel}) listening on ${host}:${port}`);
      console.log(`[printer] raw print data -> ${logDir}`);
      resolve(server);
    });
  });
}
