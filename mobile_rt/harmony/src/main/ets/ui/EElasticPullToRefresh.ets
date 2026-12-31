/**
 * OpenEasy HarmonyOS ArkUI Components — 弹性仿生脊柱下拉刷新容器 (EElasticPullToRefresh)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `E弹性下拉刷新` / `EElasticPullToRefresh`:
 * - Built on native HarmonyOS NEXT `Refresh({ refreshing, builder })` with spring motion physics
 * - Custom `@Builder 弹性表头` displaying Pulsr Liquid Glass capsule, top dynamic anchor pill,
 *   unfolding 5-node bionic spine Canvas indicator, tactile haptic tick, and status label
 * - 100% Pulsr Liquid Glass theme tokens from `ETheme.ets` (zero hardcoded theme colors)
 */

import { curves } from '@kit.ArkUI';
import { ESystem } from '../core/ESystem';
import { E主题色板, 取当前主题色板, 颜色到CanvasRGBA } from './ETheme';

/**
 * 内部 5 节展开式仿生脊柱指示器（ArkUI Canvas 2D）
 */
@Component
struct E仿生脊柱指示器 {
  @Prop @Watch('重绘脊柱') 主题: E主题色板 = 取当前主题色板();
  @Prop @Watch('重绘脊柱') 下拉进度: number = 0;
  @Prop @Watch('响应刷新变更') 正在刷新: boolean = false;
  @Prop @Watch('重绘脊柱') 已就绪: boolean = false;

  private readonly 渲染设置: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly 画布上下文: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.渲染设置);
  private 画布就绪: boolean = false;
  private 脉冲相位: number = 0;
  private 脉冲定时器: number = -1;

  aboutToAppear(): void {
    if (this.正在刷新) {
      this.启动脉冲动画();
    }
  }

  aboutToDisappear(): void {
    this.停止脉冲动画();
  }

  private 启动脉冲动画(): void {
    if (this.脉冲定时器 !== -1) {
      return;
    }
    const 步进弧度: number = (Math.PI * 2.0 * 33.0) / 950.0;
    this.脉冲定时器 = setInterval((): void => {
      this.脉冲相位 = (this.脉冲相位 + 步进弧度) % (Math.PI * 2.0);
      this.重绘脊柱();
    }, 33);
  }

  private 停止脉冲动画(): void {
    if (this.脉冲定时器 !== -1) {
      clearInterval(this.脉冲定时器);
      this.脉冲定时器 = -1;
    }
  }

  private 响应刷新变更(): void {
    if (this.正在刷新) {
      this.启动脉冲动画();
    } else {
      this.停止脉冲动画();
      this.脉冲相位 = 0;
    }
    this.重绘脊柱();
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

  private 重绘脊柱(): void {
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

    const progress: number = this.正在刷新 ? 1.0 : Math.max(0.0, Math.min(1.0, this.下拉进度));
    const ready: boolean = this.已就绪 || this.正在刷新 || progress >= 0.98;
    const spineColor: string = ready ? this.主题.Emerald : this.主题.TextPrimary;
    const cx: number = w * 0.5;
    const topY: number = 3.0;
    const maxBottomY: number = h - 7.0;
    const unfold: number = 0.35 + 0.65 * progress;
    const bottomY: number = topY + Math.max(8.0, (maxBottomY - topY) * unfold);

    // 1. 中轴虚线脊柱导轨
    ctx.strokeStyle = 颜色到CanvasRGBA(spineColor, 0.28);
    ctx.lineWidth = 1.2;
    ctx.lineCap = 'round';
    ctx.setLineDash([3.0, 3.0]);
    ctx.beginPath();
    ctx.moveTo(cx, topY);
    ctx.lineTo(cx, bottomY);
    ctx.stroke();
    ctx.setLineDash([]);

    // 2. 5 节展开式仿生椎体胶囊（下拉过程逐步舒展摆正，刷新态产生律动波纹）
    const vertebrae: number = 5;
    const swayAmp: number = ready ? 0.0 : (1.0 - progress) * 4.5;
    for (let v: number = 0; v < vertebrae; v++) {
      const t: number = v / (vertebrae - 1);
      const y: number = topY + (bottomY - topY) * t;
      const lateralWave: number = this.正在刷新
        ? Math.sin(this.脉冲相位 + v * 0.9) * 2.6
        : Math.sin(t * Math.PI) * swayAmp * (v % 2 === 0 ? 1.0 : -0.6);
      const nodeW: number = (13.0 - Math.abs(v - 2) * 1.9) * (0.65 + 0.35 * progress);
      const nodeH: number = 2.8;
      const alpha: number = 0.38 + 0.58 * progress;

      ctx.fillStyle = 颜色到CanvasRGBA(spineColor, alpha);
      this.绘制圆角胶囊(
        ctx,
        cx + lateralWave - nodeW * 0.5,
        y - nodeH * 0.5,
        nodeW,
        nodeH,
        nodeH * 0.5
      );
      ctx.fill();
    }

    // 3. 底部脊柱能量锚点
    ctx.fillStyle = 颜色到CanvasRGBA(spineColor, 1.0);
    ctx.beginPath();
    ctx.arc(
      cx,
      Math.min(h - 2.5, bottomY + 3.5),
      2.4 * Math.max(0.45, progress),
      0,
      Math.PI * 2.0,
      false
    );
    ctx.fill();
  }

  build(): void {
    Canvas(this.画布上下文)
      .width(24)
      .height(30)
      .onReady((): void => {
        this.画布就绪 = true;
        this.重绘脊柱();
      })
  }
}

