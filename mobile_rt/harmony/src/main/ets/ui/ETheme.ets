/**
 * OpenEasy HarmonyOS ArkUI Design System — Pulsr Liquid Glass 主题系统 (ETheme)
 *
 * 1:1 API & hex-token isomorphic to Android `:ui` `ETheme.kt`:
 * - Warm Porcelain Alabaster Light (`#F2F1EE`, default)
 * - True Warm Carbon Dark (`#0E0E10`)
 * - HarmonyOS API 12+ `@ObservedV2` / `@Trace` + `AppStorageV2` reactive theme controller.
 */

import { AppStorageV2 } from '@kit.ArkUI';

/**
 * OpenEasy Pulsr Liquid Glass 主题色板（全部色值采用 ArkUI `#AARRGGBB` 十六进制格式，与 Android 逐字节对齐）
 */
export interface E主题色板 {
  readonly isDark: boolean;
  readonly BgCanvas: string;
  readonly BgCanvasTopGlow: string;
  readonly BgSurface: string;
  readonly BgSurfaceElevated: string;
  readonly BgSurfaceSoft: string;
  readonly BorderSubtle: string;
  readonly BorderHighlight: string;
  readonly GlassRimTop: string;
  readonly GlassRimBottom: string;
  readonly InsightSurface: string;
  readonly InsightBorder: string;
  readonly InsightInk: string;
  readonly InsightSecondary: string;
  readonly ActionPrimaryBg: string;
  readonly ActionPrimaryFg: string;
  readonly ActionPrimarySub: string;
  readonly TextPrimary: string;
  readonly TextSecondary: string;
  readonly TextMuted: string;
  readonly Emerald: string;
  readonly EmeraldBright: string;
  readonly EmeraldContainer: string;
  readonly Cyan: string;
  readonly CyanBright: string;
  readonly CyanContainer: string;
  readonly Amber: string;
  readonly AmberBright: string;
  readonly AmberContainer: string;
  readonly Rose: string;
  readonly RoseBright: string;
  readonly RoseContainer: string;
  readonly Violet: string;
  readonly VioletContainer: string;
  readonly RingTrack: string;
  readonly Scrim: string;
  readonly DockBg: string;
  readonly DockActivePill: string;
  readonly IllustBgTop: string;
  readonly IllustBgBottom: string;
  readonly IllustBody: string;
  readonly IllustGuide: string;
}

/** 英文跨平台别名（对齐 Android `ELabPalette`） */
export type ELabPalette = E主题色板;

/** Warm Porcelain Light 浅瓷白色板（`#F2F1EE`，默认浅色主题） */
export const E浅瓷白主题: E主题色板 = {
  isDark: false,
  BgCanvas: '#FFF2F1EE',
  BgCanvasTopGlow: '#FFFAF9F6',
  BgSurface: '#EBFFFFFF',
  BgSurfaceElevated: '#FFECEAE5',
  BgSurfaceSoft: '#FFE3E0DA',
  BorderSubtle: '#14000000',
  BorderHighlight: '#24000000',
  GlassRimTop: '#FFFFFFFF',
  GlassRimBottom: '#14000000',
  InsightSurface: '#FFEBE2CE',
  InsightBorder: '#FFDCCDA8',
  InsightInk: '#FF282217',
  InsightSecondary: '#FF5D5340',
  ActionPrimaryBg: '#FF161618',
  ActionPrimaryFg: '#FFFAF9F7',
  ActionPrimarySub: '#B8FAF9F7',
  TextPrimary: '#FF141416',
  TextSecondary: '#FF66645F',
  TextMuted: '#FF96938D',
  Emerald: '#FF1D9664',
  EmeraldBright: '#FF167F53',
  EmeraldContainer: '#1D1D9664',
  Cyan: '#FF2C72B8',
  CyanBright: '#FF225E9B',
  CyanContainer: '#1B2C72B8',
  Amber: '#FFC47A18',
  AmberBright: '#FFA6620D',
  AmberContainer: '#20C47A18',
  Rose: '#FFC8493F',
  RoseBright: '#FFB03A31',
  RoseContainer: '#1CC8493F',
  Violet: '#FF6C5BD0',
  VioletContainer: '#1B6C5BD0',
  RingTrack: '#18141416',
  Scrim: '#66141416',
  DockBg: '#EFFFFFFF',
  DockActivePill: '#FFECEAE5',
  IllustBgTop: '#FFF6F5F2',
  IllustBgBottom: '#FFECEAE4',
  IllustBody: '#FF1E1E22',
  IllustGuide: '#FFCBC8C0'
};

