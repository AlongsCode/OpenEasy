//! Cross-Platform COW Ordered JSON / Dict Engine for `ert`.
//! type `0x0001_0034` / `type_id = 51`) with 100% behavioral parity against
//! `krnln_next/include/krnln_json.hpp`:
//!   pairs -> UTF-8, `MAX_DEPTH = 512`, exact `i64`/`u64`/`f64`)

use core::cell::RefCell;
use core::ffi::{c_char, c_void};
use core::mem::{offset_of, size_of};
use core::ptr;
use core::slice;
use core::sync::atomic::{AtomicU32, Ordering};
use std::collections::HashMap;

use edk::abi::{
    JsonHandle, JsonKind, JsonVTable, PfnJsonSink, JSON_ABI_VERSION,
};

// 1. Intrusive COW Node & Smart Pointer

/// Intrusive COW-friendly smart pointer for internal child references.
#[repr(transparent)]
pub struct NodePtr {
    ptr: *mut JsonNode,
}

impl NodePtr {
    #[inline]
    pub const fn null() -> Self {
        Self {
            ptr: ptr::null_mut(),
        }
    }

    #[inline]
    pub fn from_owned(p: *mut JsonNode) -> Self {
        Self { ptr: p }
    }

    #[inline]
    pub fn from_borrowed(p: *const JsonNode) -> Self {
        let m = p as *mut JsonNode;
        add_ref(m);
        Self { ptr: m }
    }

    #[inline]
    pub fn new_null() -> Self {
        Self {
            ptr: JsonNode::alloc_null(),
        }
    }

    #[inline]
    pub fn get(&self) -> *mut JsonNode {
        self.ptr
    }

    #[inline]
    pub fn is_null(&self) -> bool {
        self.ptr.is_null()
    }

    #[inline]
    pub fn release_raw(mut self) -> *mut JsonNode {
        let p = self.ptr;
        self.ptr = ptr::null_mut();
        p
    }
}

impl Clone for NodePtr {
    #[inline]
    fn clone(&self) -> Self {
        add_ref(self.ptr);
        Self { ptr: self.ptr }
    }
}

impl Drop for NodePtr {
    #[inline]
    fn drop(&mut self) {
        dec_ref(self.ptr);
        self.ptr = ptr::null_mut();
    }
}

impl Default for NodePtr {
    #[inline]
    fn default() -> Self {
        Self::null()
    }
}

/// Core COW JSON tree node. `header` MUST remain at byte offset `0`.
#[repr(C)]
pub struct JsonNode {
    pub header: JsonHandle,
    pub refcount: AtomicU32,
    pub kind: JsonKind,
    pub bool_val: bool,
    pub i64_val: i64,
    pub u64_val: u64,
    pub dbl_val: f64,
    pub str_val: String,
    pub bin_val: Vec<u8>,
    pub arr_val: Vec<NodePtr>,
    pub obj_entries: Vec<(String, NodePtr)>,
    pub obj_index: HashMap<String, usize>,
}

const _: () = {
    assert!(offset_of!(JsonNode, header) == 0);
};

impl JsonNode {
    #[inline]
    pub fn new_null() -> Self {
        Self {
            header: JsonHandle { vtable: vtable() },
            refcount: AtomicU32::new(1),
            kind: JsonKind::NULL,
            bool_val: false,
            i64_val: 0,
            u64_val: 0,
            dbl_val: 0.0,
            str_val: String::new(),
            bin_val: Vec::new(),
            arr_val: Vec::new(),
            obj_entries: Vec::new(),
            obj_index: HashMap::new(),
        }
    }

    #[inline]
    pub fn alloc_null() -> *mut Self {
        Box::into_raw(Box::new(Self::new_null()))
    }

    /// Shallow clone for structural-sharing COW (retains direct children in O(N_children)).
    pub fn shallow_clone(src: *const Self) -> *mut Self {
        if src.is_null() {
            return Self::alloc_null();
        }
        let s = unsafe { &*src };
        let dst = Self {
            header: JsonHandle { vtable: vtable() },
            refcount: AtomicU32::new(1),
            kind: s.kind,
            bool_val: s.bool_val,
            i64_val: s.i64_val,
            u64_val: s.u64_val,
            dbl_val: s.dbl_val,
            str_val: s.str_val.clone(),
            bin_val: s.bin_val.clone(),
            arr_val: s.arr_val.clone(),
            obj_entries: s.obj_entries.clone(),
            obj_index: s.obj_index.clone(),
        };
        Box::into_raw(Box::new(dst))
    }

