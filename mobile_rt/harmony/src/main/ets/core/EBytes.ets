/**
 * OpenEasy HarmonyOS Core Runtime — 字节集与编码/哈希模块 (EBytes)
 *
 * 1:1 API-isomorphic to Android `:core` `EBytes`.
 * Pure ArkTS implementation on `Uint8Array` (UTF-8, Base64, Hex, FIPS 180-4 SHA-256)
 * with zero external runtime assumptions.
 */

const BASE64_STD: string = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const BASE64_URL: string = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
const HEX_LOWER: string = '0123456789abcdef';
const HEX_UPPER: string = '0123456789ABCDEF';

const SHA256_K: Uint32Array = new Uint32Array([
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
]);

function 右旋32(值: number, 位数: number): number {
  return ((值 >>> 位数) | (值 << (32 - 位数))) >>> 0;
}

function 字符到Base64值(编码: number, URL安全: boolean): number {
  if (编码 >= 65 && 编码 <= 90) {
    return 编码 - 65; // 'A'-'Z'
  }
  if (编码 >= 97 && 编码 <= 122) {
    return 编码 - 97 + 26; // 'a'-'z'
  }
  if (编码 >= 48 && 编码 <= 57) {
    return 编码 - 48 + 52; // '0'-'9'
  }
  if (URL安全) {
    if (编码 === 45) {
      return 62; // '-'
    }
    if (编码 === 95) {
      return 63; // '_'
    }
  } else {
    if (编码 === 43) {
      return 62; // '+'
    }
    if (编码 === 47) {
      return 63; // '/'
    }
  }
  return -1;
}

function 字符到Hex半字节(编码: number): number {
  if (编码 >= 48 && 编码 <= 57) {
    return 编码 - 48; // '0'-'9'
  }
  if (编码 >= 65 && 编码 <= 70) {
    return 编码 - 65 + 10; // 'A'-'F'
  }
  if (编码 >= 97 && 编码 <= 102) {
    return 编码 - 97 + 10; // 'a'-'f'
  }
  return -1;
}

/** 文本按 UTF-8 编码到字节集（完整支持中文与 Emoji 代理对） */
export function 到字节集(文本: string): Uint8Array {
  const 缓冲: number[] = [];
  for (let i: number = 0; i < 文本.length; i++) {
    let 码点: number = 文本.charCodeAt(i);
    if (码点 >= 0xd800 && 码点 <= 0xdbff && i + 1 < 文本.length) {
      const 低代理: number = 文本.charCodeAt(i + 1);
      if (低代理 >= 0xdc00 && 低代理 <= 0xdfff) {
        码点 = ((码点 - 0xd800) << 10) + (低代理 - 0xdc00) + 0x10000;
        i++;
      }
    }

    if (码点 <= 0x7f) {
      缓冲.push(码点);
    } else if (码点 <= 0x7ff) {
      缓冲.push(0xc0 | (码点 >> 6));
      缓冲.push(0x80 | (码点 & 0x3f));
    } else if (码点 <= 0xffff) {
      缓冲.push(0xe0 | (码点 >> 12));
      缓冲.push(0x80 | ((码点 >> 6) & 0x3f));
      缓冲.push(0x80 | (码点 & 0x3f));
    } else {
      缓冲.push(0xf0 | (码点 >> 18));
      缓冲.push(0x80 | ((码点 >> 12) & 0x3f));
      缓冲.push(0x80 | ((码点 >> 6) & 0x3f));
      缓冲.push(0x80 | (码点 & 0x3f));
    }
  }
  return new Uint8Array(缓冲);
}

/** 将 32 位整数转换为 4 字节字节集（默认小端序，对齐 Android `EBytes.到字节集(Int)`） */
export function 整数到字节集(整数: number, 小端序: boolean = true): Uint8Array {
  const 结果: Uint8Array = new Uint8Array(4);
  const 视图: DataView = new DataView(结果.buffer);
  视图.setInt32(0, Math.trunc(整数), 小端序);
  return 结果;
}

