//! 幂等单例 Tokio 运行时、受控线程预算、`rustls` 幂等初始化与 `AsyncTask` 防卡死桥接。
//!
//! 启用方式：`edk = { path = "...", features = ["tokio-rt"] }`（需要 TLS 时加 `"rustls-ring"`）。
//!
//! 设计要点：
//! 1. **单例幂等**：每个支持库内使用 `OnceLock<tokio::runtime::Runtime>` 保证多线程并发首次调用
//!    只初始化一次，绝不重复建池或竞态 panic；
//! 2. **受控线程预算**：区分 `IoServer`（如 `internet`，默认 `clamp(2, 16)`）与 `ClientPool`
//!    （如 `esql` / `redis` / `Exmlrpc` / `ESSLayer`，默认 `clamp(2, 4)`），避免同进程同时
//!    链接多个 Rust 静态库时默认按 CPU 核数拉爆线程数；并支持 `EASY_TOKIO_WORKERS` 环境变量覆写；
//! 3. **TLS 幂等初始化**：`ensure_rustls_ring_provider()` 幂等忽略重复注册错误；
//! 4. **Panic-Safe 协程桥接**：`spawn_async_fallible` 自动捕获异步任务 panic 并回传
//!    `AsyncTask::fail`，杜绝易语言 `@异步` 协程永久挂起。

#[cfg(feature = "tokio-rt")]
mod rt {
    use core::future::Future;
    use core::sync::atomic::{AtomicUsize, Ordering};
    use std::sync::OnceLock;

    use crate::host::AsyncTask;

    /// 运行时线程预算档位。
    #[derive(Copy, Clone, Debug, PartialEq, Eq)]
    pub enum RuntimeProfile {
        /// 高并发服务端（如 `internet` HTTP/2 + gRPC + WebSocket）：默认 `available_parallelism().clamp(2, 16)`。
        IoServer,
        /// 客户端/连接池/辅助协议库（如 `esql` / `redis` / `Exmlrpc` / `ESSLayer`）：默认 `available_parallelism().clamp(2, 4)`。
        ClientPool,
        /// 显式指定工作线程数（将被限制在 `1..=64`）。
        Custom(usize),
    }

    struct RuntimeConfig {
        thread_name: &'static str,
        profile: RuntimeProfile,
    }

    static RT_CONFIG: OnceLock<RuntimeConfig> = OnceLock::new();
    static WORKER_HINT: AtomicUsize = AtomicUsize::new(0);
    static TOKIO_RT: OnceLock<tokio::runtime::Runtime> = OnceLock::new();

    fn parse_env_workers(key: &str) -> Option<usize> {
        std::env::var(key)
            .ok()
            .and_then(|v| v.trim().parse::<usize>().ok())
            .filter(|&n| n > 0)
            .map(|n| n.clamp(1, 64))
    }

    fn resolve_worker_threads(thread_name: &str, profile: RuntimeProfile) -> usize {
        // 1. 专属环境变量（例如 thread_name="esql-tokio" -> EASY_TOKIO_WORKERS_ESQL）
        if let Some(prefix) = thread_name.split('-').next() {
            if !prefix.is_empty() {
                let mut key = String::with_capacity(20 + prefix.len());
                key.push_str("EASY_TOKIO_WORKERS_");
                for b in prefix.bytes() {
                    if b.is_ascii_alphanumeric() {
                        key.push((b as char).to_ascii_uppercase());
                    }
                }
                if let Some(n) = parse_env_workers(&key) {
                    return n;
                }
            }
        }
        // 2. 进程级统一环境变量
        if let Some(n) = parse_env_workers("EASY_TOKIO_WORKERS") {
            return n;
        }
        // 3. 启动前显式提示
        let hint = WORKER_HINT.load(Ordering::Acquire);
        if hint > 0 {
            return hint.clamp(1, 64);
        }
        // 4. 按档位自适应
        let cpus = std::thread::available_parallelism()
            .map(|n| n.get())
            .unwrap_or(4);
        match profile {
            RuntimeProfile::IoServer => cpus.clamp(2, 16),
            RuntimeProfile::ClientPool => cpus.clamp(2, 4),
            RuntimeProfile::Custom(n) => n.clamp(1, 64),
        }
    }

    /// 幂等设置工作线程数提示（在首次访问 `runtime()` 之前调用生效，重复调用安全）。
    #[inline]
    pub fn set_worker_threads_hint(workers: usize) {
        if workers > 0 {
            WORKER_HINT.store(workers.clamp(1, 64), Ordering::Release);
        }
    }

