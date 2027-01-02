//! FFI 边界 panic 拦截辅助函数，防止 Rust 栈展开跨越 `extern "C"` / `extern "system"` 接口边界。

use std::panic::{catch_unwind, AssertUnwindSafe};

/// 在 FFI 边界内执行闭包；若发生意外 panic，则返回指定的安全默认值。
#[inline]
#[allow(dead_code)]
pub(crate) fn guard_or<T, F: FnOnce() -> T>(default: T, f: F) -> T {
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(value) => value,
        Err(_) => default,
    }
}

/// 在 FFI 边界内执行闭包；若发生意外 panic，则调用回退闭包生成返回值（如 Win32 默认过程）。
#[inline]
#[allow(dead_code)]
pub(crate) fn guard_or_else<T, F: FnOnce() -> T, D: FnOnce() -> T>(fallback: D, f: F) -> T {
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(value) => value,
        Err(_) => fallback(),
    }
}

/// 在无返回值的 FFI 边界内执行闭包，拦截内部意外 panic。
#[inline]
#[allow(dead_code)]
pub(crate) fn guard_void<F: FnOnce()>(f: F) {
    let _ = catch_unwind(AssertUnwindSafe(f));
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicBool, Ordering};

    #[test]
    fn guard_or_returns_value_and_catches_panic() {
        assert_eq!(guard_or(-1, || 42), 42);
        assert_eq!(
            guard_or(-1, || -> i32 {
                panic!("simulated ffi panic");
            }),
            -1
        );
    }

    #[test]
    fn guard_or_else_invokes_fallback_only_on_panic() {
        let called = AtomicBool::new(false);
        let ok = guard_or_else(
            || {
                called.store(true, Ordering::SeqCst);
                99
            },
            || 7,
        );
        assert_eq!(ok, 7);
        assert!(!called.load(Ordering::SeqCst));

        let recovered = guard_or_else(
            || {
                called.store(true, Ordering::SeqCst);
                99
            },
            || -> i32 {
                panic!("simulated wndproc panic");
            },
        );
        assert_eq!(recovered, 99);
        assert!(called.load(Ordering::SeqCst));
    }

    #[test]
    fn guard_void_catches_panic_across_extern_c() {
        extern "C" fn panicking_entry(flag: i32) -> i32 {
            guard_or(-1, || {
                if flag != 0 {
                    panic!("extern c panic");
                }
                1
            })
        }
        extern "C" fn panicking_void() {
            guard_void(|| {
                panic!("extern c void panic");
            });
        }

        assert_eq!(panicking_entry(0), 1);
        assert_eq!(panicking_entry(1), -1);
        panicking_void();
    }
}
