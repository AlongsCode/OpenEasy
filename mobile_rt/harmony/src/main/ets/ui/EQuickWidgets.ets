/**
 * OpenEasy HarmonyOS ArkUI Components — 快捷交互微件组 (EQuickWidgets)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `EQuickInteractions.kt`:
 * - `EFloatingGlassDock` / `E底部悬浮玻璃导航栏` (999vp liquid glass capsule bottom dock)
 * - `EStaggeredQuickFab` / `E逐层上浮悬浮菜单` (monochrome `+ -> ×` FAB with ArkUI spring curve)
 * - `EHoldToConfirmDial` / `E长按确认表盘` (24-tick Swiss-watch-crown hold-to-confirm dial)
 */

import { curves } from '@kit.ArkUI';
import { ESystem } from '../core/ESystem';
import { E主题色板, 取当前主题色板, 颜色到CanvasRGBA } from './ETheme';

/** 底部悬浮玻璃导航栏项目描述符（1:1 对齐 Android `EDockItem`） */
export interface EDockItem {
  标题: string;
  图标字符: string;
  图标资源?: Resource;
}

/** 中文类型别名 */
export type E导航项 = EDockItem;

/** 逐层上浮悬浮菜单项目描述符（1:1 对齐 Android `EQuickFabItem`） */
export interface EQuickFabItem {
  标题: string;
  图标字符: string;
  图标资源?: Resource;
  高亮?: boolean;
  点击: () => void;
}

/** 中文类型别名 */
export type E快捷菜单项 = EQuickFabItem;

/**
 * Pulsr 风格悬浮液态玻璃胶囊底部导航栏（1:1 对齐 Android `EFloatingGlassDock` / `E底部悬浮玻璃导航栏`）
 */
@Component
export struct EFloatingGlassDock {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 项目列表: EDockItem[] = [];
  @Prop 当前索引: number = 0;
  选中回调?: (索引: number) => void;

  build(): void {
    Row() {
      Row() {
        ForEach(this.项目列表, (项目: EDockItem, 索引: number) => {
          Column({ space: 2 }) {
            if (项目.图标资源 !== undefined) {
              Image(项目.图标资源)
                .width(21)
                .height(21)
                .fillColor(索引 === this.当前索引 ? this.主题.TextPrimary : this.主题.TextMuted)
            } else {
              Text(项目.图标字符)
                .fontSize(18)
                .fontColor(索引 === this.当前索引 ? this.主题.TextPrimary : this.主题.TextMuted)
            }
            Text(项目.标题)
              .fontSize(10.5)
              .fontWeight(索引 === this.当前索引 ? FontWeight.Bold : FontWeight.Medium)
              .fontColor(索引 === this.当前索引 ? this.主题.TextPrimary : this.主题.TextMuted)
              .maxLines(1)
          }
          .layoutWeight(1)
          .padding({ top: 8, bottom: 8 })
          .borderRadius(999)
          .backgroundColor(索引 === this.当前索引 ? this.主题.DockActivePill : '#00000000')
          .animation({
            curve: curves.springMotion(0.36, 0.84)
          })
          .justifyContent(FlexAlign.Center)
          .alignItems(HorizontalAlign.Center)
          .onClick(() => {
            if (this.选中回调 !== undefined) {
              this.选中回调(索引);
            }
          })
        }, (项目: EDockItem, 索引: number): string => `${索引}_${项目.标题}`)
      }
      .width('100%')
      .padding({ left: 6, right: 6, top: 5, bottom: 5 })
      .backgroundColor(this.主题.DockBg)
      .backgroundBlurStyle(BlurStyle.Regular)
      .borderRadius(999)
      .border({
        width: 1,
        color: {
          top: this.主题.GlassRimTop,
          left: this.主题.BorderSubtle,
          right: this.主题.BorderSubtle,
          bottom: this.主题.GlassRimBottom
        }
      })
      .shadow({
        radius: this.主题.isDark ? 12 : 24,
        color: this.主题.isDark ? '#44000000' : '#24000000',
        offsetX: 0,
        offsetY: 6
      })
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 10, bottom: 10 })
  }
}