    /// 幂等登记当前支持库的运行时名称与预算档位（仅首次生效，线程安全）。
    #[inline]
    pub fn configure(thread_name: &'static str, profile: RuntimeProfile) {
        let _ = RT_CONFIG.set(RuntimeConfig {
            thread_name,
            profile,
        });
    }

    /// 幂等初始化并获取当前支持库的单例 Tokio 运行时。
    pub fn init_idempotent(
        thread_name: &'static str,
        profile: RuntimeProfile,
    ) -> &'static tokio::runtime::Runtime {
        configure(thread_name, profile);
        runtime()
    }

    /// 获取当前支持库的单例 Tokio 运行时（若尚未配置则使用 `ClientPool` 档位懒加载）。
    pub fn runtime() -> &'static tokio::runtime::Runtime {
        TOKIO_RT.get_or_init(|| {
            let cfg = RT_CONFIG.get_or_init(|| RuntimeConfig {
                thread_name: "easy-tokio",
                profile: RuntimeProfile::ClientPool,
            });
            let workers = resolve_worker_threads(cfg.thread_name, cfg.profile);
            tokio::runtime::Builder::new_multi_thread()
                .enable_all()
                .worker_threads(workers)
                .thread_name(cfg.thread_name)
                .build()
                .expect("edk::tokio_rt: failed to create singleton tokio runtime")
        })
    }

    /// 获取单例 Tokio `Handle`。
    #[inline]
    pub fn handle() -> &'static tokio::runtime::Handle {
        runtime().handle()
    }

    /// 幂等在单例运行时上同步阻塞执行 Future（自动处理嵌套在 Tokio 线程内调用的情况）。
    pub fn block_on<F: Future>(fut: F) -> F::Output {
        if let Ok(h) = tokio::runtime::Handle::try_current() {
            tokio::task::block_in_place(|| h.block_on(fut))
        } else {
            runtime().block_on(fut)
        }
    }

    /// 将异步 Future 桥接到易语言 `AsyncTask`（支持 `@异步` + `@可错误`），并保证 panic 安全：
    /// 即使内部发生未预期 panic 也会自动以错误码 `-1` 结束协程任务，防止调用方永久挂起。
    pub fn spawn_async_fallible<F, T, C>(source: &'static str, fut: F, complete: C) -> i64
    where
        F: Future<Output = Result<T, (i32, String)>> + Send + 'static,
        T: Send + 'static,
        C: FnOnce(AsyncTask, T) + Send + 'static,
    {
        let Some(task) = AsyncTask::new(source) else {
            return 0;
        };
        let task_id = task.id();
        let h = handle();
        h.spawn(async move {
            let inner = tokio::spawn(fut).await;
            if task.is_done() {
                return;
            }
            match inner {
                Ok(Ok(val)) => complete(task, val),
                Ok(Err((code, msg))) => task.fail(code, &msg),
                Err(join_err) => {
                    let msg = if join_err.is_panic() {
                        "异步任务执行期间发生内部异常 (panic)".to_string()
                    } else {
                        format!("异步任务被中止: {join_err}")
                    };
                    task.fail(-1, &msg);
                }
            }
        });
        task_id
    }
}

#[cfg(feature = "tokio-rt")]
pub use rt::{
    block_on, configure, handle, init_idempotent, runtime, set_worker_threads_hint,
    spawn_async_fallible, RuntimeProfile,
};

/// 幂等安装 `rustls` 的 `ring` 默认加密提供程序（多线程安全、重复调用不 panic）。
#[cfg(feature = "rustls-ring")]
pub fn ensure_rustls_ring_provider() {
    static INIT: std::sync::OnceLock<()> = std::sync::OnceLock::new();
    INIT.get_or_init(|| {
        #[allow(deprecated)]
        let _ = rustls::crypto::ring::default_provider().install_default();
    });
}

#[cfg(test)]
mod tests {
    #[cfg(feature = "tokio-rt")]
    #[test]
    fn tokio_singleton_is_idempotent_and_runs_futures() {
        use super::*;
        set_worker_threads_hint(2);
        let rt1 = init_idempotent("test-tokio", RuntimeProfile::ClientPool);
        let rt2 = init_idempotent("ignored-second", RuntimeProfile::IoServer);
        assert!(core::ptr::eq(rt1, rt2));
        let sum = block_on(async { 20 + 22 });
        assert_eq!(sum, 42);
    }

    #[cfg(feature = "rustls-ring")]
    #[test]
    fn rustls_provider_init_is_idempotent() {
        super::ensure_rustls_ring_provider();
        super::ensure_rustls_ring_provider();
    }
}
