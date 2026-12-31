/**
 * OpenEasy HarmonyOS Core Runtime — 系统交互、设备信息与传感器模块 (ESystem)
 *
 * 1:1 API-isomorphic to Android `:core` `ESystem`, `E水平仪读数`, and `E水平仪传感器`.
 * Powered by HarmonyOS NEXT API 12+ `@kit.ArkUI`, `@kit.BasicServicesKit`,
 * `@kit.SensorServiceKit`, and `@kit.AbilityKit`.
 */

import { display, promptAction } from '@kit.ArkUI';
import { deviceInfo, pasteboard } from '@kit.BasicServicesKit';
import { sensor, vibrator } from '@kit.SensorServiceKit';
import { bundleManager, common, Want } from '@kit.AbilityKit';

/** 屏幕逻辑宽高（单位：vp，与 Android dp 1:1 等价） */
export interface E屏幕尺寸 {
  宽: number;
  高: number;
}

/** 倾角二元组（单位：度） */
export interface E倾角结果 {
  横滚角: number;
  俯仰角: number;
}

/**
 * 水平仪单次采样读数（1:1 对齐 Android `E水平仪读数`）
 */
export interface E水平仪读数 {
  横滚角: number;
  俯仰角: number;
  ax: number;
  ay: number;
  az: number;
  时间戳纳秒: number;
}

/**
 * HarmonyOS 系统交互、设备信息与触觉反馈工具集（1:1 对齐 Android `ESystem`）
 */
export class ESystem {
  /** 获取当前默认屏幕宽高（单位：vp，等价于 Android dp） */
  static 取屏幕宽高Dp(): E屏幕尺寸 {
    try {
      const info: display.Display = display.getDefaultDisplaySync();
      const density: number = info.densityPixels > 0 ? info.densityPixels : 1;
      return {
        宽: info.width / density,
        高: info.height / density
      };
    } catch (_err) {
      return { 宽: 360, 高: 780 };
    }
  }

  /**
   * 触发一次性触觉震动反馈（需声明 `ohos.permission.VIBRATE`，缺权限或模拟器静默忽略）
   */
  static 震动反馈(时长毫秒: number = 30, _强度: number = 128): void {
    const 安全时长: number = Math.max(1, Math.trunc(时长毫秒));
    try {
      const effect: vibrator.VibrateTime = {
        type: 'time',
        duration: 安全时长
      };
      const attr: vibrator.VibrateAttribute = {
        id: 0,
        usage: 'touch'
      };
      vibrator.startVibration(effect, attr).catch((_err: Error): void => {
        // 缺少权限或无马达硬件时静默降级
      });
    } catch (_err) {
      // 忽略异常
    }
  }

  /** 将纯文本写入系统剪贴板；成功返回 true */
  static 复制剪贴板(文本: string, _标签: string = 'OpenEasy'): boolean {
    try {
      const data: pasteboard.PasteData = pasteboard.createData(
        pasteboard.MIMETYPE_TEXT_PLAIN,
        文本
      );
      const board: pasteboard.SystemPasteboard = pasteboard.getSystemPasteboard();
      board.setDataSync(data);
      return true;
    } catch (_err) {
      return false;
    }
  }

  /** 读取系统剪贴板首项纯文本内容；无内容时返回空文本 `""` */
  static 读剪贴板(): string {
    try {
      const board: pasteboard.SystemPasteboard = pasteboard.getSystemPasteboard();
      if (!board.hasDataSync()) {
        return '';
      }
      const data: pasteboard.PasteData = board.getDataSync();
      const text: string = data.getPrimaryText();
      return text !== undefined ? text : '';
    } catch (_err) {
      return '';
    }
  }

  /** 通过系统 Want 调起文本分享面板；成功拉起返回 true */
  static 分享文本(context: common.UIAbilityContext, 文本: string, 标题: string = '分享'): boolean {
    try {
      const want: Want = {
        action: 'ohos.want.action.sendData',
        type: 'text/plain',
        parameters: {
          'ability.params.stream': 文本,
          'ohos.extra.param.key.title': 标题,
          'ohos.extra.param.key.content': 文本
        }
      };
      context.startAbility(want).catch((_err: Error): void => {
        // 无可用分享接收方时静默降级
      });
      return true;
    } catch (_err) {
      return false;
    }
  }

