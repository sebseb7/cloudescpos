import QRCode from 'qrcode';

export function mapEcc(eccParam) {
  if (eccParam >= 51) {
    return 'H';
  }
  if (eccParam >= 50) {
    return 'Q';
  }
  if (eccParam >= 49) {
    return 'M';
  }
  if (eccParam >= 48) {
    return 'L';
  }
  switch (eccParam) {
    case 0:
    case 1:
      return 'L';
    case 2:
      return 'M';
    case 3:
      return 'Q';
    case 4:
      return 'H';
    default:
      return 'M';
  }
}

export function parseEscZParams(params) {
  if (params[1] === 3) {
    return {
      moduleSize: params[3] >= 1 && params[3] <= 16 ? params[3] : 4,
      ecc: params[4],
    };
  }
  return {
    moduleSize: params[2] >= 1 && params[2] <= 16 ? params[2] : 4,
    ecc: params[3],
  };
}

export function qrcodeDimensions(text, moduleSize, eccParam) {
  const qr = QRCode.create(text, { errorCorrectionLevel: mapEcc(eccParam) });
  const modules = qr.modules.size;
  return {
    width: modules * moduleSize,
    height: modules * moduleSize,
  };
}

export function qrcodeToRaster(text, moduleSize, eccParam) {
  const qr = QRCode.create(text, { errorCorrectionLevel: mapEcc(eccParam) });
  const modules = qr.modules.size;
  const widthDots = modules * moduleSize;
  const heightDots = modules * moduleSize;
  const widthBytes = Math.ceil(widthDots / 8);
  const data = new Uint8Array(widthBytes * heightDots);

  for (let my = 0; my < modules; my++) {
    for (let mx = 0; mx < modules; mx++) {
      if (!qr.modules.get(mx, my)) {
        continue;
      }
      for (let dy = 0; dy < moduleSize; dy++) {
        for (let dx = 0; dx < moduleSize; dx++) {
          const x = mx * moduleSize + dx;
          const y = my * moduleSize + dy;
          const idx = y * widthBytes + (x >> 3);
          data[idx] |= 0x80 >> (x & 7);
        }
      }
    }
  }

  return {
    mode: 0,
    widthBytes,
    height: heightDots,
    data,
  };
}
