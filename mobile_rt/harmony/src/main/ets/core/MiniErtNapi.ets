/**
 * OpenEasy HarmonyOS Core Runtime — Rust MiniERT NAPI 桥接与安全降级层 (MiniErtNapi)
 *
 * 1:1 API-isomorphic to Android `:core` `MiniErtNative` and `mobile_rt/miniert/src/c_api.rs`.
 * Declares the native ABI methods exported by `libopeneasy_miniert.so`:
 * - `取内核版本` / `nativeVersion`
 * - `运行ABI自检` / `nativeAbiSelfCheck`
 * - `取内存统计` / `nativeAllocStatsJson`
 * - `原生SHA256` / `nativeSha256Hex`
 * - `原生体态评分` / `nativeEvalPostureScore`
 * - `加载EDK支持库` / `nativeLoadEdkLib`
 * - `调用EDK文本命令` / `nativeInvokeEdkTextCmd`
 * - `卸载EDK支持库` / `nativeUnloadEdkLib`
 * - `已加载EDK库数` / `nativeLoadedEdkCount`
 *
 * When `libopeneasy_miniert.so` is not bundled or bound (e.g. Previewer / unit tests),
 * every method transparently falls back to a bit-accurate pure ArkTS implementation
 * matching `mobile_rt/miniert/src/crypto_algo.rs` and Android `MiniErtNative.kt`.
 */

import { 到字节集, 取SHA256 } from './EBytes';
import { EJson } from './ECollections';

/** `libopeneasy_miniert.so` HarmonyOS NAPI 原生模块接口契约 */
export interface EMiniErtNapiModule {
  nativeVersion(): string;
  nativeAbiSelfCheck(): boolean;
  nativeAllocStatsJson(): string;
  nativeSha256Hex(data: Uint8Array): string;
  nativeEvalPostureScore(
    headTiltDeg: number,
    shoulderDiffPct: number,
    cvaDeg: number,
    kyphosisDeg: number,
    pelvicDeg: number
  ): string;
  nativeLoadEdkLib?(path: string): string;
  nativeInvokeEdkTextCmd?(handle: number, cmdName: string, argsJson: string): string;
  nativeUnloadEdkLib?(handle: number): boolean;
  nativeLoadedEdkCount?(): number;
}

const SHA256_NIST_ABC_EXPECTED: string =
  'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad';

function 清理有限数(数值: number, 默认值: number): number {
  return Number.isFinite(数值) ? 数值 : 默认值;
}

function 保留一位小数(数值: number): number {
  return Math.round(数值 * 10.0) / 10.0;
}

function 序列化文本参数数组Json(参数列表: string[]): string {
  const 序列化项列表: string[] = [];
  for (let i: number = 0; i < 参数列表.length; i++) {
    const 文本: string = 参数列表[i];
    const 输出: string[] = ['"'];
    for (let j: number = 0; j < 文本.length; j++) {
      const 码: number = 文本.charCodeAt(j);
      if (码 === 34) {
        输出.push('\\"');
      } else if (码 === 92) {
        输出.push('\\\\');
      } else if (码 === 8) {
        输出.push('\\b');
      } else if (码 === 12) {
        输出.push('\\f');
      } else if (码 === 10) {
        输出.push('\\n');
      } else if (码 === 13) {
        输出.push('\\r');
      } else if (码 === 9) {
        输出.push('\\t');
      } else if (码 < 32) {
        const hex: string = 码.toString(16);
        输出.push('\\u' + '0'.repeat(4 - hex.length) + hex);
      } else {
        输出.push(文本.charAt(j));
      }
    }
    输出.push('"');
    序列化项列表.push(输出.join(''));
  }
  return '[' + 序列化项列表.join(',') + ']';
}

function 构建EDK加载降级Json(库路径: string, 原因: string): string {
  return EJson.新建对象()
    .置键值('ok', false)
    .置键值('handle', 0)
    .置键值('path', 库路径)
    .置键值('name', '')
    .置键值('version', '')
    .置键值('commands', [])
    .置键值('error', 原因)
    .置键值('fallback', true)
    .置键值('engine', 'ArkTS-Fallback')
    .到文本();
}

