use sha2::{Digest, Sha256};
#[cfg(windows)]
use std::os::windows::fs::MetadataExt;
use std::{
    collections::BTreeMap,
    fs::{self, File},
    io,
    path::Path,
};

pub(crate) const INDEX: &str = "ert-manifest.json";
pub(crate) const UNINSTALL: &str = "Uninstall.exe";
#[cfg(windows)]
pub(crate) const ERROR_SHARING_VIOLATION: i32 = 32;

pub(crate) type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ManifestEntry {
    pub(crate) path: String,
    pub(crate) digest: String,
}

pub(crate) type Manifest = BTreeMap<String, ManifestEntry>;

pub(crate) fn manifest_key(path: &str) -> String {
    #[cfg(windows)]
    {
        path.to_ascii_lowercase()
    }
    #[cfg(not(windows))]
    {
        path.to_string()
    }
}

pub(crate) fn hash(data: &[u8]) -> String {
    format!("{:X}", Sha256::digest(data))
}

pub(crate) fn entries(raw: &[u8]) -> Result<Manifest> {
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

pub(crate) fn files(raw: &[u8], expected: &str) -> Result<Manifest> {
    if hash(raw) != expected {
        return Err("发行清单与安装包不匹配".into());
    }
    entries(raw)
}

pub(crate) fn ordinary(p: &Path) -> io::Result<bool> {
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

pub(crate) fn digest_file(path: &Path) -> Result<String> {
    let mut file = File::open(path).map_err(|e| -> Box<dyn std::error::Error> {
        #[cfg(windows)]
        if e.raw_os_error() == Some(ERROR_SHARING_VIOLATION) {
            return format!(
                "请先关闭此目录下正在运行的程序（文件被占用：{}）。",
                path.display()
            )
            .into();
        }
        e.into()
    })?;
    let mut digest = Sha256::new();
    io::copy(&mut file, &mut digest)?;
    Ok(format!("{:X}", digest.finalize()))
}

pub(crate) fn installed(root: &Path, overwrite: bool) -> Result<Option<Manifest>> {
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
    if !ordinary(&index)?
        || !index.is_file()
        || !ordinary(&uninstaller)?
        || !uninstaller.is_file()
    {
        return Err("此目录已有文件，且不是可升级的安装目录。请选择空目录，原有文件不会被覆盖。".into());
    }
    Ok(Some(entries(&fs::read(index)?)?))
}
