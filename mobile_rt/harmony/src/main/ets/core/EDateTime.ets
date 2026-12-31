/**
 * OpenEasy HarmonyOS Core Runtime — 日期与时间模块 (EDateTime)
 *
 * 1:1 API-isomorphic to Android `:core` `EDateTime`.
 * - `取现行时间戳()` returns Unix seconds.
 * - `取现行毫秒时间戳()` and all arithmetic/formatting APIs use Unix milliseconds.
 * - `取时间间隔秒(时间1毫秒, 时间2毫秒)` returns `Math.trunc((时间1毫秒 - 时间2毫秒) / 1000)`.
 * - `取星期几()` returns ISO-8601 weekday: 1 = Monday .. 7 = Sunday.
 */

const 毫秒每小时: number = 3600000;

function 补零(值: number, 宽度: number): string {
  const 文本: string = Math.trunc(Math.abs(值)).toString();
  if (文本.length >= 宽度) {
    return 文本;
  }
  return '0'.repeat(宽度 - 文本.length) + 文本;
}

function 构造本地时间(
  年: number,
  月: number,
  日: number,
  时: number,
  分: number,
  秒: number,
  毫秒: number
): number | undefined {
  if (月 < 1 || 月 > 12 || 日 < 1 || 日 > 31 || 时 < 0 || 时 > 23 || 分 < 0 || 分 > 59 || 秒 < 0 || 秒 > 59) {
    return undefined;
  }
  const 日期: Date = new Date(年, 月 - 1, 日, 时, 分, 秒, 毫秒);
  if (日期.getFullYear() !== 年 || 日期.getMonth() !== 月 - 1 || 日期.getDate() !== 日) {
    return undefined;
  }
  return 日期.getTime();
}

/** 取现行 Unix 秒级时间戳 */
export function 取现行时间戳(): number {
  return Math.floor(Date.now() / 1000);
}

/** 取现行 Unix 毫秒级时间戳 */
export function 取现行毫秒时间戳(): number {
  return Date.now();
}

/** 将毫秒时间戳格式化为文本（默认 "yyyy-MM-dd HH:mm:ss"） */
export function 时间到文本(毫秒时间戳: number, 格式: string = 'yyyy-MM-dd HH:mm:ss'): string {
  const 日期: Date = new Date(毫秒时间戳);
  if (Number.isNaN(日期.getTime())) {
    return '';
  }

  const 年: string = 补零(日期.getFullYear(), 4);
  const 月: string = 补零(日期.getMonth() + 1, 2);
  const 日: string = 补零(日期.getDate(), 2);
  const 时: string = 补零(日期.getHours(), 2);
  const 分: string = 补零(日期.getMinutes(), 2);
  const 秒: string = 补零(日期.getSeconds(), 2);
  const 毫秒: string = 补零(日期.getMilliseconds(), 3);

  return 格式
    .replace(/yyyy|YYYY/g, 年)
    .replace(/MM/g, 月)
    .replace(/dd|DD/g, 日)
    .replace(/HH/g, 时)
    .replace(/mm/g, 分)
    .replace(/ss/g, 秒)
    .replace(/SSS/g, 毫秒);
}

/** 安全解析日期时间文本为 Unix 毫秒时间戳；格式不合法时返回 undefined */
export function 文本到时间或空(时间文本: string): number | undefined {
  const 清洗: string = 时间文本.trim();
  if (清洗.length === 0) {
    return undefined;
  }

  // 显式带时区偏移或 Z 的 ISO-8601
  if (/[Zz]$|[+-]\d{2}:?\d{2}$/.test(清洗)) {
    const 毫秒值: number = Date.parse(清洗);
    return Number.isNaN(毫秒值) ? undefined : 毫秒值;
  }

  // 紧凑数字格式: yyyyMMddHHmmss / yyyyMMdd
  const 紧凑14: RegExpExecArray | null = /^(\d{4})(\d{2})(\d{2})(\d{2})(\d{2})(\d{2})$/.exec(清洗);
  if (紧凑14 !== null) {
    return 构造本地时间(
      parseInt(紧凑14[1], 10),
      parseInt(紧凑14[2], 10),
      parseInt(紧凑14[3], 10),
      parseInt(紧凑14[4], 10),
      parseInt(紧凑14[5], 10),
      parseInt(紧凑14[6], 10),
      0
    );
  }
  const 紧凑8: RegExpExecArray | null = /^(\d{4})(\d{2})(\d{2})$/.exec(清洗);
  if (紧凑8 !== null) {
    return 构造本地时间(
      parseInt(紧凑8[1], 10),
      parseInt(紧凑8[2], 10),
      parseInt(紧凑8[3], 10),
      0,
      0,
      0,
      0
    );
  }

  // 常见分隔及中文格式: yyyy-MM-dd[ HH:mm[:ss[.SSS]]] / yyyy/MM/dd / yyyy年M月d日[H时m分s秒]
  const 通用正则: RegExp =
    /^(\d{4})[-/年](\d{1,2})[-/月](\d{1,2})日?(?:[T\s]*(\d{1,2})[:时](\d{1,2})(?:[:分](\d{1,2})秒?(?:\.(\d{1,3}))?)?)?$/;
  const 匹配: RegExpExecArray | null = 通用正则.exec(清洗);
  if (匹配 !== null) {
    const 年: number = parseInt(匹配[1], 10);
    const 月: number = parseInt(匹配[2], 10);
    const 日: number = parseInt(匹配[3], 10);
    const 时: number = 匹配[4] !== undefined ? parseInt(匹配[4], 10) : 0;
    const 分: number = 匹配[5] !== undefined ? parseInt(匹配[5], 10) : 0;
    const 秒: number = 匹配[6] !== undefined ? parseInt(匹配[6], 10) : 0;
    let 毫秒: number = 0;
    if (匹配[7] !== undefined) {
      毫秒 = parseInt((匹配[7] + '000').slice(0, 3), 10);
    }
    return 构造本地时间(年, 月, 日, 时, 分, 秒, 毫秒);
  }

  return undefined;
}

