/**
 * OpenEasy HarmonyOS ArkUI Components — Pulsr Liquid Glass 交互表单控件组 (EFormControls)
 *
 * 1:1 API & visual isomorphic to Android `:ui` `EFormControls.kt`:
 * - `E输入框` / `EGlassTextField` (Liquid Glass `TextInput` / `TextArea` with focus ring & password mode)
 * - `E开关` / `EGlassSwitch` (Liquid Glass row + ArkUI `Toggle(ToggleType.Switch)` with Emerald accent)
 * - `E滑块` / `EGlassSlider` (Liquid Glass card + ArkUI `Slider` with Emerald active track & value pill)
 *
 * Strict ArkTS compliance:
 * - ZERO `any`, ZERO `unknown`, ZERO `var`, ZERO `for..in`
 * - Explicit parameter & return types everywhere
 * - ZERO hardcoded theme hex colors (100% `E主题色板` tokens from `./ETheme`)
 */

import { curves } from '@kit.ArkUI';
import { ESystem } from '../core/ESystem';
import { E主题色板, 取当前主题色板 } from './ETheme';

/**
 * Pulsr Liquid Glass 液态玻璃输入框（1:1 对齐 Android `E输入框` / `EGlassTextField`）
 *
 * 单行及密码模式使用 ArkUI `TextInput`，多行文本模式自动切换为 ArkUI `TextArea`。
 */
@Component
export struct E输入框 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 内容: string = '';
  @Prop 标签: string = '';
  @Prop 占位提示: string = '';
  @Prop 密码模式: boolean = false;
  @Prop 单行: boolean = true;
  @Prop 启用: boolean = true;
  变更回调?: (新值: string) => void;

  @State private 已聚焦: boolean = false;

  private 是否使用单行输入(): boolean {
    return this.单行 || this.密码模式;
  }

  private 触发内容变更(新值: string): void {
    if (this.启用 && this.变更回调 !== undefined) {
      this.变更回调(新值);
    }
  }

  build(): void {
    Column({ space: 6 }) {
      if (this.标签.length > 0) {
        Text(this.标签)
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.已聚焦 ? this.主题.Emerald : this.主题.TextSecondary)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .margin({ left: 2 })
      }

      Column() {
        if (this.是否使用单行输入()) {
          TextInput({ text: this.内容, placeholder: this.占位提示 })
            .type(this.密码模式 ? InputType.Password : InputType.Normal)
            .fontSize(15)
            .fontColor(this.主题.TextPrimary)
            .placeholderColor(this.主题.TextMuted)
            .placeholderFont({ size: 14.5, weight: FontWeight.Normal })
            .caretColor(this.主题.Emerald)
            .backgroundColor(Color.Transparent)
            .width('100%')
            .height(44)
            .padding({ left: 14, right: 14, top: 0, bottom: 0 })
            .enabled(this.启用)
            .onFocus((): void => {
              this.已聚焦 = true;
            })
            .onBlur((): void => {
              this.已聚焦 = false;
            })
            .onChange((新值: string): void => {
              this.触发内容变更(新值);
            })
        } else {
          TextArea({ text: this.内容, placeholder: this.占位提示 })
            .fontSize(15)
            .fontColor(this.主题.TextPrimary)
            .placeholderColor(this.主题.TextMuted)
            .placeholderFont({ size: 14.5, weight: FontWeight.Normal })
            .caretColor(this.主题.Emerald)
            .backgroundColor(Color.Transparent)
            .width('100%')
            .constraintSize({ minHeight: 96 })
            .padding({ left: 14, right: 14, top: 10, bottom: 10 })
            .enabled(this.启用)
            .onFocus((): void => {
              this.已聚焦 = true;
            })
            .onBlur((): void => {
              this.已聚焦 = false;
            })
            .onChange((新值: string): void => {
              this.触发内容变更(新值);
            })
        }
      }
      .width('100%')
      .backgroundColor(this.主题.BgSurface)
      .backgroundBlurStyle(BlurStyle.Thin)
      .borderRadius(16)
      .border({
        width: this.已聚焦 ? 1.5 : 1,
        color: {
          top: this.已聚焦 ? this.主题.Emerald : this.主题.GlassRimTop,
          left: this.已聚焦 ? this.主题.Emerald : this.主题.BorderSubtle,
          right: this.已聚焦 ? this.主题.Emerald : this.主题.BorderSubtle,
          bottom: this.已聚焦 ? this.主题.Emerald : this.主题.GlassRimBottom
        }
      })
      .shadow({
        radius: this.主题.isDark ? 0 : 10,
        color: this.主题.BorderSubtle,
        offsetX: 0,
        offsetY: this.主题.isDark ? 0 : 3
      })
      .animation({ curve: curves.springMotion(0.32, 0.84) })
      .clip(true)
    }
    .width('100%')
    .alignItems(HorizontalAlign.Start)
    .opacity(this.启用 ? 1.0 : 0.52)
  }
}

