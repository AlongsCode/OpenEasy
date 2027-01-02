//! Multi-dimensional Easy Language array header parsing, allocation, and mutation helpers.
//! Layout: `[dims: i32, dim0: i32, ..., dim_{dims-1}: i32, element_bytes...]`.

use core::ffi::{c_char, c_void, CStr};
use core::ptr;

use edk::abi::{
    Byte, DataType, MDataInf, SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT,
    SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT, SDT_SUB_PTR, SDT_TEXT,
    SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use super::{
    base_data_type, copy_slot, format_mdata_debug, is_array_dt, read_array_data_ptr, read_bool,
    read_bytes, read_date, read_i32, read_i64, read_numeric_f64, read_text_lossy,
    read_var_array_ptr, sys_data_type_size, write_var_array_ptr,
};

#[derive(Clone, Debug)]
pub struct ArrayHeader {
    pub dims: Vec<i32>,
    pub total_elems: usize,
    pub data_ptr: *mut u8,
}

/// Parses an Easy Language multi-dimensional array header safely.
pub unsafe fn parse_array_header(ary_ptr: *mut c_void) -> Option<ArrayHeader> {
    if ary_ptr.is_null() {
        return None;
    }
    let raw = ary_ptr as *mut i32;
    let dims_count = ptr::read_unaligned(raw);
    if !(1..=64).contains(&dims_count) {
        return None;
    }
    let mut dims = Vec::with_capacity(dims_count as usize);
    let mut total: usize = 1;
    for d in 0..(dims_count as usize) {
        let len = ptr::read_unaligned(raw.add(1 + d));
        if len < 0 {
            return None;
        }
        dims.push(len);
        total = total.checked_mul(len as usize)?;
    }
    let data_ptr = raw.add(1 + dims_count as usize) as *mut u8;
    Some(ArrayHeader {
        dims,
        total_elems: total,
        data_ptr,
    })
}

/// Allocates a zero-initialized Easy Language multi-dimensional array buffer
/// via `edk::host::alloc`. Returns `(ary_ptr, data_ptr)`.
pub fn alloc_array_raw(dims: &[i32], elem_size: usize) -> (*mut c_void, *mut u8) {
    let dim_count = dims.len();
    if dim_count == 0 {
        return (ptr::null_mut(), ptr::null_mut());
    }
    let mut total: usize = 1;
    for &d in dims {
        if d < 0 {
            return (ptr::null_mut(), ptr::null_mut());
        }
        total = match total.checked_mul(d as usize) {
            Some(v) => v,
            None => return (ptr::null_mut(), ptr::null_mut()),
        };
    }
    let header_bytes = (1 + dim_count) * 4;
    let payload_bytes = match total.checked_mul(elem_size) {
        Some(v) => v,
        None => return (ptr::null_mut(), ptr::null_mut()),
    };
    let total_bytes = header_bytes + payload_bytes;
    let buf = edk::host::alloc(total_bytes.max(header_bytes));
    if buf.is_null() {
        return (ptr::null_mut(), ptr::null_mut());
    }
    unsafe {
        ptr::write_bytes(buf as *mut u8, 0, total_bytes);
        let hdr = buf as *mut i32;
        ptr::write_unaligned(hdr, dim_count as i32);
        for (i, &d) in dims.iter().enumerate() {
            ptr::write_unaligned(hdr.add(1 + i), d);
        }
        let data_ptr = (buf as *mut u8).add(header_bytes);
        (buf, data_ptr)
    }
}

/// Frees inner owned pointers (`SDT_TEXT`/`SDT_BIN`) inside an array buffer and then
/// frees the array buffer itself via `edk::host::free`.
pub unsafe fn free_array_and_elements(ary_ptr: *mut c_void, elem_dt: DataType) {
    if ary_ptr.is_null() {
        return;
    }
    let base = base_data_type(elem_dt);
    if base == SDT_TEXT || base == SDT_BIN {
        if let Some(hdr) = parse_array_header(ary_ptr) {
            let ptrs = hdr.data_ptr as *mut *mut c_void;
            for i in 0..hdr.total_elems {
                let elem_p = ptr::read_unaligned(ptrs.add(i));
                if !elem_p.is_null() {
                    edk::host::free(elem_p);
                }
            }
        }
    }
    edk::host::free(ary_ptr);
}

/// Clones a single array element from `src_elem` to `dst_elem` (deep-cloning `SDT_TEXT`/`SDT_BIN`).
pub unsafe fn clone_array_element(
    dst_elem: *mut u8,
    src_elem: *const u8,
    elem_dt: DataType,
    elem_size: usize,
) {
    let base = base_data_type(elem_dt);
    if base == SDT_TEXT {
        let p = ptr::read_unaligned(src_elem as *const *const c_char);
        let cloned = if p.is_null() {
            ptr::null_mut()
        } else {
            let s = CStr::from_ptr(p).to_string_lossy();
            edk::host::clone_text(&s)
        };
        ptr::write_unaligned(dst_elem as *mut *mut c_char, cloned);
    } else if base == SDT_BIN {
        let p = ptr::read_unaligned(src_elem as *const *const Byte);
        let cloned = if p.is_null() {
            ptr::null_mut()
        } else {
            let slice = edk::marshal::bin_to_slice(p);
            edk::host::clone_bin(slice)
        };
        ptr::write_unaligned(dst_elem as *mut *mut Byte, cloned);
    } else if elem_size > 0 {
        ptr::copy_nonoverlapping(src_elem, dst_elem, elem_size);
    }
}

/// Writes a single `MDataInf` value into an array element buffer slot of type `elem_dt`.
pub unsafe fn write_mdata_to_elem(dst_elem: *mut u8, src: &MDataInf, elem_dt: DataType) {
    let slot = copy_slot(src);
    match base_data_type(elem_dt) {
        SDT_BYTE => ptr::write_unaligned(dst_elem, read_i64(&slot) as u8),
        SDT_SHORT => ptr::write_unaligned(dst_elem as *mut i16, read_i64(&slot) as i16),
        SDT_UINT16 => ptr::write_unaligned(dst_elem as *mut u16, read_i64(&slot) as u16),
        SDT_INT => ptr::write_unaligned(dst_elem as *mut i32, read_i32(&slot)),
        SDT_UINT32 => ptr::write_unaligned(dst_elem as *mut u32, read_i64(&slot) as u32),
        SDT_INT64 => ptr::write_unaligned(dst_elem as *mut i64, read_i64(&slot)),
        SDT_UINT64 => ptr::write_unaligned(dst_elem as *mut u64, read_i64(&slot) as u64),
        SDT_INT_PTR => ptr::write_unaligned(dst_elem as *mut isize, read_i64(&slot) as isize),
        SDT_PTR => ptr::write_unaligned(dst_elem as *mut usize, read_i64(&slot) as usize),
        SDT_FLOAT => ptr::write_unaligned(dst_elem as *mut f32, read_numeric_f64(&slot) as f32),
        SDT_DOUBLE => ptr::write_unaligned(dst_elem as *mut f64, read_numeric_f64(&slot)),
        SDT_BOOL => {
            let v: i32 = if read_bool(&slot) { 1 } else { 0 };
            ptr::write_unaligned(dst_elem as *mut i32, v);
        }
        SDT_DATE_TIME => ptr::write_unaligned(dst_elem as *mut f64, read_date(&slot)),
        SDT_SUB_PTR => ptr::write_unaligned(dst_elem as *mut usize, read_i64(&slot) as usize),
        SDT_TEXT => {
            let s = if slot.dt_data_type == SDT_TEXT {
                read_text_lossy(&slot)
            } else {
                format_mdata_debug(&slot)
            };
            let p = edk::host::clone_text(&s);
            ptr::write_unaligned(dst_elem as *mut *mut c_char, p);
        }
        SDT_BIN => {
            let p = if slot.dt_data_type == SDT_BIN {
                edk::host::clone_bin(read_bytes(&slot))
            } else {
                edk::host::clone_bin(&[])
            };
            ptr::write_unaligned(dst_elem as *mut *mut Byte, p);
        }
        _ => {}
    }
}

/// `重定义数组` (`ReDim`) implementation.
pub fn array_redim(ary_var: &MDataInf, keep_old: bool, new_dims: &[i32]) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL || new_dims.is_empty() {
        return;
    }
    for &d in new_dims {
        if d < 0 {
            edk::host::report_error("重定义数组的维上限值不能小于零");
            return;
        }
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    let (new_ptr, new_data) = alloc_array_raw(new_dims, elem_size);
    if new_ptr.is_null() {
        return;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        if keep_old {
            if let (Some(old_hdr), Some(new_hdr)) =
                (parse_array_header(old_ptr), parse_array_header(new_ptr))
            {
                let copy_n = old_hdr.total_elems.min(new_hdr.total_elems);
                for i in 0..copy_n {
                    clone_array_element(
                        new_data.add(i * elem_size),
                        old_hdr.data_ptr.add(i * elem_size),
                        elem_dt,
                        elem_size,
                    );
                }
            }
        }
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&slot, new_ptr);
    }
}

