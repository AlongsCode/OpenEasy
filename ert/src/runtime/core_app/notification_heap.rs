//! Optional allocator for results owned by the core runtime.

#[cfg(feature = "win32-provider")]
mod imp {
    use core::{ffi::c_void, ptr};

    #[inline]
    pub(crate) fn enable_from_environment() -> bool {
        false
    }

    #[inline]
    pub(crate) fn owns(_p: *const c_void) -> bool {
        false
    }

    #[inline]
    pub(crate) fn owns_exact(_p: *const c_void) -> bool {
        false
    }

    #[inline]
    pub(crate) fn alloc(_bytes: u32, _zeroed: bool) -> *mut c_void {
        ptr::null_mut()
    }

    #[inline]
    pub(crate) unsafe fn free(_p: *mut c_void) {}

    #[inline]
    pub(crate) unsafe fn realloc(_p: *mut c_void, _bytes: u32) -> *mut c_void {
        ptr::null_mut()
    }
}

#[cfg(not(feature = "win32-provider"))]
mod imp {
use core::{ffi::c_void, ptr};
use mimalloc_sys::mi_heap_t;
use std::sync::{
    atomic::{AtomicPtr, Ordering},
    Once,
};

static INIT: Once = Once::new();
static HEAP: AtomicPtr<mi_heap_t> = AtomicPtr::new(ptr::null_mut());

// Preserve the host heap alignment and remember the exact initialized size.
// The allocator's usable size includes byte padding that is not part of the
// old buffer when a grow operation zeroes newly exposed bytes.
// Header layout at `base = payload - ALIGNMENT`:
//   word 0: logical payload byte count (>= 1)
//   word 1: address-mixed magic tag (cleared to 0 on free/relocation)
const ALIGNMENT: usize = 2 * size_of::<usize>();

#[cfg(target_pointer_width = "64")]
const HEADER_MAGIC: usize = 0x455A_4D49_4844_5231; // "EZMIHDR1"
#[cfg(target_pointer_width = "32")]
const HEADER_MAGIC: usize = 0x455A_4D31; // "EZM1"

#[inline]
fn header_magic(base: *const c_void) -> usize {
    let tag = (base as usize).wrapping_mul(0x9E37_79B1usize) ^ HEADER_MAGIC;
    if tag == 0 { HEADER_MAGIC } else { tag }
}

pub(crate) fn enable_from_environment() -> bool {
    INIT.call_once(|| {
        if std::env::var_os("KRNLN_ALLOCATOR").is_some_and(|mode| mode == "mimalloc") {
            HEAP.store(unsafe { mimalloc_sys::mi_heap_new() }, Ordering::Release);
        }
    });
    !HEAP.load(Ordering::Acquire).is_null()
}

#[inline]
pub(crate) fn owns(p: *const c_void) -> bool {
    // Check this heap only. A static support library can link mimalloc for its
    // own allocations, which do not carry our size header.
    let heap = HEAP.load(Ordering::Acquire);
    !heap.is_null() && unsafe { mimalloc_sys::mi_heap_contains(heap, p) }
}

/// Strictly verifies that `p` is the exact payload start of a live allocation
/// from `HEAP`, rejecting unaligned/interior pointers, raw headers, foreign
/// mimalloc heaps, and already-freed blocks.
#[inline]
pub(crate) fn owns_exact(p: *const c_void) -> bool {
    let heap = HEAP.load(Ordering::Acquire);
    unsafe { owns_exact_in(heap, p) }
}

unsafe fn owns_exact_in(heap: *mut mi_heap_t, p: *const c_void) -> bool {
    if heap.is_null() || p.is_null() {
        return false;
    }
    let addr = p as usize;
    if addr < ALIGNMENT || (addr % ALIGNMENT) != 0 {
        return false;
    }
    let base = p.cast::<u8>().sub(ALIGNMENT).cast::<c_void>();
    if !mimalloc_sys::mi_heap_contains(heap, p) || !mimalloc_sys::mi_heap_contains(heap, base) {
        return false;
    }
    let usable = mimalloc_sys::mi_usable_size(base);
    if usable < ALIGNMENT {
        return false;
    }
    let hdr = base.cast::<usize>();
    if hdr.add(1).read() != header_magic(base) {
        return false;
    }
    let bytes = hdr.read();
    let Some(total) = total_size(bytes) else {
        return false;
    };
    bytes > 0 && usable >= total
}

#[cfg(all(test, windows, not(feature = "ert")))]
pub(crate) fn swap_heap_for_test(next: *mut mi_heap_t) -> *mut mi_heap_t {
    HEAP.swap(next, Ordering::AcqRel)
}

pub(crate) fn alloc(bytes: u32, zeroed: bool) -> *mut c_void {
    unsafe { alloc_in(HEAP.load(Ordering::Acquire), bytes, zeroed) }
}

unsafe fn alloc_in(heap: *mut mi_heap_t, bytes: u32, zeroed: bool) -> *mut c_void {
    let bytes = (bytes as usize).max(1);
    let Some(total) = total_size(bytes) else {
        return ptr::null_mut();
    };
    let base = if zeroed {
        mimalloc_sys::mi_heap_zalloc_aligned(heap, total, ALIGNMENT)
    } else {
        mimalloc_sys::mi_heap_malloc_aligned(heap, total, ALIGNMENT)
    };
    payload(base, bytes)
}

pub(crate) unsafe fn free(p: *mut c_void) {
    let base = p.cast::<u8>().sub(ALIGNMENT).cast::<usize>();
    base.write(0);
    base.add(1).write(0);
    mimalloc_sys::mi_free(base.cast());
}

pub(crate) unsafe fn realloc(p: *mut c_void, bytes: u32) -> *mut c_void {
    // The owning heap remains alive for the whole runtime module lifetime.
    unsafe { realloc_in(HEAP.load(Ordering::Acquire), p, bytes) }
}

unsafe fn realloc_in(heap: *mut mi_heap_t, p: *mut c_void, bytes: u32) -> *mut c_void {
    let bytes = (bytes as usize).max(1);
    let Some(total) = total_size(bytes) else {
        return ptr::null_mut();
    };
    let base = p.cast::<u8>().sub(ALIGNMENT).cast::<usize>();
    let old_total = base.read() + ALIGNMENT;
    // Clear magic before relocation so a moved old block can never pass `owns_exact`.
    base.add(1).write(0);
    let out =
        mimalloc_sys::mi_heap_rezalloc_aligned(heap, base.cast(), old_total, total, ALIGNMENT);
    if out.is_null() {
        // Allocation failed; original block remains live, so restore its magic tag.
        base.add(1).write(header_magic(base.cast()));
        return ptr::null_mut();
    }
    payload(out, bytes)
}

fn total_size(bytes: usize) -> Option<usize> {
    let total = bytes.checked_add(ALIGNMENT)?;
    (total <= isize::MAX as usize).then_some(total)
}

unsafe fn payload(base: *mut c_void, bytes: usize) -> *mut c_void {
    if base.is_null() {
        return base;
    }
    let hdr = base.cast::<usize>();
    hdr.write(bytes);
    hdr.add(1).write(header_magic(base));
    base.cast::<u8>().add(ALIGNMENT).cast()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mimalloc_blocks_keep_alignment_and_zero_growth_across_threads() {
        let heap = unsafe { mimalloc_sys::mi_heap_new() };
        assert!(!heap.is_null());
        let foreign = unsafe { mimalloc_sys::mi_malloc(32) };
        assert!(!foreign.is_null());
        assert!(!unsafe { mimalloc_sys::mi_heap_contains(heap, foreign) });
        unsafe { mimalloc_sys::mi_free(foreign) };
        for bytes in [1, 7, 8, 9, 65, 136, 4096] {
            let p = unsafe { alloc_in(heap, bytes, true) }.cast::<u8>();
            assert!(!p.is_null());
            assert_eq!(p.addr() % ALIGNMENT, 0);
            assert!(unsafe { mimalloc_sys::mi_heap_contains(heap, p.cast()) });
            let original = unsafe { std::slice::from_raw_parts_mut(p, bytes as usize) };
            assert!(original.iter().all(|&b| b == 0));
            original.fill(0xa5);
            let addr = p.expose_provenance();
            let heap_addr = heap.expose_provenance();
            std::thread::spawn(move || unsafe {
                let p = ptr::with_exposed_provenance_mut(addr);
                let heap = ptr::with_exposed_provenance_mut(heap_addr);
                let short = (bytes / 2).max(1);
                let p = realloc_in(heap, p, short);
                assert!(!p.is_null());
                let p = realloc_in(heap, p, bytes + 129);
                assert!(!p.is_null());
                let data = std::slice::from_raw_parts(p.cast::<u8>(), (bytes + 129) as usize);
                assert!(data[..short as usize].iter().all(|&b| b == 0xa5));
                assert!(data[short as usize..].iter().all(|&b| b == 0));
                free(p);
            })
            .join()
            .unwrap();
        }
        unsafe { mimalloc_sys::mi_heap_delete(heap) };
    }

    #[test]
    fn mimalloc_owns_exact_rejects_interior_base_foreign_and_freed_pointers() {
        let heap = unsafe { mimalloc_sys::mi_heap_new() };
        assert!(!heap.is_null());

        static LITERAL: &[u8] = b"mimalloc-static-literal\0";
        let mut stack_buf = [0x5Au8; 64];
        let foreign = unsafe { mimalloc_sys::mi_malloc(64) };
        assert!(!foreign.is_null());

        unsafe {
            assert!(!owns_exact_in(heap, ptr::null()));
            assert!(!owns_exact_in(heap, LITERAL.as_ptr().cast()));
            assert!(!owns_exact_in(heap, stack_buf.as_mut_ptr().cast()));
            assert!(!owns_exact_in(heap, foreign));

            for bytes in [1u32, 7, 8, 9, 65, 136, 4096, 65536] {
                let p = alloc_in(heap, bytes, true).cast::<u8>();
                assert!(!p.is_null());
                assert!(owns_exact_in(heap, p.cast()));
                // Raw base pointer (payload - ALIGNMENT) must be rejected.
                let base = p.sub(ALIGNMENT);
                assert!(!owns_exact_in(heap, base.cast()));
                // Unaligned interior pointers must be rejected.
                assert!(!owns_exact_in(heap, p.add(1).cast()));
                if bytes >= 8 {
                    assert!(!owns_exact_in(heap, p.add(7).cast()));
                }
                // Aligned interior pointer must be rejected even if payload copies the real header.
                if bytes as usize >= ALIGNMENT * 2 {
                    ptr::copy_nonoverlapping(base, p, ALIGNMENT);
                    assert!(!owns_exact_in(heap, p.add(ALIGNMENT).cast()));
                }
                free(p.cast());
                // Already-freed pointer must be rejected (no double-free).
                assert!(!owns_exact_in(heap, p.cast()));
            }

            // Realloc updates magic on new block and invalidates moved old block.
            let old = alloc_in(heap, 16, true).cast::<u8>();
            assert!(owns_exact_in(heap, old.cast()));
            let moved = realloc_in(heap, old.cast(), 65536).cast::<u8>();
            assert!(!moved.is_null());
            if moved != old {
                assert!(!owns_exact_in(heap, old.cast()));
            }
            assert!(owns_exact_in(heap, moved.cast()));
            free(moved.cast());
            assert!(!owns_exact_in(heap, moved.cast()));

            mimalloc_sys::mi_free(foreign);
            mimalloc_sys::mi_heap_delete(heap);
        }
    }
}
}

pub(super) use imp::*;
