//! Win32 System, Dynamic WinMM Media, and Winsock2/ICMP Network Runtime for `ert`.
//! Matches `krnln_next/include/{krnln_file_io,krnln_crypt,krnln_ini}.hpp` and
//! `verify_krnln_next.cpp` / `verify_edb_crypt.cpp` contracts on both x86 and x64.

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::collections::HashMap;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::Path;
#[cfg(windows)]
use std::sync::atomic::AtomicI32;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
#[cfg(not(any(windows, target_os = "linux")))]
use std::time::Instant;

use edk::abi::{
    Byte, MDataInf, MDataValue, DT_IS_ARY, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE,
    SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_PTR, SDT_SHORT,
    SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use crate::runtime::{datetime, value};

// 1. Crypt: RFC 1321 MD5, Easy Language Password Hash & 4096B Block-RC4 Codec

pub(super) mod locking;
#[cfg(target_os = "linux")]
pub(crate) mod linux;
#[cfg(target_os = "linux")]
pub(crate) mod linux_audio;
#[cfg(all(target_os = "linux", not(feature = "ert")))]
mod linux_desktop;
use locking::DiskFile;

#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) fn open_input(path: &str) -> std::io::Result<DiskFile> {
    DiskFile::open(Path::new(path), false, false, false, 1)
}

#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) fn open_output(path: &str) -> std::io::Result<DiskFile> {
    DiskFile::open(Path::new(path), true, true, true, 4)
}

// Hold both sharing claims during the copy. The exclusive destination open
// rejects a second name for the same file before it can truncate the source.
#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) fn copy_file(src: &str, dst: &str) -> std::io::Result<()> {
    let mut input = open_input(src)?;
    let meta = input.metadata()?;
    if !meta.is_file() {
        return Err(std::io::ErrorKind::InvalidInput.into());
    }
    let mut output = open_output(dst)?;
    std::io::copy(&mut *input, &mut *output)?;
    output.set_permissions(meta.permissions())
}

pub mod crypt;
pub mod ini;
pub mod disk;
pub mod sys;
pub mod media;
pub mod net;
#[cfg(windows)]
mod win_api;
#[cfg(test)]
mod tests;

// 2. Thread-Safe Disk / Encrypted-Disk / Memory-File Stream Manager

struct StreamEntry {
    is_memory: bool,
    can_read: bool,
    can_write: bool,
    file: Option<DiskFile>,
    codec: crypt::BlockRc4Codec,
    mem: Vec<u8>,
    mem_pos: usize,
}

impl StreamEntry {
    fn tell(&mut self) -> i64 {
        if self.is_memory {
            return self.mem_pos as i64;
        }
        match self.file.as_mut() {
            Some(f) => f.stream_position().map(|p| p as i64).unwrap_or(-1),
            None => -1,
        }
    }

    fn seek_pos(&mut self, offset: i64, origin: i32) -> bool {
        if self.is_memory {
            let base: i64 = match origin {
                1 => 0,
                2 => self.mem.len() as i64,
                3 => self.mem_pos as i64,
                _ => return false,
            };
            let next = base.saturating_add(offset).max(0);
            self.mem_pos = next as usize;
            return true;
        }
        let Some(f) = self.file.as_mut() else {
            return false;
        };
        let sf = match origin {
            1 => {
                if offset < 0 {
                    SeekFrom::Start(0)
                } else {
                    SeekFrom::Start(offset as u64)
                }
            }
            2 => SeekFrom::End(offset),
            3 => SeekFrom::Current(offset),
            _ => return false,
        };
        f.seek(sf).is_ok()
    }

    fn length(&mut self) -> i64 {
        if self.is_memory {
            return self.mem.len() as i64;
        }
        let Some(f) = self.file.as_mut() else {
            return -1;
        };
        f.metadata().map(|m| m.len() as i64).unwrap_or(-1)
    }

