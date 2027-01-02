#[cfg(windows)]
use std::os::windows::fs::OpenOptionsExt;
use std::{
    collections::{BTreeMap, BTreeSet},
    fs, io,
    path::{Path, PathBuf},
};

use crate::manifest::{entries, hash, installed, manifest_key, ManifestEntry, INDEX, UNINSTALL};
use crate::upgrade::{apply_upgrade, apply_upgrade_with};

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

#[cfg(windows)]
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
    assert!(
        !root.join("old").exists(),
        "empty old-only subdirs should be pruned"
    );
    assert_eq!(
        fs::read_to_string(root.join("modified.bin")).unwrap(),
        "user edit"
    );
    assert_eq!(fs::read_to_string(root.join("user.txt")).unwrap(), "mine");
    assert_eq!(
        fs::read_to_string(root.join(INDEX)).unwrap(),
        "new index"
    );
    assert_eq!(
        fs::read_to_string(root.join(UNINSTALL)).unwrap(),
        "new uninstaller"
    );
    assert!(
        !fs::read_dir(tmp.path())
            .unwrap()
            .filter_map(|e| e.ok())
            .any(|e| e
                .file_name()
                .to_string_lossy()
                .starts_with(".easymaxcore-backup-")),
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
    assert_eq!(
        fs::read_to_string(root.join(INDEX)).unwrap(),
        "old index"
    );
    assert_eq!(
        fs::read_to_string(root.join(UNINSTALL)).unwrap(),
        "old uninstaller"
    );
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
    assert_eq!(
        kept_dirs.len(),
        1,
        "expected exactly one preserved backup directory"
    );
    let kept = &kept_dirs[0];
    assert!(
        err.contains(&kept.display().to_string()),
        "error should report preserved backup dir path, got: {err}"
    );
    assert_eq!(fs::read_to_string(kept.join("a.bin")).unwrap(), "old-a");
    // Other files still rolled back cleanly and user data stayed intact.
    assert_eq!(fs::read_to_string(root.join("b.bin")).unwrap(), "old-b");
    assert_eq!(
        fs::read_to_string(root.join(INDEX)).unwrap(),
        "old index"
    );
    assert_eq!(
        fs::read_to_string(root.join(UNINSTALL)).unwrap(),
        "old uninstaller"
    );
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
    assert_eq!(
        fs::read_to_string(root.join("a.bin")).unwrap(),
        "user file"
    );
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
    assert!(
        root_names.contains("ert.md"),
        "expected lowercase ert.md, got {root_names:?}"
    );
    assert!(
        root_names.contains("readme.md"),
        "expected lowercase readme.md, got {root_names:?}"
    );
    assert!(
        root_names.contains("docs"),
        "expected lowercase docs dir, got {root_names:?}"
    );
    assert_eq!(
        fs::read_to_string(root.join("ert.md")).unwrap(),
        "same-content"
    );
    assert_eq!(fs::read_to_string(root.join("readme.md")).unwrap(), "v2");
    assert_eq!(
        fs::read_to_string(root.join("docs/guide.txt")).unwrap(),
        "guide-v2"
    );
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
    assert_eq!(
        fs::read_to_string(root.join("slot/child.txt")).unwrap(),
        "new-child"
    );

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
    assert_eq!(
        fs::read_to_string(root_rb.join("slot")).unwrap(),
        "old-file"
    );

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
    assert_eq!(
        fs::read_to_string(root2.join("bundle")).unwrap(),
        "new-bundle-file"
    );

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
    assert_eq!(
        fs::read_to_string(root3.join("bundle/user.txt")).unwrap(),
        "keep-me"
    );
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
    let mut perms = fs::metadata(root.join("EasyLens.exe"))
        .unwrap()
        .permissions();
    perms.set_readonly(true);
    fs::set_permissions(root.join("EasyLens.exe"), perms).unwrap();

    write(&stage.join("EasyLens.exe"), "new-ide");
    write(&stage.join(INDEX), "new index");
    write(&stage.join(UNINSTALL), "new uninstaller");
    let old = BTreeMap::from([owned("EasyLens.exe", "old-ide")]);
    let new = BTreeMap::from([owned("EasyLens.exe", "new-ide")]);
    apply_upgrade(&root, &stage, &old, &new, false).unwrap();
    assert_eq!(
        fs::read_to_string(root.join("EasyLens.exe")).unwrap(),
        "new-ide"
    );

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
    let err = apply_upgrade(&root, &stage2, &new, &new2, false)
        .unwrap_err()
        .to_string();
    assert!(
        err.contains("被占用"),
        "expected sharing violation error, got: {err}"
    );
    assert_eq!(
        fs::read_to_string(root.join(INDEX)).unwrap(),
        "new index"
    );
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
    assert_eq!(
        fs::read_to_string(root.join("EasyLens.exe")).unwrap(),
        "v0.0.31"
    );
    assert_eq!(
        fs::read_to_string(root.join("CHANGELOG.md")).unwrap(),
        "v0.0.31-log"
    );
    assert_eq!(
        fs::read_to_string(root.join("ai/AGENTS.md")).unwrap(),
        "v0.0.31-agents"
    );
    assert_eq!(
        fs::read_to_string(root.join(INDEX)).unwrap(),
        "new-index"
    );
    assert_eq!(
        fs::read_to_string(root.join(UNINSTALL)).unwrap(),
        "new-uninstaller"
    );
    // User data is untouched.
    assert_eq!(
        fs::read_to_string(root.join("ecom/my_mod.ec")).unwrap(),
        "user-module"
    );
    assert_eq!(
        fs::read_to_string(root.join("user.txt")).unwrap(),
        "keep-me"
    );

    // Portable dir without manifest or uninstaller is accepted in overwrite mode.
    let portable = tmp.path().join("portable");
    write(&portable.join("EasyLens.exe"), "portable-old");
    let parsed = installed(&portable, true).unwrap();
    assert!(parsed.is_some());
}