/** 字节集按 UTF-8 解码到文本 */
export function 字节集到文本(字节集: Uint8Array): string {
  if (字节集.length === 0) {
    return '';
  }
  const 字符列表: string[] = [];
  let i: number = 0;
  const 长度: number = 字节集.length;

  while (i < 长度) {
    const b0: number = 字节集[i];
    if ((b0 & 0x80) === 0) {
      字符列表.push(String.fromCharCode(b0));
      i += 1;
    } else if ((b0 & 0xe0) === 0xc0 && i + 1 < 长度) {
      const b1: number = 字节集[i + 1];
      if ((b1 & 0xc0) === 0x80) {
        const 码点: number = ((b0 & 0x1f) << 6) | (b1 & 0x3f);
        字符列表.push(String.fromCharCode(码点));
        i += 2;
      } else {
        字符列表.push('\uFFFD');
        i += 1;
      }
    } else if ((b0 & 0xf0) === 0xe0 && i + 2 < 长度) {
      const b1: number = 字节集[i + 1];
      const b2: number = 字节集[i + 2];
      if ((b1 & 0xc0) === 0x80 && (b2 & 0xc0) === 0x80) {
        const 码点: number = ((b0 & 0x0f) << 12) | ((b1 & 0x3f) << 6) | (b2 & 0x3f);
        字符列表.push(String.fromCharCode(码点));
        i += 3;
      } else {
        字符列表.push('\uFFFD');
        i += 1;
      }
    } else if ((b0 & 0xf8) === 0xf0 && i + 3 < 长度) {
      const b1: number = 字节集[i + 1];
      const b2: number = 字节集[i + 2];
      const b3: number = 字节集[i + 3];
      if ((b1 & 0xc0) === 0x80 && (b2 & 0xc0) === 0x80 && (b3 & 0xc0) === 0x80) {
        const 码点: number =
          ((b0 & 0x07) << 18) | ((b1 & 0x3f) << 12) | ((b2 & 0x3f) << 6) | (b3 & 0x3f);
        const 偏移: number = 码点 - 0x10000;
        字符列表.push(String.fromCharCode(0xd800 + (偏移 >> 10), 0xdc00 + (偏移 & 0x3ff)));
        i += 4;
      } else {
        字符列表.push('\uFFFD');
        i += 1;
      }
    } else {
      字符列表.push('\uFFFD');
      i += 1;
    }
  }
  return 字符列表.join('');
}

/** 取字节集长度 */
export function 取字节集长度(字节集: Uint8Array): number {
  return 字节集.length;
}

/** 取字节集左边 */
export function 取字节集左边(字节集: Uint8Array, 长度: number): Uint8Array {
  const 数量: number = Math.trunc(长度);
  if (数量 <= 0 || 字节集.length === 0) {
    return new Uint8Array(0);
  }
  return 字节集.slice(0, Math.min(数量, 字节集.length));
}

/** 取字节集右边 */
export function 取字节集右边(字节集: Uint8Array, 长度: number): Uint8Array {
  const 数量: number = Math.trunc(长度);
  if (数量 <= 0 || 字节集.length === 0) {
    return new Uint8Array(0);
  }
  if (数量 >= 字节集.length) {
    return 字节集.slice(0);
  }
  return 字节集.slice(字节集.length - 数量);
}

/** 取字节集中间（1-based 起始位置；起始位置 <= 0 或 取出长度 <= 0 返回空字节集） */
export function 取字节集中间(
  字节集: Uint8Array,
  起始位置: number,
  取出长度: number
): Uint8Array {
  const 起点一基: number = Math.trunc(起始位置);
  const 数量: number = Math.trunc(取出长度);
  if (起点一基 <= 0 || 数量 <= 0 || 字节集.length === 0) {
    return new Uint8Array(0);
  }
  const 起点: number = 起点一基 - 1;
  if (起点 >= 字节集.length) {
    return new Uint8Array(0);
  }
  return 字节集.slice(起点, Math.min(字节集.length, 起点 + 数量));
}

