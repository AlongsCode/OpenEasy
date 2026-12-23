use encoding_rs::{GB18030, GBK};
use std::fs::{self, File, Metadata};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use tempfile::NamedTempFile;
use zip::{write::SimpleFileOptions, CompressionMethod, ZipArchive, ZipWriter};

static UTF8: AtomicBool = AtomicBool::new(false);
type Progress<'a> = dyn FnMut(i32, &str) -> bool + 'a;
type Result<T> = zip::result::ZipResult<T>;

pub fn set_utf8(enabled: bool) {
    UTF8.store(enabled, Ordering::Relaxed);
}

pub fn utf8() -> bool {
    UTF8.load(Ordering::Relaxed)
}

fn invalid() -> zip::result::ZipError {
    io::Error::from(io::ErrorKind::InvalidInput).into()
}

pub fn status(result: Result<()>) -> i32 {
    match result {
        Ok(()) => 1,
        Err(zip::result::ZipError::Io(e))
            if e.kind() == io::ErrorKind::InvalidInput || e.kind() == io::ErrorKind::NotFound =>
        {
            -1
        }
        Err(_) => 0,
    }
}

fn cancelled() -> zip::result::ZipError {
    io::Error::from(io::ErrorKind::Interrupted).into()
}

fn portable_name(name: &str) -> Result<PathBuf> {
    let mut path = PathBuf::new();
    for name in name.trim_end_matches(['/', '\\']).split(['/', '\\']) {
        let stem = name
            .split('.')
            .next()
            .unwrap_or_default()
            .to_ascii_uppercase();
        let device = matches!(
            stem.as_str(),
            "CON" | "PRN" | "AUX" | "NUL" | "CONIN$" | "CONOUT$"
        ) || (stem.len() == 4
            && (stem.starts_with("COM") || stem.starts_with("LPT"))
            && stem.as_bytes()[3].is_ascii_digit())
            || matches!(
                stem.as_str(),
                "COM¹" | "COM²" | "COM³" | "LPT¹" | "LPT²" | "LPT³"
            );
        if name.is_empty()
            || name.ends_with(['.', ' '])
            || device
            || name
                .chars()
                .any(|ch| ch.is_control() || "<>:\"|?*".contains(ch))
        {
            return Err(invalid());
        }
        path.push(name);
    }
    Ok(path)
}

fn linked(metadata: &Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        metadata.file_attributes() & 0x400 != 0
    }
    #[cfg(not(windows))]
    metadata.file_type().is_symlink()
}

fn directory(path: &Path) -> Result<()> {
    match fs::symlink_metadata(path) {
        Ok(meta) if !linked(&meta) && meta.is_dir() => Ok(()),
        Ok(_) => Err(invalid()),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(fs::create_dir(path)?),
        Err(e) => Err(e.into()),
    }
}

fn temporary_for(path: &Path) -> Result<NamedTempFile> {
    let parent = path
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    Ok(NamedTempFile::new_in(parent)?)
}

fn with_zip(path: &str, write: impl FnOnce(&mut ZipWriter<&mut File>) -> Result<()>) -> Result<()> {
    if path.is_empty() {
        return Err(invalid());
    }
    let path = Path::new(path);
    let mut temp = temporary_for(path)?;
    let mut zip = ZipWriter::new(temp.as_file_mut());
    write(&mut zip)?;
    zip.finish()?.sync_all()?;
    temp.persist(path).map_err(|e| e.error)?;
    Ok(())
}

fn start(
    zip: &mut ZipWriter<&mut File>,
    name: &str,
    size: u64,
    is_dir: bool,
    utf8: bool,
) -> Result<()> {
    let options = SimpleFileOptions::default()
        .compression_method(if is_dir {
            CompressionMethod::Stored
        } else {
            CompressionMethod::Deflated
        })
        .large_file(size >= u32::MAX as u64);
    if utf8 {
        zip.start_file_with_options(options.name(name.as_bytes()))?;
    } else {
        let (raw, _, unrepresentable) = GBK.encode(name);
        if unrepresentable {
            zip.start_file_with_options(options.name(name.as_bytes()))?;
        } else {
            zip.start_file_with_options(options.name(raw.as_ref()))?;
        }
    }
    Ok(())
}

pub fn bytes(data: &[u8], output: &str, name: &str, utf8: bool) -> Result<()> {
    let name = name.replace('\\', "/");
    if name.ends_with('/') {
        return Err(invalid());
    }
    portable_name(&name)?;
    with_zip(output, |zip| {
        start(zip, &name, data.len() as u64, false, utf8)?;
        Ok(zip.write_all(data)?)
    })
}

