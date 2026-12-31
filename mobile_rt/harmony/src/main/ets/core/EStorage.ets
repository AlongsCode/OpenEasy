/**
 * OpenEasy HarmonyOS Core Runtime — 本地配置与沙盒文件模块 (EStorage)
 *
 * 1:1 API-isomorphic to Android `:core` `E本地配置` & `E文件`.
 * Powered by HarmonyOS NEXT API 12+ `@kit.ArkData` (`preferences`) and `@kit.CoreFileKit` (`fileIo`).
 */

import { preferences } from '@kit.ArkData';
import { fileIo as fs } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';
import { 到字节集, 字节集到文本 } from './EBytes';

/**
 * 轻量本地键值配置封装（基于 HarmonyOS `@kit.ArkData` `preferences`）
 *
 * 1:1 对齐 Android `E本地配置`（基于 `SharedPreferences`）。
 * 写入操作立即更新内存缓存并异步 `flush()` 落盘，避免阻塞 UI 线程。
 */
export class E本地配置 {
  private readonly store: preferences.Preferences;

  constructor(store: preferences.Preferences) {
    this.store = store;
  }

  /** 使用应用上下文打开指定名称的本地配置表（默认 `"openeasy_prefs"`） */
  static 打开(context: common.Context, 配置名: string = 'openeasy_prefs'): E本地配置 {
    const options: preferences.Options = { name: 配置名 };
    const pref: preferences.Preferences = preferences.getPreferencesSync(context, options);
    return new E本地配置(pref);
  }

  private 异步落盘(): void {
    this.store.flush().catch((_err: Error): void => {
      // 落盘异常静默降级，避免未捕获 Promise 拒绝
    });
  }

  /** 写入文本配置项 */
  写文本(键: string, 值: string): void {
    this.store.putSync(键, 值);
    this.异步落盘();
  }

  /** 读取文本配置项；不存在时返回默认值 */
  读文本(键: string, 默认值: string = ''): string {
    const raw: preferences.ValueType = this.store.getSync(键, 默认值);
    return typeof raw === 'string' ? raw : 默认值;
  }

  /** 写入整数配置项 */
  写整数(键: string, 值: number): void {
    this.store.putSync(键, Math.trunc(值));
    this.异步落盘();
  }

  /** 读取整数配置项；不存在时返回默认值 */
  读整数(键: string, 默认值: number = 0): number {
    const raw: preferences.ValueType = this.store.getSync(键, 默认值);
    return typeof raw === 'number' && Number.isFinite(raw) ? Math.trunc(raw) : 默认值;
  }

  /** 写入长整数配置项 */
  写长整数(键: string, 值: number): void {
    this.store.putSync(键, Math.trunc(值));
    this.异步落盘();
  }

  /** 读取长整数配置项；不存在时返回默认值 */
  读长整数(键: string, 默认值: number = 0): number {
    const raw: preferences.ValueType = this.store.getSync(键, 默认值);
    return typeof raw === 'number' && Number.isFinite(raw) ? Math.trunc(raw) : 默认值;
  }

  /** 写入小数配置项 */
  写小数(键: string, 值: number): void {
    this.store.putSync(键, 值);
    this.异步落盘();
  }

  /** 读取小数配置项；不存在时返回默认值 */
  读小数(键: string, 默认值: number = 0): number {
    const raw: preferences.ValueType = this.store.getSync(键, 默认值);
    return typeof raw === 'number' && Number.isFinite(raw) ? raw : 默认值;
  }

  /** 写入逻辑型配置项 */
  写逻辑(键: string, 值: boolean): void {
    this.store.putSync(键, 值);
    this.异步落盘();
  }

  /** 读取逻辑型配置项；不存在时返回默认值 */
  读逻辑(键: string, 默认值: boolean = false): boolean {
    const raw: preferences.ValueType = this.store.getSync(键, 默认值);
    return typeof raw === 'boolean' ? raw : 默认值;
  }

  /** 判断配置项是否存在 */
  是否存在(键: string): boolean {
    return this.store.hasSync(键);
  }

  /** 删除指定配置键 */
  删除键(键: string): void {
    this.store.deleteSync(键);
    this.异步落盘();
  }

  /** 清空本配置表中的全部键值 */
  清空(): void {
    this.store.clearSync();
    this.异步落盘();
  }
}

function 确保父目录存在(文件路径: string): void {
  const 规范路径: string = 文件路径.replace(/\\/g, '/');
  const 末尾斜杠: number = 规范路径.lastIndexOf('/');
  if (末尾斜杠 <= 0) {
    return;
  }
  const 父目录: string = 规范路径.slice(0, 末尾斜杠);
  if (!fs.accessSync(父目录)) {
    fs.mkdirSync(父目录, true);
  }
}

