/**
 * OpenEasy HarmonyOS Standard Library — 蓝牙与 BLE 状态工具模块 (EBluetooth)
 *
 * 1:1 API-isomorphic to Android `:stdlib` `E蓝牙设备` & `E蓝牙`.
 * Supports pluggable HarmonyOS `@kit.ConnectivityKit` (`access` / `ble`) adapter injection
 * with clean deterministic fallback for Previewer & Node unit tests.
 */

/** 发现到的蓝牙 / BLE 外设描述（1:1 对齐 Android `E蓝牙设备`） */
export interface E蓝牙设备 {
  名称: string;
  地址: string;
  信号强度: number;
  支持BLE: boolean;
}

/**
 * 可插拔 HarmonyOS `@kit.ConnectivityKit` 蓝牙适配契约。
 *
 * 真机运行时可注入 `access.getState()` / `ble.startBLEScan(...)` 实现。
 */
export interface E蓝牙适配器 {
  是否支持BLE(): boolean;
  是否已开启(): boolean;
  扫描设备?(超时毫秒: number): Promise<E蓝牙设备[]>;
}

/**
 * HarmonyOS 蓝牙与低功耗蓝牙 (BLE) 能力封装（1:1 对齐 Android `E蓝牙`）
 */
export class E蓝牙 {
  private static 适配器: E蓝牙适配器 | null = null;

  /** 注入 HarmonyOS `@kit.ConnectivityKit` 蓝牙适配器 */
  static 设置蓝牙适配器(适配器: E蓝牙适配器 | null): void {
    E蓝牙.适配器 = 适配器;
  }

  /** 获取当前已注册的蓝牙适配器 */
  static 取蓝牙适配器(): E蓝牙适配器 | null {
    return E蓝牙.适配器;
  }

  /** 重置为默认回退状态 */
  static 重置蓝牙适配器(): void {
    E蓝牙.适配器 = null;
  }

  /** 检查当前设备是否支持低功耗蓝牙 (BLE) */
  static 是否支持BLE(): boolean {
    const 适配器: E蓝牙适配器 | null = E蓝牙.适配器;
    if (适配器 === null) {
      return false;
    }
    try {
      return 适配器.是否支持BLE();
    } catch (_err) {
      return false;
    }
  }

  /** 检查当前系统蓝牙开关是否处于开启状态 */
  static 是否已开启(): boolean {
    const 适配器: E蓝牙适配器 | null = E蓝牙.适配器;
    if (适配器 === null) {
      return false;
    }
    try {
      return 适配器.是否已开启();
    } catch (_err) {
      return false;
    }
  }

  /**
   * 将 BLE RSSI 信号强度（dBm，越接近 0 信号越强）转换为易读中文信号等级文本
   * （阈值与文案 1:1 对齐 Android `:stdlib` `E蓝牙.取信号等级文本`）：
   * - `>= -60 dBm` -> `'极佳'`
   * - `-75..-61 dBm` -> `'良好'`
   * - `-88..-76 dBm` -> `'一般'`
   * - `< -88 dBm` -> `'较弱'`
   */
  static 取信号等级文本(rssi: number): string {
    if (!Number.isFinite(rssi)) {
      return '未知';
    }
    if (rssi >= -60) {
      return '极佳';
    }
    if (rssi >= -75) {
      return '良好';
    }
    if (rssi >= -88) {
      return '一般';
    }
    return '较弱';
  }

  /** 异步扫描附近蓝牙 / BLE 设备（未注入原生扫描适配器时安全返回空数组） */
  static async 扫描设备(超时毫秒: number = 5000): Promise<E蓝牙设备[]> {
    const 适配器: E蓝牙适配器 | null = E蓝牙.适配器;
    if (适配器 === null || 适配器.扫描设备 === undefined) {
      return [];
    }
    try {
      return await 适配器.扫描设备(Math.max(100, Math.trunc(超时毫秒)));
    } catch (_err) {
      return [];
    }
  }
}
