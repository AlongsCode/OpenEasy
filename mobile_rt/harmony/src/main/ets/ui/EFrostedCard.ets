/**
 * OpenEasy HarmonyOS ArkUI Components — 毛玻璃表面与行动组件 (E毛玻璃卡片 / EFrostedCard)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `ESurfaces.kt`:
 * - `E毛玻璃卡片` / `EFrostedCard` (`@Component` + `@BuilderParam`, top specular border, soft shadow)
 * - `E香槟洞察卡` / `EChampagneInsightCard` (`#EBE2CE` Light / `#3A3323` Dark)
 * - `E主操作按钮` / `EPrimaryActionButton` (Obsidian `#161618` Light / Ivory `#F4F3EF` Dark)
 * - `E胶囊标签` / `EPillBadge`
 */

import { E主题色板, 取当前主题色板 } from './ETheme';

/**
 * 毛玻璃半透明表面卡片：顶部微光边线 + 柔和景深阴影 + `@BuilderParam` 内容插槽（1:1 对齐 Android `E毛玻璃卡片`）
 */
@Component
export struct E毛玻璃卡片 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 圆角: number = 24;
  @Prop 内边距: number = 0;
  @Prop 背景色: string = '';
  @Prop 阴影半径: number = -1;
  点击回调?: () => void;

  @Builder
  默认空内容(): void {
  }

  @BuilderParam 内容: () => void = this.默认空内容;

  private 解析背景色(): string {
    return this.背景色.length > 0 ? this.背景色 : this.主题.BgSurface;
  }

  private 解析阴影半径(): number {
    if (this.阴影半径 >= 0) {
      return this.阴影半径;
    }
    return this.主题.isDark ? 0 : 12;
  }

  build(): void {
    Stack({ alignContent: Alignment.Top }) {
      Column() {
        this.内容();
      }
      .width('100%')
      .padding(this.内边距)

      // 顶部 1vp 微光描边线
      Row()
        .width('92%')
        .height(1)
        .linearGradient({
          direction: GradientDirection.Right,
          colors: [
            ['#00FFFFFF', 0.0],
            [this.主题.GlassRimTop, 0.5],
            ['#00FFFFFF', 1.0]
          ]
        })
        .hitTestBehavior(HitTestMode.None)
    }
    .width('100%')
    .backgroundColor(this.解析背景色())
    .backgroundBlurStyle(BlurStyle.Thin)
    .borderRadius(this.圆角)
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
      radius: this.解析阴影半径(),
      color: this.主题.isDark ? '#00000000' : '#14000000',
      offsetX: 0,
      offsetY: this.主题.isDark ? 0 : 4
    })
    .clip(true)
    .onClick(() => {
      if (this.点击回调 !== undefined) {
        this.点击回调();
      }
    })
  }
}

/** 英文跨平台别名组件（对齐 Android `EFrostedCard`） */
@Component
export struct EFrostedCard {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 圆角: number = 24;
  @Prop 内边距: number = 0;
  @Prop 背景色: string = '';
  @Prop 阴影半径: number = -1;
  点击回调?: () => void;

  @Builder
  默认空内容(): void {
  }

  @BuilderParam 内容: () => void = this.默认空内容;

  build(): void {
    E毛玻璃卡片({
      主题: this.主题,
      圆角: this.圆角,
      内边距: this.内边距,
      背景色: this.背景色,
      阴影半径: this.阴影半径,
      点击回调: this.点击回调
    }) {
      this.内容();
    }
  }
}

/**
 * 标志性暖香槟洞察卡（浅瓷白 `#EBE2CE` / 暖炭黑 `#3A3323`，1:1 对齐 Android `E香槟洞察卡`）
 */