function 构建EDK调用降级Json(句柄: number, 命令名: string, 参数Json: string, 原因: string): string {
  return EJson.新建对象()
    .置键值('ok', false)
    .置键值('handle', 句柄)
    .置键值('command', 命令名)
    .置键值('text', '')
    .置键值('active_blocks_delta', 0)
    .置键值('active_bytes_delta', 0)
    .置键值('args_json', 参数Json)
    .置键值('error', 原因)
    .置键值('fallback', true)
    .置键值('engine', 'ArkTS-Fallback')
    .到文本();
}

function 构建ArkTS内存降级Json(): string {
  return EJson.新建对象()
    .置键值('active_blocks', 0)
    .置键值('active_bytes', 0)
    .置键值('total_allocs', 0)
    .置键值('total_frees', 0)
    .置键值('total_reallocs', 0)
    .置键值('peak_bytes', 0)
    .置键值('failed_allocs', 0)
    .置键值('fallback', true)
    .置键值('engine', 'ArkTS-Fallback')
    .到文本();
}

function 计算体态评分降级Json(
  headTiltDeg: number,
  shoulderDiffPct: number,
  cvaDeg: number,
  kyphosisDeg: number,
  pelvicDeg: number
): string {
  const headTilt: number = Math.abs(清理有限数(headTiltDeg, 0.0));
  const shoulderDiff: number = Math.abs(清理有限数(shoulderDiffPct, 0.0));
  const cva: number = 清理有限数(cvaDeg, 50.0);
  const kyphosis: number = 清理有限数(kyphosisDeg, 32.0);
  const pelvic: number = 清理有限数(pelvicDeg, 8.0);

  // 正面体态扣分（与 mobile_rt/miniert/src/crypto_algo.rs 完全一致）
  const headPenalty: number = Math.min(Math.max(headTilt - 1.0, 0.0) * 3.2, 50.0);
  const shoulderPenalty: number = Math.min(Math.max(shoulderDiff - 1.0, 0.0) * 4.5, 50.0);
  const frontRaw: number = Math.min(100.0, Math.max(0.0, 100.0 - headPenalty - shoulderPenalty));

  // 侧面矢状面体态扣分
  const cvaForwardPenalty: number = Math.min(Math.max(50.0 - cva, 0.0) * 2.2, 40.0);
  const cvaHyperPenalty: number = Math.min(Math.max(cva - 65.0, 0.0) * 0.8, 10.0);
  const cvaPenalty: number = Math.min(cvaForwardPenalty + cvaHyperPenalty, 40.0);

  let kyphosisPenalty: number = 0.0;
  if (kyphosis > 40.0) {
    kyphosisPenalty = Math.min((kyphosis - 40.0) * 1.6, 35.0);
  } else if (kyphosis < 20.0) {
    kyphosisPenalty = Math.min((20.0 - kyphosis) * 1.2, 35.0);
  }

  let pelvicPenalty: number = 0.0;
  if (pelvic > 12.0) {
    pelvicPenalty = Math.min((pelvic - 12.0) * 1.8, 25.0);
  } else if (pelvic < 0.0) {
    pelvicPenalty = Math.min(-pelvic * 1.8, 25.0);
  }

  const sideRaw: number = Math.min(
    100.0,
    Math.max(0.0, 100.0 - cvaPenalty - kyphosisPenalty - pelvicPenalty)
  );
  const overallRaw: number = Math.min(100.0, Math.max(0.0, frontRaw * 0.45 + sideRaw * 0.55));

  const front: number = 保留一位小数(frontRaw);
  const side: number = 保留一位小数(sideRaw);
  const overall: number = 保留一位小数(overallRaw);

  let grade: string;
  if (overall >= 90.0) {
    grade = 'A';
  } else if (overall >= 80.0) {
    grade = 'B';
  } else if (overall >= 70.0) {
    grade = 'C';
  } else if (overall >= 60.0) {
    grade = 'D';
  } else {
    grade = 'E';
  }

  return (
    `{"overall":${overall.toFixed(1)},"front":${front.toFixed(1)},` +
    `"side":${side.toFixed(1)},"grade":"${grade}","engine":"ArkTS-Fallback","fallback":true}`
  );
}