    /// Recursive deep clone creating an independent tree with `refcount == 1` everywhere.
    pub fn deep_clone(src: *const Self) -> *mut Self {
        if src.is_null() {
            return Self::alloc_null();
        }
        let s = unsafe { &*src };
        let mut dst = Self::new_null();
        dst.kind = s.kind;
        dst.bool_val = s.bool_val;
        dst.i64_val = s.i64_val;
        dst.u64_val = s.u64_val;
        dst.dbl_val = s.dbl_val;
        dst.str_val = s.str_val.clone();
        dst.bin_val = s.bin_val.clone();
        if s.kind == JsonKind::ARRAY {
            dst.arr_val.reserve(s.arr_val.len());
            for item in &s.arr_val {
                dst.arr_val
                    .push(NodePtr::from_owned(Self::deep_clone(item.get())));
            }
        } else if s.kind == JsonKind::OBJECT {
            dst.obj_entries.reserve(s.obj_entries.len());
            dst.obj_index.reserve(s.obj_entries.len());
            for (i, (k, v)) in s.obj_entries.iter().enumerate() {
                dst.obj_entries
                    .push((k.clone(), NodePtr::from_owned(Self::deep_clone(v.get()))));
                dst.obj_index.insert(k.clone(), i);
            }
        }
        Box::into_raw(Box::new(dst))
    }

    pub fn reset_payload(&mut self, new_kind: JsonKind) {
        self.bool_val = false;
        self.i64_val = 0;
        self.u64_val = 0;
        self.dbl_val = 0.0;
        self.str_val.clear();
        self.bin_val.clear();
        self.arr_val.clear();
        self.obj_entries.clear();
        self.obj_index.clear();
        self.kind = new_kind;
    }
}

#[inline]
pub fn as_node(h: *mut JsonHandle) -> *mut JsonNode {
    h as *mut JsonNode
}

#[inline]
pub fn as_node_const(h: *const JsonHandle) -> *const JsonNode {
    h as *const JsonNode
}

#[inline]
pub fn as_handle(n: *mut JsonNode) -> *mut JsonHandle {
    n as *mut JsonHandle
}

#[inline]
pub fn as_handle_const(n: *const JsonNode) -> *const JsonHandle {
    n as *const JsonHandle
}

#[inline]
pub fn add_ref(n: *mut JsonNode) {
    if !n.is_null() {
        unsafe {
            (*n).refcount.fetch_add(1, Ordering::Relaxed);
        }
    }
}

#[inline]
pub fn dec_ref(n: *mut JsonNode) {
    if !n.is_null() {
        unsafe {
            if (*n).refcount.fetch_sub(1, Ordering::AcqRel) == 1 {
                drop(Box::from_raw(n));
            }
        }
    }
}

/// COW detach: guarantees `*slot` is non-null and uniquely owned (`refcount == 1`).
pub unsafe fn detach_slot(slot: *mut *mut JsonHandle) -> *mut JsonNode {
    if slot.is_null() {
        return ptr::null_mut();
    }
    let n = as_node(*slot);
    if n.is_null() {
        let fresh = JsonNode::alloc_null();
        *slot = as_handle(fresh);
        return fresh;
    }
    if (*n).refcount.load(Ordering::Acquire) == 1 {
        return n;
    }
    let copy = JsonNode::shallow_clone(n);
    dec_ref(n);
    *slot = as_handle(copy);
    copy
}

/// COW detach for an internal `NodePtr` slot.
pub fn detach_ptr(p: &mut NodePtr) -> *mut JsonNode {
    let n = p.get();
    if n.is_null() {
        *p = NodePtr::new_null();
        return p.get();
    }
    if unsafe { (*n).refcount.load(Ordering::Acquire) } == 1 {
        return n;
    }
    *p = NodePtr::from_owned(JsonNode::shallow_clone(n));
    p.get()
}

// 2. Thread-Local Parse Error & Sink Helper

thread_local! {
    static LAST_ERROR: RefCell<String> = const { RefCell::new(String::new()) };
}

pub fn last_error() -> String {
    LAST_ERROR.with(|e| e.borrow().clone())
}

pub fn set_last_error(msg: &str) {
    LAST_ERROR.with(|e| {
        let mut s = e.borrow_mut();
        s.clear();
        s.push_str(msg);
    });
}

pub fn clear_last_error() {
    LAST_ERROR.with(|e| e.borrow_mut().clear());
}

#[inline]
pub(self) unsafe fn emit_sink(cb: Option<PfnJsonSink>, ctx: *mut c_void, bytes: &[u8]) {
    if let Some(f) = cb {
        if !bytes.is_empty() {
            f(bytes.as_ptr() as *const c_char, bytes.len(), ctx);
        }
    }
}