/// `复制数组` (`CopyAry`) implementation.
pub fn array_copy(dst_var: &MDataInf, src_ary_data: &MDataInf) {
    let dslot = copy_slot(dst_var);
    let sslot = copy_slot(src_ary_data);
    if base_data_type(dslot.dt_data_type) == SDT_NULL
        || base_data_type(sslot.dt_data_type) == SDT_NULL
    {
        return;
    }
    let elem_dt = base_data_type(dslot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    let src_ptr = read_array_data_ptr(&sslot);
    unsafe {
        let old_ptr = read_var_array_ptr(&dslot);
        if old_ptr == src_ptr && !old_ptr.is_null() {
            return;
        }
        let Some(src_hdr) = parse_array_header(src_ptr) else {
            let (empty_ptr, _) = alloc_array_raw(&[0], elem_size);
            if !old_ptr.is_null() {
                free_array_and_elements(old_ptr, elem_dt);
            }
            write_var_array_ptr(&dslot, empty_ptr);
            return;
        };
        let (new_ptr, new_data) = alloc_array_raw(&src_hdr.dims, elem_size);
        if new_ptr.is_null() {
            return;
        }
        for i in 0..src_hdr.total_elems {
            clone_array_element(
                new_data.add(i * elem_size),
                src_hdr.data_ptr.add(i * elem_size),
                elem_dt,
                elem_size,
            );
        }
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&dslot, new_ptr);
    }
}

