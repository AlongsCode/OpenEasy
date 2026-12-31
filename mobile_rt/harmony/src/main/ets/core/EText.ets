/**
 * OpenEasy HarmonyOS Core Runtime — 文本操作与正则模块 (EText)
 *
 * 1:1 API-isomorphic to Android `:core` `EText`.
 * All positional indices (`取文本中间`, `寻找文本`, `倒找文本`, `子文本替换`) use 1-based indexing
 * matching Easy Language & OpenEasy ERT semantics (0 = not found).
 */

/** 取文本长度 */
export function 取文本长度(文本: string): number {
  return 文本.length;
}

/** 取文本左边指定个数的字符 */
export function 取文本左边(文本: string, 长度: number): string {
  const 数量: number = Math.trunc(长度);
  if (数量 <= 0 || 文本.length === 0) {
    return '';
  }
  if (数量 >= 文本.length) {
    return 文本;
  }
  return 文本.slice(0, 数量);
}

/** 取文本右边指定个数的字符 */
export function 取文本右边(文本: string, 长度: number): string {
  const 数量: number = Math.trunc(长度);
  if (数量 <= 0 || 文本.length === 0) {
    return '';
  }
  if (数量 >= 文本.length) {
    return 文本;
  }
  return 文本.slice(文本.length - 数量);
}

/** 取文本中间（1-based 起始位置；起始位置 <= 0 或 取出长度 <= 0 返回空文本） */
export function 取文本中间(文本: string, 起始位置: number, 取出长度: number): string {
  const 起点一基: number = Math.trunc(起始位置);
  const 数量: number = Math.trunc(取出长度);
  if (起点一基 <= 0 || 数量 <= 0 || 文本.length === 0) {
    return '';
  }
  const 起点: number = 起点一基 - 1;
  if (起点 >= 文本.length) {
    return '';
  }
  return 文本.slice(起点, Math.min(文本.length, 起点 + 数量));
}

/** 寻找文本（1-based 起始位置与返回值；未找到返回 0） */
export function 寻找文本(
  被搜寻文本: string,
  欲寻找文本: string,
  起始位置: number = 1,
  不区分大小写: boolean = false
): number {
  if (被搜寻文本.length === 0 || 欲寻找文本.length === 0) {
    return 0;
  }
  const 起点: number = Math.max(0, Math.trunc(起始位置) - 1);
  if (起点 >= 被搜寻文本.length) {
    return 0;
  }
  const 源文本: string = 不区分大小写 ? 被搜寻文本.toLowerCase() : 被搜寻文本;
  const 目标文本: string = 不区分大小写 ? 欲寻找文本.toLowerCase() : 欲寻找文本;
  const 位置: number = 源文本.indexOf(目标文本, 起点);
  return 位置 === -1 ? 0 : 位置 + 1;
}

/** 倒找文本（1-based 起始位置与返回值；起始位置 <= 0 或超长表示从尾部向前查找；未找到返回 0） */
export function 倒找文本(
  被搜寻文本: string,
  欲寻找文本: string,
  起始位置: number = -1,
  不区分大小写: boolean = false
): number {
  if (被搜寻文本.length === 0 || 欲寻找文本.length === 0) {
    return 0;
  }
  const 源文本: string = 不区分大小写 ? 被搜寻文本.toLowerCase() : 被搜寻文本;
  const 目标文本: string = 不区分大小写 ? 欲寻找文本.toLowerCase() : 欲寻找文本;
  const 起始: number = Math.trunc(起始位置);
  let 位置: number;
  if (起始 <= 0 || 起始 > 被搜寻文本.length) {
    位置 = 源文本.lastIndexOf(目标文本);
  } else {
    位置 = 源文本.lastIndexOf(目标文本, 起始 - 1);
  }
  return 位置 === -1 ? 0 : 位置 + 1;
}

/** 分割文本（最大返回数 > 0 时最多返回前 N 项；<= 0 返回全部项） */
export function 分割文本(
  待分割文本: string,
  分隔符: string = ',',
  最大返回数: number = 0
): string[] {
  if (待分割文本.length === 0) {
    return [];
  }
  if (分隔符.length === 0) {
    return [待分割文本];
  }
  const 分段: string[] = 待分割文本.split(分隔符);
  const 限制: number = Math.trunc(最大返回数);
  if (限制 > 0 && 限制 < 分段.length) {
    return 分段.slice(0, 限制);
  }
  return 分段;
}

/** 合并文本 */
export function 合并文本(文本数组: string[], 分隔符: string = ''): string {
  return 文本数组.join(分隔符);
}