#[inline]
pub(self) unsafe fn slice_from_raw_c<'a>(ptr: *const c_char, len: usize) -> &'a [u8] {
    if ptr.is_null() || len == 0 {
        &[]
    } else {
        slice::from_raw_parts(ptr as *const u8, len)
    }
}

#[inline]
pub(self) unsafe fn str_from_raw_c(ptr: *const c_char, len: usize) -> String {
    let bytes = slice_from_raw_c(ptr, len);
    String::from_utf8_lossy(bytes).into_owned()
}

// 3. Base64 Encoder (for Bytes serialization)

pub fn base64_encode(data: &[u8]) -> String {
    const TBL: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(data.len().div_ceil(3) * 4);
    let mut i = 0usize;
    let len = data.len();
    while i + 3 <= len {
        let v = ((data[i] as u32) << 16) | ((data[i + 1] as u32) << 8) | (data[i + 2] as u32);
        out.push(TBL[((v >> 18) & 0x3F) as usize] as char);
        out.push(TBL[((v >> 12) & 0x3F) as usize] as char);
        out.push(TBL[((v >> 6) & 0x3F) as usize] as char);
        out.push(TBL[(v & 0x3F) as usize] as char);
        i += 3;
    }
    if i < len {
        let mut v = (data[i] as u32) << 16;
        if i + 1 < len {
            v |= (data[i + 1] as u32) << 8;
        }
        out.push(TBL[((v >> 18) & 0x3F) as usize] as char);
        out.push(TBL[((v >> 12) & 0x3F) as usize] as char);
        out.push(if i + 1 < len {
            TBL[((v >> 6) & 0x3F) as usize] as char
        } else {
            '='
        });
        out.push('=');
    }
    out
}

// 4. yyjson codec

pub mod abi_impl;
mod abi_path;
mod codec;
pub mod struct_codec;
#[cfg(test)]
mod tests;

pub(self) fn format_finite_f64(v: f64) -> String {
    if v == 0.0 {
        if v.is_sign_negative() {
            "-0".to_string()
        } else {
            "0".to_string()
        }
    } else {
        format!("{v}")
    }
}

pub(crate) unsafe fn serialize(h: *const JsonHandle, indent: i32, emit: impl FnOnce(&str)) -> bool {
    codec::write(as_node_const(h), indent, emit)
}

/// Formats a `K_JSON_DATA_TYPE` / `local_type(51)` compound box (`JsonBox*`) using
/// the handle's own `vtable->stringify(h, 0, ...)`, returning `"null"` if empty.
pub unsafe fn format_compound_json(compound_data: *const c_void) -> String {
    if compound_data.is_null() {
        return "null".to_string();
    }
    let h = *(compound_data as *const *const JsonHandle);
    if h.is_null() {
        return "null".to_string();
    }
    let vt = (*h).vtable;
    if vt.is_null() {
        return "null".to_string();
    }
    unsafe extern "C" fn str_sink(data: *const c_char, size: usize, ctx: *mut c_void) {
        crate::runtime::ffi_guard::guard_void(|| {
            if !ctx.is_null() && !data.is_null() && size > 0 {
                let out = &mut *(ctx as *mut String);
                let bytes = slice::from_raw_parts(data as *const u8, size);
                out.push_str(&String::from_utf8_lossy(bytes));
            }
        });
    }
    let mut out = String::new();
    ((*vt).stringify)(
        h,
        0,
        Some(str_sink),
        &mut out as *mut String as *mut c_void,
    );
    out
}

// 6. Deep Value Equality