/**
 * 弹性仿生脊柱下拉刷新容器（1:1 对齐 Android `EElasticPullToRefresh` / `E弹性下拉刷新`）
 */
@Component
export struct EElasticPullToRefresh {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop @Watch('响应刷新状态变更') 正在刷新: boolean = false;
  @Prop 下拉提示: string = '下拉触发弹性刷新';
  @Prop 松手提示: string = '松手立即刷新';
  @Prop 刷新中提示: string = '正在同步数据...';
  刷新回调?: () => void;

  @Builder
  默认空内容(): void {
  }

  @BuilderParam 内容: () => void = this.默认空内容;

  @State private 刷新状态: RefreshStatus = RefreshStatus.Inactive;
  @State private 下拉进度: number = 0;

  private 响应刷新状态变更(): void {
    if (this.正在刷新) {
      this.刷新状态 = RefreshStatus.Refresh;
      this.下拉进度 = 1.0;
    } else {
      this.刷新状态 = RefreshStatus.Inactive;
      this.下拉进度 = 0.0;
    }
  }

  private 是否激活刷新态(): boolean {
    return this.正在刷新 || this.刷新状态 === RefreshStatus.Refresh;
  }

  private 是否达到阈值(): boolean {
    return (
      this.是否激活刷新态() ||
      this.刷新状态 === RefreshStatus.OverDrag ||
      this.下拉进度 >= 0.98
    );
  }

  private 取状态提示文本(): string {
    if (this.是否激活刷新态()) {
      return this.刷新中提示;
    }
    if (this.刷新状态 === RefreshStatus.OverDrag || this.下拉进度 >= 0.98) {
      return this.松手提示;
    }
    return this.下拉提示;
  }