    fn read_bytes(&mut self, dst: &mut [u8]) -> usize {
        if dst.is_empty() {
            return 0;
        }
        if self.is_memory {
            if self.mem_pos >= self.mem.len() {
                return 0;
            }
            let avail = dst.len().min(self.mem.len() - self.mem_pos);
            dst[..avail].copy_from_slice(&self.mem[self.mem_pos..self.mem_pos + avail]);
            self.mem_pos += avail;
            return avail;
        }
        if !self.can_read {
            return 0;
        }
        let pos = if self.codec.read_active() {
            self.tell()
        } else {
            0
        };
        let Some(f) = self.file.as_mut() else {
            return 0;
        };
        let mut total = 0usize;
        while total < dst.len() {
            match f.read(&mut dst[total..]) {
                Ok(0) => break,
                Ok(n) => total += n,
                Err(_) => break,
            }
        }
        if total > 0 && self.codec.read_active() {
            self.codec.transform(pos, &mut dst[..total], true);
        }
        total
    }

    fn write_bytes(&mut self, src: &[u8]) -> bool {
        if src.is_empty() {
            return true;
        }
        if self.is_memory {
            let end = self.mem_pos.saturating_add(src.len());
            if end > self.mem.len() {
                self.mem.resize(end, 0);
            }
            self.mem[self.mem_pos..end].copy_from_slice(src);
            self.mem_pos = end;
            return true;
        }
        if !self.can_write {
            return false;
        }
        if !self.codec.write_active() {
            let Some(f) = self.file.as_mut() else {
                return false;
            };
            return f.write_all(src).is_ok() && f.flush().is_ok();
        }
        let pos = self.tell();
        let mut enc = src.to_vec();
        self.codec.transform(pos, &mut enc, false);
        let Some(f) = self.file.as_mut() else {
            return false;
        };
        f.write_all(&enc).is_ok() && f.flush().is_ok()
    }

    fn truncate(&mut self, new_len: i64) -> bool {
        let len = new_len.max(0) as u64;
        if self.is_memory {
            self.mem.resize(len as usize, 0);
            if self.mem_pos > self.mem.len() {
                self.mem_pos = self.mem.len();
            }
            return true;
        }
        if !self.can_write {
            return false;
        }
        let Some(f) = self.file.as_mut() else {
            return false;
        };
        let _ = f.flush();
        f.set_len(len).is_ok()
    }

    fn insert_bytes(&mut self, data: &[u8]) -> bool {
        if data.is_empty() {
            return true;
        }
        if !self.can_write {
            return false;
        }
        if self.is_memory {
            if self.mem_pos > self.mem.len() {
                self.mem.resize(self.mem_pos, 0);
            }
            self.mem
                .splice(self.mem_pos..self.mem_pos, data.iter().copied());
            self.mem_pos += data.len();
            return true;
        }
        let pos = self.tell();
        let len = self.length();
        if pos < 0 || len < 0 {
            return false;
        }
        if pos >= len {
            let _ = self.seek_pos(pos, 1);
            return self.write_bytes(data);
        }
        let tail_len = len - pos;
        let buf_cap = (tail_len as usize).min(65536);
        let mut buf = vec![0u8; buf_cap];
        let mut remaining = tail_len;
        let insert_len = data.len() as i64;
        while remaining > 0 {
            let chunk = (remaining as usize).min(buf.len());
            let src_off = pos + remaining - (chunk as i64);
            if !self.seek_pos(src_off, 1) {
                return false;
            }
            if self.read_bytes(&mut buf[..chunk]) != chunk {
                return false;
            }
            if !self.seek_pos(src_off + insert_len, 1) {
                return false;
            }
            if !self.write_bytes(&buf[..chunk]) {
                return false;
            }
            remaining -= chunk as i64;
        }
        if !self.seek_pos(pos, 1) {
            return false;
        }
        self.write_bytes(data)
    }

