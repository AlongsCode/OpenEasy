use super::*;

#[inline]
pub(super) fn is_const_ptr_end(ptr_val: *const c_void) -> Option<usize> {
    if ptr_val.is_null() || !HAS_CONST_RANGE.load(Ordering::Acquire) {
        return None;
    }
    let addr = ptr_val as usize;
    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    if g.const_end > g.const_begin && addr >= g.const_begin && addr < g.const_end {
        Some(g.const_end)
    } else {
        None
    }
}

pub(super) fn alloc_block(size: u32, zeroed: bool) -> *mut c_void {
    let bytes = (size as usize).max(1);
    #[cfg(windows)]
    unsafe {
        if let Some(p) = small_blocks::take(bytes) {
            if zeroed {
                ptr::write_bytes(p.cast::<u8>(), 0, bytes);
            }
            p
        } else {
            let flags = if zeroed { win_sys::HEAP_ZERO_MEMORY } else { 0 };
            win_sys::HeapAlloc(win_sys::GetProcessHeap(), flags, bytes)
        }
    }
    #[cfg(not(windows))]
    unsafe {
        let layout = std::alloc::Layout::from_size_align(bytes + 8, 8).unwrap();
        let raw = if zeroed { std::alloc::alloc_zeroed(layout) } else { std::alloc::alloc(layout) };
        if raw.is_null() {
            ptr::null_mut()
        } else {
            *(raw as *mut usize) = bytes;
            raw.add(8) as *mut c_void
        }
    }
}

pub fn krnl_malloc_no_check(size: u32) -> *mut c_void {
    alloc_block(size, true)
}

fn local_host() -> Option<bool> {
    let host = edk::host::get_notify_sys()?;
    if std::ptr::fn_addr_eq(host, process_mimalloc_notify as edk::abi::PfnNotifySys) {
        Some(true)
    } else if std::ptr::fn_addr_eq(host, process_notify_sys as edk::abi::PfnNotifySys) {
        Some(false)
    } else {
        None
    }
}

fn alloc_local_output(bytes: u32, mimalloc: bool) -> *mut c_void {
    let p = if mimalloc {
        notification_heap::alloc(bytes, false)
    } else {
        alloc_block(bytes, false)
    };
    if p.is_null() {
        report_error(&format!("分配 {bytes} 字节内存失败!"), 0, 0, 0);
    }
    p
}

// Only for commands that initialize the entire result (header, payload and NUL).
// A foreign host keeps ownership and always receives its normal allocation request.
pub(crate) fn alloc_command_output(bytes: usize) -> *mut c_void {
    if let Some(mimalloc) = local_host() {
        alloc_local_output(bytes as u32, mimalloc)
    } else {
        edk::host::alloc(bytes)
    }
}

#[cfg(not(feature = "win32-provider"))]
pub(crate) fn clone_split_text_array(parts: &[&str]) -> *mut c_void {
    let Some(mimalloc) = local_host() else {
        return edk::host::clone_text_array(parts);
    };
    // Both the core allocator's u32 size and Rust's pointer-offset limit apply.
    let max_size = (u32::MAX as usize).min(isize::MAX as usize);
    if parts.len() > (max_size - 8) / size_of::<*mut u8>() {
        edk::host::report_error("text array size overflow");
        return ptr::null_mut();
    }
    let raw = alloc_local_output((8 + parts.len() * size_of::<*mut u8>()) as u32, mimalloc);
    if raw.is_null() {
        return raw;
    }
    unsafe {
        raw.cast::<i32>().write(1);
        raw.cast::<i32>().add(1).write(parts.len() as i32);
        let slots = raw.cast::<u8>().add(8).cast::<*mut u8>();
        #[cfg(windows)]
        if mimalloc {
            slots.write_bytes(0, parts.len());
        } else {
            small_blocks::take_text_nodes(parts, slots);
        }
        #[cfg(not(windows))]
        slots.write_bytes(0, parts.len());
        for (i, part) in parts.iter().enumerate() {
            let slot = slots.add(i);
            let mut p = slot.read();
            if p.is_null() {
                if part.len() < max_size {
                    p = alloc_local_output((part.len() + 1) as u32, mimalloc).cast();
                } else {
                    edk::host::report_error("text length overflow");
                }
                if p.is_null() {
                    // Later slots may already own blocks borrowed from the cache.
                    for j in 0..parts.len() {
                        krnl_free(slots.add(j).read().cast());
                    }
                    krnl_free(raw);
                    return ptr::null_mut();
                }
                slot.write(p);
            }
            ptr::copy_nonoverlapping(part.as_ptr(), p, part.len());
            p.add(part.len()).write(0);
        }
    }
    raw
}

