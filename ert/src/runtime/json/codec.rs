//! Convert between yyjson documents and the ordered, copy-on-write EDK handle.

use super::{base64_encode, format_finite_f64, object_set_inplace, set_last_error, JsonKind, JsonNode, NodePtr};
use core::ffi::{c_char, c_void, CStr};
use core::{ptr, slice, str};

#[repr(C)]
union Payload {
    integer: i64,
    unsigned: u64,
    real: f64,
    text: *const u8,
}

#[repr(C)]
struct Value {
    kind: JsonKind,
    len: usize,
    data: Payload,
}

impl Value {
    fn text(kind: JsonKind, s: &str) -> Self {
        Self { kind, len: s.len(), data: Payload { text: s.as_ptr() } }
    }
}

#[derive(Default)]
#[repr(C)]
struct ReadError {
    code: u32,
    message: *const c_char,
    offset: usize,
}

type Import = unsafe extern "C" fn(*mut c_void, *const u8, usize, &Value) -> *mut c_void;

extern "C" {
    fn oe_runtime_json_read(input: *const u8, len: usize, add: Import, err: &mut ReadError) -> *mut c_void;
    fn oe_runtime_json_writer_new() -> *mut c_void;
    fn oe_runtime_json_writer_free(doc: *mut c_void);
    fn oe_runtime_json_add(doc: *mut c_void, parent: *mut c_void, key: *const u8, key_len: usize, v: &Value) -> *mut c_void;
    fn oe_runtime_json_finish(doc: *mut c_void, indent: i32, len: &mut usize) -> *mut u8;
    fn oe_runtime_json_buffer_free(buffer: *mut u8);
}

// yyjson validates the complete input before importing. It owns all strings until read returns.
unsafe extern "C" fn import(parent: *mut c_void, key: *const u8, key_len: usize, v: &Value) -> *mut c_void {
    crate::runtime::ffi_guard::guard_or(ptr::null_mut(), || {
        let mut node = Box::new(JsonNode::new_null());
        node.kind = v.kind;
        match v.kind {
            JsonKind::BOOL => node.bool_val = v.data.unsigned != 0,
            JsonKind::INT64 => node.i64_val = v.data.integer,
            JsonKind::UINT64 => node.u64_val = v.data.unsigned,
            JsonKind::DOUBLE => node.dbl_val = v.data.real,
            JsonKind::STRING => {
                node.str_val = str::from_utf8_unchecked(slice::from_raw_parts(v.data.text, v.len)).to_owned();
            }
            JsonKind::ARRAY => node.arr_val.reserve(v.len),
            JsonKind::OBJECT => {
                node.obj_entries.reserve(v.len);
                node.obj_index.reserve(v.len);
            }
            _ => {}
        }
        let child = Box::into_raw(node);
        if let Some(parent) = parent.cast::<JsonNode>().as_mut() {
            let owned = NodePtr::from_owned(child);
            if key.is_null() {
                parent.arr_val.push(owned);
            } else {
                let name = str::from_utf8_unchecked(slice::from_raw_parts(key, key_len));
                object_set_inplace(parent, name, owned);
            }
        }
        child.cast()
    })
}

pub(super) fn parse(input: &[u8]) -> Result<NodePtr, String> {
    if input.is_empty() {
        return Err("输入为空".into());
    }
    let mut err = ReadError::default();
    let root = unsafe { oe_runtime_json_read(input.as_ptr(), input.len(), import, &mut err) };
    if !root.is_null() {
        return Ok(NodePtr::from_owned(root.cast()));
    }
    let message = if err.code == 15 { // YYJSON_READ_ERROR_DEPTH
        "嵌套层数超过 512"
    } else if err.message.is_null() {
        "无效的 JSON"
    } else {
        unsafe { CStr::from_ptr(err.message) }.to_str().unwrap_or("无效的 JSON")
    };
    Err(format!("偏移 {} 处：{message}", err.offset))
}

struct Writer(*mut c_void);
impl Drop for Writer {
    fn drop(&mut self) { unsafe { oe_runtime_json_writer_free(self.0) } }
}

struct Buffer(*mut u8);
impl Drop for Buffer {
    fn drop(&mut self) { unsafe { oe_runtime_json_buffer_free(self.0) } }
}

impl Writer {
    // Ordinary strings and keys borrow the COW tree. Only Base64 and float text need copying.
    unsafe fn fill(&self, root: *const JsonNode) -> bool {
        const RAW_NUMBER: JsonKind = JsonKind(9);
        let mut pending = vec![(root, ptr::null_mut(), None::<&str>)];
        while let Some((ptr, parent, key)) = pending.pop() {
            let mut v = Value { kind: JsonKind::NULL, len: 0, data: Payload { unsigned: 0 } };
            let scratch;
            let node = ptr.as_ref();
            if let Some(n) = node {
                v.kind = n.kind;
                match n.kind {
                    JsonKind::BOOL => v.data.unsigned = u64::from(n.bool_val),
                    JsonKind::INT64 => v.data.integer = n.i64_val,
                    JsonKind::UINT64 => v.data.unsigned = n.u64_val,
                    JsonKind::DOUBLE if n.dbl_val.is_finite() => {
                        scratch = format_finite_f64(n.dbl_val);
                        v = Value::text(RAW_NUMBER, &scratch);
                    }
                    JsonKind::DOUBLE => v.kind = JsonKind::NULL,
                    JsonKind::STRING => v = Value::text(n.kind, &n.str_val),
                    JsonKind::BYTES => {
                        scratch = base64_encode(&n.bin_val);
                        v = Value::text(n.kind, &scratch);
                    }
                    _ => {}
                }
            }
            let (k, len) = key.map_or((ptr::null(), 0), |s| (s.as_ptr(), s.len()));
            let dst = oe_runtime_json_add(self.0, parent, k, len, &v);
            if dst.is_null() { return false; }
            if let Some(n) = node {
                match n.kind {
                    JsonKind::ARRAY => pending.extend(n.arr_val.iter().rev()
                        .map(|v| (v.get().cast_const(), dst, None))),
                    JsonKind::OBJECT => pending.extend(n.obj_entries.iter().rev()
                        .map(|(k, v)| (v.get().cast_const(), dst, Some(k.as_str())))),
                    _ => {}
                }
            }
        }
        true
    }
}

pub(super) unsafe fn write(root: *const JsonNode, indent: i32, emit: impl FnOnce(&str)) -> bool {
    let doc = Writer(oe_runtime_json_writer_new());
    let indent = indent.clamp(0, 16);
    let mut len = 0;
    if !doc.0.is_null() && doc.fill(root) {
        let buffer = Buffer(oe_runtime_json_finish(doc.0, indent, &mut len));
        if !buffer.0.is_null() {
            let text = str::from_utf8_unchecked(slice::from_raw_parts(buffer.0, len));
            if matches!(indent, 0 | 2 | 4) {
                emit(text);
            } else {
                // yyjson uses two spaces for this case. Literal newlines in strings are escaped.
                let mut custom = String::with_capacity(len);
                for line in text.split_inclusive('\n') {
                    let content = line.trim_start_matches(' ');
                    let depth = (line.len() - content.len()) / 2;
                    custom.extend(std::iter::repeat_n(' ', depth * indent as usize));
                    custom.push_str(content);
                }
                emit(&custom);
            }
            return true;
        }
    }
    set_last_error("JSON 序列化失败");
    false
}
