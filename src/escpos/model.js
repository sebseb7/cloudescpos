/** Epson TM-m30III, 80 mm paper @ 203 dpi */
export const PAPER_WIDTH = 576;

export const FONTS = {
  A: { width: 12, height: 24, cols: 48 },
  B: { width: 10, height: 17, cols: 57 },
  C: { width: 9, height: 17, cols: 64 },
};

export const DEFAULT_LINE_SPACING = 30;

/** PC437 / CP850-ish mapping for common Western European bytes */
const CODE_PAGES = {
  0: null,
  2: null,
  16: buildCp1252(),
};

function buildCp1252() {
  const map = new Array(256);
  for (let i = 0; i < 256; i++) {
    map[i] = i < 128 || i >= 160 ? String.fromCharCode(i) : '?';
  }
  const specials = {
    0x80: '€',
    0x85: '…',
    0x91: '‘',
    0x92: '’',
    0x93: '“',
    0x94: '”',
    0x96: '–',
    0x97: '—',
  };
  for (const [byte, ch] of Object.entries(specials)) {
    map[Number(byte)] = ch;
  }
  return map;
}

export function decodeByte(byte, codePage = 0) {
  const table = CODE_PAGES[codePage];
  if (!table) {
    return byte >= 0x20 && byte <= 0x7e ? String.fromCharCode(byte) : byte === 0x09 ? '\t' : '';
  }
  return table[byte] ?? '';
}

export function cloneStyle(style) {
  return { ...style };
}

export function defaultStyle() {
  return {
    font: 'A',
    bold: false,
    doubleWidth: false,
    doubleHeight: false,
    underline: false,
    align: 0,
    lineSpacing: DEFAULT_LINE_SPACING,
  };
}
