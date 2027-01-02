//! Installation is staged next to the destination. Only authenticated manifest
//! paths may leave the archive, and removal never recursively deletes a project.
mod manifest;
mod upgrade;
#[cfg(test)]
mod tests;

use sha2::{Digest, Sha256};
use std::{
    collections::BTreeSet,
    ffi::{c_char, CStr},
    fs::{self, File},
    io::{self, BufReader, BufWriter, Read, Write},
    path::Path,
};
use zip::ZipArchive;

use crate::manifest::{digest_file, files, installed, ordinary, Result, INDEX, UNINSTALL};
use crate::upgrade::{apply_upgrade, plan_upgrade};

type Report = extern "C" fn(u64, u64) -> bool;

fn unpack(root: &Path, expected: &str, total: u64, report: Report, overwrite: bool) -> Result<()> {
    let parent = root.parent().ok_or("请指定一个新的安装目录")?;
    if !root.is_absolute() || root.file_name().is_none() {
        return Err("请选择绝对路径".into());
    }
    let old = if ordinary(root)? {
        installed(root, overwrite)?
    } else {
        None
    };
    fs::create_dir_all(parent)?;
    let stage = tempfile::Builder::new()
        .prefix(".easymaxcore-")
        .tempdir_in(parent)?;
    let src = std::env::current_exe()?;
    let mut zip = ZipArchive::new(BufReader::new(File::open(&src)?))?;
    let mut manifest = Vec::new();
    zip.by_name("bin/ert-manifest.json")?
        .take(4 << 20)
        .read_to_end(&mut manifest)?;
    let entries = files(&manifest, expected)?;
    if entries.len() + 1 != zip.len() || zip.offset() == 0 {
        return Err("压缩包内容与发行清单不符".into());
    }
    if let Some(old) = &old {
        plan_upgrade(root, old, &entries, overwrite)?;
    }
    let mut done = 0;
    let mut buffer = vec![0u8; 256 * 1024];
    for entry_meta in entries.values() {
        let name = &entry_meta.path;
        let digest = &entry_meta.digest;
        let mut entry = zip.by_name(&format!("bin/{name}"))?;
        if !entry.is_file() || entry.is_symlink() || entry.size() > total - done {
            return Err(format!("无效的安装条目 {name}").into());
        }
        let path = stage.path().join(name);
        fs::create_dir_all(path.parent().ok_or("缺少父目录")?)?;
        let mut output = BufWriter::new(File::create_new(&path)?);
        let mut sha = Sha256::new();
        loop {
            if !report(done, total) {
                return Err("已取消安装".into());
            }
            let n = entry.read(&mut buffer)?;
            if n == 0 {
                break;
            }
            done += n as u64;
            if done > total {
                return Err("安装文件超出清单大小".into());
            }
            output.write_all(&buffer[..n])?;
            sha.update(&buffer[..n]);
        }
        output.flush()?;
        if format!("{:X}", sha.finalize()) != *digest {
            return Err(format!("校验失败 {name}").into());
        }
    }
    if done != total {
        return Err("安装文件长度不符".into());
    }
    fs::write(stage.path().join(INDEX), &manifest)?;
    let mut stub = File::create_new(stage.path().join(UNINSTALL))?;
    if io::copy(&mut File::open(src)?.take(zip.offset()), &mut stub)? != zip.offset() {
        return Err("生成卸载程序失败".into());
    }
    drop(stub);
    if !report(done, total) {
        return Err("已取消安装".into());
    }
    let empty = ordinary(root)?;
    if let Some(old) = old {
        apply_upgrade(root, stage.path(), &old, &entries, overwrite)?;
        let stage_path = stage.path().to_path_buf();
        if let Err(e) = stage.close() {
            return Err(format!(
                "升级已完成，但未能清理暂存目录 {}：{e}",
                stage_path.display()
            )
            .into());
        }
        return Ok(());
    }
    if empty {
        fs::remove_dir(root)?;
    }
    if let Err(e) = fs::rename(stage.path(), root) {
        if empty {
            let _ = fs::create_dir(root);
        }
        return Err(e.into());
    }
    let _ = stage.keep();
    Ok(())
}

fn remove(root: &Path, expected: &str) -> Result<()> {
    let index = root.join(INDEX);
    let uninstaller = root.join(UNINSTALL);
    if !root.is_absolute()
        || !ordinary(root)?
        || !root.is_dir()
        || !ordinary(&index)?
        || !ordinary(&uninstaller)?
        || digest_file(&uninstaller)? != digest_file(&std::env::current_exe()?)?
    {
        return Err("请使用此安装目录自带的卸载程序".into());
    }
    let entries = files(&fs::read(&index)?, expected)?;
    let mut dirs = BTreeSet::new();
    let mut remove = Vec::new();
    for entry in entries.values() {
        let mut p = root.to_path_buf();
        for part in entry.path.split('/') {
            p.push(part);
            if !ordinary(&p)? {
                break;
            }
            if p.is_dir() {
                dirs.insert(p.clone());
            }
        }
        if p == root.join(&entry.path) && p.is_file() && digest_file(&p)? == entry.digest {
            remove.push(p);
        }
    }
    for file in remove {
        fs::remove_file(file)?;
    }
    for dir in dirs.into_iter().rev() {
        let _ = fs::remove_dir(dir);
    }
    fs::remove_file(uninstaller)?;
    fs::remove_file(index)?;
    let _ = fs::remove_dir(root);
    Ok(())
}

// C++ passes NUL-terminated UTF-8 and owns the error buffer for the duration
// of the call. The progress callback only touches atomic counters.
#[no_mangle]
pub unsafe extern "C" fn setup_payload_ex(
    uninstall: bool,
    overwrite: bool,
    path: *const c_char,
    expected: *const c_char,
    total: u64,
    report: Report,
    error: *mut u8,
    capacity: usize,
) -> bool {
    let result = std::panic::catch_unwind(|| -> Result<()> {
        let root = Path::new(CStr::from_ptr(path).to_str()?);
        let hash = CStr::from_ptr(expected).to_str()?;
        if uninstall {
            remove(root, hash)
        } else {
            unpack(root, hash, total, report, overwrite)
        }
    });
    let message = match result {
        Ok(Ok(())) => return true,
        Ok(Err(e)) => e.to_string(),
        Err(_) => "无法处理安装文件".into(),
    };
    if capacity > 0 {
        let mut size = message.len().min(capacity - 1);
        while !message.is_char_boundary(size) {
            size -= 1;
        }
        std::ptr::copy_nonoverlapping(message.as_ptr(), error, size);
        *error.add(size) = 0;
    }
    false
}

#[no_mangle]
pub unsafe extern "C" fn setup_payload(
    uninstall: bool,
    path: *const c_char,
    expected: *const c_char,
    total: u64,
    report: Report,
    error: *mut u8,
    capacity: usize,
) -> bool {
    setup_payload_ex(
        uninstall, false, path, expected, total, report, error, capacity,
    )
}
