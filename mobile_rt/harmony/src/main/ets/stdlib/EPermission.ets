/**
 * OpenEasy HarmonyOS Standard Library — 运行时权限管理模块 (EPermission)
 *
 * 1:1 API-isomorphic to Android `:stdlib` `E权限类型` & `E权限`.
 * Maps unified Chinese permission identifiers to official HarmonyOS NEXT
 * `ohos.permission.*` names and supports pluggable `@kit.AbilityKit`
 * `abilityAccessCtrl` verification hooks.
 */

/** 统一跨平台运行时权限枚举（1:1 对齐 Android `E权限类型`） */
export enum E权限类型 {
  相机 = '相机',
  相册 = '相册',
  定位 = '定位',
  麦克风 = '麦克风',
  蓝牙 = '蓝牙',
  通知 = '通知'
}

/**
 * 可插拔 HarmonyOS `abilityAccessCtrl` 授权检查钩子契约。
 *
 * 真机应用启动时可调用 `E权限.设置授权检查器(...)` 对接
 * `abilityAccessCtrl.createAtManager().checkAccessTokenSync(...)` 与
 * `requestPermissionsFromUser(...)`。
 */
export interface E权限检查适配器 {
  检查权限(鸿蒙权限名: string): boolean;
  申请权限?(鸿蒙权限列表: string[]): Promise<boolean>;
}

/**
 * HarmonyOS NEXT 权限映射与状态查询工具（1:1 对齐 Android `E权限`）
 */
export class E权限 {
  private static 检查器: E权限检查适配器 | null = null;

  /** 注册 HarmonyOS `abilityAccessCtrl` 权限检查/申请适配器 */
  static 设置授权检查器(检查器: E权限检查适配器 | null): void {
    E权限.检查器 = 检查器;
  }

  /** 获取当前已注册的权限检查器 */
  static 取授权检查器(): E权限检查适配器 | null {
    return E权限.检查器;
  }

  /** 重置为默认回退模式（预览器/单测未授权） */
  static 重置授权检查器(): void {
    E权限.检查器 = null;
  }

  /** 按中文名称或常用英文别名解析 `E权限类型`；未匹配时返回 `null`（1:1 对齐 Android `E权限.解析权限类型`） */
  static 解析权限类型(权限名: string): E权限类型 | null {
    const 原始: string = 权限名.trim();
    if (原始.length === 0) {
      return null;
    }
    const 小写: string = 原始.toLowerCase();
    if (原始 === E权限类型.相机 || 小写 === 'camera') {
      return E权限类型.相机;
    }
    if (
      原始 === E权限类型.相册 ||
      小写 === 'album' ||
      小写 === 'photos' ||
      小写 === 'photo' ||
      小写 === 'gallery' ||
      小写 === 'media' ||
      小写 === 'storage'
    ) {
      return E权限类型.相册;
    }
    if (原始 === E权限类型.定位 || 小写 === 'location' || 小写 === 'gps') {
      return E权限类型.定位;
    }
    if (
      原始 === E权限类型.麦克风 ||
      小写 === 'microphone' ||
      小写 === 'mic' ||
      小写 === 'audio' ||
      小写 === 'record_audio'
    ) {
      return E权限类型.麦克风;
    }
    if (原始 === E权限类型.蓝牙 || 小写 === 'bluetooth' || 小写 === 'ble') {
      return E权限类型.蓝牙;
    }
    if (
      原始 === E权限类型.通知 ||
      小写 === 'notification' ||
      小写 === 'notifications' ||
      小写 === 'notify'
    ) {
      return E权限类型.通知;
    }
    return null;
  }

  /**
   * 将统一权限枚举或别名映射为精确的 HarmonyOS NEXT `ohos.permission.*` 权限名列表。
   * 若直接传入 `ohos.permission.*` 原生权限名，则原样单元素返回。
   */
  static 取鸿蒙权限名(权限: E权限类型 | string): string[] {
    const 原始: string = String(权限).trim();
    if (原始.length === 0) {
      return [];
    }
    if (原始.startsWith('ohos.permission.')) {
      return [原始];
    }

    const 类型: E权限类型 | null = E权限.解析权限类型(原始);
    if (类型 === E权限类型.相机) {
      return ['ohos.permission.CAMERA'];
    }
    if (类型 === E权限类型.相册) {
      return ['ohos.permission.READ_IMAGEVIDEO'];
    }
    if (类型 === E权限类型.定位) {
      return ['ohos.permission.APPROXIMATELY_LOCATION', 'ohos.permission.LOCATION'];
    }
    if (类型 === E权限类型.麦克风) {
      return ['ohos.permission.MICROPHONE'];
    }
    if (类型 === E权限类型.蓝牙) {
      return ['ohos.permission.ACCESS_BLUETOOTH'];
    }
    if (类型 === E权限类型.通知) {
      return ['ohos.permission.NOTIFICATION_CONTROLLER'];
    }
    return [];
  }

  /** 检查指定权限是否已授予（通过注册的 `abilityAccessCtrl` 钩子或安全降级返回 `false`） */
  static 是否已授权(权限: E权限类型 | string): boolean {
    const 权限列表: string[] = E权限.取鸿蒙权限名(权限);
    if (权限列表.length === 0) {
      return false;
    }
    const 检查器: E权限检查适配器 | null = E权限.检查器;
    if (检查器 === null) {
      return false;
    }
    try {
      const 规范类型: E权限类型 | null = E权限.解析权限类型(String(权限));
      if (规范类型 === E权限类型.定位) {
        // 对齐 Android 定位授权语义与 HarmonyOS 模糊定位规则：任一定位权限授予即视为可用
        for (let i: number = 0; i < 权限列表.length; i++) {
          if (检查器.检查权限(权限列表[i])) {
            return true;
          }
        }
        return false;
      }
      for (let i: number = 0; i < 权限列表.length; i++) {
        if (!检查器.检查权限(权限列表[i])) {
          return false;
        }
      }
      return true;
    } catch (_err) {
      return false;
    }
  }

  /** 异步向系统发起运行时权限申请（需先注册支持 `申请权限` 的检查器，否则回退为当前授权状态） */
  static async 申请权限(权限: E权限类型 | string): Promise<boolean> {
    const 权限列表: string[] = E权限.取鸿蒙权限名(权限);
    if (权限列表.length === 0) {
      return false;
    }
    if (E权限.是否已授权(权限)) {
      return true;
    }
    const 检查器: E权限检查适配器 | null = E权限.检查器;
    if (检查器 === null || 检查器.申请权限 === undefined) {
      return false;
    }
    try {
      return await 检查器.申请权限(权限列表);
    } catch (_err) {
      return false;
    }
  }

  /** 返回用于界面展示的权限状态摘要文本（`'已授权'` / `'待申请'`） */
  static 取权限状态摘要(权限: E权限类型 | string): string {
    return E权限.是否已授权(权限) ? '已授权' : '待申请';
  }
}