@Component
export struct E香槟洞察卡 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 标题: string = '';
  @Prop 正文: string = '';
  @Prop 操作文字: string = '';
  @Prop 标签列表: string[] = [];
  点击回调?: () => void;

  @Builder
  默认空底部(): void {
  }

  @BuilderParam 底部内容: () => void = this.默认空底部;
  @Prop 显示底部插槽: boolean = false;

  build(): void {
    Column({ space: 0 }) {
      Row() {
        Text(this.标题)
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.主题.InsightInk)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .layoutWeight(1)

        if (this.操作文字.length > 0) {
          Row({ space: 2 }) {
            Text(this.操作文字)
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.InsightSecondary)
            Text('›')
              .fontSize(16)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.InsightSecondary)
          }
          .margin({ left: 8 })
        }
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.正文.length > 0) {
        Text(this.正文)
          .fontSize(13)
          .lineHeight(19)
          .fontColor(this.主题.InsightSecondary)
          .maxLines(3)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .margin({ top: 6 })
          .width('100%')
      }

      if (this.标签列表.length > 0) {
        Flex({ wrap: FlexWrap.Wrap }) {
          ForEach(this.标签列表, (标签: string, 索引: number) => {
            Text(标签)
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.InsightInk)
              .backgroundColor(this.主题.isDark ? '#1CF4EDDE' : '#14282217')
              .borderRadius(999)
              .padding({ left: 10, right: 10, top: 4, bottom: 4 })
              .margin({ right: 6, bottom: 6 })
          }, (标签: string, 索引: number): string => `${索引}_${标签}`)
        }
        .width('100%')
        .margin({ top: 10 })
      }

      if (this.显示底部插槽) {
        Column() {
          this.底部内容();
        }
        .width('100%')
        .margin({ top: 10 })
      }
    }
    .width('100%')
    .padding(18)
    .backgroundColor(this.主题.InsightSurface)
    .borderRadius(24)
    .border({
      width: 1,
      color: this.主题.InsightBorder
    })
    .shadow({
      radius: this.主题.isDark ? 0 : 8,
      color: this.主题.isDark ? '#00000000' : '#0F000000',
      offsetX: 0,
      offsetY: this.主题.isDark ? 0 : 2
    })
    .onClick(() => {
      if (this.点击回调 !== undefined) {
        this.点击回调();
      }
    })
  }
}

/** 英文跨平台别名（对齐 Android `EChampagneInsightCard`） */
@Component
export struct EChampagneInsightCard {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 标题: string = '';
  @Prop 正文: string = '';
  @Prop 操作文字: string = '';
  @Prop 标签列表: string[] = [];
  点击回调?: () => void;

  build(): void {
    E香槟洞察卡({
      主题: this.主题,
      标题: this.标题,
      正文: this.正文,
      操作文字: this.操作文字,
      标签列表: this.标签列表,
      点击回调: this.点击回调
    })
  }
}

/**
 * 曜石黑 (`#161618` 浅色) / 象牙白 (`#F4F3EF` 深色) 单色主行动按钮（1:1 对齐 Android `E主操作按钮`）
 *
 * 当设置 `副标题` 或 `眉标` 时自动切换为 Pulsr Hero 宽幅行动胶囊（圆角 24vp + 44vp 图标圆徽）。
 */
