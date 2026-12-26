//! Installation is staged next to the destination. Only authenticated manifest
//! paths may leave the archive, and removal never recursively deletes a project.
use sha2::{Digest, Sha256};
#[cfg(windows)]
use std::os::windows::fs::{MetadataExt, OpenOptionsExt};
use std::{
    collections::{BTreeMap, BTreeSet},
    ffi::{c_char, CStr},
    fs::{self, File},
    io::{self, BufReader, BufWriter, Read, Write},
    path::{Path, PathBuf},
};
use zip::ZipArchive;

const INDEX: &str = "ert-manifest.json";
const UNINSTALL: &str = "Uninstall.exe";
#[cfg(windows)]
const ERROR_SHARING_VIOLATION: i32 = 32;

type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
type Report = extern "C" fn(u64, u64) -> bool;

#[derive(Clone, Debug, PartialEq, Eq)]
struct ManifestEntry {
    path: String,
    digest: String,
}

type Manifest = BTreeMap<String, ManifestEntry>;

fn manifest_key(path: &str) -> String {
    #[cfg(windows)]
    {
        path.to_ascii_lowercase()
    }
    #[cfg(not(windows))]
    {
        path.to_string()
    }
}

fn hash(data: &[u8]) -> String {
    format!("{:X}", Sha256::digest(data))
}

fn entries(raw: &[u8]) -> Result<Manifest> {
    let mut entries = BTreeMap::new();
    let index_key = manifest_key(INDEX);
    let uninstall_key = manifest_key(UNINSTALL);
    for entry in serde_json::from_slice::<Vec<serde_json::Value>>(raw)? {
        let name = entry["path"].as_str().ok_or("缺少文件名")?;
        let digest = entry["sha256"].as_str().ok_or("缺少文件校验值")?;
        let key = manifest_key(name);
        if name.contains(['\\', ':'])
            || name
                .split('/')
                .any(|p| p.is_empty() || p == "." || p == ".." || p.ends_with(['.', ' ']))
            || key == index_key
            || key == uninstall_key
            || entries
                .insert(
                    key,
                    ManifestEntry {
                        path: name.to_string(),
                        digest: digest.to_string(),
                    },
                )
                .is_some()
        {
            return Err(format!("无效的发行路径 {name}").into());
        }
    }
    for (key, entry) in &entries {
        let mut prefix = key.as_str();
        while let Some((parent, _)) = prefix.rsplit_once('/') {
            if entries.contains_key(parent) {
                return Err(format!("无效的发行路径 {}", entry.path).into());
            }
            prefix = parent;
        }
    }
    if !entries.contains_key(&manifest_key("EasyLens.exe")) {
        return Err("缺少 IDE".into());
    }
    Ok(entries)
}

fn files(raw: &[u8], expected: &str) -> Result<Manifest> {
    if hash(raw) != expected {
        return Err("发行清单与安装包不匹配".into());
    }
    entries(raw)
}

fn ordinary(p: &Path) -> io::Result<bool> {
    match fs::symlink_metadata(p) {
        #[cfg(windows)]
        Ok(m) if m.file_attributes() & 0x400 != 0 => {
            Err(io::Error::other(format!("不处理重解析点 {}", p.display())))
        }
        #[cfg(not(windows))]
        Ok(m) if m.file_type().is_symlink() => {
            Err(io::Error::other(format!("不处理重解析点 {}", p.display())))
        }
        Ok(_) => Ok(true),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(false),
        Err(e) => Err(e),
    }
}

fn installed(root: &Path, overwrite: bool) -> Result<Option<Manifest>> {
    if !root.is_dir() {
        return Err("安装路径已存在且不是目录。请选择空目录或已有安装目录。".into());
    }
    if fs::read_dir(root)?.next().is_none() {
        return Ok(None);
    }
    let index = root.join(INDEX);
    let uninstaller = root.join(UNINSTALL);
    if overwrite {
        if ordinary(&index)? && index.is_file() {
            if let Ok(raw) = fs::read(&index) {
                if let Ok(m) = entries(&raw) {
                    return Ok(Some(m));
                }
            }
        }
        return Ok(Some(BTreeMap::new()));
    }
    if !ordinary(&index)? || !index.is_file() || !ordinary(&uninstaller)? || !uninstaller.is_file() {
        return Err("此目录已有文件，且不是可升级的安装目录。请选择空目录，原有文件不会被覆盖。".into());
    }
    Ok(Some(entries(&fs::read(index)?)?))
}