pub unsafe fn nodes_equal(a: *const JsonNode, b: *const JsonNode) -> bool {
    if a == b {
        return true;
    }
    let ka = if a.is_null() {
        JsonKind::NULL
    } else {
        (*a).kind
    };
    let kb = if b.is_null() {
        JsonKind::NULL
    } else {
        (*b).kind
    };
    if ka == JsonKind::NULL && kb == JsonKind::NULL {
        return true;
    }
    if a.is_null() || b.is_null() {
        return false;
    }
    let na = &*a;
    let nb = &*b;

    let is_num = |k: JsonKind| matches!(k, JsonKind::INT64 | JsonKind::UINT64 | JsonKind::DOUBLE);
    if is_num(ka) && is_num(kb) {
        if ka == JsonKind::INT64 && kb == JsonKind::INT64 {
            return na.i64_val == nb.i64_val;
        }
        if ka == JsonKind::UINT64 && kb == JsonKind::UINT64 {
            return na.u64_val == nb.u64_val;
        }
        if ka == JsonKind::INT64 && kb == JsonKind::UINT64 {
            return na.i64_val >= 0 && (na.i64_val as u64) == nb.u64_val;
        }
        if ka == JsonKind::UINT64 && kb == JsonKind::INT64 {
            return nb.i64_val >= 0 && na.u64_val == (nb.i64_val as u64);
        }
        let da = match ka {
            JsonKind::DOUBLE => na.dbl_val,
            JsonKind::INT64 => na.i64_val as f64,
            _ => na.u64_val as f64,
        };
        let db = match kb {
            JsonKind::DOUBLE => nb.dbl_val,
            JsonKind::INT64 => nb.i64_val as f64,
            _ => nb.u64_val as f64,
        };
        return da == db;
    }

    if ka != kb {
        return false;
    }
    match ka {
        JsonKind::NULL => true,
        JsonKind::BOOL => na.bool_val == nb.bool_val,
        JsonKind::STRING => na.str_val == nb.str_val,
        JsonKind::BYTES => na.bin_val == nb.bin_val,
        JsonKind::ARRAY => {
            if na.arr_val.len() != nb.arr_val.len() {
                return false;
            }
            for i in 0..na.arr_val.len() {
                if !nodes_equal(na.arr_val[i].get(), nb.arr_val[i].get()) {
                    return false;
                }
            }
            true
        }
        JsonKind::OBJECT => {
            if na.obj_entries.len() != nb.obj_entries.len() {
                return false;
            }
            for (k, v) in &na.obj_entries {
                let Some(&bidx) = nb.obj_index.get(k) else {
                    return false;
                };
                if !nodes_equal(v.get(), nb.obj_entries[bidx].1.get()) {
                    return false;
                }
            }
            true
        }
        _ => false,
    }
}

// 7. Dot / Bracket Path Parser & Object / Index Helpers

pub(self) struct PathSeg {
    pub(self) is_index: bool,
    pub(self) key: String,
    pub(self) index_1based: i64,
}

pub(self) fn parse_strict_i64(s: &str) -> Option<i64> {
    let bytes = s.as_bytes();
    if bytes.is_empty() {
        return None;
    }
    if bytes[0] == b'+' || bytes[0].is_ascii_whitespace() || bytes[bytes.len() - 1].is_ascii_whitespace() {
        return None;
    }
    s.parse::<i64>().ok()
}

pub(self) fn parse_strict_u64(s: &str) -> Option<u64> {
    let bytes = s.as_bytes();
    if bytes.is_empty() {
        return None;
    }
    if !bytes[0].is_ascii_digit() || bytes[bytes.len() - 1].is_ascii_whitespace() {
        return None;
    }
    s.parse::<u64>().ok()
}

pub(self) fn parse_strict_f64(s: &str) -> Option<f64> {
    let bytes = s.as_bytes();
    if bytes.is_empty() {
        return None;
    }
    if bytes[0] == b'+' || bytes[0].is_ascii_whitespace() || bytes[bytes.len() - 1].is_ascii_whitespace() {
        return None;
    }
    let v = s.parse::<f64>().ok()?;
    if v.is_finite() {
        Some(v)
    } else {
        None
    }
}

pub(self) fn parse_path(path: &str) -> Option<Vec<PathSeg>> {
    if path.is_empty() {
        return None;
    }
    let bytes = path.as_bytes();
    let n = bytes.len();
    let mut segs = Vec::new();
    let mut i = 0usize;
    while i < n {
        if bytes[i] == b'.' {
            if i == 0 || i + 1 == n {
                return None;
            }
            i += 1;
            continue;
        }
        if bytes[i] == b'[' {
            i += 1;
            if i >= n {
                return None;
            }
            if bytes[i] == b'\'' || bytes[i] == b'"' {
                let q = bytes[i];
                i += 1;
                let mut k = Vec::new();
                let mut closed = false;
                while i < n {
                    if bytes[i] == b'\\' && i + 1 < n {
                        k.push(bytes[i + 1]);
                        i += 2;
                    } else if bytes[i] == q {
                        i += 1;
                        closed = true;
                        break;
                    } else {
                        k.push(bytes[i]);
                        i += 1;
                    }
                }
                if !closed || i >= n || bytes[i] != b']' {
                    return None;
                }
                i += 1;
                let key = String::from_utf8(k)
                    .unwrap_or_else(|e| String::from_utf8_lossy(e.as_bytes()).into_owned());
                segs.push(PathSeg {
                    is_index: false,
                    key,
                    index_1based: 0,
                });
            } else {
                let start = i;
                while i < n && bytes[i] != b']' {
                    i += 1;
                }
                if i >= n || i == start {
                    return None;
                }
                let num_str = core::str::from_utf8(&bytes[start..i]).ok()?;
                let idx = parse_strict_i64(num_str)?;
                if idx == 0 {
                    return None;
                }
                i += 1; // skip ']'
                segs.push(PathSeg {
                    is_index: true,
                    key: String::new(),
                    index_1based: idx,
                });
            }
            continue;
        }
        let start = i;
        while i < n && bytes[i] != b'.' && bytes[i] != b'[' {
            i += 1;
        }
        if i == start {
            return None;
        }
        let key = String::from_utf8_lossy(&bytes[start..i]).into_owned();
        segs.push(PathSeg {
            is_index: false,
            key,
            index_1based: 0,
        });
    }
    if segs.is_empty() {
        None
    } else {
        Some(segs)
    }
}

