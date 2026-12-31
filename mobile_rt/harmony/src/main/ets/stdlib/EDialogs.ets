/**
 * OpenEasy HarmonyOS Standard Library — Pulsr Liquid Glass 弹窗与反馈组件库 (EDialogs)
 *
 * 1:1 API & visual isomorphic to Android `:stdlib` `EDialogs.kt`:
 * - `E确认弹窗` (Pulsr Liquid Glass confirmation modal dialog)
 * - `E底部玻璃弹窗` (Pulsr Liquid Glass bottom sheet with `@BuilderParam` content slot)
 * - `E顶部轻提示` (Floating semantic toast banner: info / success / warning / error)
 * - `E进度条` (Animated pill linear progress bar with label & trailing status text)
 * - `E加载等待遮罩` (Full-screen frosted glass loading overlay)
 *
 * Strict ArkTS compliance:
 * - ZERO `any`, ZERO `unknown`, ZERO `var`, ZERO `for..in`
 * - ZERO hardcoded theme hex colors (100% `E主题色板` tokens from `../ui/ETheme`)
 */

import { curves } from '@kit.ArkUI';
import { E主题色板, 取当前主题色板 } from '../ui/ETheme';

/**
 * Pulsr Liquid Glass 居中确认弹窗（1:1 对齐 Android `E确认弹窗`）
 */
@Component
export struct E确认弹窗 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 显示: boolean = false;
  @Prop 标题: string = '';
  @Prop 正文: string = '';
  @Prop 确认文字: string = '确认';
  @Prop 取消文字: string = '取消';
  确认回调?: () => void;
  取消回调?: () => void;

  build(): void {
    if (this.显示) {
      Stack({ alignContent: Alignment.Center }) {
        // 半透明全屏蒙层（点击空白区域取消）
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor(this.主题.Scrim)
          .transition(TransitionEffect.OPACITY.animation({ duration: 180, curve: Curve.EaseOut }))
          .onClick((): void => {
            if (this.取消回调 !== undefined) {
              this.取消回调();
            }
          })

        // Pulsr 液态玻璃居中弹窗卡片
        Column({ space: 12 }) {
          if (this.标题.length > 0) {
            Text(this.标题)
              .fontSize(18)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.主题.TextPrimary)
              .width('100%')
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }

          if (this.正文.length > 0) {
            Text(this.正文)
              .fontSize(14)
              .lineHeight(21)
              .fontColor(this.主题.TextSecondary)
              .width('100%')
          }

          Row({ space: 10 }) {
            if (this.取消文字.length > 0) {
              Row() {
                Text(this.取消文字)
                  .fontSize(14.5)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(this.主题.TextPrimary)
                  .maxLines(1)
              }
              .layoutWeight(1)
              .height(44)
              .justifyContent(FlexAlign.Center)
              .alignItems(VerticalAlign.Center)
              .backgroundColor(this.主题.BgSurfaceElevated)
              .borderRadius(999)
              .border({
                width: 1,
                color: this.主题.BorderSubtle
              })
              .onClick((): void => {
                if (this.取消回调 !== undefined) {
                  this.取消回调();
                }
              })
            }

            Row() {
              Text(this.确认文字)
                .fontSize(14.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.主题.ActionPrimaryFg)
                .maxLines(1)
            }
            .layoutWeight(1)
            .height(44)
            .justifyContent(FlexAlign.Center)
            .alignItems(VerticalAlign.Center)
            .backgroundColor(this.主题.ActionPrimaryBg)
            .borderRadius(999)
            .onClick((): void => {
              if (this.确认回调 !== undefined) {
                this.确认回调();
              }
            })
          }
          .width('100%')
          .margin({ top: 8 })
        }
        .width('86%')
        .constraintSize({ maxWidth: 360 })
        .padding({ left: 22, right: 22, top: 22, bottom: 20 })
        .backgroundColor(this.主题.BgSurface)
        .backgroundBlurStyle(BlurStyle.Regular)
        .borderRadius(28)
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
          radius: this.主题.isDark ? 0 : 20,
          color: this.主题.BorderSubtle,
          offsetX: 0,
          offsetY: this.主题.isDark ? 0 : 8
        })
        .transition(
          TransitionEffect.OPACITY
            .combine(TransitionEffect.scale({ x: 0.94, y: 0.94 }))
            .animation({ curve: curves.springMotion(0.36, 0.82) })
        )
      }
      .width('100%')
      .height('100%')
    }
  }
}

/**
 * Pulsr Liquid Glass 底部半屏玻璃抽屉弹窗（1:1 对齐 Android `E底部玻璃弹窗`）
 */