/** 英文跨平台别名（对齐 Android `EGlassTextField`） */
@Component
export struct EGlassTextField {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 内容: string = '';
  @Prop 标签: string = '';
  @Prop 占位提示: string = '';
  @Prop 密码模式: boolean = false;
  @Prop 单行: boolean = true;
  @Prop 启用: boolean = true;
  变更回调?: (新值: string) => void;

  build(): void {
    E输入框({
      主题: this.主题,
      内容: this.内容,
      标签: this.标签,
      占位提示: this.占位提示,
      密码模式: this.密码模式,
      单行: this.单行,
      启用: this.启用,
      变更回调: this.变更回调
    })
  }
}

/**
 * Pulsr Liquid Glass 开关组件（1:1 对齐 Android `E开关` / `EGlassSwitch`）
 *
 * 带有标签或副标题时呈现液态玻璃行卡片，纯开关模式可直接内联嵌入任意容器。
 */
@Component
export struct E开关 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 已开启: boolean = false;
  @Prop 标签: string = '';
  @Prop 副标题: string = '';
  @Prop 启用: boolean = true;
  切换回调?: (新状态: boolean) => void;

  private 解析滑块圆点色(): string {
    return this.主题.isDark ? this.主题.TextPrimary : this.主题.ActionPrimaryFg;
  }

  private 触发切换(新状态: boolean): void {
    if (this.启用 && this.切换回调 !== undefined) {
      ESystem.震动反馈(12);
      this.切换回调(新状态);
    }
  }

  build(): void {
    if (this.标签.length > 0 || this.副标题.length > 0) {
      Row({ space: 12 }) {
        Column({ space: 2 }) {
          if (this.标签.length > 0) {
            Text(this.标签)
              .fontSize(14.5)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.主题.TextPrimary)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          if (this.副标题.length > 0) {
            Text(this.副标题)
              .fontSize(12)
              .lineHeight(17)
              .fontColor(this.主题.TextSecondary)
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)
        .onClick((): void => {
          this.触发切换(!this.已开启);
        })

        Toggle({ type: ToggleType.Switch, isOn: this.已开启 })
          .selectedColor(this.主题.Emerald)
          .switchPointColor(this.解析滑块圆点色())
          .enabled(this.启用)
          .onChange((isOn: boolean): void => {
            this.触发切换(isOn);
          })
      }
      .width('100%')
      .padding({ left: 16, right: 14, top: 12, bottom: 12 })
      .alignItems(VerticalAlign.Center)
      .backgroundColor(this.主题.BgSurface)
      .backgroundBlurStyle(BlurStyle.Thin)
      .borderRadius(18)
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
        radius: this.主题.isDark ? 0 : 10,
        color: this.主题.BorderSubtle,
        offsetX: 0,
        offsetY: this.主题.isDark ? 0 : 3
      })
      .opacity(this.启用 ? 1.0 : 0.5)
    } else {
      Toggle({ type: ToggleType.Switch, isOn: this.已开启 })
        .selectedColor(this.主题.Emerald)
        .switchPointColor(this.解析滑块圆点色())
        .enabled(this.启用)
        .opacity(this.启用 ? 1.0 : 0.5)
        .onChange((isOn: boolean): void => {
          this.触发切换(isOn);
        })
    }
  }
}

/** 英文跨平台别名（对齐 Android `EGlassSwitch`） */
@Component
export struct EGlassSwitch {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 已开启: boolean = false;
  @Prop 标签: string = '';
  @Prop 副标题: string = '';
  @Prop 启用: boolean = true;
  切换回调?: (新状态: boolean) => void;

