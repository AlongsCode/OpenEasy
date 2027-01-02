#[cfg(windows)]
use std::os::windows::fs::OpenOptionsExt;
use std::{
    collections::BTreeSet,
    fs, io,
    path::{Path, PathBuf},
};

#[cfg(windows)]
use crate::manifest::ERROR_SHARING_VIOLATION;
use crate::manifest::{digest_file, manifest_key, ordinary, Manifest, Result, INDEX, UNINSTALL};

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

pub(crate) struct UpgradePlan {
    pub(crate) replace: Vec<String>,
    pub(crate) install_new: Vec<String>,
    pub(crate) prune_dirs: BTreeSet<PathBuf>,
}

pub(crate) fn plan_upgrade(
    root: &Path,
    old: &Manifest,
    new: &Manifest,
    overwrite: bool,
) -> Result<UpgradePlan> {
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

pub(crate) fn apply_upgrade_with<F>(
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

pub(crate) fn apply_upgrade(
    root: &Path,
    stage: &Path,
    old: &Manifest,
    new: &Manifest,
    overwrite: bool,
) -> Result<()> {
    apply_upgrade_with(root, stage, old, new, overwrite, |from, to| {
        fs::rename(from, to)
    })
}