/**
 * Rust MiniERT HarmonyOS NAPI 桥接类（1:1 对齐 Android `MiniErtNative`）
 */
export class MiniErtNapi {
  private static nativeModule: EMiniErtNapiModule | undefined = undefined;
  private static loadError: string | null = 'libopeneasy_miniert.so not bound';

  /** 标识 `libopeneasy_miniert.so` 原生模块是否已成功绑定 */
  static get isNativeLoaded(): boolean {
    return MiniErtNapi.nativeModule !== undefined;
  }

  /** 原生库未绑定时的可读诊断信息；绑定成功时为 null */
  static get nativeLoadError(): string | null {
    return MiniErtNapi.loadError;
  }

  /**
   * 由宿主 HarmonyOS EntryAbility 在启动时注入已加载的 `libopeneasy_miniert.so` NAPI 模块。
   */
  static 绑定原生模块(模块: EMiniErtNapiModule): void {
    MiniErtNapi.nativeModule = 模块;
    MiniErtNapi.loadError = null;
  }

  /** 解除原生模块绑定并切回纯 ArkTS 安全降级路径（用于测试或容灾） */
  static 解绑原生模块(原因: string = 'unbound'): void {
    MiniErtNapi.nativeModule = undefined;
    MiniErtNapi.loadError = 原因;
  }