  build(): void {
    E开关({
      主题: this.主题,
      已开启: this.已开启,
      标签: this.标签,
      副标题: this.副标题,
      启用: this.启用,
      切换回调: this.切换回调
    })
  }
}

/**
 * Pulsr Liquid Glass 连续值滑块组件（1:1 对齐 Android `E滑块` / `EGlassSlider`）
 *
 * 采用 ArkUI `Slider` 与 `E主题色板.Emerald` / `RingTrack` 双色轨道，右上角实时展示当前读数胶囊。
 */
@Component
export struct E滑块 {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 当前值: number = 0;
  @Prop 最小值: number = 0;
  @Prop 最大值: number = 100;
  @Prop 标签: string = '';
  @Prop 单位: string = '';
  @Prop 启用: boolean = true;
  变更回调?: (新值: number) => void;

  private 解析显示值(): number {
    const 下界: number = Number.isFinite(this.最小值) ? this.最小值 : 0;
    const 上界: number = Number.isFinite(this.最大值) && this.最大值 >= 下界 ? this.最大值 : 下界;
    const 原始: number = Number.isFinite(this.当前值) ? this.当前值 : 下界;
    return Math.max(下界, Math.min(上界, 原始));
  }

  private 格式化读数(): string {
    const 数值: number = this.解析显示值();
    const 文本: string =
      Math.abs(数值 - Math.round(数值)) < 0.001 ? `${Math.round(数值)}` : 数值.toFixed(1);
    return this.单位.length > 0 ? `${文本}${this.单位}` : 文本;
  }

  private 解析滑块圆点色(): string {
    return this.主题.isDark ? this.主题.TextPrimary : this.主题.ActionPrimaryFg;
  }

  build(): void {
    Column({ space: 6 }) {
      Row() {
        if (this.标签.length > 0) {
          Text(this.标签)
            .fontSize(14)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.主题.TextPrimary)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)
        } else {
          Blank()
        }

        Text(this.格式化读数())
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.主题.Emerald)
          .padding({ left: 9, right: 9, top: 3, bottom: 3 })
          .backgroundColor(this.主题.EmeraldContainer)
          .borderRadius(999)
          .maxLines(1)
          .margin({ left: 8 })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      Slider({
        value: this.当前值,
        min: this.最小值,
        max: this.最大值,
        style: SliderStyle.OutSet
      })
        .width('100%')
        .selectedColor(this.主题.Emerald)
        .trackColor(this.主题.RingTrack)
        .blockColor(this.解析滑块圆点色())
        .blockBorderColor(this.主题.Emerald)
        .blockBorderWidth(1.5)
        .trackThickness(5)
        .enabled(this.启用)
        .onChange((新值: number, _mode: SliderChangeMode): void => {
          if (this.启用 && this.变更回调 !== undefined) {
            this.变更回调(新值);
          }
        })
    }
    .width('100%')
    .padding({ left: 16, right: 16, top: 12, bottom: 10 })
    .backgroundColor(this.主题.BgSurface)
    .backgroundBlurStyle(BlurStyle.Thin)
    .borderRadius(18)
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
      radius: this.主题.isDark ? 0 : 10,
      color: this.主题.BorderSubtle,
      offsetX: 0,
      offsetY: this.主题.isDark ? 0 : 3
    })
    .opacity(this.启用 ? 1.0 : 0.5)
  }
}

/** 英文跨平台别名（对齐 Android `EGlassSlider`） */
@Component
export struct EGlassSlider {
  @Prop 主题: E主题色板 = 取当前主题色板();
  @Prop 当前值: number = 0;
  @Prop 最小值: number = 0;
  @Prop 最大值: number = 100;
  @Prop 标签: string = '';
  @Prop 单位: string = '';
  @Prop 启用: boolean = true;
  变更回调?: (新值: number) => void;

  build(): void {
    E滑块({
      主题: this.主题,
      当前值: this.当前值,
      最小值: this.最小值,
      最大值: this.最大值,
      标签: this.标签,
      单位: this.单位,
      启用: this.启用,
      变更回调: this.变更回调
    })
  }
}