/// `加入成员` (`AddElement`) implementation.
pub fn array_add_element(ary_var: &MDataInf, elem_arg: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let old_total = unsafe {
        parse_array_header(read_var_array_ptr(&slot))
            .map(|h| h.total_elems)
            .unwrap_or(0)
    };
    array_ins_element(ary_var, (old_total as i32).saturating_add(1), elem_arg);
}

/// `插入成员` (`InsElement`) implementation (1-based `pos_1based`).
pub fn array_ins_element(ary_var: &MDataInf, pos_1based: i32, elem_arg: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        let old_hdr = parse_array_header(old_ptr);
        let old_total = old_hdr.as_ref().map(|h| h.total_elems).unwrap_or(0);
        if pos_1based < 1 || (pos_1based as usize) > old_total + 1 {
            return;
        }
        let insert_idx = (pos_1based - 1) as usize;

        let eslot = copy_slot(elem_arg);
        let (add_count, src_ary_hdr) = if is_array_dt(eslot.dt_data_type) {
            match parse_array_header(read_array_data_ptr(&eslot)) {
                Some(h) => (h.total_elems, Some(h)),
                None => (0, None),
            }
        } else {
            (1, None)
        };
        if add_count == 0 {
            return;
        }
        let Some(new_total) = old_total.checked_add(add_count) else {
            return;
        };
        if new_total > i32::MAX as usize {
            return;
        }
        // Fast path: 1D array receiving a single element — stage the new element first
        // (preserving aliasing safety for self-insertion like `加入成员(a, a[1])`),
        // then grow the array buffer in-place via `edk::host::realloc` without deep-cloning
        // every existing element.
        if src_ary_hdr.is_none()
            && elem_size <= 16
            && old_hdr.as_ref().is_some_and(|h| h.dims.len() == 1)
        {
            if let Some(new_bytes) = new_total
                .checked_mul(elem_size)
                .and_then(|b| b.checked_add(8))
            {
                let mut staged = [0u8; 16];
                write_mdata_to_elem(staged.as_mut_ptr(), &eslot, elem_dt);
                let new_ptr = edk::host::realloc(old_ptr, new_bytes);
                if new_ptr.is_null() {
                    let base = base_data_type(elem_dt);
                    if base == SDT_TEXT || base == SDT_BIN {
                        let p = ptr::read_unaligned(staged.as_ptr() as *const *mut c_void);
                        if !p.is_null() {
                            edk::host::free(p);
                        }
                    }
                    return;
                }
                ptr::write_unaligned((new_ptr as *mut i32).add(1), new_total as i32);
                let new_data = (new_ptr as *mut u8).add(8);
                if insert_idx < old_total {
                    ptr::copy(
                        new_data.add(insert_idx * elem_size),
                        new_data.add((insert_idx + 1) * elem_size),
                        (old_total - insert_idx) * elem_size,
                    );
                }
                ptr::copy_nonoverlapping(
                    staged.as_ptr(),
                    new_data.add(insert_idx * elem_size),
                    elem_size,
                );
                write_var_array_ptr(&slot, new_ptr);
                return;
            }
        }
        let (new_ptr, new_data) = alloc_array_raw(&[new_total as i32], elem_size);
        if new_ptr.is_null() {
            return;
        }
        if let Some(ref oh) = old_hdr {
            for i in 0..insert_idx {
                clone_array_element(
                    new_data.add(i * elem_size),
                    oh.data_ptr.add(i * elem_size),
                    elem_dt,
                    elem_size,
                );
            }
        }
        if let Some(ref sh) = src_ary_hdr {
            for j in 0..sh.total_elems {
                clone_array_element(
                    new_data.add((insert_idx + j) * elem_size),
                    sh.data_ptr.add(j * elem_size),
                    elem_dt,
                    elem_size,
                );
            }
        } else {
            write_mdata_to_elem(new_data.add(insert_idx * elem_size), &eslot, elem_dt);
        }
        if let Some(ref oh) = old_hdr {
            for i in insert_idx..old_total {
                clone_array_element(
                    new_data.add((i + add_count) * elem_size),
                    oh.data_ptr.add(i * elem_size),
                    elem_dt,
                    elem_size,
                );
            }
        }
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&slot, new_ptr);
    }
}