fn collect_ancestors(root: &Path, rel: &str, dirs: &mut BTreeSet<PathBuf>) {
    let mut cur = root.to_path_buf();
    let parts: Vec<_> = rel.split('/').collect();
    for part in parts.iter().take(parts.len().saturating_sub(1)) {
        cur.push(part);
        dirs.insert(cur.clone());
    }
}

fn dir_fully_removable(
    rel: &str,
    dir: &Path,
    old: &Manifest,
    new: &Manifest,
    prune_dirs: &mut BTreeSet<PathBuf>,
) -> Result<bool> {
    let prefix = format!("{}/", manifest_key(rel));
    if !old.keys().any(|k| k.starts_with(&prefix)) || new.keys().any(|k| k.starts_with(&prefix)) {
        return Ok(false);
    }
    let mut visited_dirs = Vec::new();
    let mut stack = vec![(dir.to_path_buf(), rel.to_string())];
    while let Some((cur_dir, cur_rel)) = stack.pop() {
        visited_dirs.push(cur_dir.clone());
        for item in fs::read_dir(&cur_dir)? {
            let item = item?;
            let child_path = item.path();
            if !ordinary(&child_path)? {
                continue;
            }
            let Some(child_name) = item.file_name().to_str().map(str::to_string) else {
                return Ok(false);
            };
            let child_rel = format!("{cur_rel}/{child_name}");
            let child_key = manifest_key(&child_rel);
            if child_path.is_dir() {
                let child_prefix = format!("{child_key}/");
                if !old.keys().any(|k| k.starts_with(&child_prefix)) {
                    return Ok(false);
                }
                stack.push((child_path, child_rel));
            } else if child_path.is_file() {
                let Some(old_entry) = old.get(&child_key) else {
                    return Ok(false);
                };
                if new.contains_key(&child_key) || digest_file(&child_path)? != old_entry.digest {
                    return Ok(false);
                }
            } else {
                return Ok(false);
            }
        }
    }
    prune_dirs.extend(visited_dirs);
    Ok(true)
}

enum TargetState {
    Missing,
    File(String),
    RemovableDir,
}

fn inspect_new_target(
    root: &Path,
    name: &str,
    old: &Manifest,
    new: &Manifest,
    prune_dirs: &mut BTreeSet<PathBuf>,
) -> Result<TargetState> {
    let parts: Vec<_> = name.split('/').collect();
    let mut path = root.to_path_buf();
    let mut rel = String::new();
    for (index, part) in parts.iter().enumerate() {
        path.push(part);
        if !rel.is_empty() {
            rel.push('/');
        }
        rel.push_str(part);
        if !ordinary(&path)? {
            return Ok(TargetState::Missing);
        }
        if index + 1 < parts.len() {
            if path.is_dir() {
                continue;
            }
            if path.is_file() {
                let rel_key = manifest_key(&rel);
                if let Some(old_entry) = old.get(&rel_key) {
                    if !new.contains_key(&rel_key) && digest_file(&path)? == old_entry.digest {
                        return Ok(TargetState::Missing);
                    }
                }
            }
            return Err(format!("升级冲突：{name} 的父路径不是目录").into());
        } else if path.is_file() {
            return Ok(TargetState::File(digest_file(&path)?));
        } else if path.is_dir() && dir_fully_removable(&rel, &path, old, new, prune_dirs)? {
            return Ok(TargetState::RemovableDir);
        } else {
            return Err(format!("升级冲突：{name} 已存在且不是普通文件").into());
        }
    }
    Ok(TargetState::Missing)
}

fn existing_old_file(root: &Path, name: &str) -> Result<Option<String>> {
    let parts: Vec<_> = name.split('/').collect();
    let mut path = root.to_path_buf();
    for (index, part) in parts.iter().enumerate() {
        path.push(part);
        if !ordinary(&path)? {
            return Ok(None);
        }
        if index + 1 < parts.len() {
            if !path.is_dir() {
                return Ok(None);
            }
        } else if path.is_file() {
            return Ok(Some(digest_file(&path)?));
        } else {
            return Ok(None);
        }
    }
    Ok(None)
}

struct UpgradePlan {
    replace: Vec<String>,
    install_new: Vec<String>,
    prune_dirs: BTreeSet<PathBuf>,
}