  /** 1. 获取 MiniERT 内核版本文本 */
  static 取内核版本(): string {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined) {
      try {
        return mod.nativeVersion();
      } catch (err) {
        const msg: string = err instanceof Error ? err.message : String(err);
        return `OpenEasy-MiniERT-ArkTS-Fallback (napi-error: ${msg})`;
      }
    }
    return 'OpenEasy-MiniERT-ArkTS-Fallback (native-not-loaded)';
  }

  /** 2. 运行 MiniERT ABI 自检并返回结构化 JSON 报告 */
  static 运行ABI自检(): string {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined) {
      try {
        const ok: boolean = mod.nativeAbiSelfCheck();
        return EJson.新建对象()
          .置键值('passed', ok)
          .置键值('fallback', false)
          .置键值('engine', 'MiniERT-Rust-Native')
          .到文本();
      } catch (err) {
        const msg: string = err instanceof Error ? err.message : String(err);
        return EJson.新建对象()
          .置键值('passed', false)
          .置键值('fallback', true)
          .置键值('engine', 'ArkTS-Fallback')
          .置键值('error', msg)
          .到文本();
      }
    }

    const sha256Ok: boolean = 取SHA256('abc') === SHA256_NIST_ABC_EXPECTED;
    return EJson.新建对象()
      .置键值('passed', sha256Ok)
      .置键值('sha256_ok', sha256Ok)
      .置键值('fallback', true)
      .置键值('engine', 'ArkTS-Fallback')
      .置键值(
        'reason',
        MiniErtNapi.loadError !== null ? MiniErtNapi.loadError : 'native library unavailable'
      )
      .到文本();
  }

  /** 运行原生 ABI 自检并返回布尔结果（原生未加载时返回 false 以区分真机原生验证） */
  static 运行ABI自检是否通过(): boolean {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod === undefined) {
      return false;
    }
    try {
      return mod.nativeAbiSelfCheck();
    } catch (_err) {
      return false;
    }
  }

  /** 3. 获取 MiniERT 内存分配统计 JSON */
  static 取内存统计(): string {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined) {
      try {
        return mod.nativeAllocStatsJson();
      } catch (_err) {
        return 构建ArkTS内存降级Json();
      }
    }
    return 构建ArkTS内存降级Json();
  }

  /** 4. 计算字节集或 UTF-8 文本的 SHA-256 摘要（64 位小写十六进制） */
  static 原生SHA256(数据: Uint8Array | string): string {
    const 字节集: Uint8Array = typeof 数据 === 'string' ? 到字节集(数据) : 数据;
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined) {
      try {
        return mod.nativeSha256Hex(字节集);
      } catch (_err) {
        return 取SHA256(字节集);
      }
    }
    return 取SHA256(字节集);
  }

  /** 5. 计算体态生物力学综合评分 JSON（1:1 对齐 Rust MiniERT & Android `MiniErtNative`） */
  static 原生体态评分(
    headTiltDeg: number,
    shoulderDiffPct: number,
    cvaDeg: number,
    kyphosisDeg: number,
    pelvicDeg: number
  ): string {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined) {
      try {
        return mod.nativeEvalPostureScore(
          headTiltDeg,
          shoulderDiffPct,
          cvaDeg,
          kyphosisDeg,
          pelvicDeg
        );
      } catch (_err) {
        return 计算体态评分降级Json(
          headTiltDeg,
          shoulderDiffPct,
          cvaDeg,
          kyphosisDeg,
          pelvicDeg
        );
      }
    }
    return 计算体态评分降级Json(
      headTiltDeg,
      shoulderDiffPct,
      cvaDeg,
      kyphosisDeg,
      pelvicDeg
    );
  }

  /** 6. 动态加载原生 EDK `.so` 支持库并返回包含句柄与元信息的 JSON 结果 */
  static 加载EDK支持库(库路径: string): string {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined && mod.nativeLoadEdkLib !== undefined) {
      try {
        return mod.nativeLoadEdkLib(库路径);
      } catch (err) {
        const msg: string = err instanceof Error ? err.message : String(err);
        return 构建EDK加载降级Json(库路径, msg);
      }
    }
    const 原因: string =
      mod === undefined
        ? (MiniErtNapi.loadError !== null ? MiniErtNapi.loadError : 'native library unavailable')
        : 'nativeLoadEdkLib not exported by native module';
    return 构建EDK加载降级Json(库路径, 原因);
  }

  /** 7. 调用已加载 EDK 支持库的文本协议命令并返回 JSON 结果 */
  static 调用EDK文本命令(句柄: number, 命令名: string, 参数列表: string[] = []): string {
    const 规范句柄: number = Number.isFinite(句柄) ? Math.trunc(句柄) : 0;
    const 参数Json: string = 序列化文本参数数组Json(参数列表);
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined && mod.nativeInvokeEdkTextCmd !== undefined) {
      try {
        return mod.nativeInvokeEdkTextCmd(规范句柄, 命令名, 参数Json);
      } catch (err) {
        const msg: string = err instanceof Error ? err.message : String(err);
        return 构建EDK调用降级Json(规范句柄, 命令名, 参数Json, msg);
      }
    }
    const 原因: string =
      mod === undefined
        ? (MiniErtNapi.loadError !== null ? MiniErtNapi.loadError : 'native library unavailable')
        : 'nativeInvokeEdkTextCmd not exported by native module';
    return 构建EDK调用降级Json(规范句柄, 命令名, 参数Json, 原因);
  }

  /** 8. 卸载指定句柄对应的 EDK `.so` 支持库（未绑定原生库、句柄无效或失败时安全返回 false） */
  static 卸载EDK支持库(句柄: number): boolean {
    const 规范句柄: number = Number.isFinite(句柄) ? Math.trunc(句柄) : 0;
    if (规范句柄 <= 0) {
      return false;
    }
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined && mod.nativeUnloadEdkLib !== undefined) {
      try {
        return mod.nativeUnloadEdkLib(规范句柄);
      } catch (_err) {
        return false;
      }
    }
    return false;
  }

  /** 9. 查询当前进程中通过 MiniERT 已加载的 EDK 支持库数量（未绑定原生库时返回 0） */
  static 已加载EDK库数(): number {
    const mod: EMiniErtNapiModule | undefined = MiniErtNapi.nativeModule;
    if (mod !== undefined && mod.nativeLoadedEdkCount !== undefined) {
      try {
        const 数量: number = mod.nativeLoadedEdkCount();
        return Number.isFinite(数量) ? Math.max(0, Math.trunc(数量)) : 0;
      } catch (_err) {
        return 0;
      }
    }
    return 0;
  }
}

/** 与 Android `MiniErtNative` 对齐的便捷跨平台别名 */
export const MiniErtNative = MiniErtNapi;