/** 寻找字节集（1-based 起始位置与返回值；未找到返回 0） */
export function 寻找字节集(
  被搜寻字节集: Uint8Array,
  欲寻找字节集: Uint8Array,
  起始位置: number = 1
): number {
  if (
    被搜寻字节集.length === 0 ||
    欲寻找字节集.length === 0 ||
    欲寻找字节集.length > 被搜寻字节集.length
  ) {
    return 0;
  }
  const 起点: number = Math.max(0, Math.trunc(起始位置) - 1);
  const 上限: number = 被搜寻字节集.length - 欲寻找字节集.length;
  for (let i: number = 起点; i <= 上限; i++) {
    let 匹配: boolean = true;
    for (let j: number = 0; j < 欲寻找字节集.length; j++) {
      if (被搜寻字节集[i + j] !== 欲寻找字节集[j]) {
        匹配 = false;
        break;
      }
    }
    if (匹配) {
      return i + 1;
    }
  }
  return 0;
}

/** 子字节集替换（1-based 起始位置；替换次数 <= 0 表示全部替换） */
export function 子字节集替换(
  原字节集: Uint8Array,
  欲被替换字节集: Uint8Array,
  用作替换字节集: Uint8Array = new Uint8Array(0),
  起始位置: number = 1,
  替换次数: number = -1
): Uint8Array {
  if (原字节集.length === 0 || 欲被替换字节集.length === 0) {
    return 原字节集.slice(0);
  }
  const 起点: number = Math.max(0, Math.trunc(起始位置) - 1);
  if (起点 >= 原字节集.length) {
    return 原字节集.slice(0);
  }

  const 最大次数: number = Math.trunc(替换次数);
  const 片段列表: Uint8Array[] = [];
  if (起点 > 0) {
    片段列表.push(原字节集.slice(0, 起点));
  }

  let 游标: number = 起点;
  let 已替换: number = 0;

  while (游标 < 原字节集.length) {
    if (最大次数 > 0 && 已替换 >= 最大次数) {
      break;
    }
    const 命中一基: number = 寻找字节集(原字节集, 欲被替换字节集, 游标 + 1);
    if (命中一基 === 0) {
      break;
    }
    const 命中零基: number = 命中一基 - 1;
    if (命中零基 > 游标) {
      片段列表.push(原字节集.slice(游标, 命中零基));
    }
    if (用作替换字节集.length > 0) {
      片段列表.push(用作替换字节集);
    }
    游标 = 命中零基 + 欲被替换字节集.length;
    已替换++;
  }

  if (游标 < 原字节集.length) {
    片段列表.push(原字节集.slice(游标));
  }

  let 总长度: number = 0;
  for (let i: number = 0; i < 片段列表.length; i++) {
    总长度 += 片段列表[i].length;
  }
  const 结果: Uint8Array = new Uint8Array(总长度);
  let 写偏移: number = 0;
  for (let i: number = 0; i < 片段列表.length; i++) {
    结果.set(片段列表[i], 写偏移);
    写偏移 += 片段列表[i].length;
  }
  return 结果;
}

/** 拼接多个字节集 */
export function 拼接字节集(...字节集项: Uint8Array[]): Uint8Array {
  let 总长度: number = 0;
  for (let i: number = 0; i < 字节集项.length; i++) {
    总长度 += 字节集项[i].length;
  }
  const 结果: Uint8Array = new Uint8Array(总长度);
  let 偏移: number = 0;
  for (let i: number = 0; i < 字节集项.length; i++) {
    结果.set(字节集项[i], 偏移);
    偏移 += 字节集项[i].length;
  }
  return 结果;
}

