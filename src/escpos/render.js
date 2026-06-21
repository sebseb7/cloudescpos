import { createCanvas } from '@napi-rs/canvas';
import fs from 'node:fs';
import { EscPosParser, measureLineHeight, measureLineWidth, measureSpanWidth } from './parser.js';
import { FONTS, PAPER_WIDTH } from './model.js';

const MARGIN = 0;
const SCALE = 1;

const FONT_FAMILY = '"Courier New", "Liberation Mono", monospace';

function spanMetrics(span) {
  const font = FONTS[span.style.font] ?? FONTS.A;
  return {
    font,
    charWidth: font.width * (span.style.doubleWidth ? 2 : 1),
    charHeight: font.height * (span.style.doubleHeight ? 2 : 1),
  };
}

function drawSpan(ctx, span, x, y) {
  const { font, charWidth, charHeight } = spanMetrics(span);
  const weight = span.style.bold ? '600' : 'normal';

  ctx.font = `${weight} ${font.height}px ${FONT_FAMILY}`;
  ctx.fillStyle = '#000000';
  ctx.textBaseline = 'top';

  const scaleX = span.style.doubleWidth ? 2 : 1;
  const scaleY = charHeight / font.height;

  let cursor = x;
  for (const ch of span.text) {
    if (ch === '\t') {
      cursor += charWidth * 4;
      continue;
    }

    ctx.save();
    ctx.translate(cursor, y);
    ctx.scale(scaleX, scaleY);
    ctx.fillText(ch, 0, 0);
    ctx.restore();

    if (span.style.underline) {
      ctx.fillRect(cursor, y + charHeight - 2, charWidth, 1);
    }

    cursor += charWidth;
  }
}

function lineAdvance(line) {
  const contentHeight = measureLineHeight(line);
  if (contentHeight > 0) {
    return Math.max(contentHeight, line.lineSpacing ?? 30);
  }
  return line.lineSpacing ?? 24;
}

function computeLayout(lines) {
  let y = MARGIN;
  const laidOut = [];

  for (const line of lines) {
    const lineWidth = measureLineWidth(line);
    const lineHeight = lineAdvance(line);
    let x = MARGIN;

    if (line.align === 1) {
      x = MARGIN + Math.max(0, Math.floor((PAPER_WIDTH - lineWidth) / 2));
    } else if (line.align === 2) {
      x = MARGIN + Math.max(0, PAPER_WIDTH - lineWidth);
    }

    laidOut.push({ line, x, y, lineHeight, lineWidth });
    y += lineHeight;
  }

  return { lines: laidOut, height: y + MARGIN };
}

function drawRaster(ctx, raster, x, y) {
  const scaleX = raster.mode === 1 || raster.mode === 3 ? 2 : 1;
  const scaleY = raster.mode === 2 || raster.mode === 3 ? 2 : 1;

  ctx.fillStyle = '#000000';
  for (let row = 0; row < raster.height; row++) {
    const rowOffset = row * raster.widthBytes;
    for (let bx = 0; bx < raster.widthBytes; bx++) {
      const byte = raster.data[rowOffset + bx];
      for (let bit = 0; bit < 8; bit++) {
        if ((byte & (0x80 >> bit)) === 0) {
          continue;
        }
        const dotX = bx * 8 + bit;
        ctx.fillRect(x + dotX * scaleX, y + row * scaleY, scaleX, scaleY);
      }
    }
  }
}

function drawReceipt(ctx, layout, width, height) {
  ctx.fillStyle = '#ffffff';
  ctx.fillRect(0, 0, width, height);

  for (const row of layout.lines) {
    if (row.line.raster) {
      drawRaster(ctx, row.line.raster, row.x, row.y);
      continue;
    }
    let x = row.x;
    for (const span of row.line.spans) {
      drawSpan(ctx, span, x, row.y);
      x += measureSpanWidth(span);
    }
  }
}

export function renderEscPosToPng(data) {
  const parser = new EscPosParser();
  const lines = parser.parse(data);
  const layout = computeLayout(lines);

  const width = PAPER_WIDTH;
  const height = Math.max(layout.height, 40);

  const canvas = createCanvas(width * SCALE, height * SCALE);
  const ctx = canvas.getContext('2d');
  ctx.scale(SCALE, SCALE);
  drawReceipt(ctx, layout, width, height);

  return canvas.toBuffer('image/png');
}

export function renderEscPosFileToPng(filePath) {
  const data = fs.readFileSync(filePath);
  return renderEscPosToPng(data);
}

export function renderSessionToPng(sessionDir) {
  const rawBin = `${sessionDir}/raw.bin`;
  const rawTxt = `${sessionDir}/raw.txt`;
  const input = fs.existsSync(rawBin) ? rawBin : rawTxt;
  if (!fs.existsSync(input)) {
    throw new Error(`no raw.bin or raw.txt in ${sessionDir}`);
  }

  const png = renderEscPosFileToPng(input);
  const outPath = `${sessionDir}/receipt.png`;
  fs.writeFileSync(outPath, png);
  return outPath;
}
