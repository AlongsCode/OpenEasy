/**
 * OpenEasy MiniERT HarmonyOS NAPI Native Module Type Declarations (libopeneasy_miniert.so).
 *
 * Mirrors the native ABI entry points of Android `MiniErtNative` & `mobile_rt/miniert/src/c_api.rs`:
 * - `nativeVersion` / `取内核版本`
 * - `nativeAbiSelfCheck` / `运行ABI自检`
 * - `nativeAllocStatsJson` / `取内存统计`
 * - `nativeSha256Hex` / `原生SHA256`
 * - `nativeEvalPostureScore` / `原生体态评分`
 * - `nativeLoadEdkLib` / `加载EDK支持库`
 * - `nativeInvokeEdkTextCmd` / `调用EDK文本命令`
 * - `nativeUnloadEdkLib` / `卸载EDK支持库`
 * - `nativeLoadedEdkCount` / `已加载EDK库数`
 */

export declare const nativeVersion: () => string;
export declare const nativeAbiSelfCheck: () => boolean;
export declare const nativeAllocStatsJson: () => string;
export declare const nativeSha256Hex: (data: Uint8Array) => string;
export declare const nativeEvalPostureScore: (
  headTiltDeg: number,
  shoulderDiffPct: number,
  cvaDeg: number,
  kyphosisDeg: number,
  pelvicDeg: number
) => string;
export declare const nativeLoadEdkLib: ((path: string) => string) | undefined;
export declare const nativeInvokeEdkTextCmd:
  | ((handle: number, cmdName: string, argsJson: string) => string)
  | undefined;
export declare const nativeUnloadEdkLib: ((handle: number) => boolean) | undefined;
export declare const nativeLoadedEdkCount: (() => number) | undefined;

export declare const 取内核版本: () => string;
export declare const 运行ABI自检: () => string;
export declare const 取内存统计: () => string;
export declare const 原生SHA256: (输入: Uint8Array | string) => string;
export declare const 原生体态评分: (
  headTiltDeg: number,
  shoulderDiffPct: number,
  cvaDeg: number,
  kyphosisDeg: number,
  pelvicDeg: number
) => string;
export declare const 加载EDK支持库: ((库路径: string) => string) | undefined;
export declare const 调用EDK文本命令:
  | ((句柄: number, 命令名: string, 参数列表?: string[]) => string)
  | undefined;
export declare const 卸载EDK支持库: ((句柄: number) => boolean) | undefined;
export declare const 已加载EDK库数: (() => number) | undefined;