fn plan_upgrade(root: &Path, old: &Manifest, new: &Manifest, overwrite: bool) -> Result<UpgradePlan> {
    let mut replace = Vec::new();
    let mut install_new = Vec::new();
    let mut prune_dirs = BTreeSet::new();
    for (key, new_entry) in new {
        match inspect_new_target(root, &new_entry.path, old, new, &mut prune_dirs)? {
            TargetState::File(actual) => {
                if let Some(old_entry) = old.get(key) {
                    if actual == new_entry.digest && old_entry.path == new_entry.path {
                        continue;
                    }
                    if !overwrite && actual != old_entry.digest && actual != new_entry.digest {
                        return Err(format!(
                            "升级冲突：{} 已被修改或不是安装器管理的文件。请备份后改选空目录。",
                            new_entry.path
                        )
                        .into());
                    }
                    replace.push(old_entry.path.clone());
                    if old_entry.path != new_entry.path {
                        collect_ancestors(root, &old_entry.path, &mut prune_dirs);
                    }
                    install_new.push(new_entry.path.clone());
                } else {
                    if !overwrite {
                        return Err(format!(
                            "升级冲突：{} 已被修改或不是安装器管理的文件。请备份后改选空目录。",
                            new_entry.path
                        )
                        .into());
                    }
                    replace.push(new_entry.path.clone());
                    install_new.push(new_entry.path.clone());
                }
            }
            TargetState::Missing | TargetState::RemovableDir => {
                install_new.push(new_entry.path.clone());
            }
        }
    }
    for (key, old_entry) in old {
        if new.contains_key(key) {
            continue;
        }
        if let Some(actual) = existing_old_file(root, &old_entry.path)? {
            if actual == old_entry.digest {
                replace.push(old_entry.path.clone());
                collect_ancestors(root, &old_entry.path, &mut prune_dirs);
            }
        }
    }
    Ok(UpgradePlan {
        replace,
        install_new,
        prune_dirs,
    })
}

#[cfg(windows)]
fn ensure_unlocked(root: &Path, paths: &[String]) -> Result<()> {
    const FILE_SHARE_ALL: u32 = 0x1 | 0x2 | 0x4;
    for name in paths {
        let path = root.join(name);
        match fs::OpenOptions::new()
            .write(true)
            .share_mode(FILE_SHARE_ALL)
            .open(&path)
        {
            Ok(_) => {}
            Err(e) if e.raw_os_error() == Some(ERROR_SHARING_VIOLATION) => {
                return Err(format!("请先关闭此目录下正在运行的程序（文件被占用：{name}）。").into());
            }
            Err(_) => {}
        }
    }
    Ok(())
}

fn create_dir_all_tracked(root: &Path, dir: &Path, created: &mut Vec<PathBuf>) -> io::Result<()> {
    if dir == root || !dir.starts_with(root) || dir.exists() {
        return Ok(());
    }
    if let Some(parent) = dir.parent() {
        create_dir_all_tracked(root, parent, created)?;
    }
    fs::create_dir(dir)?;
    created.push(dir.to_path_buf());
    Ok(())
}

fn clear_readonly_files(root: &Path, names: &[String]) {
    for name in names {
        let path = root.join(name);
        if let Ok(meta) = fs::symlink_metadata(&path) {
            let mut perms = meta.permissions();
            if perms.readonly() {
                perms.set_readonly(false);
                let _ = fs::set_permissions(&path, perms);
            }
        }
    }
}