/** 子文本替换（1-based 起始位置；替换次数 <= 0 表示全部替换） */
export function 子文本替换(
  原文本: string,
  欲被替换子文本: string,
  用作替换子文本: string = '',
  起始位置: number = 1,
  替换次数: number = -1,
  是否区分大小写: boolean = true
): string {
  if (原文本.length === 0 || 欲被替换子文本.length === 0) {
    return 原文本;
  }
  const 起点: number = Math.max(0, Math.trunc(起始位置) - 1);
  if (起点 >= 原文本.length) {
    return 原文本;
  }

  const 源匹配串: string = 是否区分大小写 ? 原文本 : 原文本.toLowerCase();
  const 目标匹配串: string = 是否区分大小写 ? 欲被替换子文本 : 欲被替换子文本.toLowerCase();
  const 最大次数: number = Math.trunc(替换次数);

  const 片段: string[] = [];
  if (起点 > 0) {
    片段.push(原文本.slice(0, 起点));
  }

  let 游标: number = 起点;
  let 已替换次数: number = 0;

  while (游标 <= 原文本.length) {
    if (最大次数 > 0 && 已替换次数 >= 最大次数) {
      break;
    }
    const 命中: number = 源匹配串.indexOf(目标匹配串, 游标);
    if (命中 === -1) {
      break;
    }
    片段.push(原文本.slice(游标, 命中));
    片段.push(用作替换子文本);
    游标 = 命中 + 欲被替换子文本.length;
    已替换次数++;
  }

  片段.push(原文本.slice(游标));
  return 片段.join('');
}

/** 删除文本开头的所有空白字符（含半角/全角空格、制表符、换行符） */
export function 删首空(文本: string): string {
  return 文本.replace(/^[\s\u3000]+/, '');
}

/** 删除文本末尾的所有空白字符（含半角/全角空格、制表符、换行符） */
export function 删尾空(文本: string): string {
  return 文本.replace(/[\s\u3000]+$/, '');
}

/** 删除文本首尾两端的空白字符（含半角/全角空格、制表符、换行符） */
export function 删首尾空(文本: string): string {
  return 删尾空(删首空(文本));
}

/** 删除文本中全部空白字符（含半角/全角空格、制表符、换行符） */
export function 删全部空(文本: string): string {
  return 文本.replace(/[\s\u3000]+/g, '');
}

/** 转为大写 */
export function 到大写(文本: string): string {
  return 文本.toUpperCase();
}

/** 转为小写 */
export function 到小写(文本: string): string {
  return 文本.toLowerCase();
}

/** 取重复文本（次数在前、待重复文本在后，对齐易语言/ERT） */
export function 取重复文本(重复次数: number, 待重复文本: string): string {
  const 次数: number = Math.trunc(重复次数);
  if (次数 <= 0 || 待重复文本.length === 0) {
    return '';
  }
  return 待重复文本.repeat(次数);
}

/** 判断文本是否包含指定子文本（默认区分大小写，`不区分大小写 = false` 对齐 Android `EText`） */
export function 是否包含(文本: string, 子文本: string, 不区分大小写: boolean = false): boolean {
  if (!不区分大小写) {
    return 文本.includes(子文本);
  }
  return 文本.toLowerCase().includes(子文本.toLowerCase());
}

/** 判断文本是否以指定前缀开头（默认区分大小写，`不区分大小写 = false` 对齐 Android `EText`） */
export function 是否前缀(文本: string, 前缀: string, 不区分大小写: boolean = false): boolean {
  if (!不区分大小写) {
    return 文本.startsWith(前缀);
  }
  return 文本.toLowerCase().startsWith(前缀.toLowerCase());
}

/** 判断文本是否以指定后缀结尾（默认区分大小写，`不区分大小写 = false` 对齐 Android `EText`） */
export function 是否后缀(文本: string, 后缀: string, 不区分大小写: boolean = false): boolean {
  if (!不区分大小写) {
    return 文本.endsWith(后缀);
  }
  return 文本.toLowerCase().endsWith(后缀.toLowerCase());
}

/** 判断文本是否匹配正则表达式（语法非法时安全返回 false） */
export function 正则匹配(
  文本: string,
  正则表达式: string,
  忽略大小写: boolean = false,
  全文匹配: boolean = false
): boolean {
  try {
    const 模式: string = 全文匹配 ? `^(?:${正则表达式})$` : 正则表达式;
    const 正则: RegExp = new RegExp(模式, 忽略大小写 ? 'i' : '');
    return 正则.test(文本);
  } catch (_错误) {
    return false;
  }
}

