/**
 * 功能：极简零依赖纯 JS MD5（RFC 1321）。
 * 原因：局域网 http://192.168.x.x/ 下 window.crypto.subtle 不可用，用本模块计算整包小写 MD5 交给 Update.setMD5() 校验。
 */
const K = new Uint32Array(64);
for (let i = 0; i < 64; i++) {
  K[i] = Math.floor(Math.abs(Math.sin(i + 1)) * 0x100000000) >>> 0;
}

const S = [
  7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
  5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
];

function rotl(x: number, c: number): number {
  return ((x << c) | (x >>> (32 - c))) >>> 0;
}

function toHexLe(val: number): string {
  let out = '';
  for (let i = 0; i < 4; i++) {
    out += ((val >>> (i * 8)) & 0xff).toString(16).padStart(2, '0');
  }
  return out;
}

export function computeBufferMd5Hex(buffer: ArrayBuffer): string {
  const src = new Uint8Array(buffer);
  const len = src.length;
  const paddedLen = (((len + 8) >>> 6) + 1) << 6;
  const msg = new Uint8Array(paddedLen);
  msg.set(src);
  msg[len] = 0x80;

  const view = new DataView(msg.buffer);
  const bitLen = len * 8;
  view.setUint32(paddedLen - 8, bitLen >>> 0, true);
  view.setUint32(paddedLen - 4, Math.floor(bitLen / 0x100000000) >>> 0, true);

  let a0 = 0x67452301;
  let b0 = 0xefcdab89;
  let c0 = 0x98badcfe;
  let d0 = 0x10325476;

  for (let off = 0; off < paddedLen; off += 64) {
    let A = a0;
    let B = b0;
    let C = c0;
    let D = d0;
    for (let i = 0; i < 64; i++) {
      let F = 0;
      let g = 0;
      if (i < 16) {
        F = (B & C) | (~B & D);
        g = i;
      } else if (i < 32) {
        F = (D & B) | (~D & C);
        g = (5 * i + 1) % 16;
      } else if (i < 48) {
        F = B ^ C ^ D;
        g = (3 * i + 5) % 16;
      } else {
        F = C ^ (B | ~D);
        g = (7 * i) % 16;
      }
      const m = view.getUint32(off + g * 4, true);
      const sum = (A + F + K[i] + m) >>> 0;
      A = D;
      D = C;
      C = B;
      B = (B + rotl(sum, S[i])) >>> 0;
    }
    a0 = (a0 + A) >>> 0;
    b0 = (b0 + B) >>> 0;
    c0 = (c0 + C) >>> 0;
    d0 = (d0 + D) >>> 0;
  }

  return toHexLe(a0) + toHexLe(b0) + toHexLe(c0) + toHexLe(d0);
}