fn apply_upgrade_with<F>(
    root: &Path,
    stage: &Path,
    old: &Manifest,
    new: &Manifest,
    overwrite: bool,
    mut rename: F,
) -> Result<()>
where
    F: FnMut(&Path, &Path) -> io::Result<()>,
{
    let mut plan = plan_upgrade(root, old, new, overwrite)?;
    for special in [INDEX, UNINSTALL] {
        let p = root.join(special);
        if ordinary(&p)? {
            if p.is_file() {
                plan.replace.push(special.into());
            } else {
                return Err(format!("升级冲突：{special} 已存在且不是普通文件").into());
            }
        }
    }
    plan.install_new.push(INDEX.into());
    plan.install_new.push(UNINSTALL.into());

    #[cfg(windows)]
    ensure_unlocked(root, &plan.replace)?;

    let backup = tempfile::Builder::new()
        .prefix(".easymaxcore-backup-")
        .tempdir_in(root.parent().ok_or("安装目录缺少父目录")?)?;
    let mut backed_up = Vec::new();
    let mut removed_dirs = Vec::new();
    let mut created_dirs = Vec::new();
    let mut installed_new = Vec::new();
    let result = (|| -> Result<()> {
        for name in &plan.replace {
            let target = backup.path().join(name);
            fs::create_dir_all(target.parent().ok_or("备份路径缺少父目录")?)?;
            rename(&root.join(name), &target)?;
            backed_up.push(name.clone());
        }
        for dir in plan.prune_dirs.iter().rev() {
            if dir != root && dir.starts_with(root) && fs::remove_dir(dir).is_ok() {
                removed_dirs.push(dir.clone());
            }
        }
        for name in &plan.install_new {
            let target = root.join(name);
            let parent = target.parent().ok_or("安装路径缺少父目录")?;
            create_dir_all_tracked(root, parent, &mut created_dirs)?;
            rename(&stage.join(name), &target)?;
            installed_new.push(name.clone());
        }
        Ok(())
    })();
    if let Err(error) = result {
        let mut rollback_errors = Vec::new();
        for name in installed_new.iter().rev() {
            let target = stage.join(name);
            if let Some(parent) = target.parent() {
                let _ = fs::create_dir_all(parent);
            }
            if let Err(e) = rename(&root.join(name), &target) {
                rollback_errors.push(format!("{name}: {e}"));
            }
        }
        for dir in created_dirs.iter().rev() {
            let _ = fs::remove_dir(dir);
        }
        for dir in removed_dirs.iter().rev() {
            let _ = fs::create_dir_all(dir);
        }
        for name in backed_up.iter().rev() {
            let target = root.join(name);
            if let Some(parent) = target.parent() {
                let _ = fs::create_dir_all(parent);
            }
            if let Err(e) = rename(&backup.path().join(name), &target) {
                rollback_errors.push(format!("{name}: {e}"));
            }
        }
        if rollback_errors.is_empty() {
            let _ = backup.close();
            return Err(error);
        }
        let kept = backup.keep();
        return Err(format!(
            "{error}；回滚未完全成功，备份目录已保留在 {}：{}",
            kept.display(),
            rollback_errors.join("; ")
        )
        .into());
    }
    clear_readonly_files(backup.path(), &backed_up);
    let backup_path = backup.path().to_path_buf();
    if let Err(e) = backup.close() {
        return Err(format!(
            "升级已完成，但未能清理临时备份目录 {}：{e}",
            backup_path.display()
        )
        .into());
    }
    Ok(())
}

fn apply_upgrade(root: &Path, stage: &Path, old: &Manifest, new: &Manifest, overwrite: bool) -> Result<()> {
    apply_upgrade_with(root, stage, old, new, overwrite, |from, to| fs::rename(from, to))
}