/** Base64 编码（支持字节集或 UTF-8 文本、URL 安全字符集与无填充选项） */
export function Base64编码(
  数据: Uint8Array | string,
  URL安全: boolean = false,
  无填充: boolean = false
): string {
  const 字节集: Uint8Array = typeof 数据 === 'string' ? 到字节集(数据) : 数据;
  const 长度: number = 字节集.length;
  if (长度 === 0) {
    return '';
  }
  const 字母表: string = URL安全 ? BASE64_URL : BASE64_STD;
  const 字符表: string[] = [];
  let i: number = 0;
  while (i < 长度) {
    const b0: number = 字节集[i++];
    const 有b1: boolean = i < 长度;
    const b1: number = 有b1 ? 字节集[i++] : 0;
    const 有b2: boolean = i < 长度;
    const b2: number = 有b2 ? 字节集[i++] : 0;

    const 三字节: number = (b0 << 16) | (b1 << 8) | b2;
    字符表.push(字母表.charAt((三字节 >> 18) & 0x3f));
    字符表.push(字母表.charAt((三字节 >> 12) & 0x3f));
    if (有b1) {
      字符表.push(字母表.charAt((三字节 >> 6) & 0x3f));
    } else if (!无填充) {
      字符表.push('=');
    }
    if (有b2) {
      字符表.push(字母表.charAt(三字节 & 0x3f));
    } else if (!无填充) {
      字符表.push('=');
    }
  }
  return 字符表.join('');
}

/** Base64 解码（自动忽略空白并支持标准及 URL-Safe 模式） */
export function Base64解码(编码文本: string, URL安全: boolean = false): Uint8Array {
  const 清洗值: number[] = [];
  for (let i: number = 0; i < 编码文本.length; i++) {
    const 码: number = 编码文本.charCodeAt(i);
    if (码 === 32 || 码 === 9 || 码 === 10 || 码 === 13 || 码 === 61) {
      continue;
    }
    const 值: number = 字符到Base64值(码, URL安全);
    if (值 === -1) {
      throw new Error('Base64解码失败: 存在非法字符');
    }
    清洗值.push(值);
  }

  const 有效长度: number = 清洗值.length;
  if (有效长度 === 0) {
    return new Uint8Array(0);
  }
  const 输出字节: number[] = [];
  let i: number = 0;
  while (i < 有效长度) {
    const c0: number = 清洗值[i++];
    const c1: number = i < 有效长度 ? 清洗值[i++] : 0;
    const 有c2: boolean = i < 有效长度;
    const c2: number = 有c2 ? 清洗值[i++] : 0;
    const 有c3: boolean = i < 有效长度;
    const c3: number = 有c3 ? 清洗值[i++] : 0;

    输出字节.push(((c0 << 2) | (c1 >> 4)) & 0xff);
    if (有c2) {
      输出字节.push((((c1 & 0x0f) << 4) | (c2 >> 2)) & 0xff);
    }
    if (有c3) {
      输出字节.push((((c2 & 0x03) << 6) | c3) & 0xff);
    }
  }
  return new Uint8Array(输出字节);
}

/** Hex 十六进制编码（默认小写，`小写 = true` 与 Android `EBytes.Hex编码` 1:1 对齐） */
export function Hex编码(字节集: Uint8Array, 小写: boolean = true): string {
  if (字节集.length === 0) {
    return '';
  }
  const 字母表: string = 小写 ? HEX_LOWER : HEX_UPPER;
  const 片段: string[] = [];
  for (let i: number = 0; i < 字节集.length; i++) {
    const b: number = 字节集[i];
    片段.push(字母表.charAt((b >> 4) & 0x0f));
    片段.push(字母表.charAt(b & 0x0f));
  }
  return 片段.join('');
}

/** Hex 十六进制解码（自动忽略空白与 0x/0X 前缀） */
export function Hex解码(十六进制文本: string): Uint8Array {
  let 清洗: string = 十六进制文本.replace(/[\s\u3000]+/g, '');
  if (清洗.startsWith('0x') || 清洗.startsWith('0X')) {
    清洗 = 清洗.slice(2);
  }
  if (清洗.length === 0) {
    return new Uint8Array(0);
  }
  if (清洗.length % 2 !== 0) {
    throw new Error(`十六进制文本长度必须为偶数，实际长度: ${清洗.length}`);
  }
  const 结果: Uint8Array = new Uint8Array(清洗.length / 2);
  for (let i: number = 0; i < 清洗.length; i += 2) {
    const 高位: number = 字符到Hex半字节(清洗.charCodeAt(i));
    const 低位: number = 字符到Hex半字节(清洗.charCodeAt(i + 1));
    if (高位 === -1 || 低位 === -1) {
      throw new Error(`包含非法十六进制字符: '${清洗.slice(i, i + 2)}'`);
    }
    结果[i >> 1] = (高位 << 4) | 低位;
  }
  return 结果;
}

