/**
 * OpenEasy HarmonyOS ArkUI Components — 临床三色区间进度条 (EClinicalRangeBar)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `E临床三色条` / `EClinicalRangeBar`.
 * Uses ArkUI Canvas 2D to draw the 3-zone clinical threshold gradient bar with
 * luminous 3-layer marker dot and bottom threshold labels.
 */

import { E主题色板, 取当前主题色板, 颜色到CanvasRGBA } from './ETheme';

/**
 * 临床三色区间条（支持“越低越好”与“越高越好”双向阈值区间）
 */
@Component
export struct EClinicalRangeBar {
  @Prop @Watch('重绘三色条') 主题: E主题色板 = 取当前主题色板();
  @Prop @Watch('重绘三色条') 当前值: number = 0;
  @Prop @Watch('重绘三色条') 最小值: number = 0;
  @Prop @Watch('重绘三色条') 最大值: number = 100;
  @Prop @Watch('重绘三色条') 正常阈值: number = 40;
  @Prop @Watch('重绘三色条') 严重阈值: number = 75;
  @Prop @Watch('重绘三色条') 越高越好: boolean = false;
  @Prop 左标签: string = '';
  @Prop 中标签: string = '';
  @Prop 右标签: string = '';
  @Prop 状态色: string = '';

  private readonly 渲染设置: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly 画布上下文: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.渲染设置);
  private 画布就绪: boolean = false;

  private 解析标记色(): string {
    if (this.状态色.length > 0) {
      return this.状态色;
    }
    if (this.越高越好) {
      if (this.当前值 >= this.正常阈值) {
        return this.主题.Emerald;
      }
      if (this.当前值 >= this.严重阈值) {
        return this.主题.Amber;
      }
      return this.主题.Rose;
    }
    if (this.当前值 <= this.正常阈值) {
      return this.主题.Emerald;
    }
    if (this.当前值 <= this.严重阈值) {
      return this.主题.Amber;
    }
    return this.主题.Rose;
  }

  private 钳制(值: number, 下界: number, 上界: number): number {
    return Math.max(下界, Math.min(上界, 值));
  }

  private 绘制圆角胶囊(
    ctx: CanvasRenderingContext2D,
    x: number,
    y: number,
    w: number,
    h: number,
    r: number
  ): void {
    const 半径: number = Math.min(r, w * 0.5, h * 0.5);
    ctx.beginPath();
    ctx.moveTo(x + 半径, y);
    ctx.lineTo(x + w - 半径, y);
    ctx.arc(x + w - 半径, y + 半径, 半径, -Math.PI * 0.5, Math.PI * 0.5, false);
    ctx.lineTo(x + 半径, y + h);
    ctx.arc(x + 半径, y + 半径, 半径, Math.PI * 0.5, Math.PI * 1.5, false);
    ctx.closePath();
  }

  private 重绘三色条(): void {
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

    const span: number = Math.max(0.01, this.最大值 - this.最小值);
    const fraction: number = this.钳制((this.当前值 - this.最小值) / span, 0.02, 0.98);
    const barH: number = 5.0;
    const yTop: number = (h - barH) * 0.5;
    const markerColor: string = this.解析标记色();

    // 1. 三色临床阈值渐变轨道
    const grad: CanvasGradient = ctx.createLinearGradient(0, 0, w, 0);
    if (this.越高越好) {
      const pSev: number = this.钳制((this.严重阈值 - this.最小值) / span, 0.15, 0.65);
      const pNorm: number = this.钳制((this.正常阈值 - this.最小值) / span, pSev + 0.1, 0.90);
      grad.addColorStop(0.0, 颜色到CanvasRGBA(this.主题.Rose, 0.78));
      grad.addColorStop(pSev, 颜色到CanvasRGBA(this.主题.Amber, 0.78));
      grad.addColorStop(pNorm, 颜色到CanvasRGBA(this.主题.Emerald, 0.82));
      grad.addColorStop(1.0, 颜色到CanvasRGBA(this.主题.Emerald, 1.0));
    } else {
      const pNorm: number = this.钳制((this.正常阈值 - this.最小值) / span, 0.12, 0.55);
      const pSev: number = this.钳制((this.严重阈值 - this.最小值) / span, pNorm + 0.12, 0.88);
      grad.addColorStop(0.0, 颜色到CanvasRGBA(this.主题.Emerald, 1.0));
      grad.addColorStop(pNorm, 颜色到CanvasRGBA(this.主题.Emerald, 0.82));
      grad.addColorStop(pSev, 颜色到CanvasRGBA(this.主题.Amber, 0.78));
      grad.addColorStop(1.0, 颜色到CanvasRGBA(this.主题.Rose, 0.78));
    }

    ctx.fillStyle = grad;
    this.绘制圆角胶囊(ctx, 0, yTop, w, barH, barH * 0.5);
    ctx.fill();

    // 2. 三层发光标记圆点（柔光晕 + 背景镂空环 + 状态内核）
    const mx: number = w * fraction;
    const my: number = h * 0.5;

    ctx.fillStyle = 颜色到CanvasRGBA(markerColor, 0.22);
    ctx.beginPath();
    ctx.arc(mx, my, 9.0, 0, Math.PI * 2.0, false);
    ctx.fill();

    ctx.fillStyle = 颜色到CanvasRGBA(this.主题.isDark ? this.主题.BgCanvas : '#FFFFFFFF', 1.0);
    ctx.beginPath();
    ctx.arc(mx, my, 6.5, 0, Math.PI * 2.0, false);
    ctx.fill();

    ctx.fillStyle = 颜色到CanvasRGBA(markerColor, 1.0);
    ctx.beginPath();
    ctx.arc(mx, my, 4.2, 0, Math.PI * 2.0, false);
    ctx.fill();
  }

  build(): void {
    Column() {
      Canvas(this.画布上下文)
        .width('100%')
        .height(18)
        .onReady(() => {
          this.画布就绪 = true;
          this.重绘三色条();
        })

      if (this.左标签.length > 0 || this.中标签.length > 0 || this.右标签.length > 0) {
        Row() {
          Text(this.左标签)
            .fontSize(10)
            .fontColor(this.主题.TextMuted)
          Blank()
          Text(this.中标签)
            .fontSize(10)
            .fontColor(this.主题.TextMuted)
          Blank()
          Text(this.右标签)
            .fontSize(10)
            .fontColor(this.主题.TextMuted)
        }
        .width('100%')
        .margin({ top: 3 })
      }
    }
    .width('100%')
  }
}

/** 中文别名组件（1:1 对齐 Android `E临床三色条`） */
@Component
export struct E临床三色条 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 当前值: number = 0;
  @Prop 最小值: number = 0;
  @Prop 最大值: number = 100;
  @Prop 正常阈值: number = 40;
  @Prop 严重阈值: number = 75;
  @Prop 越高越好: boolean = false;
  @Prop 左标签: string = '';
  @Prop 中标签: string = '';
  @Prop 右标签: string = '';
  @Prop 状态色: string = '';

  build(): void {
    EClinicalRangeBar({
      主题: this.主题,
      当前值: this.当前值,
      最小值: this.最小值,
      最大值: this.最大值,
      正常阈值: this.正常阈值,
      严重阈值: this.严重阈值,
      越高越好: this.越高越好,
      左标签: this.左标签,
      中标签: this.中标签,
      右标签: this.右标签,
      状态色: this.状态色
    })
  }
}