    fn remove_bytes(&mut self, count: i64) -> bool {
        if count <= 0 {
            return true;
        }
        if !self.can_write {
            return false;
        }
        if self.is_memory {
            if self.mem_pos >= self.mem.len() {
                return true;
            }
            let del = (count as usize).min(self.mem.len() - self.mem_pos);
            self.mem.drain(self.mem_pos..self.mem_pos + del);
            return true;
        }
        let pos = self.tell();
        let len = self.length();
        if pos < 0 || len < 0 {
            return false;
        }
        if pos >= len {
            return true;
        }
        let actual_del = count.min(len - pos);
        let tail_len = len - (pos + actual_del);
        let mut buf = vec![0u8; 65536];
        let mut write_pos = pos;
        let mut rem = tail_len;
        while rem > 0 {
            let chunk = (rem as usize).min(buf.len());
            if !self.seek_pos(write_pos + actual_del, 1) {
                return false;
            }
            if self.read_bytes(&mut buf[..chunk]) != chunk {
                return false;
            }
            if !self.seek_pos(write_pos, 1) {
                return false;
            }
            if !self.write_bytes(&buf[..chunk]) {
                return false;
            }
            write_pos += chunk as i64;
            rem -= chunk as i64;
        }
        if !self.truncate(len - actual_del) {
            return false;
        }
        let _ = self.seek_pos(pos, 1);
        true
    }

    fn read_cstr(&mut self) -> Option<String> {
        let mut bytes = Vec::new();
        let mut b = [0u8; 1];
        loop {
            if self.read_bytes(&mut b) != 1 {
                return None;
            }
            if b[0] == 0 {
                return Some(String::from_utf8_lossy(&bytes).into_owned());
            }
            bytes.push(b[0]);
        }
    }
}

struct FileTable {
    next_id: i32,
    entries: HashMap<i32, Arc<Mutex<StreamEntry>>>,
}

impl FileTable {
    fn new() -> Self {
        Self {
            next_id: 1,
            entries: HashMap::new(),
        }
    }

    fn alloc_id(&mut self) -> i32 {
        loop {
            let id = self.next_id;
            self.next_id = if self.next_id == i32::MAX {
                1
            } else {
                self.next_id + 1
            };
            if id > 0 && !self.entries.contains_key(&id) {
                return id;
            }
        }
    }
}

fn file_table() -> &'static Mutex<FileTable> {
    static TABLE: OnceLock<Mutex<FileTable>> = OnceLock::new();
    TABLE.get_or_init(|| {
        crate::runtime::core_app::register_teardown_hook(close_all_files);
        Mutex::new(FileTable::new())
    })
}

fn get_stream(handle: i32) -> Option<Arc<Mutex<StreamEntry>>> {
    if handle <= 0 {
        return None;
    }
    let g = file_table().lock().unwrap_or_else(|e| e.into_inner());
    g.entries.get(&handle).cloned()
}

pub fn open_encrypted_disk(
    path_utf8: &str,
    mode: i32,
    share: i32,
    password: &str,
    plain_offset: i32,
) -> i32 {
    if path_utf8.is_empty() || !(1..=6).contains(&mode) {
        return 0;
    }
    let can_write = mode != 1;
    let Ok(file) = DiskFile::open(Path::new(path_utf8), can_write, mode >= 4, mode == 4, share)
    else {
        return 0;
    };

    let mut codec = crypt::BlockRc4Codec::default();
    if !password.is_empty() {
        codec.set_password(password, plain_offset);
    }

    let entry = Arc::new(Mutex::new(StreamEntry {
        is_memory: false,
        can_read: true,
        can_write,
        file: Some(file),
        codec,
        mem: Vec::new(),
        mem_pos: 0,
    }));

    let mut g = file_table().lock().unwrap_or_else(|e| e.into_inner());
    let id = g.alloc_id();
    g.entries.insert(id, entry);
    id
}

pub fn open_disk(path_utf8: &str, mode: i32, share: i32) -> i32 {
    open_encrypted_disk(path_utf8, mode, share, "", 0)
}

pub fn open_memory() -> i32 {
    let entry = Arc::new(Mutex::new(StreamEntry {
        is_memory: true,
        can_read: true,
        can_write: true,
        file: None,
        codec: crypt::BlockRc4Codec::default(),
        mem: Vec::with_capacity(1024),
        mem_pos: 0,
    }));
    let mut g = file_table().lock().unwrap_or_else(|e| e.into_inner());
    let id = g.alloc_id();
    g.entries.insert(id, entry);
    id
}

pub fn close(handle: i32) {
    let removed = {
        let mut g = file_table().lock().unwrap_or_else(|e| e.into_inner());
        g.entries.remove(&handle)
    };
    drop(removed);
}