/** 英文别名（对齐 Android `LightPorcelainPalette`） */
export const LightPorcelainPalette: ELabPalette = E浅瓷白主题;

/** True Warm Carbon Dark 暖炭黑色板（`#0E0E10`，深色主题） */
export const E暖炭黑主题: E主题色板 = {
  isDark: true,
  BgCanvas: '#FF0E0E10',
  BgCanvasTopGlow: '#FF18181B',
  BgSurface: '#E618181B',
  BgSurfaceElevated: '#FF222226',
  BgSurfaceSoft: '#FF2C2C31',
  BorderSubtle: '#18FFFFFF',
  BorderHighlight: '#2EFFFFFF',
  GlassRimTop: '#2CFFFFFF',
  GlassRimBottom: '#0AFFFFFF',
  InsightSurface: '#FF3A3323',
  InsightBorder: '#FF554B34',
  InsightInk: '#FFF4EDDE',
  InsightSecondary: '#FFC8BD9E',
  ActionPrimaryBg: '#FFF4F3EF',
  ActionPrimaryFg: '#FF121214',
  ActionPrimarySub: '#B8121214',
  TextPrimary: '#FFF4F3EF',
  TextSecondary: '#FF9E9C96',
  TextMuted: '#FF6B6963',
  Emerald: '#FF34C284',
  EmeraldBright: '#FF4ED69B',
  EmeraldContainer: '#2434C284',
  Cyan: '#FF569BE0',
  CyanBright: '#FF74B2EE',
  CyanContainer: '#22569BE0',
  Amber: '#FFE0A042',
  AmberBright: '#FFEDB45F',
  AmberContainer: '#26E0A042',
  Rose: '#FFE0645B',
  RoseBright: '#FFED7E76',
  RoseContainer: '#26E0645B',
  Violet: '#FF9586E8',
  VioletContainer: '#249586E8',
  RingTrack: '#22FFFFFF',
  Scrim: '#99060608',
  DockBg: '#EE18181C',
  DockActivePill: '#FF29292E',
  IllustBgTop: '#FF1F1F23',
  IllustBgBottom: '#FF151518',
  IllustBody: '#FFECEBE6',
  IllustGuide: '#FF3B3B42'
};

/** 英文别名（对齐 Android `DarkCarbonPalette`） */
export const DarkCarbonPalette: ELabPalette = E暖炭黑主题;

/** `AppStorageV2` 全局主题状态存储键 */
export const E主题存储键: string = 'openeasy_theme_controller';

/**
 * HarmonyOS API 12+ 状态管理 V2 主题控制器（`@ObservedV2` + `@Trace` + `AppStorageV2`）
 *
 * 在 `@ComponentV2` 中可直接通过 `AppStorageV2.connect(E主题控制器, E主题存储键, () => new E主题控制器())`
 * 获得自动响应式主题切换；在 `@Component` (V1) 中亦可调用 `订阅变更` 或直接传入 `色板` 属性。
 */
@ObservedV2
export class E主题控制器 {
  @Trace 深色模式: boolean = false;
  @Trace 色板: E主题色板 = E浅瓷白主题;

  private 监听者列表: Array<(色板: E主题色板) => void> = [];