  /** 弹出系统 Toast 轻提示（基于 `@kit.ArkUI` `promptAction`） */
  static 轻提示(消息: string, 长时显示: boolean = false): void {
    try {
      promptAction.showToast({
        message: 消息,
        duration: 长时显示 ? 3500 : 2000
      });
    } catch (_err) {
      // 非 UI 上下文静默忽略
    }
  }

  /** 返回当前应用版本名；获取失败时返回 `"unknown"` */
  static 取应用版本名(): string {
    try {
      const info: bundleManager.BundleInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_DEFAULT
      );
      return info.versionName.length > 0 ? info.versionName : 'unknown';
    } catch (_err) {
      return 'unknown';
    }
  }

  /** 返回规范化设备品牌与型号文本 */
  static 取设备型号(): string {
    try {
      const brand: string = deviceInfo.brand.trim();
      const model: string = (deviceInfo.marketName.length > 0
        ? deviceInfo.marketName
        : deviceInfo.productModel
      ).trim();
      if (brand.length === 0) {
        return model.length > 0 ? model : 'HarmonyOS Device';
      }
      if (model.length === 0) {
        return brand;
      }
      if (model.toLowerCase().startsWith(brand.toLowerCase())) {
        return model;
      }
      return `${brand} ${model}`;
    } catch (_err) {
      return 'HarmonyOS Device';
    }
  }
}

const 弧度转角度: number = 180.0 / Math.PI;

/**
 * 基于 HarmonyOS 加速度传感器（`@kit.SensorServiceKit`）的水平仪封装
 *
 * 内置一阶低通滤波消除手部微抖，1:1 对齐 Android `E水平仪传感器`。
 */
export class E水平仪传感器 {
  private readonly alpha: number;
  private activeCallback: ((data: sensor.AccelerometerResponse) => void) | undefined = undefined;
  private initialized: boolean = false;
  private fx: number = 0;
  private fy: number = 0;
  private fz: number = 0;

  constructor(低通滤波系数: number = 0.18) {
    this.alpha = Math.min(1.0, Math.max(0.01, 低通滤波系数));
  }

  /** 纯数学倾角计算函数（1:1 对齐 Android `E水平仪传感器.计算倾角`） */
  static 计算倾角(ax: number, ay: number, az: number): E倾角结果 {
    const roll: number = Math.atan2(ax, Math.hypot(ay, az)) * 弧度转角度;
    const pitch: number = Math.atan2(ay, Math.hypot(ax, az)) * 弧度转角度;
    return { 横滚角: roll, 俯仰角: pitch };
  }

  /**
   * 开始监听水平仪倾角变化
   * @param 回调 读数回调函数
   * @param 采样间隔纳秒 采样周期（默认 60_000_000 ns ≈ 60ms，对应 UI 刷新率）
   */
  开始监听(回调: (读数: E水平仪读数) => void, 采样间隔纳秒: number = 60000000): boolean {
    this.停止监听();
    this.initialized = false;

    const listener: (data: sensor.AccelerometerResponse) => void = (
      data: sensor.AccelerometerResponse
    ): void => {
      if (!this.initialized) {
        this.fx = data.x;
        this.fy = data.y;
        this.fz = data.z;
        this.initialized = true;
      } else {
        this.fx += this.alpha * (data.x - this.fx);
        this.fy += this.alpha * (data.y - this.fy);
        this.fz += this.alpha * (data.z - this.fz);
      }
      const 倾角: E倾角结果 = E水平仪传感器.计算倾角(this.fx, this.fy, this.fz);
      const 读数: E水平仪读数 = {
        横滚角: 倾角.横滚角,
        俯仰角: 倾角.俯仰角,
        ax: this.fx,
        ay: this.fy,
        az: this.fz,
        时间戳纳秒: data.timestamp
      };
      回调(读数);
    };

    try {
      sensor.on(sensor.SensorId.ACCELEROMETER, listener, { interval: 采样间隔纳秒 });
      this.activeCallback = listener;
      return true;
    } catch (_err) {
      this.activeCallback = undefined;
      return false;
    }
  }

  /** 停止传感器监听 */
  停止监听(): void {
    if (this.activeCallback === undefined) {
      return;
    }
    try {
      sensor.off(sensor.SensorId.ACCELEROMETER, this.activeCallback);
    } catch (_err) {
      // 忽略注销异常
    }
    this.activeCallback = undefined;
  }
}