/// Closes all currently open disk and memory files (used by `关闭所有文件`).
pub fn close_all_files() {
    let old = {
        let mut g = file_table().lock().unwrap_or_else(|e| e.into_inner());
        std::mem::take(&mut g.entries)
    };
    drop(old);
}

/// Closes all open disk/memory files, active `dir` search handles, and media playback.
/// Invoked by `FREE_LIB_DATA` cleanup.
#[cfg(windows)]
pub(crate) fn find_first_entry(pattern: &str) -> Option<(*mut c_void, u32, String)> {
    win_api::find_first_entry(pattern)
}

#[cfg(windows)]
pub(crate) fn find_next_entry(handle: *mut c_void) -> Option<(u32, String)> {
    win_api::find_next_entry(handle)
}

#[cfg(windows)]
pub(crate) fn find_close_raw(handle: *mut c_void) {
    win_api::find_close_raw(handle);
}

pub fn close_all() {
    close_all_files();
    disk::close_dir_search();
    media::stop_all();
}

pub fn lock_file(handle: i32, pos: i32, length: i32, timeout_ms: i32) -> bool {
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    g.is_memory || g.file.as_mut().is_some_and(|file| {
        file.lock_range(pos as u32 as u64, length as u32 as u64, timeout_ms)
    })
}

pub fn unlock_file(handle: i32, pos: i32, length: i32) -> bool {
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    g.is_memory || g.file.as_mut().is_some_and(|file| {
        file.unlock_range(pos as u32 as u64, length as u32 as u64)
    })
}

pub fn seek(handle: i32, origin: i32, offset: i64) -> bool {
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    g.seek_pos(offset, origin)
}

