/**
 * OpenEasy HarmonyOS Core Runtime — 数学与位运算模块 (EMath)
 *
 * 1:1 API-isomorphic to Android `:core` `EMath` & OpenEasy ERT (`ert_math.rs`).
 * Strict ArkTS (API 12+): zero `any`, explicit types, deterministic numeric semantics.
 */

const 简体数字表: string[] = ['零', '一', '二', '三', '四', '五', '六', '七', '八', '九'];
const 大写数字表: string[] = ['零', '壹', '贰', '叁', '肆', '伍', '陆', '柒', '捌', '玖'];
const 简体小单位: string[] = ['', '十', '百', '千'];
const 大写小单位: string[] = ['', '拾', '佰', '仟'];
const 大单位表: string[] = ['', '万', '亿', '兆'];

function 校正浮点误差(数值: number): number {
  const 整数部: number = Math.trunc(数值);
  const 小数部: number = Math.abs(数值 - 整数部);
  if (小数部 > 0.999999999999) {
    return 整数部 + (数值 < 0 ? -1 : 数值 > 0 ? 1 : 0);
  }
  return 数值;
}

function 整数到中文(数值: number, 是否简体: boolean): string {
  const 数字表: string[] = 是否简体 ? 简体数字表 : 大写数字表;
  const 小单位: string[] = 是否简体 ? 简体小单位 : 大写小单位;
  if (数值 === 0) {
    return 数字表[0];
  }

  const 分段: number[] = [];
  let 临时: number = Math.floor(数值);
  while (临时 > 0 && 分段.length < 4) {
    分段.push(临时 % 10000);
    临时 = Math.floor(临时 / 10000);
  }

  let 输出: string = '';
  let 跨段补零: boolean = false;
  const 段数: number = 分段.length;

  for (let g: number = 段数 - 1; g >= 0; g--) {
    const 段值: number = 分段[g];
    if (段值 === 0) {
      跨段补零 = true;
      continue;
    }
    let 待补零: boolean = (跨段补零 || (g + 1 < 段数 && 段值 < 1000)) && 输出.length > 0;
    跨段补零 = false;

    const 各位: number[] = [
      Math.floor(段值 / 1000) % 10,
      Math.floor(段值 / 100) % 10,
      Math.floor(段值 / 10) % 10,
      段值 % 10
    ];

    for (let i: number = 0; i < 4; i++) {
      const 位值: number = 各位[i];
      if (位值 === 0) {
        if (输出.length > 0) {
          待补零 = true;
        }
      } else {
        if (待补零) {
          输出 += 数字表[0];
          待补零 = false;
        }
        const 省略首位一: boolean =
          是否简体 && g + 1 === 段数 && 段值 >= 10 && 段值 <= 19 && i === 2 && 位值 === 1;
        if (!省略首位一) {
          输出 += 数字表[位值];
        }
        输出 += 小单位[3 - i];
      }
    }
    输出 += 大单位表[g];
  }
  return 输出;
}

/** 取绝对值 */
export function 取绝对值(数值: number): number {
  return Math.abs(数值);
}

/** 四舍五入（按易镜 ERT 规则远离零对称进位；支持正/零/负保留位数） */
export function 四舍五入(数值: number, 保留位数: number = 0): number {
  if (数值 === 0 || !Number.isFinite(数值)) {
    return 数值 === 0 ? 0 : 数值;
  }
  const 位数: number = Math.trunc(保留位数);
  const 为负: boolean = 数值 < 0;
  const 正值: number = 为负 ? -数值 : 数值;
  let 舍入值: number;

  if (位数 < 0) {
    const 倍率: number = Math.pow(10, -位数);
    if (!Number.isFinite(倍率) || 倍率 === 0) {
      return 0;
    }
    const 偏移: number = 正值 / 倍率 + 1e-12;
    const 整数部: number = Math.trunc(偏移);
    const 小数部: number = 偏移 - 整数部;
    舍入值 = (小数部 >= 0.5 ? 整数部 + 1 : 整数部) * 倍率;
  } else if (位数 === 0) {
    const 偏移: number = 正值 + 1e-12;
    const 整数部: number = Math.trunc(偏移);
    const 小数部: number = 偏移 - 整数部;
    舍入值 = 小数部 >= 0.5 ? 整数部 + 1 : 整数部;
  } else {
    const 倍率: number = Math.pow(10, 位数);
    if (!Number.isFinite(倍率) || 倍率 === 0) {
      return 数值;
    }
    const 偏移: number = 正值 * 倍率 + 1e-12;
    const 整数部: number = Math.trunc(偏移);
    const 小数部: number = 偏移 - 整数部;
    舍入值 = (小数部 >= 0.5 ? 整数部 + 1 : 整数部) / 倍率;
  }

  const 结果: number = 为负 ? -舍入值 : 舍入值;
  return 结果 === 0 ? 0 : 结果;
}

/** 求次方 */
export function 求次方(底数: number, 指数: number): number {
  return Math.pow(底数, 指数);
}

/** 求平方根（负数返回 NaN） */
export function 求平方根(数值: number): number {
  if (数值 < 0) {
    return Number.NaN;
  }
  return Math.sqrt(数值);
}

/** 取随机数（闭区间 [最小值, 最大值] 内的整数，自动兼容反转边界） */
export function 取随机数(最小值: number = 0, 最大值: number = 2147483647): number {
  let 下界: number = Math.trunc(最小值);
  let 上界: number = Math.trunc(最大值);
  if (下界 > 上界) {
    const 临时: number = 下界;
    下界 = 上界;
    上界 = 临时;
  }
  if (下界 === 上界) {
    return 下界;
  }
  const 跨度: number = 上界 - 下界 + 1;
  return Math.floor(Math.random() * 跨度) + 下界;
}