@Component
export struct E主操作按钮 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 文字: string = '';
  @Prop 副标题: string = '';
  @Prop 眉标: string = '';
  @Prop 图标字符: string = '';
  @Prop 圆角: number = -1;
  @Prop 启用: boolean = true;
  点击回调?: () => void;

  private 是否英雄样式(): boolean {
    return this.副标题.length > 0 || this.眉标.length > 0;
  }

  private 解析圆角(): number {
    if (this.圆角 >= 0) {
      return this.圆角;
    }
    return this.是否英雄样式() ? 24 : 999;
  }

  build(): void {
    Row() {
      if (this.是否英雄样式()) {
        if (this.图标字符.length > 0) {
          Column() {
            Text(this.图标字符)
              .fontSize(20)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.ActionPrimaryFg)
          }
          .width(44)
          .height(44)
          .borderRadius(22)
          .backgroundColor(this.主题.isDark ? '#24121214' : '#24FAF9F7')
          .justifyContent(FlexAlign.Center)
          .alignItems(HorizontalAlign.Center)
          .margin({ right: 14 })
        }

        Column({ space: 2 }) {
          if (this.眉标.length > 0) {
            Text(this.眉标)
              .fontSize(10)
              .fontWeight(FontWeight.Medium)
              .letterSpacing(1.4)
              .fontColor(this.主题.ActionPrimarySub)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          Text(this.文字)
            .fontSize(17.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.主题.ActionPrimaryFg)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
          if (this.副标题.length > 0) {
            Text(this.副标题)
              .fontSize(11.5)
              .fontColor(this.主题.ActionPrimarySub)
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)
      } else {
        if (this.图标字符.length > 0) {
          Column() {
            Text(this.图标字符)
              .fontSize(16)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.ActionPrimaryFg)
          }
          .width(30)
          .height(30)
          .borderRadius(15)
          .backgroundColor(this.主题.isDark ? '#24121214' : '#24FAF9F7')
          .justifyContent(FlexAlign.Center)
          .alignItems(HorizontalAlign.Center)
          .margin({ right: 10 })
        }
        Text(this.文字)
          .fontSize(15)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.主题.ActionPrimaryFg)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
    }
    .width(this.是否英雄样式() ? '100%' : 'auto')
    .justifyContent(this.是否英雄样式() ? FlexAlign.Start : FlexAlign.Center)
    .alignItems(VerticalAlign.Center)
    .padding(
      this.是否英雄样式()
        ? { left: 18, right: 18, top: 16, bottom: 16 }
        : { left: 20, right: 20, top: 12, bottom: 12 }
    )
    .backgroundColor(this.主题.ActionPrimaryBg)
    .borderRadius(this.解析圆角())
    .opacity(this.启用 ? 1.0 : 0.45)
    .shadow({
      radius: this.主题.isDark ? 0 : 14,
      color: this.主题.isDark ? '#00000000' : '#22000000',
      offsetX: 0,
      offsetY: this.主题.isDark ? 0 : 4
    })
    .enabled(this.启用)
    .onClick(() => {
      if (this.启用 && this.点击回调 !== undefined) {
        this.点击回调();
      }
    })
  }
}

/** 英文跨平台别名（对齐 Android `EPrimaryActionButton`） */
@Component
export struct EPrimaryActionButton {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 文字: string = '';
  @Prop 副标题: string = '';
  @Prop 眉标: string = '';
  @Prop 图标字符: string = '';
  @Prop 圆角: number = -1;
  @Prop 启用: boolean = true;
  点击回调?: () => void;

  build(): void {
    E主操作按钮({
      主题: this.主题,
      文字: this.文字,
      副标题: this.副标题,
      眉标: this.眉标,
      图标字符: this.图标字符,
      圆角: this.圆角,
      启用: this.启用,
      点击回调: this.点击回调
    })
  }
}

/** 轻量胶囊状态标签（1:1 对齐 Android `E胶囊标签`） */
@Component
export struct E胶囊标签 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 文字: string = '';
  @Prop 前景色: string = '';
  @Prop 背景色: string = '';
  @Prop 图标字符: string = '';
  点击回调?: () => void;

  build(): void {
    Row({ space: 5 }) {
      if (this.图标字符.length > 0) {
        Text(this.图标字符)
          .fontSize(12)
          .fontColor(this.前景色.length > 0 ? this.前景色 : this.主题.TextSecondary)
      }
      Text(this.文字)
        .fontSize(11.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.前景色.length > 0 ? this.前景色 : this.主题.TextSecondary)
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
    }
    .padding({ left: 10, right: 10, top: 4.5, bottom: 4.5 })
    .backgroundColor(this.背景色.length > 0 ? this.背景色 : this.主题.BgSurfaceElevated)
    .borderRadius(999)
    .onClick(() => {
      if (this.点击回调 !== undefined) {
        this.点击回调();
      }
    })
  }
}

/** 英文跨平台别名（对齐 Android `EPillBadge`） */
@Component
export struct EPillBadge {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 文字: string = '';
  @Prop 前景色: string = '';
  @Prop 背景色: string = '';
  @Prop 图标字符: string = '';
  点击回调?: () => void;

  build(): void {
    E胶囊标签({
      主题: this.主题,
      文字: this.文字,
      前景色: this.前景色,
      背景色: this.背景色,
      图标字符: this.图标字符,
      点击回调: this.点击回调
    })
  }
}