/** 中文别名组件（1:1 对齐 Android `E底部悬浮玻璃导航栏`） */
@Component
export struct E底部悬浮玻璃导航栏 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 项目列表: EDockItem[] = [];
  @Prop 当前索引: number = 0;
  选中回调?: (索引: number) => void;

  build(): void {
    EFloatingGlassDock({
      主题: this.主题,
      项目列表: this.项目列表,
      当前索引: this.当前索引,
      选中回调: this.选中回调
    })
  }
}

/**
 * 逐层上浮悬浮液态玻璃胶囊菜单（使用 ArkUI `curves.interpolatingSpring` 与 `curves.springMotion` 物理弹簧）
 *
 * 1:1 对齐 Android `EStaggeredQuickFab` / `E逐层上浮悬浮菜单`。
 */
@Component
export struct EStaggeredQuickFab {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 已展开: boolean = false;
  @Prop 菜单项列表: EQuickFabItem[] = [];
  @Prop 右边距: number = 18;
  @Prop 底边距: number = 14;
  切换回调?: () => void;
  关闭回调?: () => void;

  build(): void {
    Stack({ alignContent: Alignment.BottomEnd }) {
      // 展开时的半透明全屏遮罩
      if (this.已展开) {
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor(this.主题.Scrim)
          .transition(TransitionEffect.OPACITY.animation({ duration: 180, curve: Curve.EaseOut }))
          .onClick(() => {
            if (this.关闭回调 !== undefined) {
              this.关闭回调();
            }
          })
      }

      // 右下角逐层上浮菜单 + 圆形 FAB
      Column({ space: 10 }) {
        if (this.已展开) {
          ForEach(this.菜单项列表, (动作: EQuickFabItem, 索引: number) => {
            Row() {
              Text(动作.标题)
                .fontSize(13.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(动作.高亮 === true ? this.主题.ActionPrimaryFg : this.主题.TextPrimary)

              Row()
                .width(1)
                .height(15)
                .margin({ left: 12, right: 10 })
                .backgroundColor(
                  动作.高亮 === true
                    ? (this.主题.isDark ? '#38121214' : '#38FAF9F7')
                    : this.主题.BorderHighlight
                )

              if (动作.图标资源 !== undefined) {
                Image(动作.图标资源)
                  .width(18)
                  .height(18)
                  .fillColor(动作.高亮 === true ? this.主题.ActionPrimaryFg : this.主题.TextPrimary)
              } else {
                Text(动作.图标字符)
                  .fontSize(16)
                  .fontColor(动作.高亮 === true ? this.主题.ActionPrimaryFg : this.主题.TextPrimary)
              }
            }
            .padding({ left: 18, right: 14, top: 11, bottom: 11 })
            .borderRadius(999)
            .backgroundColor(动作.高亮 === true ? this.主题.ActionPrimaryBg : this.主题.DockBg)
            .backgroundBlurStyle(动作.高亮 === true ? BlurStyle.NONE : BlurStyle.Thin)
            .border({
              width: 1,
              color: 动作.高亮 === true ? this.主题.BorderHighlight : this.主题.GlassRimTop
            })
            .shadow({
              radius: this.主题.isDark ? 14 : 18,
              color: '#28000000',
              offsetX: 0,
              offsetY: 4
            })
            .transition(
              TransitionEffect.OPACITY
                .combine(
                  TransitionEffect.translate({
                    y: 22 * (this.菜单项列表.length - 索引)
                  })
                )
                .combine(TransitionEffect.scale({ x: 0.88, y: 0.88 }))
                .animation({
                  delay: (this.菜单项列表.length - 1 - 索引) * 45,
                  curve: curves.interpolatingSpring(0, 1, 420, 28)
                })
            )
            .onClick(() => {
              ESystem.震动反馈(16);
              if (this.关闭回调 !== undefined) {
                this.关闭回调();
              }
              动作.点击();
            })
          }, (动作: EQuickFabItem, 索引: number): string => `${索引}_${动作.标题}`)
        }

        // 曜石黑 / 象牙白单色圆形主 FAB (`+ -> ×` 弹簧旋转 45°)
        Column() {
          Text('+')
            .fontSize(26)
            .fontWeight(FontWeight.Lighter)
            .fontColor(this.主题.ActionPrimaryFg)
            .rotate({ angle: this.已展开 ? 45 : 0 })
            .animation({
              curve: curves.springMotion(0.42, 0.65)
            })
        }
        .width(52)
        .height(52)
        .borderRadius(26)
        .backgroundColor(this.主题.ActionPrimaryBg)
        .border({
          width: 1,
          color: this.主题.isDark ? '#38FFFFFF' : '#58FFFFFF'
        })
        .shadow({
          radius: this.主题.isDark ? 16 : 22,
          color: '#36000000',
          offsetX: 0,
          offsetY: 6
        })
        .justifyContent(FlexAlign.Center)
        .alignItems(HorizontalAlign.Center)
        .onClick(() => {
          ESystem.震动反馈(24);
          if (this.切换回调 !== undefined) {
            this.切换回调();
          }
        })
      }
      .alignItems(HorizontalAlign.End)
      .margin({ right: this.右边距, bottom: this.底边距 })
    }
    .width('100%')
    .height('100%')
    .hitTestBehavior(this.已展开 ? HitTestMode.Default : HitTestMode.Transparent)
  }
}

/** 中文别名组件（1:1 对齐 Android `E逐层上浮悬浮菜单`） */
@Component
export struct E逐层上浮悬浮菜单 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 已展开: boolean = false;
  @Prop 菜单项列表: EQuickFabItem[] = [];
  @Prop 右边距: number = 18;
  @Prop 底边距: number = 14;
  切换回调?: () => void;
  关闭回调?: () => void;