fn unpack(root: &Path, expected: &str, total: u64, report: Report, overwrite: bool) -> Result<()> {
    let parent = root.parent().ok_or("请指定一个新的安装目录")?;
    if !root.is_absolute() || root.file_name().is_none() {
        return Err("请选择绝对路径".into());
    }
    let old = if ordinary(root)? { installed(root, overwrite)? } else { None };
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

fn digest_file(path: &Path) -> Result<String> {
    let mut file = File::open(path).map_err(|e| -> Box<dyn std::error::Error> {
        #[cfg(windows)]
        if e.raw_os_error() == Some(ERROR_SHARING_VIOLATION) {
            return format!("请先关闭此目录下正在运行的程序（文件被占用：{}）。", path.display()).into();
        }
        e.into()
    })?;
    let mut digest = Sha256::new();
    io::copy(&mut file, &mut digest)?;
    Ok(format!("{:X}", digest.finalize()))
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
    setup_payload_ex(uninstall, false, path, expected, total, report, error, capacity)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn write(path: &Path, data: &str) {
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, data).unwrap();
    }

    fn owned(path: &str, data: &str) -> (String, ManifestEntry) {
        (
            manifest_key(path),
            ManifestEntry {
                path: path.to_string(),
                digest: hash(data.as_bytes()),
            },
        )
    }

    fn manifest_json(items: &[(&str, &str)]) -> Vec<u8> {
        let list: Vec<_> = items
            .iter()
            .map(|(p, data)| serde_json::json!({ "path": p, "sha256": hash(data.as_bytes()) }))
            .collect();
        serde_json::to_vec(&list).unwrap()
    }

    #[test]
    fn upgrade_replaces_only_owned_files_and_preserves_user_data() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        for (name, data) in [
            ("a.bin", "old-a"),
            ("b.bin", "old-b"),
            ("old/deep/old.bin", "old-only"),
            ("modified.bin", "user edit"),
            ("user.txt", "mine"),
        ] {
            write(&root.join(name), data);
        }
        write(&root.join(INDEX), "old index");
        write(&root.join(UNINSTALL), "old uninstaller");
        let old = BTreeMap::from([
            owned("a.bin", "old-a"),
            owned("b.bin", "old-b"),
            owned("old/deep/old.bin", "old-only"),
            owned("modified.bin", "old-owned"),
        ]);
        let new = BTreeMap::from([
            owned("a.bin", "new-a"),
            owned("b.bin", "new-b"),
            owned("new.bin", "new"),
        ]);
        for (name, data) in [("a.bin", "new-a"), ("b.bin", "new-b"), ("new.bin", "new")] {
            write(&stage.join(name), data);
        }
        write(&stage.join(INDEX), "new index");
        write(&stage.join(UNINSTALL), "new uninstaller");
        apply_upgrade(&root, &stage, &old, &new, false).unwrap();
        assert_eq!(fs::read_to_string(root.join("a.bin")).unwrap(), "new-a");
        assert_eq!(fs::read_to_string(root.join("new.bin")).unwrap(), "new");
        assert!(!root.join("old/deep/old.bin").exists());
        assert!(!root.join("old").exists(), "empty old-only subdirs should be pruned");
        assert_eq!(fs::read_to_string(root.join("modified.bin")).unwrap(), "user edit");
        assert_eq!(fs::read_to_string(root.join("user.txt")).unwrap(), "mine");
        assert_eq!(fs::read_to_string(root.join(INDEX)).unwrap(), "new index");
        assert_eq!(fs::read_to_string(root.join(UNINSTALL)).unwrap(), "new uninstaller");
        assert!(
            !fs::read_dir(tmp.path())
                .unwrap()
                .filter_map(|e| e.ok())
                .any(|e| e.file_name().to_string_lossy().starts_with(".easymaxcore-backup-")),
            "backup dir must be cleaned on success"
        );
    }

    #[test]
    fn upgrade_rolls_back_files_and_marker_when_staging_move_fails() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        for (name, data) in [("a.bin", "old-a"), ("b.bin", "old-b"), ("user.txt", "mine")] {
            write(&root.join(name), data);
        }
        write(&root.join(INDEX), "old index");
        write(&root.join(UNINSTALL), "old uninstaller");
        write(&stage.join("a.bin"), "new-a");
        // b.bin is deliberately absent from staging, causing the second move to fail.
        write(&stage.join(INDEX), "new index");
        write(&stage.join(UNINSTALL), "new uninstaller");
        let old = BTreeMap::from([owned("a.bin", "old-a"), owned("b.bin", "old-b")]);
        let new = BTreeMap::from([owned("a.bin", "new-a"), owned("b.bin", "new-b")]);
        assert!(apply_upgrade(&root, &stage, &old, &new, false).is_err());
        assert_eq!(fs::read_to_string(root.join("a.bin")).unwrap(), "old-a");
        assert_eq!(fs::read_to_string(root.join("b.bin")).unwrap(), "old-b");
        assert_eq!(fs::read_to_string(root.join("user.txt")).unwrap(), "mine");
        assert_eq!(fs::read_to_string(root.join(INDEX)).unwrap(), "old index");
        assert_eq!(fs::read_to_string(root.join(UNINSTALL)).unwrap(), "old uninstaller");
    }

    #[test]
    fn partial_rollback_failure_preserves_backup_dir_and_reports_path() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        for (name, data) in [("a.bin", "old-a"), ("b.bin", "old-b"), ("user.txt", "mine")] {
            write(&root.join(name), data);
        }
        write(&root.join(INDEX), "old index");
        write(&root.join(UNINSTALL), "old uninstaller");
        write(&stage.join("a.bin"), "new-a");
        // b.bin is missing from stage so install fails after moving a.bin.
        write(&stage.join(INDEX), "new index");
        write(&stage.join(UNINSTALL), "new uninstaller");
        let old = BTreeMap::from([owned("a.bin", "old-a"), owned("b.bin", "old-b")]);
        let new = BTreeMap::from([owned("a.bin", "new-a"), owned("b.bin", "new-b")]);

        let err = apply_upgrade_with(&root, &stage, &old, &new, false, |from, to| {
            // Simulate a restore failure when moving a.bin back out of backup.
            let from_backup = from
                .components()
                .any(|c| c.as_os_str().to_string_lossy().starts_with(".easymaxcore-backup-"));
            if from_backup && to.file_name().and_then(|n| n.to_str()) == Some("a.bin") {
                return Err(io::Error::new(
                    io::ErrorKind::PermissionDenied,
                    "simulated rollback restore failure",
                ));
            }
            fs::rename(from, to)
        })
        .unwrap_err()
        .to_string();

        let kept_dirs: Vec<PathBuf> = fs::read_dir(tmp.path())
            .unwrap()
            .filter_map(|e| e.ok())
            .map(|e| e.path())
            .filter(|p| {
                p.file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.starts_with(".easymaxcore-backup-"))
            })
            .collect();
        assert_eq!(kept_dirs.len(), 1, "expected exactly one preserved backup directory");
        let kept = &kept_dirs[0];
        assert!(
            err.contains(&kept.display().to_string()),
            "error should report preserved backup dir path, got: {err}"
        );
        assert_eq!(fs::read_to_string(kept.join("a.bin")).unwrap(), "old-a");
        // Other files still rolled back cleanly and user data stayed intact.
        assert_eq!(fs::read_to_string(root.join("b.bin")).unwrap(), "old-b");
        assert_eq!(fs::read_to_string(root.join(INDEX)).unwrap(), "old index");
        assert_eq!(fs::read_to_string(root.join(UNINSTALL)).unwrap(), "old uninstaller");
        assert_eq!(fs::read_to_string(root.join("user.txt")).unwrap(), "mine");
    }

    #[test]
    fn upgrade_rejects_unowned_or_modified_paths_without_touching_them() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        write(&root.join("a.bin"), "user file");
        write(&stage.join("a.bin"), "new-a");
        let old = BTreeMap::new();
        let new = BTreeMap::from([owned("a.bin", "new-a")]);
        assert!(apply_upgrade(&root, &stage, &old, &new, false).is_err());
        assert_eq!(fs::read_to_string(root.join("a.bin")).unwrap(), "user file");
        assert!(stage.join("a.bin").is_file());
    }

    #[cfg(windows)]
    #[test]
    fn windows_case_only_rename_upgrades_without_conflict() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        write(&root.join("ERT.md"), "same-content");
        write(&root.join("README.md"), "v1");
        write(&root.join("Docs/Guide.txt"), "guide-v1");
        write(&root.join(INDEX), "old index");
        write(&root.join(UNINSTALL), "old uninstaller");

        write(&stage.join("ert.md"), "same-content");
        write(&stage.join("readme.md"), "v2");
        write(&stage.join("docs/guide.txt"), "guide-v2");
        write(&stage.join(INDEX), "new index");
        write(&stage.join(UNINSTALL), "new uninstaller");

        let old = BTreeMap::from([
            owned("ERT.md", "same-content"),
            owned("README.md", "v1"),
            owned("Docs/Guide.txt", "guide-v1"),
        ]);
        let new = BTreeMap::from([
            owned("ert.md", "same-content"),
            owned("readme.md", "v2"),
            owned("docs/guide.txt", "guide-v2"),
        ]);

        apply_upgrade(&root, &stage, &old, &new, false).unwrap();

        let root_names: BTreeSet<String> = fs::read_dir(&root)
            .unwrap()
            .map(|e| e.unwrap().file_name().to_string_lossy().into_owned())
            .collect();
        assert!(root_names.contains("ert.md"), "expected lowercase ert.md, got {root_names:?}");
        assert!(root_names.contains("readme.md"), "expected lowercase readme.md, got {root_names:?}");
        assert!(root_names.contains("docs"), "expected lowercase docs dir, got {root_names:?}");
        assert_eq!(fs::read_to_string(root.join("ert.md")).unwrap(), "same-content");
        assert_eq!(fs::read_to_string(root.join("readme.md")).unwrap(), "v2");
        assert_eq!(fs::read_to_string(root.join("docs/guide.txt")).unwrap(), "guide-v2");
    }

    #[cfg(windows)]
    #[test]
    fn manifest_rejects_case_insensitive_duplicates_and_reserved_variants() {
        let dup = manifest_json(&[("EasyLens.exe", "ide"), ("ERT.md", "a"), ("ert.md", "b")]);
        assert!(entries(&dup).is_err());

        let idx_variant = manifest_json(&[("EasyLens.exe", "ide"), ("ERT-MANIFEST.JSON", "x")]);
        assert!(entries(&idx_variant).is_err());

        let uninst_variant = manifest_json(&[("EasyLens.exe", "ide"), ("uninstall.exe", "x")]);
        assert!(entries(&uninst_variant).is_err());

        let prefix_collision = manifest_json(&[("EasyLens.exe", "ide"), ("Foo", "a"), ("foo/bar", "b")]);
        assert!(entries(&prefix_collision).is_err());
    }

    #[test]
    fn upgrade_handles_file_and_directory_type_changes() {
        // Direction 1: old file `slot` -> new directory `slot/child.txt`
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install1");
        let stage = tmp.path().join("stage1");
        write(&root.join("slot"), "old-file");
        write(&root.join(INDEX), "old index");
        write(&root.join(UNINSTALL), "old uninstaller");
        write(&stage.join("slot/child.txt"), "new-child");
        write(&stage.join(INDEX), "new index");
        write(&stage.join(UNINSTALL), "new uninstaller");
        let old1 = BTreeMap::from([owned("slot", "old-file")]);
        let new1 = BTreeMap::from([owned("slot/child.txt", "new-child")]);
        apply_upgrade(&root, &stage, &old1, &new1, false).unwrap();
        assert!(root.join("slot").is_dir());
        assert_eq!(fs::read_to_string(root.join("slot/child.txt")).unwrap(), "new-child");

        // Direction 1 rollback when staging fails after creating `slot` directory
        let root_rb = tmp.path().join("install_rb");
        let stage_rb = tmp.path().join("stage_rb");
        write(&root_rb.join("slot"), "old-file");
        write(&root_rb.join(INDEX), "old index");
        write(&root_rb.join(UNINSTALL), "old uninstaller");
        // Intentionally omit `slot/child.txt` from stage_rb so rename fails after creating `slot/`.
        write(&stage_rb.join(INDEX), "new index");
        write(&stage_rb.join(UNINSTALL), "new uninstaller");
        assert!(apply_upgrade(&root_rb, &stage_rb, &old1, &new1, false).is_err());
        assert!(root_rb.join("slot").is_file());
        assert_eq!(fs::read_to_string(root_rb.join("slot")).unwrap(), "old-file");

        // Direction 2: old directory `bundle/sub/item.txt` -> new file `bundle`
        let root2 = tmp.path().join("install2");
        let stage2 = tmp.path().join("stage2");
        write(&root2.join("bundle/sub/item.txt"), "old-item");
        write(&root2.join(INDEX), "old index");
        write(&root2.join(UNINSTALL), "old uninstaller");
        write(&stage2.join("bundle"), "new-bundle-file");
        write(&stage2.join(INDEX), "new index");
        write(&stage2.join(UNINSTALL), "new uninstaller");
        let old2 = BTreeMap::from([owned("bundle/sub/item.txt", "old-item")]);
        let new2 = BTreeMap::from([owned("bundle", "new-bundle-file")]);
        apply_upgrade(&root2, &stage2, &old2, &new2, false).unwrap();
        assert!(root2.join("bundle").is_file());
        assert_eq!(fs::read_to_string(root2.join("bundle")).unwrap(), "new-bundle-file");

        // Direction 2 conflict: user file inside `bundle/` must block replacement
        let root3 = tmp.path().join("install3");
        let stage3 = tmp.path().join("stage3");
        write(&root3.join("bundle/sub/item.txt"), "old-item");
        write(&root3.join("bundle/user.txt"), "keep-me");
        write(&root3.join(INDEX), "old index");
        write(&root3.join(UNINSTALL), "old uninstaller");
        write(&stage3.join("bundle"), "new-bundle-file");
        write(&stage3.join(INDEX), "new index");
        write(&stage3.join(UNINSTALL), "new uninstaller");
        assert!(apply_upgrade(&root3, &stage3, &old2, &new2, false).is_err());
        assert_eq!(fs::read_to_string(root3.join("bundle/user.txt")).unwrap(), "keep-me");
    }

    #[test]
    fn installed_rejects_regular_file_root_cleanly() {
        let tmp = tempfile::tempdir().unwrap();
        let file_root = tmp.path().join("not-a-dir");
        fs::write(&file_root, "plain file").unwrap();
        let err = installed(&file_root, false).unwrap_err().to_string();
        assert!(err.contains("不是目录"), "unexpected error: {err}");
    }

    #[cfg(windows)]
    #[test]
    fn upgrade_handles_readonly_file_and_blocks_sharing_violation() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        write(&root.join("EasyLens.exe"), "old-ide");
        write(&root.join(INDEX), "old index");
        write(&root.join(UNINSTALL), "old uninstaller");
        let mut perms = fs::metadata(root.join("EasyLens.exe")).unwrap().permissions();
        perms.set_readonly(true);
        fs::set_permissions(root.join("EasyLens.exe"), perms).unwrap();

        write(&stage.join("EasyLens.exe"), "new-ide");
        write(&stage.join(INDEX), "new index");
        write(&stage.join(UNINSTALL), "new uninstaller");
        let old = BTreeMap::from([owned("EasyLens.exe", "old-ide")]);
        let new = BTreeMap::from([owned("EasyLens.exe", "new-ide")]);
        apply_upgrade(&root, &stage, &old, &new, false).unwrap();
        assert_eq!(fs::read_to_string(root.join("EasyLens.exe")).unwrap(), "new-ide");

        // Now hold a running-image-like handle (read/delete shared, write denied -> ERROR_SHARING_VIOLATION).
        let stage2 = tmp.path().join("stage2");
        write(&stage2.join("EasyLens.exe"), "v3-ide");
        write(&stage2.join(INDEX), "v3 index");
        write(&stage2.join(UNINSTALL), "v3 uninstaller");
        let _lock = fs::OpenOptions::new()
            .read(true)
            .share_mode(0x1 | 0x4)
            .open(root.join("EasyLens.exe"))
            .unwrap();
        let new2 = BTreeMap::from([owned("EasyLens.exe", "v3-ide")]);
        let err = apply_upgrade(&root, &stage2, &new, &new2, false).unwrap_err().to_string();
        assert!(err.contains("被占用"), "expected sharing violation error, got: {err}");
        assert_eq!(fs::read_to_string(root.join(INDEX)).unwrap(), "new index");
    }

    #[test]
    fn overwrite_replaces_online_updated_and_portable_files_while_preserving_user_data() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("install");
        let stage = tmp.path().join("stage");
        // Simulate an install that received an online auto-update (CHANGELOG.md & EasyLens.exe
        // no longer match old ert-manifest.json) plus a new file not in old manifest + user files.
        write(&root.join("EasyLens.exe"), "v0.0.30-online");
        write(&root.join("CHANGELOG.md"), "v0.0.30-online-log");
        write(&root.join("ai/AGENTS.md"), "online-added-file");
        write(&root.join("ecom/my_mod.ec"), "user-module");
        write(&root.join("user.txt"), "keep-me");
        write(&root.join(INDEX), "old-index");

        write(&stage.join("EasyLens.exe"), "v0.0.31");
        write(&stage.join("CHANGELOG.md"), "v0.0.31-log");
        write(&stage.join("ai/AGENTS.md"), "v0.0.31-agents");
        write(&stage.join(INDEX), "new-index");
        write(&stage.join(UNINSTALL), "new-uninstaller");

        let old = BTreeMap::from([
            owned("EasyLens.exe", "v0.0.28"),
            owned("CHANGELOG.md", "v0.0.28-log"),
        ]);
        let new = BTreeMap::from([
            owned("EasyLens.exe", "v0.0.31"),
            owned("CHANGELOG.md", "v0.0.31-log"),
            owned("ai/AGENTS.md", "v0.0.31-agents"),
        ]);

        // Strict mode still refuses modified files.
        assert!(apply_upgrade(&root, &stage, &old, &new, false).is_err());
        // Overwrite mode succeeds even without Uninstall.exe and replaces only release paths.
        apply_upgrade(&root, &stage, &old, &new, true).unwrap();
        assert_eq!(fs::read_to_string(root.join("EasyLens.exe")).unwrap(), "v0.0.31");
        assert_eq!(fs::read_to_string(root.join("CHANGELOG.md")).unwrap(), "v0.0.31-log");
        assert_eq!(fs::read_to_string(root.join("ai/AGENTS.md")).unwrap(), "v0.0.31-agents");
        assert_eq!(fs::read_to_string(root.join(INDEX)).unwrap(), "new-index");
        assert_eq!(fs::read_to_string(root.join(UNINSTALL)).unwrap(), "new-uninstaller");
        // User data is untouched.
        assert_eq!(fs::read_to_string(root.join("ecom/my_mod.ec")).unwrap(), "user-module");
        assert_eq!(fs::read_to_string(root.join("user.txt")).unwrap(), "keep-me");

        // Portable dir without manifest or uninstaller is accepted in overwrite mode.
        let portable = tmp.path().join("portable");
        write(&portable.join("EasyLens.exe"), "portable-old");
        let parsed = installed(&portable, true).unwrap();
        assert!(parsed.is_some());
    }
}