  @Builder
  弹性表头(): void {
    Column({ space: 6 }) {
      // 顶部灵动锚点胶囊条
      Row()
        .width(34 + 14 * (this.是否激活刷新态() ? 1.0 : this.下拉进度))
        .height(3.5)
        .borderRadius(999)
        .backgroundColor(this.是否达到阈值() ? this.主题.Emerald : this.主题.TextMuted)
        .opacity(0.45 + 0.55 * (this.是否激活刷新态() ? 1.0 : this.下拉进度))
        .animation({ curve: curves.springMotion(0.38, 0.78) })

      // Pulsr 液态玻璃刷新胶囊 + 展开式仿生脊柱 + 状态文本
      Row({ space: 10 }) {
        E仿生脊柱指示器({
          主题: this.主题,
          下拉进度: this.下拉进度,
          正在刷新: this.是否激活刷新态(),
          已就绪: this.是否达到阈值()
        })

        Text(this.取状态提示文本())
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.是否达到阈值() ? this.主题.Emerald : this.主题.TextSecondary)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      .padding({ left: 16, right: 18, top: 7, bottom: 7 })
      .backgroundColor(this.主题.BgSurface)
      .backgroundBlurStyle(BlurStyle.Thin)
      .borderRadius(999)
      .border({
        width: 1,
        color: {
          top: this.是否达到阈值() ? this.主题.Emerald : this.主题.GlassRimTop,
          left: this.是否达到阈值() ? this.主题.Emerald : this.主题.BorderSubtle,
          right: this.是否达到阈值() ? this.主题.Emerald : this.主题.BorderSubtle,
          bottom: this.是否达到阈值() ? this.主题.Emerald : this.主题.GlassRimBottom
        }
      })
      .shadow({
        radius: this.主题.isDark ? 0 : 12,
        color: this.主题.BorderSubtle,
        offsetX: 0,
        offsetY: this.主题.isDark ? 0 : 4
      })
      .scale({
        x: 0.92 + 0.08 * (this.是否激活刷新态() ? 1.0 : this.下拉进度),
        y: 0.92 + 0.08 * (this.是否激活刷新态() ? 1.0 : this.下拉进度)
      })
      .animation({ curve: curves.springMotion(0.38, 0.78) })
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
    .padding({ top: 10, bottom: 10 })
    .alignItems(HorizontalAlign.Center)
    .justifyContent(FlexAlign.Center)
  }

  build(): void {
    Refresh({
      refreshing: this.正在刷新,
      builder: this.弹性表头
    }) {
      Column() {
        this.内容();
      }
      .width('100%')
    }
    .width('100%')
    .height('100%')
    .backgroundColor(this.主题.BgCanvas)
    .refreshOffset(76)
    .pullToRefresh(true)
    .onOffsetChange((offsetVp: number): void => {
      this.下拉进度 = Math.max(0.0, Math.min(1.0, offsetVp / 76.0));
    })
    .onStateChange((status: RefreshStatus): void => {
      if (status === RefreshStatus.OverDrag && this.刷新状态 !== RefreshStatus.OverDrag) {
        ESystem.震动反馈(14);
      }
      this.刷新状态 = status;
      if (status === RefreshStatus.Inactive || status === RefreshStatus.Done) {
        this.下拉进度 = 0.0;
      } else if (status === RefreshStatus.Refresh) {
        this.下拉进度 = 1.0;
      }
    })
    .onRefreshing((): void => {
      this.刷新状态 = RefreshStatus.Refresh;
      this.下拉进度 = 1.0;
      ESystem.震动反馈(24);
      if (this.刷新回调 !== undefined) {
        this.刷新回调();
      }
    })
  }
}

/** 中文别名组件（1:1 对齐 Android `E弹性下拉刷新`） */
@Component
export struct E弹性下拉刷新 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 正在刷新: boolean = false;
  @Prop 下拉提示: string = '下拉触发弹性刷新';
  @Prop 松手提示: string = '松手立即刷新';
  @Prop 刷新中提示: string = '正在同步数据...';
  刷新回调?: () => void;

  @Builder
  默认空内容(): void {
  }

  @BuilderParam 内容: () => void = this.默认空内容;

  build(): void {
    EElasticPullToRefresh({
      主题: this.主题,
      正在刷新: this.正在刷新,
      下拉提示: this.下拉提示,
      松手提示: this.松手提示,
      刷新中提示: this.刷新中提示,
      刷新回调: this.刷新回调
    }) {
      this.内容();
    }
  }
}