  /** 设置深色/浅色主题模式 */
  置深色模式(启用深色: boolean): void {
    if (this.深色模式 === 启用深色) {
      return;
    }
    this.深色模式 = 启用深色;
    this.色板 = 启用深色 ? E暖炭黑主题 : E浅瓷白主题;
    const 快照: Array<(色板: E主题色板) => void> = this.监听者列表.slice(0);
    for (let i: number = 0; i < 快照.length; i++) {
      快照[i](this.色板);
    }
  }

  /** 切换浅瓷白 / 暖炭黑主题 */
  切换深色模式(): boolean {
    this.置深色模式(!this.深色模式);
    return this.深色模式;
  }

  /** 订阅主题切换（返回退订函数，兼容 ArkUI V1 `@Component` 联动） */
  订阅变更(回调: (色板: E主题色板) => void): () => void {
    this.监听者列表.push(回调);
    return (): void => {
      const idx: number = this.监听者列表.indexOf(回调);
      if (idx !== -1) {
        this.监听者列表.splice(idx, 1);
      }
    };
  }
}

let 本地主题控制器实例: E主题控制器 | undefined = undefined;

/**
 * 获取或连接 `AppStorageV2` 托管的全局 `E主题控制器` 单例
 */
export function 取全局主题控制器(): E主题控制器 {
  try {
    const connected: E主题控制器 | undefined = AppStorageV2.connect(
      E主题控制器,
      E主题存储键,
      (): E主题控制器 => new E主题控制器()
    );
    if (connected !== undefined) {
      本地主题控制器实例 = connected;
      return connected;
    }
  } catch (_err) {
    // 非 UI 上下文或预览环境回退到内存单例
  }
  if (本地主题控制器实例 === undefined) {
    本地主题控制器实例 = new E主题控制器();
  }
  return 本地主题控制器实例;
}

/** 读取当前激活主题色板 */
export function 取当前主题色板(): E主题色板 {
  return 取全局主题控制器().色板;
}

/** 根据 0..100 综合分值返回临床语义强调色（与 Android `eScoreAccentColor` 1:1 对齐） */
export function eScoreAccentColor(score: number, palette: E主题色板 = 取当前主题色板()): string {
  if (score >= 85) {
    return palette.Emerald;
  }
  if (score >= 72) {
    return palette.Amber;
  }
  return palette.Rose;
}

/**
 * 将 ArkUI `#AARRGGBB` 或 `#RRGGBB` 色值转换为 Canvas 2D 兼容的 `rgba(r, g, b, a)` 文本。
 * 避免 HTML5/ArkUI Canvas 将 8 位十六进制误解为 `#RRGGBBAA`。
 */
export function 颜色到CanvasRGBA(argbHex: string, 透明度覆盖?: number): string {
  const 清洗: string = argbHex.startsWith('#') ? argbHex.slice(1) : argbHex;
  let a: number = 1.0;
  let r: number = 0;
  let g: number = 0;
  let b: number = 0;

  if (清洗.length === 8) {
    a = parseInt(清洗.slice(0, 2), 16) / 255.0;
    r = parseInt(清洗.slice(2, 4), 16);
    g = parseInt(清洗.slice(4, 6), 16);
    b = parseInt(清洗.slice(6, 8), 16);
  } else if (清洗.length === 6) {
    r = parseInt(清洗.slice(0, 2), 16);
    g = parseInt(清洗.slice(2, 4), 16);
    b = parseInt(清洗.slice(4, 6), 16);
  }

  const 最终透明: number =
    透明度覆盖 !== undefined
      ? Math.max(0, Math.min(1, 透明度覆盖))
      : Math.max(0, Math.min(1, a));
  return `rgba(${r}, ${g}, ${b}, ${最终透明.toFixed(3)})`;
}

/** 生成与 Android `eCanvasBrush` 对齐的顶光纵向渐变色停靠点 */
export function 取画布渐变色停(palette: E主题色板 = 取当前主题色板()): Array<[ResourceColor, number]> {
  return [
    [palette.BgCanvasTopGlow, 0.0],
    [palette.BgCanvas, 0.35],
    [palette.BgCanvas, 1.0]
  ];
}
