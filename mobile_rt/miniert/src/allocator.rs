//! Thread-safe tracked allocator backing EDK `NRS_MALLOC`, `NRS_MFREE`,
//! and `NRS_MREALLOC`.
//!
//! Stores `(alloc_size, align)` metadata in a mutex-protected table indexed by
//! pointer address so `mrealloc` and `mfree` operate safely without UB even if
//! a caller double-frees or passes an unknown pointer, while maintaining
//! atomic telemetry counters (`active_blocks`, `active_bytes`, `total_allocs`,
//! `total_frees`, `total_reallocs`, `peak_bytes`, `failed_allocs`).

use std::alloc::{self, Layout};
use std::collections::HashMap;
use std::ptr;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Mutex, OnceLock};

/// 16-byte default alignment satisfies `max_align_t` across ARM64, x86_64,
/// ARMv7, and x86 targets.
const DEFAULT_ALIGN: usize = 16;

/// Maximum byte size permitted in a single allocation (safely below `isize::MAX`).
const MAX_ALLOC_BYTES: usize = (isize::MAX as usize) - DEFAULT_ALIGN;

#[derive(Copy, Clone, Debug)]
struct BlockMeta {
    /// Bytes requested by the caller (used for `active_bytes` accounting).
    requested_size: usize,
    /// Actual non-zero bytes passed to `std::alloc` (always `>= 1`).
    alloc_size: usize,
    /// Alignment passed to `std::alloc`.
    align: usize,
}

/// Snapshot of allocator telemetry counters.
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct AllocStats {
    pub active_blocks: u64,
    pub active_bytes: u64,
    pub total_allocs: u64,
    pub total_frees: u64,
    pub total_reallocs: u64,
    pub peak_bytes: u64,
    pub failed_allocs: u64,
}

impl AllocStats {
    /// Formats stats into a compact, deterministic JSON object with zero dependencies.
    pub fn to_json(&self) -> String {
        format!(
            "{{\"active_blocks\":{},\"active_bytes\":{},\"total_allocs\":{},\"total_frees\":{},\"total_reallocs\":{},\"peak_bytes\":{},\"failed_allocs\":{}}}",
            self.active_blocks,
            self.active_bytes,
            self.total_allocs,
            self.total_frees,
            self.total_reallocs,
            self.peak_bytes,
            self.failed_allocs
        )
    }
}

/// Thread-safe, leak-tracked allocator implementing ERT / EDK heap semantics.
pub struct TrackedAllocator {
    live: Mutex<HashMap<usize, BlockMeta>>,
    active_blocks: AtomicU64,
    active_bytes: AtomicU64,
    total_allocs: AtomicU64,
    total_frees: AtomicU64,
    total_reallocs: AtomicU64,
    peak_bytes: AtomicU64,
    failed_allocs: AtomicU64,
}

impl TrackedAllocator {
    pub fn new() -> Self {
        Self {
            live: Mutex::new(HashMap::new()),
            active_blocks: AtomicU64::new(0),
            active_bytes: AtomicU64::new(0),
            total_allocs: AtomicU64::new(0),
            total_frees: AtomicU64::new(0),
            total_reallocs: AtomicU64::new(0),
            peak_bytes: AtomicU64::new(0),
            failed_allocs: AtomicU64::new(0),
        }
    }

    #[inline]
    fn make_layout(requested_size: usize) -> Option<(usize, Layout)> {
        if requested_size > MAX_ALLOC_BYTES {
            return None;
        }
        // `std::alloc::alloc_zeroed` forbids zero-sized layouts; reserve 1 byte
        // so `malloc(0)` still returns a distinct, safely-freeable pointer.
        let alloc_size = requested_size.max(1);
        let layout = Layout::from_size_align(alloc_size, DEFAULT_ALIGN).ok()?;
        Some((alloc_size, layout))
    }

