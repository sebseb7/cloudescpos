import { config, localIPv4Addresses } from './config.js';
import { startPrinterServer } from './printer.js';

const ips = localIPv4Addresses();

console.log('');
console.log('  Cloud POS printer simulator — Epson TM-m30III (development only)');
console.log('  ────────────────────────────────────────────────────────────────');
console.log(`  Model:      ${config.printerModel}`);
console.log(`  Listening:  tcp://${config.host}:${config.port}`);
for (const ip of ips) {
  console.log(`  Client IP:  ${ip}`);
}
console.log(`  Port:       ${config.port}`);
console.log(`  Log dir:    ${config.logDir}`);
console.log('');
console.log('  Point your POS at one of the Client IP addresses above, port 9100.');
console.log('  All received bytes are written raw to the log directory.');
console.log('');

await startPrinterServer(config);