pub fn tell(handle: i32) -> i32 {
    let Some(arc) = get_stream(handle) else {
        return -1;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    g.tell() as i32
}

pub fn length(handle: i32) -> i32 {
    let Some(arc) = get_stream(handle) else {
        return -1;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    g.length() as i32
}

pub fn read_bin(handle: i32, count: i32) -> Vec<u8> {
    if count <= 0 {
        return Vec::new();
    }
    let Some(arc) = get_stream(handle) else {
        return Vec::new();
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    let mut buf = vec![0u8; count as usize];
    let got = g.read_bytes(&mut buf);
    buf.truncate(got);
    buf
}

pub fn write_bin<'a>(handle: i32, chunks: impl IntoIterator<Item = &'a [u8]>) -> bool {
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    for sp in chunks {
        if !sp.is_empty() && !g.write_bytes(sp) {
            return false;
        }
    }
    true
}

pub fn read_text(handle: i32, max_len: Option<i32>) -> String {
    let Some(arc) = get_stream(handle) else {
        return String::new();
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    let pos = g.tell();
    let len = g.length();
    if pos < 0 || len < 0 || pos >= len {
        return String::new();
    }
    let mut to_read = len - pos;
    if let Some(m) = max_len {
        if m <= 0 {
            return String::new();
        }
        to_read = to_read.min(m as i64);
    }
    let mut buf = vec![0u8; to_read as usize];
    let got = g.read_bytes(&mut buf);
    buf.truncate(got);
    for (i, &c) in buf.iter().enumerate() {
        if c == 0 || c == 26 {
            buf.truncate(i);
            let _ = g.seek_pos(pos + (i as i64), 1);
            break;
        }
    }
    String::from_utf8_lossy(&buf).into_owned()
}

pub fn read_line(handle: i32) -> String {
    let Some(arc) = get_stream(handle) else {
        return String::new();
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    let mut out = Vec::new();
    let mut buf = [0u8; 512];
    loop {
        let start_pos = g.tell();
        let n = g.read_bytes(&mut buf);
        if n == 0 {
            break;
        }
        let mut stopped = false;
        for (i, &ch) in buf[..n].iter().enumerate() {
            if ch == b'\n' || ch == 0 || ch == 26 {
                out.extend_from_slice(&buf[..i]);
                let next_pos = start_pos + (i as i64) + if ch == b'\n' { 1 } else { 0 };
                let _ = g.seek_pos(next_pos, 1);
                stopped = true;
                break;
            }
        }
        if stopped {
            break;
        }
        out.extend_from_slice(&buf[..n]);
    }
    if out.last() == Some(&b'\r') {
        out.pop();
    }
    String::from_utf8_lossy(&out).into_owned()
}

pub fn is_eof(handle: i32, text_mode: bool) -> bool {
    let Some(arc) = get_stream(handle) else {
        return true;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    let pos = g.tell();
    let len = g.length();
    if pos < 0 || len < 0 || pos >= len {
        return true;
    }
    if text_mode {
        let mut ch = [0u8; 1];
        let eof = g.read_bytes(&mut ch) != 1 || ch[0] == 0 || ch[0] == 26;
        let _ = g.seek_pos(pos, 1);
        return eof;
    }
    false
}

pub fn insert_bin<'a>(handle: i32, chunks: impl IntoIterator<Item = &'a [u8]>) -> bool {
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    for sp in chunks {
        if !sp.is_empty() && !g.insert_bytes(sp) {
            return false;
        }
    }
    true
}

pub fn remove_data(handle: i32, count: i32) -> bool {
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    g.remove_bytes(count as i64)
}

/// Formats an arbitrary Easy Language `MDataInf` argument as UTF-8 text (matching `krnln_file_io.hpp`).
pub fn arg_to_text(arg: &MDataInf) -> String {
    let slot = value::copy_slot(arg);
    let is_ary = (slot.dt_data_type & DT_IS_ARY) != 0;
    let dt = slot.dt_data_type & !DT_IS_ARY;

    if (is_ary && value::is_numeric_type(dt)) || (!is_ary && dt == SDT_BIN) {
        unsafe {
            let raw = if is_ary {
                slot.value.ary_data as *const u8
            } else {
                slot.value.bin_ptr
            };
            if raw.is_null() {
                return String::new();
            }
            let dims = ptr::read_unaligned(raw as *const i32);
            if !(1..=16).contains(&dims) {
                return String::new();
            }
            let mut count = 1usize;
            for d in 0..(dims as usize) {
                let dim_len = ptr::read_unaligned(raw.add(4 + d * 4) as *const i32);
                if dim_len <= 0 {
                    count = 0;
                    break;
                }
                count = count.saturating_mul(dim_len as usize);
            }
            let elem_sz = if dt == SDT_BIN {
                1usize
            } else {
                value::sys_data_type_size(dt)
            };
            let byte_len = count.saturating_mul(elem_sz);
            let data = core::slice::from_raw_parts(raw.add(4 + (dims as usize) * 4), byte_len);
            let actual = data.iter().position(|&b| b == 0).unwrap_or(data.len());
            return String::from_utf8_lossy(&data[..actual]).into_owned();
        }
    }
    if is_ary {
        return String::new();
    }

    let val = slot.value;
    unsafe {
        match dt {
            SDT_TEXT => {
                let p = val.text_ptr;
                if p.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(p).to_string_lossy().into_owned()
                }
            }
            SDT_BOOL => {
                if val.bool_val != 0 {
                    "真".to_string()
                } else {
                    "假".to_string()
                }
            }
            SDT_DATE_TIME => datetime::format_datetime_utf8(val.date_val, 1),
            SDT_BYTE => val.byte_val.to_string(),
            SDT_SHORT => val.short_val.to_string(),
            SDT_UINT16 => val.uint16_val.to_string(),
            SDT_INT => val.int_val.to_string(),
            SDT_UINT32 => val.uint_val.to_string(),
            SDT_INT64 => val.int64_val.to_string(),
            SDT_UINT64 => val.uint64_val.to_string(),
            SDT_INT_PTR => val.intptr_val.to_string(),
            SDT_PTR => val.uintptr_val.to_string(),
            SDT_FLOAT => value::float_to_text(val.float_val),
            SDT_DOUBLE => value::double_to_text(val.double_val),
            SDT_SUB_PTR => val.sub_code_adr.to_string(),
            JSON_DATA_TYPE | 52 => crate::runtime::json::format_compound_json(val.compound_data),
            _ => String::new(),
        }
    }
}

pub fn write_text_args(args: &[MDataInf], append_crlf: bool, insert_mode: bool) -> bool {
    if args.len() < 2 {
        return false;
    }
    let handle = value::arg_i32(args, 0, 0);
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    for arg in &args[1..] {
        let mut t = arg_to_text(arg);
        if append_crlf {
            t.push_str("\r\n");
        }
        if t.is_empty() {
            continue;
        }
        let ok = if insert_mode {
            g.insert_bytes(t.as_bytes())
        } else {
            g.write_bytes(t.as_bytes())
        };
        if !ok {
            return false;
        }
    }
    true
}

/// Binary formatted `读入数据` (cmd 171) with atomic rollback on error.
pub fn read_formatted_data(args: &[MDataInf]) -> bool {
    if args.len() < 2 {
        return false;
    }
    let handle = value::arg_i32(args, 0, 0);
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    let orig_pos = g.tell();
    let mut ok = true;

    for arg in &args[1..] {
        if !ok {
            break;
        }
        let slot = value::copy_slot(arg);
        let is_ary = (slot.dt_data_type & DT_IS_ARY) != 0;
        let dt = slot.dt_data_type & !DT_IS_ARY;

        unsafe {
            if !is_ary {
                if dt == SDT_TEXT {
                    let pp = slot.value.pp_text;
                    if pp.is_null() {
                        ok = false;
                        break;
                    }
                    let Some(s) = g.read_cstr() else {
                        ok = false;
                        break;
                    };
                    if !(*pp).is_null() {
                        edk::host::free(*pp as *mut c_void);
                    }
                    *pp = edk::host::clone_text(&s);
                } else if dt == SDT_BIN {
                    let pp = slot.value.pp_bin;
                    if pp.is_null() {
                        ok = false;
                        break;
                    }
                    let mut len_bytes = [0u8; 4];
                    if g.read_bytes(&mut len_bytes) != 4 {
                        ok = false;
                        break;
                    }
                    let blen = i32::from_ne_bytes(len_bytes);
                    if blen < 0 {
                        ok = false;
                        break;
                    }
                    let mut buf = vec![0u8; blen as usize];
                    if blen > 0 && g.read_bytes(&mut buf) != buf.len() {
                        ok = false;
                        break;
                    }
                    if !(*pp).is_null() {
                        edk::host::free(*pp as *mut c_void);
                    }
                    *pp = edk::host::clone_bin(&buf);
                } else {
                    let sz = value::sys_primitive_byte_size(dt);
                    let dst = slot.value.p_int as *mut u8;
                    if sz == 0 || dst.is_null() {
                        ok = false;
                        break;
                    }
                    let out = core::slice::from_raw_parts_mut(dst, sz);
                    if g.read_bytes(out) != sz {
                        ok = false;
                        break;
                    }
                }
            } else {
                let ary_ptr = value::read_var_array_ptr(&slot);
                let Some(hdr) = value::parse_array_header(ary_ptr) else {
                    ok = false;
                    break;
                };
                if dt == SDT_TEXT {
                    let ptrs = hdr.data_ptr as *mut *mut c_char;
                    for k in 0..hdr.total_elems {
                        let Some(s) = g.read_cstr() else {
                            ok = false;
                            break;
                        };
                        let cur = ptr::read_unaligned(ptrs.add(k));
                        if !cur.is_null() {
                            edk::host::free(cur as *mut c_void);
                        }
                        ptr::write_unaligned(ptrs.add(k), edk::host::clone_text(&s));
                    }
                } else if dt == SDT_BIN {
                    let ptrs = hdr.data_ptr as *mut *mut Byte;
                    for k in 0..hdr.total_elems {
                        let mut len_bytes = [0u8; 4];
                        if g.read_bytes(&mut len_bytes) != 4 {
                            ok = false;
                            break;
                        }
                        let blen = i32::from_ne_bytes(len_bytes);
                        if blen < 0 {
                            ok = false;
                            break;
                        }
                        let mut buf = vec![0u8; blen as usize];
                        if blen > 0 && g.read_bytes(&mut buf) != buf.len() {
                            ok = false;
                            break;
                        }
                        let cur = ptr::read_unaligned(ptrs.add(k));
                        if !cur.is_null() {
                            edk::host::free(cur as *mut c_void);
                        }
                        ptr::write_unaligned(ptrs.add(k), edk::host::clone_bin(&buf));
                    }
                } else {
                    let sz = value::sys_primitive_byte_size(dt);
                    if sz == 0 {
                        ok = false;
                        break;
                    }
                    let total_bytes = hdr.total_elems.saturating_mul(sz);
                    if total_bytes > 0 {
                        let out = core::slice::from_raw_parts_mut(hdr.data_ptr, total_bytes);
                        if g.read_bytes(out) != total_bytes {
                            ok = false;
                            break;
                        }
                    }
                }
            }
        }
    }

    if !ok {
        let _ = g.seek_pos(orig_pos, 1);
    }
    ok
}

/// Binary formatted `写出数据` (cmd 172) with atomic rollback on error.
pub fn write_formatted_data(args: &[MDataInf]) -> bool {
    if args.len() < 2 {
        return false;
    }
    let handle = value::arg_i32(args, 0, 0);
    let Some(arc) = get_stream(handle) else {
        return false;
    };
    let mut g = arc.lock().unwrap_or_else(|e| e.into_inner());
    let orig_pos = g.tell();
    let mut ok = true;

    for arg in &args[1..] {
        if !ok {
            break;
        }
        let slot = value::copy_slot(arg);
        let is_ary = (slot.dt_data_type & DT_IS_ARY) != 0;
        let dt = slot.dt_data_type & !DT_IS_ARY;

        unsafe {
            if !is_ary {
                if dt == SDT_TEXT {
                    let s = if slot.value.text_ptr.is_null() {
                        &[][..]
                    } else {
                        CStr::from_ptr(slot.value.text_ptr).to_bytes()
                    };
                    ok = g.write_bytes(s) && g.write_bytes(&[0u8]);
                } else if dt == SDT_BIN {
                    let sp = edk::marshal::bin_to_slice(slot.value.bin_ptr);
                    let blen = sp.len() as i32;
                    ok = g.write_bytes(&blen.to_ne_bytes())
                        && (sp.is_empty() || g.write_bytes(sp));
                } else {
                    let sz = value::sys_primitive_byte_size(dt);
                    if sz == 0 {
                        ok = false;
                        break;
                    }
                    let val = slot.value;
                    let src = core::slice::from_raw_parts(
                        &val as *const MDataValue as *const u8,
                        sz,
                    );
                    ok = g.write_bytes(src);
                }
            } else {
                let ary_ptr = slot.value.ary_data;
                if ary_ptr.is_null() {
                    continue;
                }
                let Some(hdr) = value::parse_array_header(ary_ptr) else {
                    ok = false;
                    break;
                };
                if dt == SDT_TEXT {
                    let ptrs = hdr.data_ptr as *const *const c_char;
                    for k in 0..hdr.total_elems {
                        let p = ptr::read_unaligned(ptrs.add(k));
                        let s = if p.is_null() {
                            &[][..]
                        } else {
                            CStr::from_ptr(p).to_bytes()
                        };
                        if !g.write_bytes(s) || !g.write_bytes(&[0u8]) {
                            ok = false;
                            break;
                        }
                    }
                } else if dt == SDT_BIN {
                    let ptrs = hdr.data_ptr as *const *const Byte;
                    for k in 0..hdr.total_elems {
                        let p = ptr::read_unaligned(ptrs.add(k));
                        let sp = edk::marshal::bin_to_slice(p);
                        let blen = sp.len() as i32;
                        if !g.write_bytes(&blen.to_ne_bytes())
                            || (!sp.is_empty() && !g.write_bytes(sp))
                        {
                            ok = false;
                            break;
                        }
                    }
                } else {
                    let sz = value::sys_primitive_byte_size(dt);
                    if sz == 0 {
                        ok = false;
                        break;
                    }
                    let total_bytes = hdr.total_elems.saturating_mul(sz);
                    if total_bytes > 0 {
                        let src = core::slice::from_raw_parts(hdr.data_ptr, total_bytes);
                        ok = g.write_bytes(src);
                    }
                }
            }
        }
    }

    if !ok {
        let _ = g.seek_pos(orig_pos, 1);
    }
    ok
}
