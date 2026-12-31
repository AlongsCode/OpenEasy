/**
 * OpenEasy HarmonyOS ArkUI Components — Pulsr 呼吸光晕评分头图 (EPulsrScoreHero)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `E呼吸光晕评分` / `EPulsrScoreHero`:
 * - ArkUI Canvas 2D organic luminous breathing aura orb with 3 layered flowing silk ribbons
 * - Airy thin-weight 58fp score numeral with smooth ease-out count-up animation
 * - Two side-by-side Liquid Glass metric capsules with animated Canvas progress rings
 */

import { ELiquidGlassCard } from './ELiquidGlassCard';
import { E主题色板, eScoreAccentColor, 取当前主题色板, 颜色到CanvasRGBA } from './ETheme';

/**
 * 内部双列液态玻璃指标胶囊（含 34vp Canvas 进度环）
 */
@Component
struct ELiquidGlassMetricPill {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 指标名: string = '';
  @Prop @Watch('重绘进度环') 指标值: number = 0;
  @Prop 单位: string = '分';
  @Prop 副标题: string = '';
  @Prop 强调色: string = '';
  点击回调?: () => void;

  private readonly 渲染设置: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly 画布上下文: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.渲染设置);
  private 画布就绪: boolean = false;

  private 重绘进度环(): void {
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
    const strokeW: number = 3.6;
    const radius: number = Math.max(4, Math.min(w, h) * 0.5 - strokeW * 0.5 - 1);
    const progress: number = Math.max(0, Math.min(1, this.指标值 / 100.0));
    const sweepRad: number = Math.max((8.0 * Math.PI) / 180.0, progress * Math.PI * 2.0);
    const startRad: number = -Math.PI * 0.5;
    const activeHex: string =
      this.强调色.length > 0 ? this.强调色 : eScoreAccentColor(this.指标值, this.主题);

    ctx.lineCap = 'round';
    ctx.lineWidth = strokeW;

    // 背景轨道环
    ctx.beginPath();
    ctx.strokeStyle = 颜色到CanvasRGBA(this.主题.RingTrack);
    ctx.arc(cx, cy, radius, 0, Math.PI * 2.0, false);
    ctx.stroke();

    // 指标进度弧
    ctx.beginPath();
    ctx.strokeStyle = 颜色到CanvasRGBA(activeHex);
    ctx.arc(cx, cy, radius, startRad, startRad + sweepRad, false);
    ctx.stroke();
  }

  build(): void {
    ELiquidGlassCard({
      主题: this.主题,
      圆角: 999,
      内边距: 0,
      点击回调: this.点击回调
    }) {
      Row({ space: 11 }) {
        Canvas(this.画布上下文)
          .width(34)
          .height(34)
          .onReady(() => {
            this.画布就绪 = true;
            this.重绘进度环();
          })

        Column({ space: 1 }) {
          Row({ space: 4 }) {
            Text(`${Math.round(this.指标值)}${this.单位}`)
              .fontSize(17)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.TextPrimary)
              .maxLines(1)

            if (this.指标名.length > 0 && this.副标题.length > 0) {
              Text(this.指标名)
                .fontSize(10.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.主题.TextSecondary)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .margin({ bottom: 2 })
            }
          }
          .alignItems(VerticalAlign.Bottom)

          if (this.副标题.length > 0 || this.指标名.length > 0) {
            Text(this.副标题.length > 0 ? this.副标题 : this.指标名)
              .fontSize(10.5)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.TextMuted)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)
      }
      .width('100%')
      .padding({ left: 14, right: 14, top: 12, bottom: 12 })
      .alignItems(VerticalAlign.Center)
    }
  }
}

/**
 * Pulsr 呼吸光晕评分头图（1:1 对齐 Android `EPulsrScoreHero` / `E呼吸光晕评分`）
 */