fn entries(
    root: &Path,
    path: &Path,
    archive: &Path,
    output: &mut Vec<(PathBuf, String, Metadata)>,
) -> Result<()> {
    let mut children = fs::read_dir(path)?.collect::<io::Result<Vec<_>>>()?;
    children.sort_by_key(|item| (item.path().is_dir(), item.file_name()));
    for child in children {
        let path = child.path();
        let meta = fs::symlink_metadata(&path)?;
        if path == archive || linked(&meta) || !(meta.is_file() || meta.is_dir()) {
            continue;
        }
        let mut name = path
            .strip_prefix(root)
            .map_err(|_| invalid())?
            .to_str()
            .ok_or_else(invalid)?
            .replace('\\', "/");
        portable_name(&name)?;
        if meta.is_dir() {
            name.push('/');
            output.push((path.clone(), name, meta));
            entries(root, &path, archive, output)?;
        } else {
            output.push((path, name, meta));
        }
    }
    Ok(())
}

pub fn pack(input: &str, output: &str, utf8: bool, progress: &mut Progress<'_>) -> Result<()> {
    if input.is_empty() || output.is_empty() {
        return Err(invalid());
    }
    let metadata = fs::symlink_metadata(input)?;
    if linked(&metadata) {
        return Err(invalid());
    }
    let root = fs::canonicalize(input)?;
    let out_path = Path::new(output);
    let out_parent = out_path
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let destination = fs::canonicalize(out_parent)?.join(out_path.file_name().ok_or_else(invalid)?);
    if metadata.is_file() && root == destination {
        return Err(invalid());
    }
    let mut files = Vec::new();
    if metadata.is_dir() {
        entries(&root, &root, &destination, &mut files)?;
    } else if metadata.is_file() {
        let name = Path::new(input)
            .file_name()
            .and_then(|n| n.to_str())
            .ok_or_else(invalid)?;
        portable_name(name)?;
        files.push((root, name.to_owned(), metadata));
    } else {
        return Err(invalid());
    }
    let count = files.len();
    with_zip(output, |zip| {
        for (i, (path, name, meta)) in files.into_iter().enumerate() {
            start(zip, &name, meta.len(), meta.is_dir(), utf8)?;
            if meta.is_file() {
                io::copy(&mut File::open(&path)?, zip)?;
            }
            if !progress(((i + 1) * 100 / count) as i32, &path.display().to_string()) {
                return Err(cancelled());
            }
        }
        Ok(())
    })
}

pub fn unpack(input: &str, output: &str, utf8: bool, progress: &mut Progress<'_>) -> Result<()> {
    if input.is_empty() || output.is_empty() {
        return Err(invalid());
    }
    let mut zip = ZipArchive::new(File::open(input)?)?;
    let root = Path::new(output);
    let len = zip.len();
    let mut names = Vec::with_capacity(len);
    for i in 0..len {
        let entry = zip.by_index(i)?;
        if entry.is_symlink() {
            return Err(invalid());
        }
        let raw = entry.name_raw();
        let name = if let Ok(name) = std::str::from_utf8(raw) {
            name.to_owned()
        } else if utf8 {
            entry.name()?.into_owned()
        } else {
            let (name, _, bad) = GB18030.decode(raw);
            if bad {
                entry.name()?.into_owned()
            } else {
                name.into_owned()
            }
        };
        names.push((portable_name(&name)?, entry.is_dir()));
    }
    fs::create_dir_all(root)?;
    directory(root)?;
    let source = fs::canonicalize(input)?;
    for (i, (path, is_dir)) in names.into_iter().enumerate() {
        let target = root.join(&path);
        let mut parent = root.to_owned();
        let relative_parent = if is_dir {
            &path
        } else {
            path.parent().unwrap_or(Path::new(""))
        };
        for part in relative_parent.components() {
            parent.push(part);
            directory(&parent)?;
        }
        if !is_dir {
            if let Ok(meta) = fs::symlink_metadata(&target) {
                if linked(&meta) || !meta.is_file() || fs::canonicalize(&target)? == source {
                    return Err(invalid());
                }
            }
            let mut file = temporary_for(&target)?;
            io::copy(&mut zip.by_index(i)?, file.as_file_mut())?;
            file.persist(&target).map_err(|e| e.error)?;
        }
        if !progress((i * 100 / len) as i32, &target.display().to_string()) {
            return Err(cancelled());
        }
    }
    if len > 0 && !progress(100, "") {
        return Err(cancelled());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_and_cancelled_pack_preserves_archive() -> Result<()> {
        let temp = tempfile::tempdir()?;
        let zip = temp.path().join("test.zip");
        let src = temp.path().join("源");
        fs::create_dir(&src)?;
        fs::write(src.join("中文.txt"), b"example")?;
        let path = zip.to_str().unwrap();
        bytes(b"original\0", path, "资料/旧文件", false)?;
        assert_eq!(
            status(pack(src.to_str().unwrap(), path, false, &mut |_, _| false)),
            0
        );
        let out = temp.path().join("out");
        unpack(path, out.to_str().unwrap(), false, &mut |_, _| true)?;
        assert_eq!(fs::read(out.join("资料/旧文件"))?, b"original\0");
        pack(src.to_str().unwrap(), path, true, &mut |_, _| true)?;
        unpack(path, out.to_str().unwrap(), true, &mut |_, _| true)?;
        assert_eq!(fs::read(out.join("中文.txt"))?, b"example");
        assert_eq!(status(bytes(b"x", path, "../outside.txt", true)), -1);
        Ok(())
    }
}