    #[inline]
    fn record_peak(&self, current_bytes: u64) {
        let mut prev = self.peak_bytes.load(Ordering::Relaxed);
        while current_bytes > prev {
            match self.peak_bytes.compare_exchange_weak(
                prev,
                current_bytes,
                Ordering::Relaxed,
                Ordering::Relaxed,
            ) {
                Ok(_) => break,
                Err(actual) => prev = actual,
            }
        }
    }

    /// Allocates `size` zero-initialized bytes (`NRS_MALLOC` semantics).
    pub fn malloc(&self, size: usize) -> *mut u8 {
        let Some((alloc_size, layout)) = Self::make_layout(size) else {
            self.failed_allocs.fetch_add(1, Ordering::Relaxed);
            return ptr::null_mut();
        };

        // SAFETY: `layout.size() >= 1` and alignment is a power of two (`16`).
        let raw = unsafe { alloc::alloc_zeroed(layout) };
        if raw.is_null() {
            self.failed_allocs.fetch_add(1, Ordering::Relaxed);
            return ptr::null_mut();
        }

        let meta = BlockMeta {
            requested_size: size,
            alloc_size,
            align: DEFAULT_ALIGN,
        };
        {
            let mut map = self.live.lock().unwrap_or_else(|e| e.into_inner());
            map.insert(raw as usize, meta);
        }

        self.total_allocs.fetch_add(1, Ordering::Relaxed);
        self.active_blocks.fetch_add(1, Ordering::Relaxed);
        let now_bytes = self
            .active_bytes
            .fetch_add(size as u64, Ordering::Relaxed)
            .saturating_add(size as u64);
        self.record_peak(now_bytes);

        raw
    }

    /// Frees a pointer previously allocated by `malloc` or `mrealloc` (`NRS_MFREE`).
    ///
    /// Returns `true` if the pointer was found and freed, or `false` if null or
    /// untracked (preventing double-free / foreign-pointer UB).
    pub fn mfree(&self, ptr: *mut u8) -> bool {
        if ptr.is_null() {
            return false;
        }
        let addr = ptr as usize;
        let removed = {
            let mut map = self.live.lock().unwrap_or_else(|e| e.into_inner());
            map.remove(&addr)
        };

        let Some(meta) = removed else {
            return false;
        };

        if let Ok(layout) = Layout::from_size_align(meta.alloc_size, meta.align) {
            // SAFETY: `ptr` was allocated by `std::alloc` with this exact `layout`
            // and was atomically removed from `live` so it can only be freed once.
            unsafe {
                alloc::dealloc(ptr, layout);
            }
        }

        self.total_frees.fetch_add(1, Ordering::Relaxed);
        self.active_blocks.fetch_sub(1, Ordering::Relaxed);
        self.active_bytes
            .fetch_sub(meta.requested_size as u64, Ordering::Relaxed);
        true
    }