/// `删除成员` (`RemoveElement`) implementation (1-based `pos_1based`).
pub fn array_remove_element(ary_var: &MDataInf, pos_1based: i32, count: i32) -> i32 {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL || pos_1based < 1 || count <= 0 {
        return 0;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return 0;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        let Some(old_hdr) = parse_array_header(old_ptr) else {
            return 0;
        };
        let start = (pos_1based - 1) as usize;
        if start >= old_hdr.total_elems {
            return 0;
        }
        let del = (count as usize).min(old_hdr.total_elems - start);
        let new_total = old_hdr.total_elems - del;
        let (new_ptr, new_data) = alloc_array_raw(&[new_total as i32], elem_size);
        if new_ptr.is_null() {
            return 0;
        }
        for i in 0..start {
            clone_array_element(
                new_data.add(i * elem_size),
                old_hdr.data_ptr.add(i * elem_size),
                elem_dt,
                elem_size,
            );
        }
        for i in (start + del)..old_hdr.total_elems {
            clone_array_element(
                new_data.add((i - del) * elem_size),
                old_hdr.data_ptr.add(i * elem_size),
                elem_dt,
                elem_size,
            );
        }
        free_array_and_elements(old_ptr, elem_dt);
        write_var_array_ptr(&slot, new_ptr);
        del as i32
    }
}

