/**
 * OpenEasy HarmonyOS ArkUI Components — 生物力学评分环 (EBiometricScoreRing)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `E评分环` / `EBiometricScoreRing`:
 * - ArkUI Canvas 2D smooth ring track + animated score progress arc (800ms cubic ease-out)
 * - Thin-weight center score numeral + unit with count-up animation synchronized to arc sweep
 * - Bottom primary label and optional muted subtitle using 100% Pulsr Liquid Glass theme tokens
 */

import { E主题色板, eScoreAccentColor, 取当前主题色板, 颜色到CanvasRGBA } from './ETheme';

/**
 * 生物力学圆形评分环（1:1 对齐 Android `EBiometricScoreRing` / `E评分环`）
 */
@Component
export struct EBiometricScoreRing {
  @Prop @Watch('重绘评分环') 主题: E主题色板 = 取当前主题色板();
  @Prop @Watch('响应数据变更') 分数: number = 0;
  @Prop 标签: string = '';
  @Prop 单位: string = '分';
  @Prop 副标题: string = '';
  @Prop @Watch('重绘评分环') 尺寸: number = 90;
  @Prop @Watch('重绘评分环') 强调色: string = '';
  @Prop @Watch('响应数据变更') 刷新键: number = 0;
  @Prop @Watch('重绘评分环') 线宽: number = 7;
  @Prop 字号: number = 24;
  @Prop @Watch('重绘评分环') 终点强调色: string = '';

  @State private 显示分值: number = 0;

  private readonly 渲染设置: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly 画布上下文: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.渲染设置);
  private 画布就绪: boolean = false;
  private 动画进度: number = 0;
  private 动画定时器: number = -1;
  private 上次刷新键: number = 0;

  aboutToAppear(): void {
    this.上次刷新键 = this.刷新键;
    this.启动分数动画(true);
  }

  aboutToDisappear(): void {
    this.停止动画定时器();
  }

  private 停止动画定时器(): void {
    if (this.动画定时器 !== -1) {
      clearInterval(this.动画定时器);
      this.动画定时器 = -1;
    }
  }

  private 响应数据变更(): void {
    const 从零重播: boolean = this.刷新键 !== this.上次刷新键;
    this.上次刷新键 = this.刷新键;
    this.启动分数动画(从零重播);
  }

  private 重绘评分环(): void {
    this.绘制评分环();
  }

  private 解析强调色(): string {
    return this.强调色.length > 0 ? this.强调色 : eScoreAccentColor(this.分数, this.主题);
  }

  private 解析终点强调色(起始色: string): string {
    return this.终点强调色.length > 0 ? this.终点强调色 : 起始色;
  }

  private 启动分数动画(从零开始: boolean): void {
    this.停止动画定时器();

    const 目标分: number = Math.max(0.0, Math.min(100.0, this.分数));
    const 目标进度: number = 目标分 / 100.0;
    const 起点进度: number = 从零开始 ? 0.0 : this.动画进度;
    const 总帧数: number = 25;
    let 帧: number = 0;

    this.动画进度 = 起点进度;
    this.显示分值 = Math.round(起点进度 * 100.0);
    this.绘制评分环();

    this.动画定时器 = setInterval((): void => {
      帧++;
      const t: number = Math.min(1.0, 帧 / 总帧数);
      const easeOut: number = 1.0 - Math.pow(1.0 - t, 3);
      this.动画进度 = 起点进度 + (目标进度 - 起点进度) * easeOut;
      this.显示分值 = Math.round(this.动画进度 * 100.0);
      this.绘制评分环();

      if (帧 >= 总帧数) {
        this.动画进度 = 目标进度;
        this.显示分值 = Math.round(目标分);
        this.绘制评分环();
        this.停止动画定时器();
      }
    }, 32);
  }

  private 绘制评分环(): void {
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
    const strokeW: number = Math.max(2.0, this.线宽);
    const radius: number = Math.max(4.0, Math.min(w, h) * 0.5 - strokeW * 0.5 - 2.0);
    const progress: number = Math.max(0.0, Math.min(1.0, this.动画进度));
    const startRad: number = -Math.PI * 0.5;
    const minSweepRad: number = (5.0 * Math.PI) / 180.0;
    const sweepRad: number = Math.max(minSweepRad, progress * Math.PI * 2.0);
    const activeHex: string = this.解析强调色();
    const endHex: string = this.解析终点强调色(activeHex);

    ctx.lineCap = 'round';
    ctx.lineWidth = strokeW;

    // 1. 评分环背景轨道
    ctx.beginPath();
    ctx.strokeStyle = 颜色到CanvasRGBA(this.主题.RingTrack);
    ctx.arc(cx, cy, radius, 0, Math.PI * 2.0, false);
    ctx.stroke();

    // 2. 分值扫过进度弧（支持单色或首尾渐变强调色）
    ctx.beginPath();
    if (endHex !== activeHex) {
      const grad: CanvasGradient = ctx.createLinearGradient(cx, cy - radius, cx, cy + radius);
      grad.addColorStop(0.0, 颜色到CanvasRGBA(activeHex, 1.0));
      grad.addColorStop(1.0, 颜色到CanvasRGBA(endHex, 1.0));
      ctx.strokeStyle = grad;
    } else {
      ctx.strokeStyle = 颜色到CanvasRGBA(activeHex, 1.0);
    }
    ctx.arc(cx, cy, radius, startRad, startRad + sweepRad, false);
    ctx.stroke();
  }

  build(): void {
    Column() {
      Stack({ alignContent: Alignment.Center }) {
        Canvas(this.画布上下文)
          .width(this.尺寸)
          .height(this.尺寸)
          .onReady((): void => {
            this.画布就绪 = true;
            this.绘制评分环();
          })

        Column() {
          Text(`${this.显示分值}`)
            .fontSize(this.字号)
            .fontWeight(FontWeight.Lighter)
            .fontColor(this.主题.TextPrimary)
            .maxLines(1)

          if (this.单位.length > 0) {
            Text(this.单位)
              .fontSize(10)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.TextMuted)
              .maxLines(1)
          }
        }
        .alignItems(HorizontalAlign.Center)
        .justifyContent(FlexAlign.Center)
      }
      .width(this.尺寸)
      .height(this.尺寸)

      if (this.标签.length > 0) {
        Text(this.标签)
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.主题.TextPrimary)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .margin({ top: 7 })
      }

      if (this.副标题.length > 0) {
        Text(this.副标题)
          .fontSize(10.5)
          .fontColor(this.主题.TextMuted)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .margin({ top: this.标签.length > 0 ? 2 : 7 })
      }
    }
    .alignItems(HorizontalAlign.Center)
  }
}

/** 中文别名组件（1:1 对齐 Android `E评分环`） */
@Component
export struct E评分环 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 分数: number = 0;
  @Prop 标签: string = '';
  @Prop 单位: string = '分';
  @Prop 副标题: string = '';
  @Prop 尺寸: number = 90;
  @Prop 强调色: string = '';
  @Prop 刷新键: number = 0;
  @Prop 线宽: number = 7;
  @Prop 字号: number = 24;
  @Prop 终点强调色: string = '';

  build(): void {
    EBiometricScoreRing({
      主题: this.主题,
      分数: this.分数,
      标签: this.标签,
      单位: this.单位,
      副标题: this.副标题,
      尺寸: this.尺寸,
      强调色: this.强调色,
      刷新键: this.刷新键,
      线宽: this.线宽,
      字号: this.字号,
      终点强调色: this.终点强调色
    })
  }
}