/** 纯 ArkTS FIPS 180-4 SHA-256 原始 32 字节摘要 */
export function 取SHA256字节集(数据: Uint8Array | string): Uint8Array {
  const 源字节: Uint8Array = typeof 数据 === 'string' ? 到字节集(数据) : 数据;
  const 原长: number = 源字节.length;

  const 填充后长度: number = Math.ceil((原长 + 9) / 64) * 64;
  const 缓冲: Uint8Array = new Uint8Array(填充后长度);
  缓冲.set(源字节, 0);
  缓冲[原长] = 0x80;

  const 高32位: number = Math.floor(原长 / 0x20000000) >>> 0;
  const 低32位: number = (原长 << 3) >>> 0;
  缓冲[填充后长度 - 8] = (高32位 >>> 24) & 0xff;
  缓冲[填充后长度 - 7] = (高32位 >>> 16) & 0xff;
  缓冲[填充后长度 - 6] = (高32位 >>> 8) & 0xff;
  缓冲[填充后长度 - 5] = 高32位 & 0xff;
  缓冲[填充后长度 - 4] = (低32位 >>> 24) & 0xff;
  缓冲[填充后长度 - 3] = (低32位 >>> 16) & 0xff;
  缓冲[填充后长度 - 2] = (低32位 >>> 8) & 0xff;
  缓冲[填充后长度 - 1] = 低32位 & 0xff;

  let h0: number = 0x6a09e667;
  let h1: number = 0xbb67ae85;
  let h2: number = 0x3c6ef372;
  let h3: number = 0xa54ff53a;
  let h4: number = 0x510e527f;
  let h5: number = 0x9b05688c;
  let h6: number = 0x1f83d9ab;
  let h7: number = 0x5be0cd19;

  const w: Uint32Array = new Uint32Array(64);

  for (let 块偏移: number = 0; 块偏移 < 填充后长度; 块偏移 += 64) {
    for (let i: number = 0; i < 16; i++) {
      const idx: number = 块偏移 + i * 4;
      w[i] =
        ((缓冲[idx] << 24) | (缓冲[idx + 1] << 16) | (缓冲[idx + 2] << 8) | 缓冲[idx + 3]) >>> 0;
    }
    for (let i: number = 16; i < 64; i++) {
      const s0: number = (右旋32(w[i - 15], 7) ^ 右旋32(w[i - 15], 18) ^ (w[i - 15] >>> 3)) >>> 0;
      const s1: number = (右旋32(w[i - 2], 17) ^ 右旋32(w[i - 2], 19) ^ (w[i - 2] >>> 10)) >>> 0;
      w[i] = (w[i - 16] + s0 + w[i - 7] + s1) >>> 0;
    }

    let a: number = h0;
    let b: number = h1;
    let c: number = h2;
    let d: number = h3;
    let e: number = h4;
    let f: number = h5;
    let g: number = h6;
    let h: number = h7;

    for (let i: number = 0; i < 64; i++) {
      const S1: number = (右旋32(e, 6) ^ 右旋32(e, 11) ^ 右旋32(e, 25)) >>> 0;
      const ch: number = ((e & f) ^ (~e & g)) >>> 0;
      const temp1: number = (h + S1 + ch + SHA256_K[i] + w[i]) >>> 0;
      const S0: number = (右旋32(a, 2) ^ 右旋32(a, 13) ^ 右旋32(a, 22)) >>> 0;
      const maj: number = ((a & b) ^ (a & c) ^ (b & c)) >>> 0;
      const temp2: number = (S0 + maj) >>> 0;

      h = g;
      g = f;
      f = e;
      e = (d + temp1) >>> 0;
      d = c;
      c = b;
      b = a;
      a = (temp1 + temp2) >>> 0;
    }

    h0 = (h0 + a) >>> 0;
    h1 = (h1 + b) >>> 0;
    h2 = (h2 + c) >>> 0;
    h3 = (h3 + d) >>> 0;
    h4 = (h4 + e) >>> 0;
    h5 = (h5 + f) >>> 0;
    h6 = (h6 + g) >>> 0;
    h7 = (h7 + h) >>> 0;
  }

  const 摘要: Uint8Array = new Uint8Array(32);
  const 状态: number[] = [h0, h1, h2, h3, h4, h5, h6, h7];
  for (let i: number = 0; i < 8; i++) {
    const 字: number = 状态[i];
    摘要[i * 4] = (字 >>> 24) & 0xff;
    摘要[i * 4 + 1] = (字 >>> 16) & 0xff;
    摘要[i * 4 + 2] = (字 >>> 8) & 0xff;
    摘要[i * 4 + 3] = 字 & 0xff;
  }
  return 摘要;
}