pub fn krnl_malloc(size: u32) -> *mut c_void {
    let p = krnl_malloc_no_check(size);
    if p.is_null() {
        let msg = format!("分配 {size} 字节内存失败!");
        report_error(&msg, 0, 0, 0);
    }
    p
}

pub fn krnl_free(p: *mut c_void) {
    if p.is_null() {
        return;
    }
    if notification_heap::owns(p) {
        unsafe { notification_heap::free(p) };
        return;
    }
    if is_const_ptr_end(p).is_some() {
        return;
    }
    #[cfg(windows)]
    unsafe {
        let heap = win_sys::GetProcessHeap();
        if !small_blocks::put(heap, p) {
            let _ = win_sys::HeapFree(heap, 0, p);
        }
    }
    #[cfg(not(windows))]
    unsafe {
        let raw = (p as *mut u8).sub(8);
        let bytes = *(raw as *const usize);
        if let Ok(layout) = std::alloc::Layout::from_size_align(bytes + 8, 8) {
            std::alloc::dealloc(raw, layout);
        }
    }
}

/// Checks whether `p` is a valid live allocation managed by `krnl_malloc`
/// (`notification_heap` or Windows `GetProcessHeap()`).
/// Safely rejects null pointers, EXE/DLL `.rdata`/`.data` static literals (`MEM_IMAGE`),
/// mapped/read-only pages, stack addresses, foreign private heaps, interior/unaligned
/// pointers, and already-freed (`small_blocks` or cleared `mimalloc`) blocks without
/// corrupting heap state.
pub fn is_managed_heap_ptr(p: *const c_void) -> bool {
    if p.is_null() || is_const_ptr_end(p).is_some() {
        return false;
    }
    if notification_heap::owns_exact(p) {
        return true;
    }
    // Reject non-exact pointers that fall inside the mimalloc notification heap pages
    // before touching Win32 `HeapValidate`.
    if notification_heap::owns(p) {
        return false;
    }
    #[cfg(windows)]
    unsafe {
        let mut mbi = win_sys::MemoryBasicInformation::default();
        if win_sys::VirtualQuery(p, &mut mbi, size_of::<win_sys::MemoryBasicInformation>()) == 0 {
            return false;
        }
        let writable =
            (mbi.protect & (win_sys::PAGE_READWRITE | win_sys::PAGE_EXECUTE_READWRITE)) != 0
                && (mbi.protect & (win_sys::PAGE_GUARD | win_sys::PAGE_NOACCESS)) == 0;
        if mbi.state != win_sys::MEM_COMMIT || mbi.mem_type != win_sys::MEM_PRIVATE || !writable {
            return false;
        }
        let heap = win_sys::GetProcessHeap();
        win_sys::HeapValidate(heap, 0, p) != 0 && !small_blocks::contains(heap, p)
    }
    #[cfg(not(windows))]
    {
        false
    }
}

/// Safely frees `p` ONLY when it is verified to be owned by `krnl_malloc`
/// (`notification_heap` or Windows `GetProcessHeap()`).
/// Intended for boundary code freeing untrusted pointers returned by legacy closed-source
/// `.fne` libraries that may unlawfully return static string literals, interior slices,
/// or foreign heap buffers.
/// Returns `true` if `p` was freed, `false` if safely ignored.
pub fn krnl_free_safe(p: *mut c_void) -> bool {
    if p.is_null() || is_const_ptr_end(p).is_some() {
        return false;
    }
    if notification_heap::owns_exact(p) {
        unsafe { notification_heap::free(p) };
        return true;
    }
    if notification_heap::owns(p) {
        return false;
    }
    #[cfg(windows)]
    unsafe {
        if !is_managed_heap_ptr(p) {
            return false;
        }
        let heap = win_sys::GetProcessHeap();
        if !small_blocks::put(heap, p) {
            let _ = win_sys::HeapFree(heap, 0, p);
        }
        true
    }
    #[cfg(not(windows))]
    {
        false
    }
}

