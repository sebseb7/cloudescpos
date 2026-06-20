import fs from 'node:fs';
import path from 'node:path';
import { renderSessionToPng } from './escpos/index.js';

const target = process.argv[2];
if (!target) {
  console.error('usage: node src/render.js <session-dir|raw.bin>');
  process.exit(1);
}

let outPath;
if (fs.statSync(target).isDirectory()) {
  outPath = renderSessionToPng(target);
} else {
  const { renderEscPosFileToPng } = await import('./escpos/index.js');
  const png = renderEscPosFileToPng(target);
  outPath = path.join(path.dirname(target), 'receipt.png');
  fs.writeFileSync(outPath, png);
}

console.log(outPath);