@Component
export struct E底部玻璃弹窗 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 显示: boolean = false;
  @Prop 标题: string = '';
  关闭回调?: () => void;

  @Builder
  默认空内容(): void {
  }

  @BuilderParam 内容: () => void = this.默认空内容;

  build(): void {
    if (this.显示) {
      Stack({ alignContent: Alignment.Bottom }) {
        // 半透明蒙层
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor(this.主题.Scrim)
          .transition(TransitionEffect.OPACITY.animation({ duration: 180, curve: Curve.EaseOut }))
          .onClick((): void => {
            if (this.关闭回调 !== undefined) {
              this.关闭回调();
            }
          })

        // 底部液态玻璃容器
        Column({ space: 12 }) {
          // 顶部拖拽指示胶囊
          Row()
            .width(38)
            .height(4)
            .borderRadius(999)
            .backgroundColor(this.主题.BorderHighlight)
            .margin({ top: 10, bottom: 2 })

          if (this.标题.length > 0 || this.关闭回调 !== undefined) {
            Row() {
              Text(this.标题)
                .fontSize(17)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.主题.TextPrimary)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)

              if (this.关闭回调 !== undefined) {
                Row() {
                  Text('×')
                    .fontSize(18)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.主题.TextSecondary)
                }
                .width(30)
                .height(30)
                .borderRadius(15)
                .backgroundColor(this.主题.BgSurfaceElevated)
                .justifyContent(FlexAlign.Center)
                .alignItems(VerticalAlign.Center)
                .onClick((): void => {
                  if (this.关闭回调 !== undefined) {
                    this.关闭回调();
                  }
                })
              }
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Divider()
              .strokeWidth(1)
              .color(this.主题.BorderSubtle)
          }

          Column() {
            this.内容();
          }
          .width('100%')
        }
        .width('100%')
        .padding({ left: 20, right: 20, top: 0, bottom: 24 })
        .alignItems(HorizontalAlign.Center)
        .backgroundColor(this.主题.BgSurface)
        .backgroundBlurStyle(BlurStyle.Regular)
        .borderRadius({
          topLeft: 28,
          topRight: 28,
          bottomLeft: 0,
          bottomRight: 0
        })
        .border({
          width: { top: 1, left: 1, right: 1, bottom: 0 },
          color: {
            top: this.主题.GlassRimTop,
            left: this.主题.BorderSubtle,
            right: this.主题.BorderSubtle,
            bottom: this.主题.BorderSubtle
          }
        })
        .shadow({
          radius: this.主题.isDark ? 0 : 20,
          color: this.主题.BorderSubtle,
          offsetX: 0,
          offsetY: this.主题.isDark ? 0 : -4
        })
        .transition(
          TransitionEffect.move(TransitionEdge.BOTTOM).animation({
            curve: curves.springMotion(0.38, 0.84)
          })
        )
      }
      .width('100%')
      .height('100%')
    }
  }
}

/**
 * Pulsr Liquid Glass 顶部语义悬浮轻提示横幅（1:1 对齐 Android `E顶部轻提示`）
 *
 * 支持 `类型`: `'info'` / `'success'` / `'warning'` / `'error'`（及中文 `'信息'` / `'成功'` / `'警告'` / `'错误'`）。
 */
@Component
export struct E顶部轻提示 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 显示: boolean = false;
  @Prop 内容: string = '';
  @Prop 类型: string = 'info';
  关闭回调?: () => void;

  private 解析强调色(): string {
    const 规范: string = this.类型.trim().toLowerCase();
    if (规范 === 'success' || 规范 === '成功') {
      return this.主题.Emerald;
    }
    if (规范 === 'warning' || 规范 === 'warn' || 规范 === '警告') {
      return this.主题.Amber;
    }
    if (规范 === 'error' || 规范 === 'danger' || 规范 === '错误') {
      return this.主题.Rose;
    }
    return this.主题.Cyan;
  }

  private 解析容器底色(): string {
    const 规范: string = this.类型.trim().toLowerCase();
    if (规范 === 'success' || 规范 === '成功') {
      return this.主题.EmeraldContainer;
    }
    if (规范 === 'warning' || 规范 === 'warn' || 规范 === '警告') {
      return this.主题.AmberContainer;
    }
    if (规范 === 'error' || 规范 === 'danger' || 规范 === '错误') {
      return this.主题.RoseContainer;
    }
    return this.主题.CyanContainer;
  }

  private 解析图标字符(): string {
    const 规范: string = this.类型.trim().toLowerCase();
    if (规范 === 'success' || 规范 === '成功') {
      return '✓';
    }
    if (规范 === 'warning' || 规范 === 'warn' || 规范 === '警告') {
      return '!';
    }
    if (规范 === 'error' || 规范 === 'danger' || 规范 === '错误') {
      return '×';
    }
    return 'i';
  }

  build(): void {
    if (this.显示) {
      Row() {
        Row({ space: 10 }) {
          // 左侧语义图标徽章
          Row() {
            Text(this.解析图标字符())
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.解析强调色())
          }
          .width(24)
          .height(24)
          .borderRadius(12)
          .backgroundColor(this.解析容器底色())
          .justifyContent(FlexAlign.Center)
          .alignItems(VerticalAlign.Center)

          // 提示文本
          Text(this.内容)
            .fontSize(13.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.主题.TextPrimary)
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (this.关闭回调 !== undefined) {
            Text('×')
              .fontSize(16)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.TextMuted)
              .padding({ left: 6, right: 2, top: 2, bottom: 2 })
              .onClick((): void => {
                if (this.关闭回调 !== undefined) {
                  this.关闭回调();
                }
              })
          }
        }
        .width('100%')
        .padding({ left: 14, right: 16, top: 11, bottom: 11 })
        .alignItems(VerticalAlign.Center)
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
          radius: this.主题.isDark ? 0 : 14,
          color: this.主题.BorderSubtle,
          offsetX: 0,
          offsetY: this.主题.isDark ? 0 : 4
        })
        .transition(
          TransitionEffect.OPACITY
            .combine(TransitionEffect.move(TransitionEdge.TOP))
            .animation({ curve: curves.springMotion(0.36, 0.82) })
        )
      }
      .width('100%')
      .padding({ left: 16, right: 16, top: 10, bottom: 6 })
    }
  }
}

