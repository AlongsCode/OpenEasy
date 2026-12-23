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
    Bool, Byte, JsonHandle, JsonKind, JsonVTable, PfnJsonSink, JSON_ABI_VERSION,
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
unsafe fn emit_sink(cb: Option<PfnJsonSink>, ctx: *mut c_void, bytes: &[u8]) {
    if let Some(f) = cb {
        if !bytes.is_empty() {
            f(bytes.as_ptr() as *const c_char, bytes.len(), ctx);
        }
    }
}

#[inline]
unsafe fn slice_from_raw_c<'a>(ptr: *const c_char, len: usize) -> &'a [u8] {
    if ptr.is_null() || len == 0 {
        &[]
    } else {
        slice::from_raw_parts(ptr as *const u8, len)
    }
}

#[inline]
unsafe fn str_from_raw_c(ptr: *const c_char, len: usize) -> String {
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

mod codec;
pub mod struct_codec;

fn format_finite_f64(v: f64) -> String {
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
        if !ctx.is_null() && !data.is_null() && size > 0 {
            let out = &mut *(ctx as *mut String);
            let bytes = slice::from_raw_parts(data as *const u8, size);
            out.push_str(&String::from_utf8_lossy(bytes));
        }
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

struct PathSeg {
    is_index: bool,
    key: String,
    index_1based: i64,
}

fn parse_strict_i64(s: &str) -> Option<i64> {
    let bytes = s.as_bytes();
    if bytes.is_empty() {
        return None;
    }
    if bytes[0] == b'+' || bytes[0].is_ascii_whitespace() || bytes[bytes.len() - 1].is_ascii_whitespace() {
        return None;
    }
    s.parse::<i64>().ok()
}

fn parse_strict_u64(s: &str) -> Option<u64> {
    let bytes = s.as_bytes();
    if bytes.is_empty() {
        return None;
    }
    if !bytes[0].is_ascii_digit() || bytes[bytes.len() - 1].is_ascii_whitespace() {
        return None;
    }
    s.parse::<u64>().ok()
}

fn parse_strict_f64(s: &str) -> Option<f64> {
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

fn parse_path(path: &str) -> Option<Vec<PathSeg>> {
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

// 8. C-ABI VTable Implementation (All 40 Functions Matching abi.hpp 1:1)

pub mod abi_impl {
    use super::*;

    pub unsafe extern "C" fn create_null() -> *mut JsonHandle {
        as_handle(JsonNode::alloc_null())
    }

    pub unsafe extern "C" fn retain(h: *mut JsonHandle) -> *mut JsonHandle {
        add_ref(as_node(h));
        h
    }

    pub unsafe extern "C" fn release(h: *mut JsonHandle) {
        dec_ref(as_node(h));
    }

    pub unsafe extern "C" fn deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
        as_handle(JsonNode::deep_clone(as_node_const(h)))
    }

    pub unsafe extern "C" fn detach(h: *mut JsonHandle) -> *mut JsonHandle {
        let mut slot = h;
        let _ = detach_slot(&mut slot);
        slot
    }

    pub unsafe extern "C" fn kind(h: *const JsonHandle) -> JsonKind {
        let n = as_node_const(h);
        if n.is_null() {
            JsonKind::NULL
        } else {
            (*n).kind
        }
    }

    pub unsafe extern "C" fn size(h: *const JsonHandle) -> usize {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        if node.kind == JsonKind::OBJECT {
            node.obj_entries.len()
        } else if node.kind == JsonKind::ARRAY {
            node.arr_val.len()
        } else {
            0
        }
    }

    pub unsafe extern "C" fn equals(a: *const JsonHandle, b: *const JsonHandle) -> Bool {
        if nodes_equal(as_node_const(a), as_node_const(b)) {
            1
        } else {
            0
        }
    }

    pub unsafe extern "C" fn parse(
        slot: *mut *mut JsonHandle,
        utf8: *const c_char,
        len: usize,
        err_cb: Option<PfnJsonSink>,
        err_ctx: *mut c_void,
    ) -> Bool {
        if slot.is_null() {
            return 0;
        }
        let input = slice_from_raw_c(utf8, len);
        match codec::parse(input) {
            Ok(parsed) => {
                clear_last_error();
                dec_ref(as_node(*slot));
                *slot = as_handle(parsed.release_raw());
                1
            }
            Err(err) => {
                set_last_error(&err);
                emit_sink(err_cb, err_ctx, err.as_bytes());
                0
            }
        }
    }

    pub unsafe extern "C" fn stringify(
        h: *const JsonHandle,
        indent: i32,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool {
        serialize(h, indent, |s| emit_sink(out_cb, out_ctx, s.as_bytes())) as Bool
    }

    pub unsafe extern "C" fn set_null(slot: *mut *mut JsonHandle) {
        if slot.is_null() {
            return;
        }
        dec_ref(as_node(*slot));
        *slot = ptr::null_mut();
    }

    pub unsafe extern "C" fn set_bool(slot: *mut *mut JsonHandle, v: Bool) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::BOOL);
            (*n).bool_val = v != 0;
        }
    }

    pub unsafe extern "C" fn set_i64(slot: *mut *mut JsonHandle, v: i64) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::INT64);
            (*n).i64_val = v;
        }
    }

    pub unsafe extern "C" fn set_u64(slot: *mut *mut JsonHandle, v: u64) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::UINT64);
            (*n).u64_val = v;
        }
    }

    pub unsafe extern "C" fn set_double(slot: *mut *mut JsonHandle, v: f64) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::DOUBLE);
            (*n).dbl_val = v;
        }
    }

    pub unsafe extern "C" fn set_string(
        slot: *mut *mut JsonHandle,
        utf8: *const c_char,
        len: usize,
    ) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::STRING);
            if !utf8.is_null() && len > 0 {
                (*n).str_val = str_from_raw_c(utf8, len);
            }
        }
    }

    pub unsafe extern "C" fn set_bytes(
        slot: *mut *mut JsonHandle,
        data: *const Byte,
        len: usize,
    ) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::BYTES);
            if !data.is_null() && len > 0 {
                (*n).bin_val.extend_from_slice(slice::from_raw_parts(data, len));
            }
        }
    }

    pub unsafe extern "C" fn set_empty_array(slot: *mut *mut JsonHandle) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::ARRAY);
        }
    }

    pub unsafe extern "C" fn set_empty_object(slot: *mut *mut JsonHandle) {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::OBJECT);
        }
    }

    pub unsafe extern "C" fn get_bool(h: *const JsonHandle, out: *mut Bool) -> Bool {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::BOOL => {
                *out = if node.bool_val { 1 } else { 0 };
                1
            }
            JsonKind::INT64 => {
                *out = if node.i64_val != 0 { 1 } else { 0 };
                1
            }
            JsonKind::UINT64 => {
                *out = if node.u64_val != 0 { 1 } else { 0 };
                1
            }
            JsonKind::DOUBLE => {
                *out = if node.dbl_val != 0.0 && !node.dbl_val.is_nan() {
                    1
                } else {
                    0
                };
                1
            }
            JsonKind::STRING => match node.str_val.as_str() {
                "true" | "1" | "真" | "TRUE" => {
                    *out = 1;
                    1
                }
                "false" | "0" | "假" | "FALSE" | "" => {
                    *out = 0;
                    1
                }
                _ => 0,
            },
            _ => 0,
        }
    }

    pub unsafe extern "C" fn get_i64(h: *const JsonHandle, out: *mut i64) -> Bool {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::INT64 => {
                *out = node.i64_val;
                1
            }
            JsonKind::UINT64 => {
                *out = node.u64_val as i64;
                1
            }
            JsonKind::DOUBLE => {
                *out = node.dbl_val as i64;
                1
            }
            JsonKind::BOOL => {
                *out = if node.bool_val { 1 } else { 0 };
                1
            }
            JsonKind::STRING => {
                if let Some(iv) = parse_strict_i64(&node.str_val) {
                    *out = iv;
                    return 1;
                }
                if let Some(dv) = parse_strict_f64(&node.str_val) {
                    *out = dv as i64;
                    return 1;
                }
                0
            }
            _ => 0,
        }
    }

    pub unsafe extern "C" fn get_u64(h: *const JsonHandle, out: *mut u64) -> Bool {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::UINT64 => {
                *out = node.u64_val;
                1
            }
            JsonKind::INT64 => {
                *out = node.i64_val as u64;
                1
            }
            JsonKind::DOUBLE => {
                *out = node.dbl_val as u64;
                1
            }
            JsonKind::BOOL => {
                *out = if node.bool_val { 1 } else { 0 };
                1
            }
            JsonKind::STRING => {
                if let Some(uv) = parse_strict_u64(&node.str_val) {
                    *out = uv;
                    return 1;
                }
                0
            }
            _ => 0,
        }
    }

    pub unsafe extern "C" fn get_double(h: *const JsonHandle, out: *mut f64) -> Bool {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::DOUBLE => {
                *out = node.dbl_val;
                1
            }
            JsonKind::INT64 => {
                *out = node.i64_val as f64;
                1
            }
            JsonKind::UINT64 => {
                *out = node.u64_val as f64;
                1
            }
            JsonKind::BOOL => {
                *out = if node.bool_val { 1.0 } else { 0.0 };
                1
            }
            JsonKind::STRING => {
                if let Some(dv) = parse_strict_f64(&node.str_val) {
                    *out = dv;
                    return 1;
                }
                0
            }
            _ => 0,
        }
    }

    pub unsafe extern "C" fn get_string(
        h: *const JsonHandle,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::STRING => {
                emit_sink(out_cb, out_ctx, node.str_val.as_bytes());
                1
            }
            JsonKind::BOOL => {
                emit_sink(
                    out_cb,
                    out_ctx,
                    if node.bool_val { b"true" } else { b"false" },
                );
                1
            }
            JsonKind::INT64 => {
                let s = node.i64_val.to_string();
                emit_sink(out_cb, out_ctx, s.as_bytes());
                1
            }
            JsonKind::UINT64 => {
                let s = node.u64_val.to_string();
                emit_sink(out_cb, out_ctx, s.as_bytes());
                1
            }
            JsonKind::DOUBLE => {
                if !node.dbl_val.is_finite() {
                    return 0;
                }
                let s = format_finite_f64(node.dbl_val);
                emit_sink(out_cb, out_ctx, s.as_bytes());
                1
            }
            JsonKind::BYTES => {
                let b64 = base64_encode(&node.bin_val);
                emit_sink(out_cb, out_ctx, b64.as_bytes());
                1
            }
            JsonKind::ARRAY | JsonKind::OBJECT => stringify(h, 0, out_cb, out_ctx),
            _ => 0,
        }
    }

    pub unsafe extern "C" fn get_bytes(
        h: *const JsonHandle,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        if node.kind == JsonKind::BYTES {
            emit_sink(out_cb, out_ctx, &node.bin_val);
            return 1;
        }
        if node.kind == JsonKind::STRING {
            emit_sink(out_cb, out_ctx, node.str_val.as_bytes());
            return 1;
        }
        0
    }

    pub unsafe extern "C" fn obj_has(
        h: *const JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> Bool {
        let n = as_node_const(h);
        if n.is_null() || (*n).kind != JsonKind::OBJECT {
            return 0;
        }
        let ks = str_from_raw_c(key, klen);
        if (*n).obj_index.contains_key(&ks) {
            1
        } else {
            0
        }
    }

    pub unsafe extern "C" fn obj_get(
        h: *const JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> *const JsonHandle {
        let n = as_node_const(h);
        if n.is_null() {
            return ptr::null();
        }
        let node = &*n;
        if node.kind != JsonKind::OBJECT {
            return ptr::null();
        }
        let ks = str_from_raw_c(key, klen);
        let Some(&idx) = node.obj_index.get(&ks) else {
            return ptr::null();
        };
        as_handle_const(node.obj_entries[idx].1.get())
    }

    pub unsafe extern "C" fn obj_set(
        slot: *mut *mut JsonHandle,
        key: *const c_char,
        klen: usize,
        val: *const JsonHandle,
    ) -> Bool {
        if slot.is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::OBJECT {
            return 0;
        }
        // Retain val BEFORE detach_slot so self-assignment (j.Set("self", j)) triggers COW safely!
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = detach_slot(slot);
        if n.is_null() {
            return 0;
        }
        let ks = str_from_raw_c(key, klen);
        object_set_inplace(n, &ks, v);
        1
    }

    pub unsafe extern "C" fn obj_remove(
        slot: *mut *mut JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> Bool {
        if slot.is_null() || (*slot).is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if cur.is_null() || (*cur).kind != JsonKind::OBJECT {
            return 0;
        }
        let ks = str_from_raw_c(key, klen);
        if !(*cur).obj_index.contains_key(&ks) {
            return 0;
        }
        let n = detach_slot(slot);
        if object_remove_inplace(n, &ks) {
            1
        } else {
            0
        }
    }

    pub unsafe extern "C" fn obj_key_at(
        h: *const JsonHandle,
        index: usize,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        if node.kind != JsonKind::OBJECT || index >= node.obj_entries.len() {
            return 0;
        }
        emit_sink(out_cb, out_ctx, node.obj_entries[index].0.as_bytes());
        1
    }

    pub unsafe extern "C" fn obj_val_at(
        h: *const JsonHandle,
        index: usize,
    ) -> *const JsonHandle {
        let n = as_node_const(h);
        if n.is_null() {
            return ptr::null();
        }
        let node = &*n;
        if node.kind != JsonKind::OBJECT || index >= node.obj_entries.len() {
            return ptr::null();
        }
        as_handle_const(node.obj_entries[index].1.get())
    }

    pub unsafe extern "C" fn obj_merge(
        slot: *mut *mut JsonHandle,
        src_h: *const JsonHandle,
        overwrite: Bool,
    ) -> Bool {
        let src = as_node_const(src_h);
        if slot.is_null() || src.is_null() || (*src).kind != JsonKind::OBJECT {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::OBJECT {
            return 0;
        }
        // Retain src first in case *slot == src_h (self-merge!)
        let src_guard = NodePtr::from_borrowed(src);
        let dst = detach_slot(slot);
        let d = &mut *dst;
        if d.kind != JsonKind::OBJECT {
            d.reset_payload(JsonKind::OBJECT);
        }
        let s = &*src_guard.get();
        for (k, v) in &s.obj_entries {
            if let Some(&idx) = d.obj_index.get(k) {
                if overwrite != 0 {
                    d.obj_entries[idx].1 = v.clone();
                }
            } else {
                let idx = d.obj_entries.len();
                d.obj_index.insert(k.clone(), idx);
                d.obj_entries.push((k.clone(), v.clone()));
            }
        }
        1
    }

    pub unsafe extern "C" fn arr_get(h: *const JsonHandle, index: usize) -> *const JsonHandle {
        let n = as_node_const(h);
        if n.is_null() {
            return ptr::null();
        }
        let node = &*n;
        if node.kind != JsonKind::ARRAY || index >= node.arr_val.len() {
            return ptr::null();
        }
        as_handle_const(node.arr_val[index].get())
    }

    pub unsafe extern "C" fn arr_set(
        slot: *mut *mut JsonHandle,
        index: usize,
        val: *const JsonHandle,
    ) -> Bool {
        if slot.is_null() || (*slot).is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if cur.is_null() || (*cur).kind != JsonKind::ARRAY || index >= (*cur).arr_val.len() {
            return 0;
        }
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = &mut *detach_slot(slot);
        n.arr_val[index] = v;
        1
    }

    pub unsafe extern "C" fn arr_push(
        slot: *mut *mut JsonHandle,
        val: *const JsonHandle,
    ) -> Bool {
        if slot.is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::ARRAY {
            return 0;
        }
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = detach_slot(slot);
        if (*n).kind != JsonKind::ARRAY {
            (*n).reset_payload(JsonKind::ARRAY);
        }
        (*n).arr_val.push(v);
        1
    }

    pub unsafe extern "C" fn arr_insert(
        slot: *mut *mut JsonHandle,
        index: usize,
        val: *const JsonHandle,
    ) -> Bool {
        if slot.is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::ARRAY {
            return 0;
        }
        let cur_sz = if !cur.is_null() && (*cur).kind == JsonKind::ARRAY {
            (*cur).arr_val.len()
        } else {
            0
        };
        if index > cur_sz {
            return 0;
        }
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = detach_slot(slot);
        if (*n).kind != JsonKind::ARRAY {
            (*n).reset_payload(JsonKind::ARRAY);
        }
        (*n).arr_val.insert(index, v);
        1
    }

    pub unsafe extern "C" fn arr_remove(slot: *mut *mut JsonHandle, index: usize) -> Bool {
        if slot.is_null() || (*slot).is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if cur.is_null() || (*cur).kind != JsonKind::ARRAY || index >= (*cur).arr_val.len() {
            return 0;
        }
        let n = detach_slot(slot);
        (*n).arr_val.remove(index);
        1
    }

    pub unsafe extern "C" fn path_get(
        h: *const JsonHandle,
        path: *const c_char,
        plen: usize,
    ) -> *const JsonHandle {
        if h.is_null() || path.is_null() || plen == 0 {
            return ptr::null();
        }
        let ps = str_from_raw_c(path, plen);
        let Some(segs) = parse_path(&ps) else {
            return ptr::null();
        };
        let mut cur = as_node_const(h);
        for s in &segs {
            if cur.is_null() {
                return ptr::null();
            }
            let node = &*cur;
            if s.is_index {
                if node.kind != JsonKind::ARRAY {
                    return ptr::null();
                }
                let Some(idx0) = resolve_1based_index(s.index_1based, node.arr_val.len()) else {
                    return ptr::null();
                };
                cur = node.arr_val[idx0].get();
            } else {
                if node.kind != JsonKind::OBJECT {
                    return ptr::null();
                }
                let Some(&pos) = node.obj_index.get(&s.key) else {
                    return ptr::null();
                };
                cur = node.obj_entries[pos].1.get();
            }
        }
        as_handle_const(cur)
    }

    pub unsafe extern "C" fn path_set(
        slot: *mut *mut JsonHandle,
        path: *const c_char,
        plen: usize,
        val: *const JsonHandle,
    ) -> Bool {
        if slot.is_null() || path.is_null() || plen == 0 {
            return 0;
        }
        let ps = str_from_raw_c(path, plen);
        let Some(segs) = parse_path(&ps) else {
            return 0;
        };
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };

        let mut cur = detach_slot(slot);
        for i in 0..(segs.len() - 1) {
            let s = &segs[i];
            let next = &segs[i + 1];
            let node = &mut *cur;
            if s.is_index {
                if s.index_1based <= 0 {
                    return 0;
                }
                if node.kind == JsonKind::NULL {
                    node.reset_payload(JsonKind::ARRAY);
                }
                if node.kind != JsonKind::ARRAY {
                    return 0;
                }
                let idx0_u64 = (s.index_1based as u64) - 1;
                if idx0_u64 > (node.arr_val.len() as u64) + 4096 {
                    return 0;
                }
                let idx0 = idx0_u64 as usize;
                while node.arr_val.len() <= idx0 {
                    node.arr_val.push(NodePtr::new_null());
                }
                cur = detach_ptr(&mut node.arr_val[idx0]);
            } else {
                if node.kind == JsonKind::NULL {
                    node.reset_payload(JsonKind::OBJECT);
                }
                if node.kind != JsonKind::OBJECT {
                    return 0;
                }
                if let Some(&pos) = node.obj_index.get(&s.key) {
                    cur = detach_ptr(&mut node.obj_entries[pos].1);
                } else {
                    let mut child = Box::new(JsonNode::new_null());
                    child.kind = if next.is_index {
                        JsonKind::ARRAY
                    } else {
                        JsonKind::OBJECT
                    };
                    let child_raw = Box::into_raw(child);
                    let pos = node.obj_entries.len();
                    node.obj_index.insert(s.key.clone(), pos);
                    node.obj_entries
                        .push((s.key.clone(), NodePtr::from_owned(child_raw)));
                    cur = child_raw;
                }
            }
        }

        let last = &segs[segs.len() - 1];
        if last.is_index {
            let node = &mut *cur;
            if last.index_1based <= 0 {
                return 0;
            }
            if node.kind == JsonKind::NULL {
                node.reset_payload(JsonKind::ARRAY);
            }
            if node.kind != JsonKind::ARRAY {
                return 0;
            }
            let idx0_u64 = (last.index_1based as u64) - 1;
            if idx0_u64 > (node.arr_val.len() as u64) + 4096 {
                return 0;
            }
            let idx0 = idx0_u64 as usize;
            while node.arr_val.len() <= idx0 {
                node.arr_val.push(NodePtr::new_null());
            }
            node.arr_val[idx0] = v;
            1
        } else {
            let node = &mut *cur;
            if node.kind == JsonKind::NULL {
                node.reset_payload(JsonKind::OBJECT);
            }
            if node.kind != JsonKind::OBJECT {
                return 0;
            }
            object_set_inplace(cur, &last.key, v);
            1
        }
    }

    pub unsafe extern "C" fn path_remove(
        slot: *mut *mut JsonHandle,
        path: *const c_char,
        plen: usize,
    ) -> Bool {
        if slot.is_null() || (*slot).is_null() || path.is_null() || plen == 0 {
            return 0;
        }
        let ps = str_from_raw_c(path, plen);
        let Some(segs) = parse_path(&ps) else {
            return 0;
        };
        // Verify target exists before detaching (avoid unnecessary COW on miss!)
        if path_get(*slot, path, plen).is_null() {
            return 0;
        }
        let mut cur = detach_slot(slot);
        for i in 0..(segs.len() - 1) {
            let s = &segs[i];
            let node = &mut *cur;
            if s.is_index {
                if node.kind != JsonKind::ARRAY {
                    return 0;
                }
                let Some(idx0) = resolve_1based_index(s.index_1based, node.arr_val.len()) else {
                    return 0;
                };
                cur = detach_ptr(&mut node.arr_val[idx0]);
            } else {
                if node.kind != JsonKind::OBJECT {
                    return 0;
                }
                let Some(&pos) = node.obj_index.get(&s.key) else {
                    return 0;
                };
                cur = detach_ptr(&mut node.obj_entries[pos].1);
            }
        }
        let last = &segs[segs.len() - 1];
        if last.is_index {
            let node = &mut *cur;
            if node.kind != JsonKind::ARRAY {
                return 0;
            }
            let Some(idx0) = resolve_1based_index(last.index_1based, node.arr_val.len()) else {
                return 0;
            };
            node.arr_val.remove(idx0);
            1
        } else if object_remove_inplace(cur, &last.key) {
            1
        } else {
            0
        }
    }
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

#[cfg(test)]
mod tests {
    use super::*;

    unsafe extern "C" fn collect_str(data: *const c_char, size: usize, ctx: *mut c_void) {
        if !ctx.is_null() && !data.is_null() && size > 0 {
            let out = &mut *(ctx as *mut String);
            let bytes = slice::from_raw_parts(data as *const u8, size);
            out.push_str(&String::from_utf8_lossy(bytes));
        }
    }

    unsafe fn vtable_stringify(vt: &JsonVTable, h: *const JsonHandle, indent: i32) -> String {
        let mut s = String::new();
        (vt.stringify)(h, indent, Some(collect_str), &mut s as *mut String as *mut c_void);
        s
    }

    #[test]
    fn yyjson_preserves_order_numbers_indentation_and_parse_transactions() {
        let src = br#"{"a":1,"b":{"\u0000":"\n\u001f"},"a":2,"n":[1.0,-0.0,-0,18446744073709551615]}"#;
        let expected = r#"{"a":2,"b":{"\u0000":"\n\u001f"},"n":[1,-0,0,18446744073709551615]}"#;
        unsafe {
            let vt = vtable();
            let mut h = ptr::null_mut();
            assert_eq!((vt.parse)(&mut h, src.as_ptr().cast(), src.len(), None, ptr::null_mut()), 1);
            assert_eq!(vtable_stringify(vt, h, 0), expected);
            for indent in [1, 2, 3, 4, 8, 16, 20] {
                let pretty = vtable_stringify(vt, h, indent);
                let unit = " ".repeat(indent.min(16) as usize);
                assert!(pretty.contains(&format!("\n{unit}{unit}\"\\u0000\": \"\\n\\u001f\"")));
                assert!(pretty.ends_with(&format!("\n{unit}]\n}}")));
            }
            let orig = h;
            for invalid in [&b"\"\xff\""[..], br#""\uD800""#, b"[1,]", b"1e999", b"{} false"] {
                let mut err = String::new();
                assert_eq!((vt.parse)(&mut h, invalid.as_ptr().cast(), invalid.len(),
                    Some(collect_str), (&mut err as *mut String).cast()), 0);
                assert!(!err.is_empty());
                assert_eq!(err, last_error());
                assert_eq!(h, orig);
                assert_eq!(vtable_stringify(vt, h, 0), expected);
            }
            let deep = "[".repeat(512) + "0" + &"]".repeat(512);
            assert_eq!((vt.parse)(&mut h, deep.as_ptr().cast(), deep.len(), None, ptr::null_mut()), 1);
            assert!(last_error().is_empty());
            assert_eq!(vtable_stringify(vt, h, 0), deep);
            (vt.release)(h);
        }
    }

    #[test]
    fn vtable_parse_cow_path_and_depth_limit() {
        let vt = vtable();
        assert_eq!(vt.abi_version, JSON_ABI_VERSION);
        assert_eq!(vt.struct_size as usize, size_of::<JsonVTable>());

        unsafe {
            let mut h: *mut JsonHandle = ptr::null_mut();
            let sample = "\u{FEFF}{\"name\":\"张三\\uD83D\\uDE00\",\"big\":9007199254740993,\"u64\":18446744073709551615,\"pi\":3.14159,\"ok\":true,\"nil\":null,\"arr\":[10,20]}";
            let mut err = String::new();
            assert_eq!(
                (vt.parse)(
                    &mut h,
                    sample.as_ptr() as *const c_char,
                    sample.len(),
                    Some(collect_str),
                    &mut err as *mut String as *mut c_void
                ),
                1
            );
            assert!(err.is_empty());
            assert_eq!((vt.kind)(h), JsonKind::OBJECT);
            assert_eq!((vt.size)(h), 7);

            // Exact insertion order
            let mut k0 = String::new();
            assert_eq!(
                (vt.obj_key_at)(h, 0, Some(collect_str), &mut k0 as *mut String as *mut c_void),
                1
            );
            assert_eq!(k0, "name");

            // Emoji surrogate decoded
            let name_h = (vt.obj_get)(h, b"name".as_ptr() as *const c_char, 4);
            let mut name_s = String::new();
            assert_eq!(
                (vt.get_string)(name_h, Some(collect_str), &mut name_s as *mut String as *mut c_void),
                1
            );
            assert_eq!(name_s, "张三😀");

            // 64-bit integer precision
            let big_h = (vt.obj_get)(h, b"big".as_ptr() as *const c_char, 3);
            let mut big_v = 0i64;
            assert_eq!((vt.get_i64)(big_h, &mut big_v), 1);
            assert_eq!(big_v, 9_007_199_254_740_993i64);

            let u64_h = (vt.obj_get)(h, b"u64".as_ptr() as *const c_char, 3);
            let mut u64_v = 0u64;
            assert_eq!((vt.get_u64)(u64_h, &mut u64_v), 1);
            assert_eq!(u64_v, u64::MAX);

            // COW retain + path_set isolation
            let mut h2 = (vt.retain)(h);
            assert_eq!(h, h2);
            let mut v_new: *mut JsonHandle = ptr::null_mut();
            (vt.set_string)(&mut v_new, b"Bob".as_ptr() as *const c_char, 3);
            assert_eq!(
                (vt.path_set)(&mut h2, b"user.roles[2].title".as_ptr() as *const c_char, 19, v_new),
                1
            );
            assert_ne!(h, h2);
            assert_eq!((vt.equals)(h, h2), 0);
            assert!((vt.path_get)(h, b"user.roles[-1].title".as_ptr() as *const c_char, 20).is_null());
            let found = (vt.path_get)(h2, b"user.roles[-1].title".as_ptr() as *const c_char, 20);
            assert!(!found.is_null());
            assert_eq!(vtable_stringify(vt, found, 0), "\"Bob\"");

            // Self-assignment COW safety
            assert_eq!((vt.obj_set)(&mut h2, b"self".as_ptr() as *const c_char, 4, h2), 1);

            // Deep clone + equality
            let h3 = (vt.deep_clone)(h);
            assert_ne!(h, h3);
            assert_eq!((vt.equals)(h, h3), 1);

            // Bytes base64 roundtrip
            let mut hb: *mut JsonHandle = ptr::null_mut();
            (vt.set_bytes)(&mut hb, b"hi!".as_ptr(), 3);
            assert_eq!(vtable_stringify(vt, hb, 0), "\"aGkh\"");

            // Nesting depth limit (513 levels must fail cleanly without stack overflow)
            let mut deep = "[".repeat(513);
            deep.push_str(&"]".repeat(513));
            let mut deep_err = String::new();
            let mut h_deep: *mut JsonHandle = ptr::null_mut();
            assert_eq!(
                (vt.parse)(
                    &mut h_deep,
                    deep.as_ptr() as *const c_char,
                    deep.len(),
                    Some(collect_str),
                    &mut deep_err as *mut String as *mut c_void
                ),
                0
            );
            assert!(deep_err.contains("512"));

            (vt.release)(v_new);
            (vt.release)(hb);
            (vt.release)(h3);
            (vt.release)(h2);
            (vt.release)(h);
        }
    }
}