/** 提取文本中所有匹配正则表达式的子文本或指定捕获组（语法非法时安全返回空数组） */
export function 正则提取全部(
  文本: string,
  正则表达式: string,
  忽略大小写: boolean = false,
  分组索引: number = 0
): string[] {
  const 组号: number = Math.trunc(分组索引);
  if (组号 < 0) {
    return [];
  }
  try {
    const 正则: RegExp = new RegExp(正则表达式, 忽略大小写 ? 'gi' : 'g');
    const 结果: string[] = [];
    let 匹配: RegExpExecArray | null = 正则.exec(文本);
    while (匹配 !== null) {
      if (组号 < 匹配.length && 匹配[组号] !== undefined) {
        结果.push(匹配[组号]);
      }
      if (匹配[0].length === 0) {
        正则.lastIndex++;
      }
      匹配 = 正则.exec(文本);
    }
    return 结果;
  } catch (_错误) {
    return [];
  }
}

/** 面向对象命名空间包装（与 Kotlin `object EText` 1:1 对齐） */
export class EText {
  static 取文本长度(文本: string): number {
    return 取文本长度(文本);
  }

  static 取文本左边(文本: string, 长度: number): string {
    return 取文本左边(文本, 长度);
  }

  static 取文本右边(文本: string, 长度: number): string {
    return 取文本右边(文本, 长度);
  }

  static 取文本中间(文本: string, 起始位置: number, 取出长度: number): string {
    return 取文本中间(文本, 起始位置, 取出长度);
  }

  static 寻找文本(
    被搜寻文本: string,
    欲寻找文本: string,
    起始位置: number = 1,
    不区分大小写: boolean = false
  ): number {
    return 寻找文本(被搜寻文本, 欲寻找文本, 起始位置, 不区分大小写);
  }

  static 倒找文本(
    被搜寻文本: string,
    欲寻找文本: string,
    起始位置: number = -1,
    不区分大小写: boolean = false
  ): number {
    return 倒找文本(被搜寻文本, 欲寻找文本, 起始位置, 不区分大小写);
  }

  static 分割文本(
    待分割文本: string,
    分隔符: string = ',',
    最大返回数: number = 0
  ): string[] {
    return 分割文本(待分割文本, 分隔符, 最大返回数);
  }

  static 合并文本(文本数组: string[], 分隔符: string = ''): string {
    return 合并文本(文本数组, 分隔符);
  }

  static 子文本替换(
    原文本: string,
    欲被替换子文本: string,
    用作替换子文本: string = '',
    起始位置: number = 1,
    替换次数: number = -1,
    是否区分大小写: boolean = true
  ): string {
    return 子文本替换(原文本, 欲被替换子文本, 用作替换子文本, 起始位置, 替换次数, 是否区分大小写);
  }

  static 删首空(文本: string): string {
    return 删首空(文本);
  }

  static 删尾空(文本: string): string {
    return 删尾空(文本);
  }

  static 删首尾空(文本: string): string {
    return 删首尾空(文本);
  }

  static 删全部空(文本: string): string {
    return 删全部空(文本);
  }

  static 到大写(文本: string): string {
    return 到大写(文本);
  }

  static 到小写(文本: string): string {
    return 到小写(文本);
  }

  static 取重复文本(重复次数: number, 待重复文本: string): string {
    return 取重复文本(重复次数, 待重复文本);
  }

  static 是否包含(文本: string, 子文本: string, 不区分大小写: boolean = false): boolean {
    return 是否包含(文本, 子文本, 不区分大小写);
  }

  static 是否前缀(文本: string, 前缀: string, 不区分大小写: boolean = false): boolean {
    return 是否前缀(文本, 前缀, 不区分大小写);
  }

  static 是否后缀(文本: string, 后缀: string, 不区分大小写: boolean = false): boolean {
    return 是否后缀(文本, 后缀, 不区分大小写);
  }

  static 正则匹配(
    文本: string,
    正则表达式: string,
    忽略大小写: boolean = false,
    全文匹配: boolean = false
  ): boolean {
    return 正则匹配(文本, 正则表达式, 忽略大小写, 全文匹配);
  }

  static 正则提取全部(
    文本: string,
    正则表达式: string,
    忽略大小写: boolean = false,
    分组索引: number = 0
  ): string[] {
    return 正则提取全部(文本, 正则表达式, 忽略大小写, 分组索引);
  }
}