/**
 * Pulsr 胶囊线性进度条（1:1 对齐 Android `E进度条`）
 *
 * `进度` 范围为 `0.0 ~ 1.0`，自动夹紧并以弹簧动画平滑过渡。
 */
@Component
export struct E进度条 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 进度: number = 0;
  @Prop 标签: string = '';
  @Prop 右侧文字: string = '';
  @Prop 强调色: string = '';
  @Prop 高度: number = 8;

  private 规范进度(): number {
    if (!Number.isFinite(this.进度)) {
      return 0;
    }
    return Math.max(0.0, Math.min(1.0, this.进度));
  }

  private 解析强调色(): string {
    return this.强调色.length > 0 ? this.强调色 : this.主题.Emerald;
  }

  private 解析右侧文本(): string {
    if (this.右侧文字.length > 0) {
      return this.右侧文字;
    }
    return `${Math.round(this.规范进度() * 100)}%`;
  }

  build(): void {
    Column({ space: 6 }) {
      if (this.标签.length > 0 || this.右侧文字.length > 0) {
        Row() {
          Text(this.标签)
            .fontSize(13)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.主题.TextPrimary)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          Text(this.解析右侧文本())
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.规范进度() >= 0.999 ? this.主题.Emerald : this.主题.TextSecondary)
            .maxLines(1)
            .margin({ left: 8 })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)
      }

      Stack({ alignContent: Alignment.Start }) {
        Row()
          .width('100%')
          .height('100%')
          .backgroundColor(this.主题.RingTrack)
          .borderRadius(999)

        Row()
          .width(`${(this.规范进度() * 100).toFixed(1)}%`)
          .height('100%')
          .linearGradient({
            direction: GradientDirection.Right,
            colors:
              this.强调色.length > 0
                ? [
                    [this.解析强调色(), 0.0],
                    [this.解析强调色(), 1.0]
                  ]
                : this.规范进度() >= 0.999
                  ? [
                      [this.主题.Emerald, 0.0],
                      [this.主题.EmeraldBright, 1.0]
                    ]
                  : [
                      [this.主题.Cyan, 0.0],
                      [this.主题.Emerald, 1.0]
                    ]
          })
          .borderRadius(999)
          .animation({ curve: curves.springMotion(0.36, 0.85) })
      }
      .width('100%')
      .height(Math.max(4, this.高度))
      .borderRadius(999)
      .clip(true)
    }
    .width('100%')
  }
}

/**
 * Pulsr Liquid Glass 全屏毛玻璃加载等待遮罩（1:1 对齐 Android `E加载等待遮罩`）
 */
@Component
export struct E加载等待遮罩 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 显示: boolean = false;
  @Prop 提示文字: string = '正在处理...';

  build(): void {
    if (this.显示) {
      Stack({ alignContent: Alignment.Center }) {
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor(this.主题.Scrim)
          .transition(TransitionEffect.OPACITY.animation({ duration: 160, curve: Curve.EaseOut }))
          .onClick((): void => {
            // 拦截底层点击防止重复提交
          })

        Column({ space: 12 }) {
          LoadingProgress()
            .width(36)
            .height(36)
            .color(this.主题.Emerald)

          if (this.提示文字.length > 0) {
            Text(this.提示文字)
              .fontSize(13.5)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.TextPrimary)
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .textAlign(TextAlign.Center)
          }
        }
        .constraintSize({ minWidth: 136, maxWidth: 260 })
        .padding({ left: 26, right: 26, top: 22, bottom: 22 })
        .alignItems(HorizontalAlign.Center)
        .justifyContent(FlexAlign.Center)
        .backgroundColor(this.主题.BgSurface)
        .backgroundBlurStyle(BlurStyle.Regular)
        .borderRadius(24)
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
          radius: this.主题.isDark ? 0 : 16,
          color: this.主题.BorderSubtle,
          offsetX: 0,
          offsetY: this.主题.isDark ? 0 : 6
        })
        .transition(
          TransitionEffect.OPACITY
            .combine(TransitionEffect.scale({ x: 0.94, y: 0.94 }))
            .animation({ curve: curves.springMotion(0.36, 0.82) })
        )
      }
      .width('100%')
      .height('100%')
    }
  }
}