/** 将日期时间文本解析为 Unix 毫秒时间戳（解析失败抛出 Error，与 Android `EDateTime.文本到时间` 对齐） */
export function 文本到时间(时间文本: string): number {
  const 结果: number | undefined = 文本到时间或空(时间文本);
  if (结果 === undefined) {
    throw new Error(`无法解析时间文本: "${时间文本}"`);
  }
  return 结果;
}

/** 在指定毫秒时间戳上增减自然日天数（支持负数，夏令时安全） */
export function 增减天数(毫秒时间戳: number, 天数: number): number {
  const 日期: Date = new Date(毫秒时间戳);
  日期.setDate(日期.getDate() + Math.trunc(天数));
  return 日期.getTime();
}

/** 在指定毫秒时间戳上增减小时数（支持负数） */
export function 增减小时(毫秒时间戳: number, 小时数: number): number {
  return 毫秒时间戳 + Math.trunc(小时数) * 毫秒每小时;
}

/** 计算 `时间1毫秒 - 时间2毫秒` 之间相差的整秒数（向零截断，对齐 Android `EDateTime.取时间间隔秒`） */
export function 取时间间隔秒(时间1毫秒: number, 时间2毫秒: number): number {
  const 差值: number = Math.trunc((时间1毫秒 - 时间2毫秒) / 1000);
  return 差值 === 0 ? 0 : 差值;
}

/** 取星期几（ISO-8601 规范：1=星期一, 2=星期二, ..., 6=星期六, 7=星期日） */
export function 取星期几(毫秒时间戳: number): number {
  const 星期: number = new Date(毫秒时间戳).getDay();
  return 星期 === 0 ? 7 : 星期;
}

/** 判断两个毫秒时间戳是否处于本地同一自然日 */
export function 是否同一天(时间1毫秒: number, 时间2毫秒: number): boolean {
  const a: Date = new Date(时间1毫秒);
  const b: Date = new Date(时间2毫秒);
  return (
    a.getFullYear() === b.getFullYear() &&
    a.getMonth() === b.getMonth() &&
    a.getDate() === b.getDate()
  );
}

/** 面向对象命名空间包装（与 Kotlin `object EDateTime` 1:1 对齐） */
export class EDateTime {
  static 取现行时间戳(): number {
    return 取现行时间戳();
  }

  static 取现行毫秒时间戳(): number {
    return 取现行毫秒时间戳();
  }

  static 时间到文本(毫秒时间戳: number, 格式: string = 'yyyy-MM-dd HH:mm:ss'): string {
    return 时间到文本(毫秒时间戳, 格式);
  }

  static 文本到时间(时间文本: string): number {
    return 文本到时间(时间文本);
  }

  static 文本到时间或空(时间文本: string): number | undefined {
    return 文本到时间或空(时间文本);
  }

  static 增减天数(毫秒时间戳: number, 天数: number): number {
    return 增减天数(毫秒时间戳, 天数);
  }

  static 增减小时(毫秒时间戳: number, 小时数: number): number {
    return 增减小时(毫秒时间戳, 小时数);
  }

  static 取时间间隔秒(时间1毫秒: number, 时间2毫秒: number): number {
    return 取时间间隔秒(时间1毫秒, 时间2毫秒);
  }

  static 取星期几(毫秒时间戳: number): number {
    return 取星期几(毫秒时间戳);
  }

  static 是否同一天(时间1毫秒: number, 时间2毫秒: number): boolean {
    return 是否同一天(时间1毫秒, 时间2毫秒);
  }
}
