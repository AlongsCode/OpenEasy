//! File & filesystem operation helpers for `ert_sys_io` commands.

use std::io::{Read, Write};

pub(crate) fn ch_dir(path: &str) -> bool {
    !path.is_empty() && std::env::set_current_dir(path).is_ok()
}

pub(crate) fn cur_dir() -> String {
    std::env::current_dir()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_default()
}

pub(crate) fn mk_dir(path: &str) -> bool {
    !path.is_empty() && std::fs::create_dir(path).is_ok()
}

pub(crate) fn rm_dir(path: &str) -> bool {
    !path.is_empty() && std::path::Path::new(path).is_dir() && std::fs::remove_dir_all(path).is_ok()
}

pub(crate) fn file_move(src: &str, dst: &str) -> bool {
    if src.is_empty() || dst.is_empty() {
        return false;
    }
    if std::fs::rename(src, dst).is_ok() {
        return true;
    }
    std::fs::copy(src, dst).is_ok() && std::fs::remove_file(src).is_ok()
}

pub(crate) fn kill_file(path: &str) -> bool {
    !path.is_empty() && !std::path::Path::new(path).is_dir() && std::fs::remove_file(path).is_ok()
}

pub(crate) fn rename_path(src: &str, dst: &str) -> bool {
    !src.is_empty() && !dst.is_empty() && std::fs::rename(src, dst).is_ok()
}

pub(crate) fn is_file_exist(path: &str) -> bool {
    !path.is_empty() && std::path::Path::new(path).exists()
}

pub(crate) fn file_len(path: &str) -> i32 {
    if path.is_empty() {
        return -1;
    }
    std::fs::metadata(path)
        .ok()
        .filter(|m| m.is_file())
        .map(|m| m.len() as i32)
        .unwrap_or(-1)
}

pub(crate) fn read_file(path: &str) -> edk::Bytes {
    if path.is_empty() {
        return edk::Bytes::new();
    }
    let mut bytes = Vec::new();
    if crate::runtime::file_io::open_input(path)
        .and_then(|mut f| f.read_to_end(&mut bytes))
        .is_err()
    {
        return edk::Bytes::new();
    }
    edk::Bytes(bytes)
}

pub(crate) fn write_file(path: &str, chunks: edk::Variadic<'_, edk::Bytes>) -> bool {
    if path.is_empty() {
        return false;
    }
    let Ok(mut f) = crate::runtime::file_io::open_output(path) else {
        return false;
    };
    for chunk in chunks.iter() {
        if !chunk.is_empty() && f.write_all(&chunk).is_err() {
            return false;
        }
    }
    f.flush().is_ok()
}

pub(crate) fn write_bin_variadic(file_no: i32, chunks: edk::Variadic<'_, edk::Bytes>) -> bool {
    let bufs: Vec<edk::Bytes> = chunks.iter().collect();
    crate::runtime::file_io::write_bin(file_no, bufs.iter().map(|b| b.as_ref()))
}

pub(crate) fn ins_bin_variadic(file_no: i32, chunks: edk::Variadic<'_, edk::Bytes>) -> bool {
    let bufs: Vec<edk::Bytes> = chunks.iter().collect();
    crate::runtime::file_io::insert_bin(file_no, bufs.iter().map(|b| b.as_ref()))
}