/** 返回小于或等于指定小数的最大整数（与易镜 ERT / Android `EMath.取整` 一致，如 `-7.8 -> -8`） */
export function 取整(数值: number): number {
  if (!Number.isFinite(数值)) {
    return 0;
  }
  const 结果: number = Math.floor(校正浮点误差(数值));
  return 结果 === 0 ? 0 : 结果;
}

/** 向零截断取整（与易镜 ERT / Android `EMath.绝对取整` 一致，如 `-7.8 -> -7`） */
export function 绝对取整(数值: number): number {
  if (!Number.isFinite(数值)) {
    return 0;
  }
  const 结果: number = Math.trunc(校正浮点误差(数值));
  return 结果 === 0 ? 0 : 结果;
}

/** 将数值限制在 [最小值, 最大值] 闭区间内 */
export function 夹紧(数值: number, 最小值: number, 最大值: number): number {
  let 下界: number = 最小值;
  let 上界: number = 最大值;
  if (下界 > 上界) {
    const 临时: number = 下界;
    下界 = 上界;
    上界 = 临时;
  }
  if (数值 < 下界) {
    return 下界;
  }
  if (数值 > 上界) {
    return 上界;
  }
  return 数值;
}

/** 32位按位与 */
export function 位与(左值: number, 右值: number): number {
  return (左值 | 0) & (右值 | 0);
}

/** 32位按位或 */
export function 位或(左值: number, 右值: number): number {
  return (左值 | 0) | (右值 | 0);
}

/** 32位按位异或 */
export function 位异或(左值: number, 右值: number): number {
  return (左值 | 0) ^ (右值 | 0);
}

/** 32位按位取反 */
export function 位取反(数值: number): number {
  return ~(数值 | 0);
}

/** 将整数转换为无符号十六进制文本（如 `255 -> "FF"`，`-1 -> "FFFFFFFF"`） */
export function 取十六进制文本(数值: number, 大写: boolean = true, 最小宽度: number = 0): string {
  const 整数: number = Math.trunc(数值);
  let 文本: string = 整数 < 0 ? (整数 >>> 0).toString(16) : 整数.toString(16);
  if (大写) {
    文本 = 文本.toUpperCase();
  }
  const 宽度: number = Math.trunc(最小宽度);
  if (宽度 > 文本.length) {
    文本 = '0'.repeat(宽度 - 文本.length) + 文本;
  }
  return 文本;
}

/** 将数值转换为中文人民币金额大写（或简体）文本，与 Android `EMath.数值到金额` 语义 1:1 对齐 */
export function 数值到金额(金额: number, 是否简体: boolean = false): string {
  const 数字表: string[] = 是否简体 ? 简体数字表 : 大写数字表;
  const 为负: boolean = 金额 < 0;
  const 正值: number = 为负 ? -金额 : 金额;
  if (!Number.isFinite(正值)) {
    return '溢出';
  }

  const 放大值: number = 正值 * 100.0 + 1e-12;
  let 整数分: number = Math.trunc(放大值);
  if (放大值 - 整数分 >= 0.5) {
    整数分 += 1;
  }
  if (整数分 > 9.99999999999999e14) {
    return '溢出';
  }
  if (整数分 === 0) {
    return 数字表[0] + '元整';
  }

  const 元: number = Math.floor(整数分 / 100);
  const 角: number = Math.floor(整数分 / 10) % 10;
  const 分: number = 整数分 % 10;

  let 结果: string = 为负 ? '负' : '';
  if (元 > 0) {
    结果 += 整数到中文(元, 是否简体) + '元';
  }

  if (角 === 0 && 分 === 0) {
    结果 += '整';
  } else if (角 === 0 && 分 > 0) {
    if (元 > 0) {
      结果 += 数字表[0];
    }
    结果 += 数字表[分] + '分';
  } else if (角 > 0 && 分 === 0) {
    结果 += 数字表[角] + '角整';
  } else {
    结果 += 数字表[角] + '角' + 数字表[分] + '分';
  }
  return 结果;
}

/** 面向对象命名空间包装（与 Kotlin `object EMath` 1:1 对齐） */
export class EMath {
  static 取绝对值(数值: number): number {
    return 取绝对值(数值);
  }

  static 四舍五入(数值: number, 保留位数: number = 0): number {
    return 四舍五入(数值, 保留位数);
  }

  static 求次方(底数: number, 指数: number): number {
    return 求次方(底数, 指数);
  }

  static 求平方根(数值: number): number {
    return 求平方根(数值);
  }

  static 取随机数(最小值: number = 0, 最大值: number = 2147483647): number {
    return 取随机数(最小值, 最大值);
  }

  static 取整(数值: number): number {
    return 取整(数值);
  }

  static 绝对取整(数值: number): number {
    return 绝对取整(数值);
  }

  static 夹紧(数值: number, 最小值: number, 最大值: number): number {
    return 夹紧(数值, 最小值, 最大值);
  }

  static 位与(左值: number, 右值: number): number {
    return 位与(左值, 右值);
  }

  static 位或(左值: number, 右值: number): number {
    return 位或(左值, 右值);
  }

  static 位异或(左值: number, 右值: number): number {
    return 位异或(左值, 右值);
  }

  static 位取反(数值: number): number {
    return 位取反(数值);
  }

  static 取十六进制文本(数值: number, 大写: boolean = true, 最小宽度: number = 0): string {
    return 取十六进制文本(数值, 大写, 最小宽度);
  }

  static 数值到金额(金额: number, 是否简体: boolean = false): string {
    return 数值到金额(金额, 是否简体);
  }
}
