//! A wizard runs on the UI thread. Consume the edit list exactly once, even on error.
use edk::abi::*;
use std::{cell::RefCell, ffi::CStr};
#[derive(Default)]
struct Change {
    op: i32,
    item: i32,
    prop: i32,
    kind: i32,
    key: String,
    arg: String,
    value: Vec<u8>,
}
thread_local! {static EDITS:RefCell<Vec<Change>>=const{RefCell::new(Vec::new())};}
pub fn clear() {
    EDITS.with(|e| e.borrow_mut().clear());
}
fn push(change: Change) {
    EDITS.with(|e| e.borrow_mut().push(change));
}
pub fn add(op: i32, key: &str, arg: &str, value: &str) {
    push(Change {
        op,
        key: key.into(),
        arg: arg.into(),
        value: value.as_bytes().to_vec(),
        ..Default::default()
    });
}
pub fn info(op: i32, fields: &[Option<&str>], icon: Option<&[u8]>) {
    for (i, field) in fields.iter().enumerate() {
        if let Some(s) = field {
            push(Change {
                op,
                item: i as i32,
                value: s.as_bytes().to_vec(),
                ..Default::default()
            });
        }
    }
    if let Some(data) = icon {
        push(Change {
            op,
            item: 4,
            value: data.into(),
            ..Default::default()
        });
    }
}
unsafe fn string(slot: MDataInf) -> String {
    let p = slot.value.text_ptr;
    if p.is_null() {
        String::new()
    } else {
        CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}
pub unsafe fn queue(op: i32, ret: *mut MDataInf, args: &[MDataInf]) {
    if !ret.is_null() {
        ret.write_unaligned(MDataInf::zeroed());
    }
    let at = |i: usize| args.get(i).copied().unwrap_or_else(MDataInf::zeroed);
    let mut change = Change {
        op,
        ..Default::default()
    };
    if matches!(op, 0 | 2 | 5) {
        change.item = at(0).value.int_val;
        change.key = string(at(1));
    } else {
        change.key = string(at(0));
    }
    if op == 0 {
        change.arg = string(at(2));
    }
    if op == 5 {
        change.prop = at(2).value.int_val;
    }
    if matches!(op, 5 | 6 | 10) {
        let data = at(if op == 5 { 3 } else { 1 });
        let x = data.value;
        let (tag, bytes) = match data.dt_data_type {
            SDT_BIN => (3, edk::marshal::bin_to_slice(x.bin_ptr).to_vec()),
            SDT_BOOL => (
                2,
                if x.bool_val != 0 {
                    vec![b'1']
                } else {
                    vec![b'0']
                },
            ),
            SDT_BYTE => (1, x.byte_val.to_string().into_bytes()),
            SDT_SHORT => (1, x.short_val.to_string().into_bytes()),
            SDT_INT => (1, x.int_val.to_string().into_bytes()),
            SDT_INT64 => (1, x.int64_val.to_string().into_bytes()),
            SDT_FLOAT => (1, x.float_val.to_string().into_bytes()),
            SDT_DOUBLE => (1, x.double_val.to_string().into_bytes()),
            SDT_DATE_TIME => (4, x.date_val.to_string().into_bytes()),
            SDT_TEXT => (0, string(data).into_bytes()),
            _ => (0, vec![]),
        };
        change.kind = tag;
        change.value = bytes;
    }
    push(change)
}
#[repr(C)]
struct Part {
    data: *const u8,
    n: usize,
}
fn part(s: &[u8]) -> Part {
    Part {
        data: s.as_ptr(),
        n: s.len(),
    }
}
#[repr(C)]
struct Op {
    op: i32,
    item: i32,
    prop: i32,
    kind: i32,
    key: Part,
    arg: Part,
    value: Part,
}
extern "C" {
    fn ew_render(
        data: Part,
        ops: *const Op,
        count: usize,
        ctx: *mut std::ffi::c_void,
        save: extern "C" fn(*mut std::ffi::c_void, Part),
    ) -> bool;
}
extern "C" fn save(dest: *mut std::ffi::c_void, src: Part) {
    if src.n > 0 {
        unsafe {
            (*dest.cast::<Vec<u8>>()).extend_from_slice(std::slice::from_raw_parts(src.data, src.n));
        }
    }
}
pub fn render(input: &[u8]) -> Result<Vec<u8>, String> {
    let edits = EDITS.with(|e| e.take());
    let ops = edits
        .iter()
        .map(|x| Op {
            op: x.op,
            item: x.item,
            prop: x.prop,
            kind: x.kind,
            key: part(x.key.as_bytes()),
            arg: part(x.arg.as_bytes()),
            value: part(&x.value),
        })
        .collect::<Vec<_>>();
    let mut output = vec![];
    let ok = unsafe { ew_render(part(input), ops.as_ptr(), ops.len(), (&mut output as *mut Vec<u8>).cast(), save) };
    if !ok {
        return Err(String::from_utf8_lossy(&output).into_owned());
    }
    Ok(output)
}
pub fn write(input: &[u8], close: bool) -> String {
    let data = match render(input) {
        Ok(v) => v,
        Err(e) => return e,
    };
    let path = std::env::var_os("EWIZARD_OUTPUT")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| {
            std::env::temp_dir().join(format!(
                "ewizard-{}-{}.e",
                std::process::id(),
                if close { "new" } else { "merge" }
            ))
        });
    use std::io::Write;
    let mut file = match std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(&path)
    {
        Ok(v) => v,
        Err(e) => return format!("无法新建 {}，{e}", path.display()),
    };
    if let Err(e) = file.write_all(&data).and_then(|_| file.flush()) {
        return e.to_string();
    }
    if std::env::var_os("EWIZARD_OUTPUT").is_some() {
        String::new()
    } else {
        format!("当前宿主未提供向导回传接口，已另存为 {}", path.display())
    }
}
