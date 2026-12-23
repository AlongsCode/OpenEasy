use edk::host;
use std::ffi::c_void;
pub unsafe fn replace(slot: *mut *mut c_void, value: *mut c_void, strings: bool) {
    if slot.is_null() || value.is_null() {
        return;
    }
    let old = slot.read_unaligned();
    if strings && !old.is_null() {
        let header = old.cast::<u32>();
        let rank = header.read_unaligned() as usize;
        if (1..=32).contains(&rank) {
            let size = (1..=rank).fold(1usize, |a, i| {
                a.saturating_mul(header.add(i).read_unaligned() as usize)
            });
            let data = header.add(1 + rank).cast::<*mut c_void>();
            for i in 0..size {
                let p = data.add(i).read_unaligned();
                if !p.is_null() {
                    host::free(p);
                }
            }
        }
    }
    if !old.is_null() {
        host::free(old);
    }
    slot.write_unaligned(value);
}
