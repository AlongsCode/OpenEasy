//! Keep the original 32-bit fields. Never store native pointers in an Easy integer.
use std::collections::HashMap;
use std::sync::{Arc, LazyLock, Mutex, MutexGuard};

pub fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

// Do not hold the registry lock across blocking I/O. In-flight commands keep
// the object alive even if another thread closes its public handle.
pub struct Registry<T>(LazyLock<Mutex<HashMap<i32, Arc<T>>>>);

impl<T> Registry<T> {
    pub const fn new() -> Self {
        Self(LazyLock::new(|| Mutex::new(HashMap::new())))
    }

    pub fn add(&self, item: T, native: Option<i32>) -> i32 {
        use std::sync::atomic::{AtomicI32, Ordering};
        static NEXT: AtomicI32 = AtomicI32::new(1);
        let mut entries = lock(&self.0);
        let key = native.unwrap_or_else(|| loop {
            let n = NEXT.fetch_add(1, Ordering::Relaxed) & i32::MAX;
            if n != 0 && !entries.contains_key(&n) {
                break n;
            }
        });
        if key == 0 || entries.contains_key(&key) {
            return 0;
        }
        entries.insert(key, Arc::new(item));
        key
    }

    pub fn get(&self, id: i32) -> Option<Arc<T>> {
        lock(&self.0).get(&id).cloned()
    }

    pub fn take(&self, id: i32) -> Option<Arc<T>> {
        lock(&self.0).remove(&id)
    }

    pub fn close(&self, id: i32) {
        let old = self.take(id);
        drop(old);
    }
}
