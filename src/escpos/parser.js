import { cloneStyle, decodeByte, defaultStyle, FONTS } from './model.js';
import { qrcodeToRaster, parseEscZParams } from './qrcode.js';

function styleKey(style) {
  return [
    style.font,
    style.bold ? 1 : 0,
    style.doubleWidth ? 1 : 0,
    style.doubleHeight ? 1 : 0,
    style.underline ? 1 : 0,
  ].join(':');
}

export class EscPosParser {
  #state = defaultStyle();
  #fontFromEscM = 'A';
  #codePage = 0;
  #lines = [];
  #currentLine = null;
  #currentSpan = null;
  #pendingAlign = null;

  parse(data) {
    const bytes = data instanceof Uint8Array ? data : new Uint8Array(data);
    let i = 0;
    while (i < bytes.length) {
      const byte = bytes[i];

      if (byte === 0x0a) {
        this.#endLine();
        i += 1;
        continue;
      }

      if (byte === 0x0d) {
        i += 1;
        continue;
      }

      if (byte === 0x1b) {
        const consumed = this.#handleEsc(bytes, i);
        if (consumed > 0) {
          i += consumed;
          continue;
        }
      }

      if (byte === 0x1d) {
        const consumed = this.#handleGs(bytes, i);
        if (consumed > 0) {
          i += consumed;
          continue;
        }
      }

      if (byte === 0x1c || byte === 0x10 || byte === 0x1f) {
        const consumed = this.#handleTwoByteCommand(bytes, i);
        if (consumed > 0) {
          i += consumed;
          continue;
        }
      }

      if (byte >= 0x20 || byte === 0x09) {
        this.#appendText(decodeByte(byte, this.#codePage));
      }
      i += 1;
    }

    return this.#finish();
  }