/** 计算 SHA-256 哈希并返回 64 位小写十六进制文本 */
export function 取SHA256(数据: Uint8Array | string): string {
  return Hex编码(取SHA256字节集(数据), true);
}

/** 面向对象命名空间包装（与 Kotlin `object EBytes` 1:1 对齐） */
export class EBytes {
  static 到字节集(文本: string): Uint8Array {
    return 到字节集(文本);
  }

  static 整数到字节集(整数: number, 小端序: boolean = true): Uint8Array {
    return 整数到字节集(整数, 小端序);
  }

  static 字节集到文本(字节集: Uint8Array): string {
    return 字节集到文本(字节集);
  }

  static 取字节集长度(字节集: Uint8Array): number {
    return 取字节集长度(字节集);
  }

  static 取字节集左边(字节集: Uint8Array, 长度: number): Uint8Array {
    return 取字节集左边(字节集, 长度);
  }

  static 取字节集右边(字节集: Uint8Array, 长度: number): Uint8Array {
    return 取字节集右边(字节集, 长度);
  }

  static 取字节集中间(字节集: Uint8Array, 起始位置: number, 取出长度: number): Uint8Array {
    return 取字节集中间(字节集, 起始位置, 取出长度);
  }

  static 寻找字节集(
    被搜寻字节集: Uint8Array,
    欲寻找字节集: Uint8Array,
    起始位置: number = 1
  ): number {
    return 寻找字节集(被搜寻字节集, 欲寻找字节集, 起始位置);
  }

  static 子字节集替换(
    原字节集: Uint8Array,
    欲被替换字节集: Uint8Array,
    用作替换字节集: Uint8Array = new Uint8Array(0),
    起始位置: number = 1,
    替换次数: number = -1
  ): Uint8Array {
    return 子字节集替换(原字节集, 欲被替换字节集, 用作替换字节集, 起始位置, 替换次数);
  }

  static 拼接字节集(...字节集项: Uint8Array[]): Uint8Array {
    return 拼接字节集(...字节集项);
  }

  static Base64编码(
    数据: Uint8Array | string,
    URL安全: boolean = false,
    无填充: boolean = false
  ): string {
    return Base64编码(数据, URL安全, 无填充);
  }

  static Base64解码(编码文本: string, URL安全: boolean = false): Uint8Array {
    return Base64解码(编码文本, URL安全);
  }

  static Hex编码(字节集: Uint8Array, 小写: boolean = true): string {
    return Hex编码(字节集, 小写);
  }

  static Hex解码(十六进制文本: string): Uint8Array {
    return Hex解码(十六进制文本);
  }

  static 取SHA256字节集(数据: Uint8Array | string): Uint8Array {
    return 取SHA256字节集(数据);
  }

  static 取SHA256(数据: Uint8Array | string): string {
    return 取SHA256(数据);
  }
}