@Component
export struct EPulsrScoreHero {
  @Prop @Watch('响应数据变更') 主题: E主题色板 = 取当前主题色板();
  @Prop @Watch('响应数据变更') 总分: number = 0;
  @Prop 标签: string = 'INDEX';
  @Prop 等级: string = '';
  @Prop 单位: string = '分';
  @Prop 变化值: number = 0;
  @Prop 左指标名: string = '';
  @Prop 左指标值: number = 0;
  @Prop 左副标题: string = '';
  @Prop 右指标名: string = '';
  @Prop 右指标值: number = 0;
  @Prop 右副标题: string = '';
  @Prop 左强调色: string = '';
  @Prop 右强调色: string = '';
  @Prop @Watch('响应数据变更') 刷新键: number = 0;
  左点击?: () => void;
  右点击?: () => void;

  @State private 显示分值: number = 0;

  private readonly 渲染设置: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly 光晕上下文: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.渲染设置);
  private 画布就绪: boolean = false;
  private 呼吸相位: number = 0;
  private 呼吸定时器: number = -1;
  private 分数动画定时器: number = -1;

  aboutToAppear(): void {
    this.启动分数动画();
    this.启动呼吸光晕();
  }

  aboutToDisappear(): void {
    if (this.呼吸定时器 !== -1) {
      clearInterval(this.呼吸定时器);
      this.呼吸定时器 = -1;
    }
    if (this.分数动画定时器 !== -1) {
      clearInterval(this.分数动画定时器);
      this.分数动画定时器 = -1;
    }
  }

  private 响应数据变更(): void {
    this.启动分数动画();
    this.绘制光晕球();
  }

  private 启动分数动画(): void {
    if (this.分数动画定时器 !== -1) {
      clearInterval(this.分数动画定时器);
      this.分数动画定时器 = -1;
    }
    const 目标: number = Math.max(0, Math.min(100, Math.round(this.总分)));
    const 起点: number = 0;
    const 总帧数: number = 24;
    let 帧: number = 0;
    this.显示分值 = 起点;

    this.分数动画定时器 = setInterval(() => {
      帧++;
      const t: number = Math.min(1, 帧 / 总帧数);
      const easeOut: number = 1 - Math.pow(1 - t, 3);
      this.显示分值 = Math.round(起点 + (目标 - 起点) * easeOut);
      if (帧 >= 总帧数) {
        this.显示分值 = 目标;
        clearInterval(this.分数动画定时器);
        this.分数动画定时器 = -1;
      }
    }, 32);
  }

  private 启动呼吸光晕(): void {
    if (this.呼吸定时器 !== -1) {
      clearInterval(this.呼吸定时器);
    }
    // 5400ms 周期，每 33ms 推进相位（约 30fps，流畅且低功耗）
    const 步进弧度: number = (Math.PI * 2.0 * 33.0) / 5400.0;
    this.呼吸定时器 = setInterval(() => {
      this.呼吸相位 = (this.呼吸相位 + 步进弧度) % (Math.PI * 2.0);
      this.绘制光晕球();
    }, 33);
  }

  private 取次级光晕色(): string {
    if (this.总分 >= 85) {
      return this.主题.Cyan;
    }
    if (this.总分 >= 72) {
      return '#FFE0885B';
    }
    return '#FFE58A6C';
  }

  private 绘制光晕球(): void {
    if (!this.画布就绪) {
      return;
    }
    const ctx: CanvasRenderingContext2D = this.光晕上下文;
    const w: number = ctx.width;
    const h: number = ctx.height;
    if (w <= 0 || h <= 0) {
      return;
    }
    ctx.clearRect(0, 0, w, h);

    const cx: number = w * 0.5;
    const cy: number = h * 0.5;
    const r: number = Math.min(w, h) * 0.46;
    const phase: number = this.呼吸相位;
    const breathe: number = 1.0 + 0.035 * Math.sin(phase);
    const primaryAccent: string = eScoreAccentColor(this.总分, this.主题);
    const secondaryGlow: string = this.取次级光晕色();

    // 1. 柔和环境漫射光晕
    const auraRadius: number = r * 1.15 * breathe;
    const grad: CanvasGradient = ctx.createRadialGradient(cx, cy, 0, cx, cy, auraRadius);
    grad.addColorStop(0.0, 颜色到CanvasRGBA(primaryAccent, this.主题.isDark ? 0.34 : 0.26));
    grad.addColorStop(0.55, 颜色到CanvasRGBA(secondaryGlow, this.主题.isDark ? 0.16 : 0.14));
    grad.addColorStop(1.0, 'rgba(0, 0, 0, 0.0)');
    ctx.fillStyle = grad;
    ctx.beginPath();
    ctx.arc(cx, cy, auraRadius, 0, Math.PI * 2.0, false);
    ctx.fill();

    // 2. 内层瓷白 / 炭黑玻璃折射细环
    ctx.strokeStyle = 颜色到CanvasRGBA(primaryAccent, this.主题.isDark ? 0.20 : 0.16);
    ctx.lineWidth = 1.2;
    ctx.beginPath();
    ctx.arc(cx, cy, r * 0.78 * breathe, 0, Math.PI * 2.0, false);
    ctx.stroke();

    // 3. 三层流动丝绸光带（与 Android Canvas cubicTo 曲线 1:1 对齐）
    const waveW: number = r * 1.32;
    const startX: number = cx - waveW * 0.5;
    const endX: number = cx + waveW * 0.5;
    ctx.lineCap = 'round';

    for (let layer: number = 0; layer <= 2; layer++) {
      const shift: number = layer * 1.1;
      const amp: number = 11.0 - layer * 2.5;
      const cp1x: number = cx - waveW * 0.18;
      const cp1y: number = cy - amp * Math.sin(phase + shift);
      const cp2x: number = cx + waveW * 0.18;
      const cp2y: number = cy + amp * Math.cos(phase + shift);

      let ribbonHex: string;
      let ribbonAlpha: number;
      if (layer === 0) {
        ribbonHex = secondaryGlow;
        ribbonAlpha = this.主题.isDark ? 0.72 : 0.65;
      } else if (layer === 1) {
        ribbonHex = primaryAccent;
        ribbonAlpha = this.主题.isDark ? 0.88 : 0.82;
      } else {
        ribbonHex = '#FFFFFFFF';
        ribbonAlpha = this.主题.isDark ? 0.92 : 0.95;
      }

      // 外层柔光辉晕通道
      ctx.strokeStyle = 颜色到CanvasRGBA(ribbonHex, ribbonAlpha * 0.30);
      ctx.lineWidth = 12.0 - layer * 3.5;
      ctx.beginPath();
      ctx.moveTo(startX, cy);
      ctx.bezierCurveTo(cp1x, cp1y, cp2x, cp2y, endX, cy);
      ctx.stroke();

      // 内层锐利光丝通道
      ctx.strokeStyle = 颜色到CanvasRGBA(ribbonHex, ribbonAlpha);
      ctx.lineWidth = 3.4 - layer * 0.7;
      ctx.beginPath();
      ctx.moveTo(startX, cy);
      ctx.bezierCurveTo(cp1x, cp1y, cp2x, cp2y, endX, cy);
      ctx.stroke();
    }
  }

  private 构建副标行(): string {
    if (this.标签.length > 0 && this.等级.length > 0) {
      return `${this.标签}  ·  ${this.等级}`;
    }
    return this.标签.length > 0 ? this.标签 : this.等级;
  }

  private 是否显示双指标胶囊(): boolean {
    return (
      this.左指标名.length > 0 ||
      this.左副标题.length > 0 ||
      this.左指标值 > 0 ||
      this.右指标名.length > 0 ||
      this.右副标题.length > 0 ||
      this.右指标值 > 0
    );
  }

  build(): void {
    Column() {
      // 134vp 呼吸光晕球 Canvas
      Canvas(this.光晕上下文)
        .width(134)
        .height(134)
        .onReady(() => {
          this.画布就绪 = true;
          this.绘制光晕球();
        })

      // Pulsr 轻盈细字重大评分数字（58fp Light）
      Row() {
        Text(`${this.显示分值}`)
          .fontSize(58)
          .lineHeight(60)
          .fontWeight(FontWeight.Lighter)
          .letterSpacing(-2.0)
          .fontColor(this.主题.TextPrimary)

        if (this.单位.length > 0) {
          Text(this.单位)
            .fontSize(20)
            .fontWeight(FontWeight.Lighter)
            .fontColor(this.主题.TextSecondary)
            .margin({ left: 3, bottom: 10 })
        }
      }
      .alignItems(VerticalAlign.Bottom)
      .justifyContent(FlexAlign.Center)

      // 标签 · 等级 + 变化值
      if (this.构建副标行().length > 0 || this.变化值 !== 0) {
        Row({ space: 8 }) {
          if (this.构建副标行().length > 0) {
            Text(this.构建副标行())
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .letterSpacing(1.6)
              .fontColor(this.主题.TextSecondary)
          }
          if (this.变化值 !== 0) {
            Text(this.变化值 > 0 ? `+${this.变化值}` : `${this.变化值}`)
              .fontSize(11)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.变化值 > 0 ? this.主题.Emerald : this.主题.Rose)
          }
        }
        .margin({ top: 4 })
        .alignItems(VerticalAlign.Center)
      }

      // 左右并排液态玻璃指标胶囊
      if (this.是否显示双指标胶囊()) {
        Row({ space: 12 }) {
          Column() {
            ELiquidGlassMetricPill({
              主题: this.主题,
              指标名: this.左指标名,
              指标值: this.左指标值,
              单位: this.单位,
              副标题: this.左副标题,
              强调色: this.左强调色.length > 0 ? this.左强调色 : this.主题.Cyan,
              点击回调: this.左点击
            })
          }
          .layoutWeight(1)

          Column() {
            ELiquidGlassMetricPill({
              主题: this.主题,
              指标名: this.右指标名,
              指标值: this.右指标值,
              单位: this.单位,
              副标题: this.右副标题,
              强调色:
                this.右强调色.length > 0
                  ? this.右强调色
                  : eScoreAccentColor(this.右指标值, this.主题),
              点击回调: this.右点击
            })
          }
          .layoutWeight(1)
        }
        .width('100%')
        .margin({ top: 14 })
      }
    }
    .width('100%')
    .alignItems(HorizontalAlign.Center)
  }
}

/** 中文别名组件（1:1 对齐 Android `E呼吸光晕评分`） */
@Component
export struct E呼吸光晕评分 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 总分: number = 0;
  @Prop 标签: string = 'INDEX';
  @Prop 等级: string = '';
  @Prop 单位: string = '分';
  @Prop 变化值: number = 0;
  @Prop 左指标名: string = '';
  @Prop 左指标值: number = 0;
  @Prop 左副标题: string = '';
  @Prop 右指标名: string = '';
  @Prop 右指标值: number = 0;
  @Prop 右副标题: string = '';
  @Prop 刷新键: number = 0;
  左点击?: () => void;
  右点击?: () => void;

  build(): void {
    EPulsrScoreHero({
      主题: this.主题,
      总分: this.总分,
      标签: this.标签,
      等级: this.等级,
      单位: this.单位,
      变化值: this.变化值,
      左指标名: this.左指标名,
      左指标值: this.左指标值,
      左副标题: this.左副标题,
      右指标名: this.右指标名,
      右指标值: this.右指标值,
      右副标题: this.右副标题,
      刷新键: this.刷新键,
      左点击: this.左点击,
      右点击: this.右点击
    })
  }
}