  build(): void {
    EStaggeredQuickFab({
      主题: this.主题,
      已展开: this.已展开,
      菜单项列表: this.菜单项列表,
      右边距: this.右边距,
      底边距: this.底边距,
      切换回调: this.切换回调,
      关闭回调: this.关闭回调
    })
  }
}

/**
 * 瑞士腕表表冠风格 24 刻度径向长按确认表盘（1:1 对齐 Android `EHoldToConfirmDial` / `E长按确认表盘`）
 */
@Component
export struct EHoldToConfirmDial {
  @Prop @Watch('重绘表盘') 主题: E主题色板 = 取当前主题色板();
  @Prop 标签: string = '长按确认';
  @Prop 已确认标签: string = '已确认';
  @Prop 尺寸: number = 66;
  @Prop 长按毫秒: number = 720;
  @Prop 强调色: string = '';
  @Prop 图标字符: string = '✓';
  确认回调?: () => void;

  @State private 已确认: boolean = false;
  private 进度: number = 0;
  private readonly 渲染设置: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly 画布上下文: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.渲染设置);
  private 画布就绪: boolean = false;
  private 动画定时器: number = -1;

  aboutToDisappear(): void {
    this.停止定时器();
  }

  private 停止定时器(): void {
    if (this.动画定时器 !== -1) {
      clearInterval(this.动画定时器);
      this.动画定时器 = -1;
    }
  }

  private 解析强调色(): string {
    return this.强调色.length > 0 ? this.强调色 : this.主题.Emerald;
  }

  private 开始充能(): void {
    this.停止定时器();
    this.已确认 = false;
    if (this.进度 >= 0.99) {
      this.进度 = 0;
    }
    const 时长: number = Math.max(120, Math.trunc(this.长按毫秒));
    const 步长: number = 16.0 / 时长;

    this.动画定时器 = setInterval(() => {
      this.进度 = Math.min(1.0, this.进度 + 步长);
      this.重绘表盘();
      if (this.进度 >= 0.995) {
        this.进度 = 1.0;
        this.已确认 = true;
        this.停止定时器();
        this.重绘表盘();
        ESystem.震动反馈(35);
        if (this.确认回调 !== undefined) {
          this.确认回调();
        }
      }
    }, 16);
  }

  private 回弹归零(): void {
    if (this.已确认) {
      return;
    }
    this.停止定时器();
    this.动画定时器 = setInterval(() => {
      this.进度 = Math.max(0, this.进度 - 0.08);
      this.重绘表盘();
      if (this.进度 <= 0.001) {
        this.进度 = 0;
        this.停止定时器();
        this.重绘表盘();
      }
    }, 16);
  }

  private 重绘表盘(): void {
    if (!this.画布就绪) {
      return;
    }
    const ctx: CanvasRenderingContext2D = this.画布上下文;
    const w: number = ctx.width;
    const h: number = ctx.height;
    if (w <= 0 || h <= 0) {
      return;
    }
    ctx.clearRect(0, 0, w, h);

    const cx: number = w * 0.5;
    const cy: number = h * 0.5;
    const outerR: number = Math.min(w, h) * 0.5 - 2.0;
    const ringR: number = outerR - 5.0;
    const accentHex: string = this.解析强调色();
    const progress: number = this.进度;

    // 1. 24 根腕表径向表冠刻度（每 6 格为主刻度）
    const tickCount: number = 24;
    ctx.lineCap = 'round';
    for (let i: number = 0; i < tickCount; i++) {
      const deg: number = -90.0 + i * (360.0 / tickCount);
      const rad: number = (deg * Math.PI) / 180.0;
      const active: boolean = i / tickCount <= progress && progress > 0.01;
      const isMajor: boolean = i % 6 === 0;
      const innerR: number = outerR - (isMajor ? 4.0 : 2.5);

      ctx.strokeStyle = active
        ? 颜色到CanvasRGBA(accentHex, 1.0)
        : 颜色到CanvasRGBA(this.主题.TextMuted, 0.45);
      ctx.lineWidth = isMajor ? 1.6 : 1.1;
      ctx.beginPath();
      ctx.moveTo(cx + Math.cos(rad) * innerR, cy + Math.sin(rad) * innerR);
      ctx.lineTo(cx + Math.cos(rad) * outerR, cy + Math.sin(rad) * outerR);
      ctx.stroke();
    }

    // 2. 表盘内环底轨与实时扫过进度弧
    ctx.lineWidth = 3.2;
    ctx.strokeStyle = 颜色到CanvasRGBA(this.主题.RingTrack);
    ctx.beginPath();
    ctx.arc(cx, cy, ringR, 0, Math.PI * 2.0, false);
    ctx.stroke();

    if (progress > 0.01) {
      const startRad: number = -Math.PI * 0.5;
      ctx.strokeStyle = 颜色到CanvasRGBA(accentHex, 1.0);
      ctx.beginPath();
      ctx.arc(cx, cy, ringR, startRad, startRad + Math.PI * 2.0 * progress, false);
      ctx.stroke();
    }

    // 3. 中心触控圆盘
    ctx.fillStyle = this.已确认
      ? 颜色到CanvasRGBA(accentHex, 1.0)
      : 颜色到CanvasRGBA(this.主题.BgSurfaceElevated, 1.0);
    ctx.beginPath();
    ctx.arc(cx, cy, Math.max(4, ringR - 4.0), 0, Math.PI * 2.0, false);
    ctx.fill();
  }

  build(): void {
    Column({ space: 3 }) {
      Stack({ alignContent: Alignment.Center }) {
        Canvas(this.画布上下文)
          .width(this.尺寸)
          .height(this.尺寸)
          .onReady(() => {
            this.画布就绪 = true;
            this.重绘表盘();
          })

        Text(this.图标字符)
          .fontSize(20)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.已确认 ? '#FFFFFFFF' : this.解析强调色())
      }
      .width(this.尺寸)
      .height(this.尺寸)
      .scale({ x: this.已确认 ? 1.04 : 1.0, y: this.已确认 ? 1.04 : 1.0 })
      .animation({ curve: curves.springMotion(0.35, 0.7) })
      .onTouch((event: TouchEvent) => {
        if (event.type === TouchType.Down) {
          this.开始充能();
        } else if (event.type === TouchType.Up || event.type === TouchType.Cancel) {
          this.回弹归零();
        }
      })

      Text(this.已确认 ? this.已确认标签 : this.标签)
        .fontSize(10)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.已确认 ? this.解析强调色() : this.主题.TextMuted)
    }
    .alignItems(HorizontalAlign.Center)
  }
}

/** 中文别名组件（1:1 对齐 Android `E长按确认表盘`） */
@Component
export struct E长按确认表盘 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 标签: string = '长按确认';
  @Prop 已确认标签: string = '已确认';
  @Prop 尺寸: number = 66;
  @Prop 长按毫秒: number = 720;
  @Prop 强调色: string = '';
  @Prop 图标字符: string = '✓';
  确认回调?: () => void;

  build(): void {
    EHoldToConfirmDial({
      主题: this.主题,
      标签: this.标签,
      已确认标签: this.已确认标签,
      尺寸: this.尺寸,
      长按毫秒: this.长按毫秒,
      强调色: this.强调色,
      图标字符: this.图标字符,
      确认回调: this.确认回调
    })
  }
}
