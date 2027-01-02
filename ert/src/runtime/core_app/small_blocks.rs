use super::{c_void, ptr, win_sys, Ordering};
use std::sync::atomic::{AtomicPtr, AtomicUsize};
use std::sync::Mutex;

const MAX_BYTES: usize = 256;
const SHARDS: usize = 8;
const CLOSED: *mut c_void = ptr::dangling_mut::<u8>().cast();
// Keep a few independent blocks per size so that releasing a batch does not
// immediately spill all but one back to the OS. No in-band headers or freelist
// pointers: native callers may pass any live process-heap block to MFree.
const DEPTH: usize = 4;
type Bin = [AtomicPtr<c_void>; DEPTH];
type Slots = [Bin; MAX_BYTES + 1];
static CACHE: [Slots; SHARDS] =
    [const { [const { [const { AtomicPtr::new(CLOSED) }; DEPTH] }; MAX_BYTES + 1] }; SHARDS];
static NEXT_SHARD: AtomicUsize = AtomicUsize::new(0);
thread_local! {
    static SHARD: usize = NEXT_SHARD.fetch_add(1, Ordering::Relaxed) % SHARDS;
}

// Short strings often arrive a whole array at a time. Maintain a bounded
// stack for each exact size rather than walking a long list of atomic slots.
const TINY_BYTES: usize = 32;
const TINY_DEPTH: usize = 128;
struct TinyBins {
    open: bool,
    blocks: [Vec<usize>; TINY_BYTES],
}
static TINY: [Mutex<TinyBins>; SHARDS] = [const { Mutex::new(TinyBins {
    open: false,
    blocks: [const { Vec::new() }; TINY_BYTES],
}) }; SHARDS];

fn tiny_shard(shard: usize) -> std::sync::MutexGuard<'static, TinyBins> {
    TINY[shard].lock().unwrap_or_else(|e| e.into_inner())
}

fn take_slot(slots: &Bin) -> Option<*mut c_void> {
    for slot in slots {
        let p = slot.load(Ordering::Relaxed);
        if !p.is_null() && p != CLOSED && slot.compare_exchange(
            p, ptr::null_mut(), Ordering::Acquire, Ordering::Relaxed,
        ).is_ok() {
            return Some(p);
        }
    }
    None
}

// Initialize every output slot, including misses, before the caller starts
// allocating. This also makes partially constructed arrays easy to unwind.
#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(super) unsafe fn take_text_nodes(parts: &[&str], slots: *mut *mut u8) {
    let shard = SHARD.with(|&s| s);
    let mut cache = tiny_shard(shard);
    for (i, part) in parts.iter().enumerate() {
        let p = cache.blocks.get_mut(part.len()).and_then(|bin| {
            bin.pop().map(ptr::with_exposed_provenance_mut)
                .or_else(|| take_slot(&CACHE[shard][part.len() + 1]))
        });
        slots.add(i).write(p.unwrap_or(ptr::null_mut()).cast());
    }
}

pub(super) fn open() {
    for shard in &TINY {
        shard.lock().unwrap_or_else(|e| e.into_inner()).open = true;
    }
    for slot in CACHE.iter().flatten().flatten() {
        let _ = slot.compare_exchange(
            CLOSED, ptr::null_mut(), Ordering::Relaxed, Ordering::Relaxed,
        );
    }
}

pub(super) fn close() {
    let heap = unsafe { win_sys::GetProcessHeap() };
    for slot in CACHE.iter().flatten().flatten() {
        // Closing the slot also prevents an in-flight free from refilling it.
        let p = slot.swap(CLOSED, Ordering::AcqRel);
        if !p.is_null() && p != CLOSED {
            unsafe { win_sys::HeapFree(heap, 0, p) };
        }
    }
    for shard in &TINY {
        let mut cache = shard.lock().unwrap_or_else(|e| e.into_inner());
        cache.open = false;
        for bin in &mut cache.blocks {
            for address in core::mem::take(bin) {
                unsafe { win_sys::HeapFree(heap, 0, ptr::with_exposed_provenance_mut(address)) };
            }
        }
    }
}

pub(super) fn take(bytes: usize) -> Option<*mut c_void> {
    if bytes > MAX_BYTES {
        return None;
    }
    let shard = SHARD.with(|&s| s);
    let fast = take_slot(&CACHE[shard][bytes]);
    if fast.is_some() || bytes > TINY_BYTES {
        return fast;
    }
    tiny_shard(shard).blocks[bytes - 1].pop().map(ptr::with_exposed_provenance_mut)
}

pub(super) unsafe fn contains(heap: *mut c_void, p: *const c_void) -> bool {
    if CACHE[0][0][0].load(Ordering::Acquire) == CLOSED {
        return false;
    }
    let size = win_sys::HeapSize(heap, 0, p);
    if size == 0 || size > MAX_BYTES {
        return false;
    }
    let target = p as *mut c_void;
    for shard in &CACHE {
        if shard[size].iter().any(|slot| slot.load(Ordering::Acquire) == target) {
            return true;
        }
    }
    if size <= TINY_BYTES {
        let addr = p as usize;
        for shard in &TINY {
            let cache = shard.lock().unwrap_or_else(|e| e.into_inner());
            if cache.blocks[size - 1].contains(&addr) {
                return true;
            }
        }
    }
    false
}

pub(super) unsafe fn put(heap: *mut c_void, p: *mut c_void) -> bool {
    // Slot zero is unused for blocks (zero-size requests allocate one byte).
    let shard = SHARD.with(|&s| s);
    let slots = &CACHE[shard];
    if slots[0][0].load(Ordering::Relaxed) == CLOSED {
        return false;
    }
    let size = win_sys::HeapSize(heap, 0, p);
    if size == 0 || size > MAX_BYTES {
        return false;
    }
    // Ordinary slice commands typically have only one or two blocks in
    // flight. Only a batch that fills all fast slots touches the deeper bin.
    if slots[size].iter().any(|slot| slot.load(Ordering::Relaxed).is_null()
        && slot.compare_exchange(ptr::null_mut(), p, Ordering::Release, Ordering::Relaxed).is_ok()) {
        return true;
    }
    if size <= TINY_BYTES {
        let mut cache = tiny_shard(shard);
        if !cache.open {
            return false;
        }
        let bin = &mut cache.blocks[size - 1];
        if bin.len() == TINY_DEPTH || bin.try_reserve(1).is_err() {
            return false;
        }
        bin.push(p.expose_provenance());
        return true;
    }
    false
}