    /// Resizes a tracked allocation (`NRS_MREALLOC` semantics).
    ///
    /// - `ptr == null` behaves like `malloc(new_size)`.
    /// - `new_size == 0` frees `ptr` and returns `null`.
    /// - Growing preserves existing bytes and zero-initializes the newly added tail,
    ///   matching ERT's `krnl_realloc`.
    /// - Untracked non-null pointers safely return `null` without UB.
    pub fn mrealloc(&self, ptr: *mut u8, new_size: usize) -> *mut u8 {
        if ptr.is_null() {
            return self.malloc(new_size);
        }
        if new_size == 0 {
            self.mfree(ptr);
            return ptr::null_mut();
        }

        let Some((new_alloc_size, _new_layout)) = Self::make_layout(new_size) else {
            self.failed_allocs.fetch_add(1, Ordering::Relaxed);
            return ptr::null_mut();
        };

        let addr = ptr as usize;
        let old_meta = {
            let mut map = self.live.lock().unwrap_or_else(|e| e.into_inner());
            map.remove(&addr)
        };

        let Some(meta) = old_meta else {
            self.failed_allocs.fetch_add(1, Ordering::Relaxed);
            return ptr::null_mut();
        };

        let Ok(old_layout) = Layout::from_size_align(meta.alloc_size, meta.align) else {
            self.failed_allocs.fetch_add(1, Ordering::Relaxed);
            return ptr::null_mut();
        };

        // SAFETY: `ptr` was allocated with `old_layout`, `new_alloc_size >= 1`,
        // and `new_alloc_size` rounded to `meta.align` does not overflow `isize::MAX`.
        let new_ptr = unsafe { alloc::realloc(ptr, old_layout, new_alloc_size) };
        if new_ptr.is_null() {
            // Re-insert original metadata because `realloc` leaves the old block valid on OOM.
            let mut map = self.live.lock().unwrap_or_else(|e| e.into_inner());
            map.insert(addr, meta);
            self.failed_allocs.fetch_add(1, Ordering::Relaxed);
            return ptr::null_mut();
        }

        // Zero-fill newly grown bytes to match ERT `krnl_realloc` guarantee.
        if new_alloc_size > meta.alloc_size {
            unsafe {
                ptr::write_bytes(
                    new_ptr.add(meta.alloc_size),
                    0,
                    new_alloc_size - meta.alloc_size,
                );
            }
        }

        let updated = BlockMeta {
            requested_size: new_size,
            alloc_size: new_alloc_size,
            align: meta.align,
        };
        {
            let mut map = self.live.lock().unwrap_or_else(|e| e.into_inner());
            map.insert(new_ptr as usize, updated);
        }

        self.total_reallocs.fetch_add(1, Ordering::Relaxed);
        if new_size >= meta.requested_size {
            let delta = (new_size - meta.requested_size) as u64;
            let now_bytes = self
                .active_bytes
                .fetch_add(delta, Ordering::Relaxed)
                .saturating_add(delta);
            self.record_peak(now_bytes);
        } else {
            let delta = (meta.requested_size - new_size) as u64;
            self.active_bytes.fetch_sub(delta, Ordering::Relaxed);
        }

        new_ptr
    }

    /// Returns the requested byte size of a currently live tracked allocation, if tracked.
    pub(crate) fn block_size(&self, ptr: *const u8) -> Option<usize> {
        if ptr.is_null() {
            return None;
        }
        let addr = ptr as usize;
        let map = self.live.lock().unwrap_or_else(|e| e.into_inner());
        map.get(&addr).map(|meta| meta.requested_size)
    }

    /// Returns a snapshot of allocator counters.
    pub fn stats(&self) -> AllocStats {
        AllocStats {
            active_blocks: self.active_blocks.load(Ordering::Relaxed),
            active_bytes: self.active_bytes.load(Ordering::Relaxed),
            total_allocs: self.total_allocs.load(Ordering::Relaxed),
            total_frees: self.total_frees.load(Ordering::Relaxed),
            total_reallocs: self.total_reallocs.load(Ordering::Relaxed),
            peak_bytes: self.peak_bytes.load(Ordering::Relaxed),
            failed_allocs: self.failed_allocs.load(Ordering::Relaxed),
        }
    }
}

impl Default for TrackedAllocator {
    fn default() -> Self {
        Self::new()
    }
}

static GLOBAL_ALLOCATOR: OnceLock<TrackedAllocator> = OnceLock::new();

#[inline]
pub fn global_allocator() -> &'static TrackedAllocator {
    GLOBAL_ALLOCATOR.get_or_init(TrackedAllocator::new)
}

#[inline]
pub fn mini_malloc(size: usize) -> *mut u8 {
    global_allocator().malloc(size)
}

#[inline]
pub fn mini_mfree(ptr: *mut u8) -> bool {
    global_allocator().mfree(ptr)
}

#[inline]
pub fn mini_mrealloc(ptr: *mut u8, new_size: usize) -> *mut u8 {
    global_allocator().mrealloc(ptr, new_size)
}

#[inline]
pub(crate) fn mini_block_size(ptr: *const u8) -> Option<usize> {
    global_allocator().block_size(ptr)
}

#[inline]
pub fn alloc_stats() -> AllocStats {
    global_allocator().stats()
}
