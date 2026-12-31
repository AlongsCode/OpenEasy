/**
 * OpenEasy HarmonyOS Standard Library — 媒体与图片几何工具模块 (EMedia)
 *
 * 1:1 API-isomorphic to Android `:stdlib` `E图片信息` & `E图片工具`.
 * Pure strict ArkTS (zero `any` / `unknown` / `var` / `for..in`).
 */

/** 图片基础元数据（1:1 对齐 Android `E图片信息`） */
export interface E图片信息 {
  宽度: number;
  高度: number;
  字节大小: number;
  格式: string;
}

/**
 * 图片采样缩放、等比尺寸计算与文件头探测工具集（1:1 对齐 Android `E图片工具`）
 */
export class E图片工具 {
  /**
   * 计算 2 的整数次幂下采样倍率（对应 Android `BitmapFactory.Options.inSampleSize`）。
   * 保证下采样后的最长边不超过 `最大边长`；非法入参安全返回 `1`。
   */
  static 计算缩放采样率(原宽: number, 原高: number, 最大边长: number): number {
    if (
      !Number.isFinite(原宽) ||
      !Number.isFinite(原高) ||
      !Number.isFinite(最大边长) ||
      原宽 <= 0 ||
      原高 <= 0 ||
      最大边长 <= 0
    ) {
      return 1;
    }
    const 原始长边: number = Math.max(Math.trunc(原宽), Math.trunc(原高));
    const 目标最大边: number = Math.max(1, Math.trunc(最大边长));
    let 采样率: number = 1;
    while (Math.floor(原始长边 / 采样率) > 目标最大边 && 采样率 <= 1073741824) {
      采样率 *= 2;
    }
    return 采样率;
  }

  /**
   * 按 `最大边长` 等比计算目标图片尺寸（不放大原图；非法入参返回 0×0）。
   */
  static 计算等比尺寸(原宽: number, 原高: number, 最大边长: number): E图片信息 {
    if (!Number.isFinite(原宽) || !Number.isFinite(原高) || 原宽 <= 0 || 原高 <= 0) {
      return {
        宽度: 0,
        高度: 0,
        字节大小: 0,
        格式: ''
      };
    }

    const 安全宽: number = Math.max(1, Math.round(原宽));
    const 安全高: number = Math.max(1, Math.round(原高));
    const 当前长边: number = Math.max(安全宽, 安全高);

    if (!Number.isFinite(最大边长) || 最大边长 <= 0 || 当前长边 <= 最大边长) {
      return {
        宽度: 安全宽,
        高度: 安全高,
        字节大小: 0,
        格式: ''
      };
    }

    const 缩放比: number = 最大边长 / 当前长边;
    return {
      宽度: Math.max(1, Math.round(安全宽 * 缩放比)),
      高度: Math.max(1, Math.round(安全高 * 缩放比)),
      字节大小: 0,
      格式: ''
    };
  }

  /** 通过魔数探测常见图片格式（`PNG` / `JPEG` / `GIF` / `WEBP` / `BMP` / `UNKNOWN`） */
  static 识别图片格式(字节集: Uint8Array): string {
    if (
      字节集.length >= 8 &&
      字节集[0] === 0x89 &&
      字节集[1] === 0x50 &&
      字节集[2] === 0x4e &&
      字节集[3] === 0x47
    ) {
      return 'PNG';
    }
    if (字节集.length >= 3 && 字节集[0] === 0xff && 字节集[1] === 0xd8 && 字节集[2] === 0xff) {
      return 'JPEG';
    }
    if (
      字节集.length >= 6 &&
      字节集[0] === 0x47 &&
      字节集[1] === 0x49 &&
      字节集[2] === 0x46 &&
      字节集[3] === 0x38
    ) {
      return 'GIF';
    }
    if (
      字节集.length >= 12 &&
      字节集[0] === 0x52 &&
      字节集[1] === 0x49 &&
      字节集[2] === 0x46 &&
      字节集[3] === 0x46 &&
      字节集[8] === 0x57 &&
      字节集[9] === 0x45 &&
      字节集[10] === 0x42 &&
      字节集[11] === 0x50
    ) {
      return 'WEBP';
    }
    if (字节集.length >= 2 && 字节集[0] === 0x42 && 字节集[1] === 0x4d) {
      return 'BMP';
    }
    return 'UNKNOWN';
  }

  /** 纯 ArkTS 解析常见图片字节集头信息（支持 PNG / GIF / BMP / JPEG 尺寸探测） */
  static 解析图片头信息(字节集: Uint8Array): E图片信息 {
    const 格式: string = E图片工具.识别图片格式(字节集);
    let 宽度: number = 0;
    let 高度: number = 0;

    if (格式 === 'PNG' && 字节集.length >= 24) {
      宽度 =
        ((字节集[16] << 24) | (字节集[17] << 16) | (字节集[18] << 8) | 字节集[19]) >>> 0;
      高度 =
        ((字节集[20] << 24) | (字节集[21] << 16) | (字节集[22] << 8) | 字节集[23]) >>> 0;
    } else if (格式 === 'GIF' && 字节集.length >= 10) {
      宽度 = 字节集[6] | (字节集[7] << 8);
      高度 = 字节集[8] | (字节集[9] << 8);
    } else if (格式 === 'BMP' && 字节集.length >= 26) {
      宽度 = 字节集[18] | (字节集[19] << 8) | (字节集[20] << 16) | (字节集[21] << 24);
      高度 = Math.abs(
        字节集[22] | (字节集[23] << 8) | (字节集[24] << 16) | (字节集[25] << 24)
      );
    } else if (格式 === 'JPEG') {
      let 偏移: number = 2;
      while (偏移 + 9 < 字节集.length) {
        if (字节集[偏移] !== 0xff) {
          偏移++;
          continue;
        }
        const 标记: number = 字节集[偏移 + 1];
        if (标记 === 0xc0 || 标记 === 0xc2) {
          高度 = (字节集[偏移 + 5] << 8) | 字节集[偏移 + 6];
          宽度 = (字节集[偏移 + 7] << 8) | 字节集[偏移 + 8];
          break;
        }
        const 段长: number = (字节集[偏移 + 2] << 8) | 字节集[偏移 + 3];
        if (段长 < 2) {
          break;
        }
        偏移 += 2 + 段长;
      }
    }

    return {
      宽度: 宽度,
      高度: 高度,
      字节大小: 字节集.length,
      格式: 格式
    };
  }
}