  #finish() {
    this.#flushSpan();
    if (this.#currentLine && (this.#currentLine.spans.length > 0 || this.#currentLine.blank)) {
      this.#lines.push(this.#currentLine);
      this.#currentLine = null;
    }
    return this.#lines;
  }

  #ensureLine() {
    if (!this.#currentLine) {
      this.#currentLine = {
        align: this.#pendingAlign ?? this.#state.align,
        spans: [],
        blank: false,
        lineSpacing: this.#state.lineSpacing,
      };
      this.#pendingAlign = null;
    }
  }

  #endLine() {
    this.#flushSpan();
    if (!this.#currentLine) {
      this.#currentLine = {
        align: this.#pendingAlign ?? this.#state.align,
        spans: [],
        blank: true,
        lineSpacing: this.#state.lineSpacing,
      };
    } else {
      this.#currentLine.blank = this.#currentLine.spans.length === 0 && !this.#currentLine.raster;
    }
    this.#lines.push(this.#currentLine);
    this.#currentLine = null;
    this.#currentSpan = null;
    this.#pendingAlign = null;
  }

  #flushSpan() {
    if (!this.#currentSpan || this.#currentSpan.text.length === 0) {
      this.#currentSpan = null;
      return;
    }
    this.#ensureLine();
    this.#currentLine.spans.push(this.#currentSpan);
    this.#currentSpan = null;
  }

  #appendText(text) {
    if (!text) {
      return;
    }
    this.#ensureLine();
    const key = styleKey(this.#state);
    if (!this.#currentSpan || this.#currentSpan.key !== key) {
      this.#flushSpan();
      this.#currentSpan = {
        key,
        text: '',
        style: cloneStyle(this.#state),
      };
    }
    this.#currentSpan.text += text;
  }

  #applyEscBang(n) {
    this.#state.bold = (n & 0x08) !== 0;
    this.#state.doubleHeight = (n & 0x10) !== 0;
    this.#state.doubleWidth = (n & 0x20) !== 0;
    this.#state.underline = (n & 0x80) !== 0;
    if (n & 0x01) {
      this.#state.font = 'B';
    } else {
      this.#state.font = this.#fontFromEscM;
    }
    this.#flushSpan();
  }

  #handleEsc(bytes, i) {
    if (i + 1 >= bytes.length) {
      return 0;
    }
    const cmd = bytes[i + 1];

    if (cmd === 0x40) {
      this.#state = defaultStyle();
      this.#fontFromEscM = 'A';
      this.#codePage = 0;
      this.#flushSpan();
      return 2;
    }

    if (cmd === 0x21 && i + 2 < bytes.length) {
      this.#applyEscBang(bytes[i + 2]);
      return 3;
    }

    if (cmd === 0x45 && i + 2 < bytes.length) {
      this.#state.bold = bytes[i + 2] !== 0;
      this.#flushSpan();
      return 3;
    }

    if (cmd === 0x61 && i + 2 < bytes.length) {
      const align = bytes[i + 2];
      if (this.#currentLine && this.#currentLine.spans.length === 0) {
        this.#currentLine.align = align;
      } else {
        this.#pendingAlign = align;
      }
      this.#state.align = align;
      return 3;
    }

    if (cmd === 0x4d && i + 2 < bytes.length) {
      const fontId = bytes[i + 2];
      this.#fontFromEscM = fontId === 1 ? 'B' : fontId === 2 ? 'C' : 'A';
      this.#state.font = this.#fontFromEscM;
      this.#flushSpan();
      return 3;
    }

    if (cmd === 0x33 && i + 2 < bytes.length) {
      this.#state.lineSpacing = bytes[i + 2];
      return 3;
    }

    if (cmd === 0x32) {
      this.#state.lineSpacing = 30;
      return 2;
    }

    if (cmd === 0x74 && i + 2 < bytes.length) {
      this.#codePage = bytes[i + 2];
      return 3;
    }

    if (cmd === 0x2d && i + 2 < bytes.length) {
      this.#state.underline = bytes[i + 2] !== 0;
      this.#flushSpan();
      return 3;
    }

    if (cmd === 0x64 && i + 2 < bytes.length) {
      const lines = bytes[i + 2];
      for (let n = 0; n < lines; n++) {
        this.#endLine();
      }
      return 3;
    }

    if (cmd === 0x4a && i + 2 < bytes.length) {
      this.#endLine();
      return 3;
    }

    if (cmd === 0x5a && i + 6 < bytes.length) {
      const params = bytes.slice(i + 2, i + 7);
      let j = i + 7;
      while (j < bytes.length && bytes[j] !== 0x1b) {
        j += 1;
      }
      if (j > i + 7) {
        const text = new TextDecoder().decode(bytes.slice(i + 7, j));
        this.#addQrcode(params, text);
      }
      return j - i;
    }

    return 2;
  }

  #addQrcode(params, text) {
    const { moduleSize, ecc } = parseEscZParams(params);
    const raster = qrcodeToRaster(text, moduleSize, ecc);
    this.#flushSpan();
    if (this.#currentLine) {
      this.#endLine();
    }
    this.#lines.push({
      align: this.#pendingAlign ?? this.#state.align,
      spans: [],
      blank: false,
      raster,
      lineSpacing: this.#state.lineSpacing,
    });
    this.#pendingAlign = null;
  }

  #handleGs(bytes, i) {
    if (i + 1 >= bytes.length) {
      return 0;
    }
    const cmd = bytes[i + 1];

    if (cmd === 0x76 && i + 2 < bytes.length && bytes[i + 2] === 0x30) {
      if (i + 7 >= bytes.length) {
        return 0;
      }
      const mode = bytes[i + 3];
      const widthBytes = bytes[i + 4] + bytes[i + 5] * 256;
      const height = bytes[i + 6] + bytes[i + 7] * 256;
      if (widthBytes <= 0 || height <= 0) {
        return 0;
      }
      const dataLen = widthBytes * height;
      if (i + 8 + dataLen > bytes.length) {
        return 0;
      }
      this.#addRaster({
        mode,
        widthBytes,
        height,
        data: bytes.slice(i + 8, i + 8 + dataLen),
      });
      return 8 + dataLen;
    }

    if (cmd === 0x56) {
      if (i + 2 < bytes.length && bytes[i + 2] <= 3 && i + 3 < bytes.length) {
        return 4;
      }
      return 3;
    }

    if (cmd === 0x21 && i + 2 < bytes.length) {
      return 3;
    }

    return 2;
  }

  #addRaster(raster) {
    this.#flushSpan();
    if (this.#currentLine) {
      this.#endLine();
    }
    this.#lines.push({
      align: this.#pendingAlign ?? this.#state.align,
      spans: [],
      blank: false,
      raster,
      lineSpacing: this.#state.lineSpacing,
    });
    this.#pendingAlign = null;
  }

  #handleTwoByteCommand(bytes, i) {
    return 2;
  }
}

export function rasterWidthDots(raster) {
  if (!raster) {
    return 0;
  }
  let w = raster.widthBytes * 8;
  if (raster.mode === 1 || raster.mode === 3) {
    w *= 2;
  }
  return w;
}

export function rasterHeightDots(raster) {
  if (!raster) {
    return 0;
  }
  let h = raster.height;
  if (raster.mode === 2 || raster.mode === 3) {
    h *= 2;
  }
  return h;
}

export function measureSpanWidth(span) {
  const font = FONTS[span.style.font] ?? FONTS.A;
  let width = 0;
  for (const ch of span.text) {
    width += ch === '\t' ? font.width * 4 : font.width;
  }
  if (span.style.doubleWidth) {
    width *= 2;
  }
  return width;
}

export function measureLineHeight(line) {
  if (line.raster) {
    return rasterHeightDots(line.raster);
  }
  let maxHeight = 0;
  for (const span of line.spans) {
    const font = FONTS[span.style.font] ?? FONTS.A;
    let h = font.height;
    if (span.style.doubleHeight) {
      h *= 2;
    }
    maxHeight = Math.max(maxHeight, h);
  }
  return Math.max(maxHeight, 0);
}

export function measureLineWidth(line) {
  if (line.raster) {
    return rasterWidthDots(line.raster);
  }
  return line.spans.reduce((sum, span) => sum + measureSpanWidth(span), 0);
}
