/**
 * OpenEasy HarmonyOS Core Runtime — 异步调度与事件总线模块 (EAsync)
 *
 * 1:1 API-isomorphic to Android `:core` `EAsync` & `E事件总线`.
 * Strict ArkTS (API 12+): zero `any` / `unknown`, typed pub/sub channels.
 */

/** 启动异步任务并统一捕获异常 */
export function 启动异步<T>(
  任务: () => Promise<T> | T,
  错误回调?: (错误: Error) => void
): Promise<T | undefined> {
  return Promise.resolve()
    .then((): Promise<T> | T => 任务())
    .catch((异常: Error): T | undefined => {
      const 规范错误: Error = 异常 instanceof Error ? 异常 : new Error(String(异常));
      if (错误回调 !== undefined) {
        错误回调(规范错误);
        return undefined;
      }
      throw 规范错误;
    });
}

/** 启动 IO 异步任务（HarmonyOS 主事件循环上通过微任务/异步 Promise 调度） */
export function 启动IO异步<T>(
  任务: () => Promise<T> | T,
  错误回调?: (错误: Error) => void
): Promise<T | undefined> {
  return 启动异步<T>(任务, 错误回调);
}

/** 切回主线程执行 UI 更新（ArkTS UI 线程单线程事件循环直接微任务调度） */
export function 切回主线程<T>(任务: () => Promise<T> | T): Promise<T> {
  return Promise.resolve().then((): Promise<T> | T => 任务());
}

/** 非阻塞异步延时（毫秒；毫秒 <= 0 时立即返回） */
export function 延时(毫秒: number): Promise<void> {
  const 等待毫秒: number = Math.trunc(毫秒);
  if (等待毫秒 <= 0) {
    return Promise.resolve();
  }
  return new Promise<void>((完成: () => void) => {
    setTimeout(() => {
      完成();
    }, 等待毫秒);
  });
}

/** 内部频道管理基接口（零 any/unknown 的类型擦除边界） */
interface E频道基类 {
  清空(): void;
  取订阅数(): number;
}

/** 强类型事件频道：零装箱、零强制转换的发布/订阅通道 */
export class E事件频道<T> implements E频道基类 {
  private 监听列表: Array<(载荷: T) => void> = [];

  /** 订阅事件，返回取消订阅句柄函数 */
  订阅(监听者: (载荷: T) => void): () => void {
    this.监听列表.push(监听者);
    return (): void => {
      this.取消订阅(监听者);
    };
  }

  /** 单次订阅事件（触发一次后自动退订） */
  单次订阅(监听者: (载荷: T) => void): () => void {
    const 包装器: (载荷: T) => void = (载荷: T): void => {
      this.取消订阅(包装器);
      监听者(载荷);
    };
    return this.订阅(包装器);
  }

  /** 取消订阅 */
  取消订阅(监听者: (载荷: T) => void): void {
    const 索引: number = this.监听列表.indexOf(监听者);
    if (索引 !== -1) {
      this.监听列表.splice(索引, 1);
    }
  }

  /** 发布事件到全部订阅者 */
  发布(载荷: T): void {
    const 快照: Array<(载荷: T) => void> = this.监听列表.slice(0);
    for (let i: number = 0; i < 快照.length; i++) {
      快照[i](载荷);
    }
  }

  清空(): void {
    this.监听列表 = [];
  }

  取订阅数(): number {
    return this.监听列表.length;
  }
}

/**
 * 强类型事件总线（1:1 对齐 Android `:core` `E事件总线`）
 *
 * 既支持 `E事件总线.全局` / 静态便捷方法，也支持创建独立实例 `new E事件总线()`。
 */
export class E事件总线 {
  static readonly 全局: E事件总线 = new E事件总线();

  private readonly 频道表: Map<string, E频道基类> = new Map<string, E频道基类>();

  static 订阅<T>(主题: string, 监听者: (数据: T) => void): () => void {
    return E事件总线.全局.订阅<T>(主题, 监听者);
  }

  static 发布<T>(主题: string, 数据: T): void {
    E事件总线.全局.发布<T>(主题, 数据);
  }

  static 尝试发布<T>(主题: string, 数据: T): boolean {
    return E事件总线.全局.尝试发布<T>(主题, 数据);
  }

  /** 获取或创建指定主题的强类型事件频道 */
  获取频道<T>(主题: string): E事件频道<T> {
    const 已有: E频道基类 | undefined = this.频道表.get(主题);
    if (已有 !== undefined) {
      return 已有 as E事件频道<T>;
    }
    const 新频道: E事件频道<T> = new E事件频道<T>();
    this.频道表.set(主题, 新频道);
    return 新频道;
  }

  /** 订阅指定主题事件，返回取消订阅函数 */
  订阅<T>(主题: string, 监听者: (数据: T) => void): () => void {
    return this.获取频道<T>(主题).订阅(监听者);
  }

  /** 单次订阅指定主题事件 */
  单次订阅<T>(主题: string, 监听者: (数据: T) => void): () => void {
    return this.获取频道<T>(主题).单次订阅(监听者);
  }

  /** 取消指定监听者订阅 */
  取消订阅<T>(主题: string, 监听者: (数据: T) => void): void {
    const 已有: E频道基类 | undefined = this.频道表.get(主题);
    if (已有 !== undefined) {
      (已有 as E事件频道<T>).取消订阅(监听者);
    }
  }

  /** 向指定主题发布事件 */
  发布<T>(主题: string, 数据: T): void {
    const 已有: E频道基类 | undefined = this.频道表.get(主题);
    if (已有 !== undefined) {
      (已有 as E事件频道<T>).发布(数据);
    }
  }

  /** 快速发布事件（有订阅者并投递完成返回 true） */
  尝试发布<T>(主题: string, 数据: T): boolean {
    const 已有: E频道基类 | undefined = this.频道表.get(主题);
    if (已有 === undefined || 已有.取订阅数() === 0) {
      return false;
    }
    (已有 as E事件频道<T>).发布(数据);
    return true;
  }

  /** 查询指定主题当前订阅者数量 */
  取订阅数(主题: string): number {
    const 已有: E频道基类 | undefined = this.频道表.get(主题);
    return 已有 !== undefined ? 已有.取订阅数() : 0;
  }

  /** 清空指定主题（省略参数则清空全部主题） */
  清空(主题?: string): void {
    if (主题 !== undefined) {
      const 已有: E频道基类 | undefined = this.频道表.get(主题);
      if (已有 !== undefined) {
        已有.清空();
        this.频道表.delete(主题);
      }
      return;
    }
    this.频道表.forEach((频道: E频道基类) => {
      频道.清空();
    });
    this.频道表.clear();
  }
}

/** 面向对象命名空间包装（与 Kotlin `object EAsync` 1:1 对齐） */
export class EAsync {
  static 启动异步<T>(
    任务: () => Promise<T> | T,
    错误回调?: (错误: Error) => void
  ): Promise<T | undefined> {
    return 启动异步<T>(任务, 错误回调);
  }

  static 启动IO异步<T>(
    任务: () => Promise<T> | T,
    错误回调?: (错误: Error) => void
  ): Promise<T | undefined> {
    return 启动IO异步<T>(任务, 错误回调);
  }

  static 切回主线程<T>(任务: () => Promise<T> | T): Promise<T> {
    return 切回主线程<T>(任务);
  }

  static 延时(毫秒: number): Promise<void> {
    return 延时(毫秒);
  }
}