pub fn krnl_realloc(p: *mut c_void, new_size: u32) -> *mut c_void {
    if p.is_null() {
        return krnl_malloc(new_size);
    }
    if notification_heap::owns(p) {
        let out = unsafe { notification_heap::realloc(p, new_size) };
        if out.is_null() {
            report_error(&format!("分配 {new_size} 字节内存失败!"), 0, 0, 0);
        }
        return out;
    }
    let bytes = (new_size as usize).max(1);
    if let Some(const_end) = is_const_ptr_end(p) {
        let dst = krnl_malloc(new_size);
        if dst.is_null() {
            return ptr::null_mut();
        }
        let avail = const_end.saturating_sub(p as usize);
        let ncopy = bytes.min(avail);
        if ncopy > 0 {
            unsafe {
                ptr::copy_nonoverlapping(p as *const u8, dst as *mut u8, ncopy);
            }
        }
        return dst;
    }
    #[cfg(windows)]
    {
        let heap = unsafe { win_sys::GetProcessHeap() };
        let old_size = unsafe { win_sys::HeapSize(heap, 0, p) };
        if old_size != usize::MAX && old_size != 0 {
            if bytes <= old_size && old_size <= bytes.saturating_mul(2).max(256) {
                return p;
            }
            let req = if bytes > old_size && old_size >= 32 && bytes - old_size < old_size / 2 {
                bytes.max(old_size.saturating_add((old_size / 2).min(4 * 1024 * 1024)))
            } else {
                bytes
            };
            let out = unsafe { win_sys::HeapReAlloc(heap, win_sys::HEAP_ZERO_MEMORY, p, req) };
            if out.is_null() {
                let msg = format!("分配 {new_size} 字节内存失败!");
                report_error(&msg, 0, 0, 0);
            }
            return out;
        }
        let out = unsafe {
            win_sys::HeapReAlloc(heap, win_sys::HEAP_ZERO_MEMORY, p, bytes)
        };
        if out.is_null() {
            let msg = format!("分配 {new_size} 字节内存失败!");
            report_error(&msg, 0, 0, 0);
        }
        out
    }
    #[cfg(not(windows))]
    {
        unsafe {
            let old_raw = (p as *mut u8).sub(8);
            let old_bytes = *(old_raw as *const usize);
            let Ok(old_layout) = std::alloc::Layout::from_size_align(old_bytes + 8, 8) else {
                return ptr::null_mut();
            };
            let Some(new_total) = bytes.checked_add(8) else {
                let msg = format!("分配 {new_size} 字节内存失败!");
                report_error(&msg, 0, 0, 0);
                return ptr::null_mut();
            };
            let new_raw = std::alloc::realloc(old_raw, old_layout, new_total);
            if new_raw.is_null() {
                let msg = format!("分配 {new_size} 字节内存失败!");
                report_error(&msg, 0, 0, 0);
                return ptr::null_mut();
            }
            *(new_raw as *mut usize) = bytes;
            let dst = new_raw.add(8);
            if bytes > old_bytes {
                ptr::write_bytes(dst.add(old_bytes), 0, bytes - old_bytes);
            }
            dst as *mut c_void
        }
    }
}

pub(super) fn clone_text_bytes(bytes: &[u8]) -> *mut c_char {
    if bytes.is_empty() {
        return ptr::null_mut();
    }
    let p = krnl_malloc((bytes.len() + 1) as u32) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        ptr::copy_nonoverlapping(bytes.as_ptr(), p, bytes.len());
        *p.add(bytes.len()) = 0;
    }
    p as *mut c_char
}

#[cfg(not(feature = "ert"))]
pub(super) fn clone_cstr(raw: *const c_char) -> *mut c_char {
    if raw.is_null() {
        return ptr::null_mut();
    }
    let bytes = unsafe { CStr::from_ptr(raw).to_bytes() };
    clone_text_bytes(bytes)
}

#[cfg(not(feature = "ert"))]
pub(super) fn clone_bin_bytes(data: &[u8]) -> *mut u8 {
    if data.is_empty() {
        return ptr::null_mut();
    }
    let p = krnl_malloc((8 + data.len()) as u32) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        *(p as *mut i32) = 1;
        *(p.add(4) as *mut i32) = data.len() as i32;
        ptr::copy_nonoverlapping(data.as_ptr(), p.add(8), data.len());
    }
    p
}

pub fn copy_const_ary(elem_size: i32, pp_ary: *mut *mut c_void) {
    if pp_ary.is_null() || elem_size <= 0 {
        return;
    }
    let old = unsafe { *pp_ary };
    if old.is_null() || is_const_ptr_end(old).is_none() {
        return;
    }
    let dims = unsafe { *(old as *const i32) };
    if dims <= 0 || dims > 64 {
        return;
    }
    let mut total = 1usize;
    for i in 0..dims as usize {
        let d = unsafe { *((old as *const i32).add(1 + i)) };
        if d < 0 {
            return;
        }
        total = total.saturating_mul(d as usize);
    }
    let header = 4 + (dims as usize) * 4;
    let total_bytes = header.saturating_add(total.saturating_mul(elem_size as usize));
    let dst = krnl_malloc(total_bytes as u32);
    if !dst.is_null() {
        unsafe {
            ptr::copy_nonoverlapping(old as *const u8, dst as *mut u8, total_bytes);
            *pp_ary = dst;
        }
    }
}