/**
 * 沙盒文件与目录读写工具集（基于 HarmonyOS `@kit.CoreFileKit` `fileIo`）
 *
 * 1:1 对齐 Android `E文件`。
 */
export class E文件 {
  /** 将 UTF-8 文本写入指定文件路径（自动创建不存在的父目录） */
  static 写文本文件(路径: string, 内容: string, 追加: boolean = false): boolean {
    return E文件.写字节集文件(路径, 到字节集(内容), 追加);
  }

  /** 读取指定 UTF-8 文本文件全部内容；文件不存在或读取失败返回默认值 */
  static 读文本文件(路径: string, 默认值: string = ''): string {
    try {
      if (!fs.accessSync(路径)) {
        return 默认值;
      }
      const stat: fs.Stat = fs.statSync(路径);
      if (!stat.isFile()) {
        return 默认值;
      }
      const 数据: Uint8Array = E文件.读字节集文件(路径);
      return 字节集到文本(数据);
    } catch (_err) {
      return 默认值;
    }
  }

  /** 将字节集写入指定文件路径（自动创建不存在的父目录） */
  static 写字节集文件(路径: string, 数据: Uint8Array, 追加: boolean = false): boolean {
    let file: fs.File | undefined = undefined;
    try {
      确保父目录存在(路径);
      const mode: number = 追加
        ? fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.APPEND
        : fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC;
      file = fs.openSync(路径, mode);
      const 拷贝缓冲: ArrayBuffer = 数据.slice(0).buffer;
      fs.writeSync(file.fd, 拷贝缓冲);
      return true;
    } catch (_err) {
      return false;
    } finally {
      if (file !== undefined) {
        try {
          fs.closeSync(file);
        } catch (_closeErr) {
          // 忽略关闭异常
        }
      }
    }
  }

  /** 读取指定文件的全部字节；文件不存在或读取失败返回空字节集 */
  static 读字节集文件(路径: string): Uint8Array {
    let file: fs.File | undefined = undefined;
    try {
      if (!fs.accessSync(路径)) {
        return new Uint8Array(0);
      }
      const stat: fs.Stat = fs.statSync(路径);
      if (!stat.isFile() || stat.size <= 0) {
        return new Uint8Array(0);
      }
      file = fs.openSync(路径, fs.OpenMode.READ_ONLY);
      const 缓冲: ArrayBuffer = new ArrayBuffer(stat.size);
      const 实际读取: number = fs.readSync(file.fd, 缓冲);
      return new Uint8Array(缓冲, 0, Math.max(0, 实际读取));
    } catch (_err) {
      return new Uint8Array(0);
    } finally {
      if (file !== undefined) {
        try {
          fs.closeSync(file);
        } catch (_closeErr) {
          // 忽略关闭异常
        }
      }
    }
  }

  /** 判断文件或目录是否存在 */
  static 文件是否存在(路径: string): boolean {
    try {
      return fs.accessSync(路径);
    } catch (_err) {
      return false;
    }
  }

  /** 删除指定文件或目录（目录递归删除） */
  static 删除文件(路径: string): boolean {
    try {
      if (!fs.accessSync(路径)) {
        return false;
      }
      const stat: fs.Stat = fs.statSync(路径);
      if (stat.isDirectory()) {
        fs.rmdirSync(路径);
      } else {
        fs.unlinkSync(路径);
      }
      return true;
    } catch (_err) {
      return false;
    }
  }

  /** 列举指定目录下的直接子项，按名称升序排列 */
  static 列举目录(
    目录路径: string,
    仅文件: boolean = false,
    返回绝对路径: boolean = false
  ): string[] {
    try {
      if (!fs.accessSync(目录路径)) {
        return [];
      }
      const stat: fs.Stat = fs.statSync(目录路径);
      if (!stat.isDirectory()) {
        return [];
      }
      const 规范目录: string = 目录路径.endsWith('/') ? 目录路径.slice(0, -1) : 目录路径;
      const 名称列表: string[] = fs.listFileSync(规范目录);
      名称列表.sort();

      const 结果: string[] = [];
      for (let i: number = 0; i < 名称列表.length; i++) {
        const 名称: string = 名称列表[i];
        const 完整路径: string = `${规范目录}/${名称}`;
        if (仅文件) {
          try {
            if (!fs.statSync(完整路径).isFile()) {
              continue;
            }
          } catch (_statErr) {
            continue;
          }
        }
        结果.push(返回绝对路径 ? 完整路径 : 名称);
      }
      return 结果;
    } catch (_err) {
      return [];
    }
  }

  /** 返回当前应用私有持久化沙盒目录绝对路径 */
  static 取沙盒目录(context: common.Context): string {
    return context.filesDir;
  }

  /** 返回当前应用私有缓存目录绝对路径 */
  static 取缓存目录(context: common.Context): string {
    return context.cacheDir;
  }
}