/// Resolves 1-based positive or negative reverse array index into 0-based index.
#[inline]
pub fn resolve_1based_index(idx1: i64, len: usize) -> Option<usize> {
    if idx1 > 0 {
        let u = (idx1 as u64) - 1;
        if u < (len as u64) {
            return Some(u as usize);
        }
        return None;
    }
    if idx1 < 0 {
        let pos = (len as i128) + (idx1 as i128);
        if pos >= 0 && (pos as u128) < (len as u128) {
            return Some(pos as usize);
        }
    }
    None
}

/// Sets a key on an already-detached `JsonNode`.
pub unsafe fn object_set_inplace(obj: *mut JsonNode, key: &str, val: NodePtr) {
    let o = &mut *obj;
    if o.kind != JsonKind::OBJECT {
        o.reset_payload(JsonKind::OBJECT);
    }
    if let Some(&idx) = o.obj_index.get(key) {
        o.obj_entries[idx].1 = val;
    } else {
        let ks = key.to_string();
        let idx = o.obj_entries.len();
        o.obj_index.insert(ks.clone(), idx);
        o.obj_entries.push((ks, val));
    }
}

pub unsafe fn object_remove_inplace(obj: *mut JsonNode, key: &str) -> bool {
    if obj.is_null() {
        return false;
    }
    let o = &mut *obj;
    if o.kind != JsonKind::OBJECT {
        return false;
    }
    let Some(pos) = o.obj_index.remove(key) else {
        return false;
    };
    o.obj_entries.remove(pos);
    for i in pos..o.obj_entries.len() {
        o.obj_index.insert(o.obj_entries[i].0.clone(), i);
    }
    true
}


static JSON_VTABLE: JsonVTable = JsonVTable {
    abi_version: JSON_ABI_VERSION,
    struct_size: size_of::<JsonVTable>() as u32,
    create_null: abi_impl::create_null,
    retain: abi_impl::retain,
    release: abi_impl::release,
    deep_clone: abi_impl::deep_clone,
    detach: abi_impl::detach,
    kind: abi_impl::kind,
    size: abi_impl::size,
    equals: abi_impl::equals,
    parse: abi_impl::parse,
    stringify: abi_impl::stringify,
    set_null: abi_impl::set_null,
    set_bool: abi_impl::set_bool,
    set_i64: abi_impl::set_i64,
    set_u64: abi_impl::set_u64,
    set_double: abi_impl::set_double,
    set_string: abi_impl::set_string,
    set_bytes: abi_impl::set_bytes,
    set_empty_array: abi_impl::set_empty_array,
    set_empty_object: abi_impl::set_empty_object,
    get_bool: abi_impl::get_bool,
    get_i64: abi_impl::get_i64,
    get_u64: abi_impl::get_u64,
    get_double: abi_impl::get_double,
    get_string: abi_impl::get_string,
    get_bytes: abi_impl::get_bytes,
    obj_has: abi_impl::obj_has,
    obj_get: abi_impl::obj_get,
    obj_set: abi_impl::obj_set,
    obj_remove: abi_impl::obj_remove,
    obj_key_at: abi_impl::obj_key_at,
    obj_val_at: abi_impl::obj_val_at,
    obj_merge: abi_impl::obj_merge,
    arr_get: abi_impl::arr_get,
    arr_set: abi_impl::arr_set,
    arr_push: abi_impl::arr_push,
    arr_insert: abi_impl::arr_insert,
    arr_remove: abi_impl::arr_remove,
    path_get: abi_impl::path_get,
    path_set: abi_impl::path_set,
    path_remove: abi_impl::path_remove,
};

/// Returns the static process-wide `JsonVTable` (exposed via `NotifyLib::NAS_GET_JSON_VTABLE`).
#[inline]
pub fn vtable() -> &'static JsonVTable {
    &JSON_VTABLE
}