/// `清除数组` (`RemoveAll`) implementation.
pub fn array_remove_all(ary_var: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt).max(1);
    let (empty_ptr, _) = alloc_array_raw(&[0], elem_size);
    if empty_ptr.is_null() {
        return;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&slot, empty_ptr);
    }
}

/// `数组排序` (`SortAry`) in-place implementation preserving array dimensions.
pub fn array_sort(ary_var: &MDataInf, asc: bool) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    unsafe {
        let ary_ptr = read_var_array_ptr(&slot);
        let Some(hdr) = parse_array_header(ary_ptr) else {
            return;
        };
        if hdr.total_elems <= 1 {
            return;
        }
        let n = hdr.total_elems;
        macro_rules! sort_ord {
            ($ty:ty) => {{
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut $ty, n);
                if asc {
                    slice.sort_unstable();
                } else {
                    slice.sort_unstable_by(|a, b| b.cmp(a));
                }
            }};
        }
        match elem_dt {
            SDT_BYTE => sort_ord!(u8),
            SDT_SHORT => sort_ord!(i16),
            SDT_UINT16 => sort_ord!(u16),
            SDT_INT | SDT_BOOL => sort_ord!(i32),
            SDT_UINT32 => sort_ord!(u32),
            SDT_INT64 => sort_ord!(i64),
            SDT_UINT64 => sort_ord!(u64),
            SDT_INT_PTR => sort_ord!(isize),
            SDT_PTR | SDT_SUB_PTR => sort_ord!(usize),
            SDT_FLOAT => {
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut f32, n);
                if asc {
                    slice.sort_unstable_by(|a, b| a.total_cmp(b));
                } else {
                    slice.sort_unstable_by(|a, b| b.total_cmp(a));
                }
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut f64, n);
                if asc {
                    slice.sort_unstable_by(|a, b| a.total_cmp(b));
                } else {
                    slice.sort_unstable_by(|a, b| b.total_cmp(a));
                }
            }
            SDT_TEXT => {
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut *mut c_char, n);
                slice.sort_by(|&a, &b| {
                    let sa = if a.is_null() {
                        &[][..]
                    } else {
                        CStr::from_ptr(a).to_bytes()
                    };
                    let sb = if b.is_null() {
                        &[][..]
                    } else {
                        CStr::from_ptr(b).to_bytes()
                    };
                    if asc { sa.cmp(sb) } else { sb.cmp(sa) }
                });
            }
            _ => {}
        }
    }
}

/// `数组清零` (`ZeroAry`) in-place implementation preserving array dimensions.
pub fn array_zero(ary_var: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    unsafe {
        let ary_ptr = read_var_array_ptr(&slot);
        let Some(hdr) = parse_array_header(ary_ptr) else {
            return;
        };
        if hdr.total_elems == 0 {
            return;
        }
        if elem_dt == SDT_TEXT || elem_dt == SDT_BIN {
            let ptrs = hdr.data_ptr as *mut *mut c_void;
            for i in 0..hdr.total_elems {
                let p = ptr::read_unaligned(ptrs.add(i));
                if !p.is_null() {
                    edk::host::free(p);
                    ptr::write_unaligned(ptrs.add(i), ptr::null_mut());
                }
            }
        } else {
            ptr::write_bytes(hdr.data_ptr, 0, hdr.total_elems * elem_size);
        }
    }
}
