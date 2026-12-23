use std::fs::File;
use zip::ZipArchive;

#[edk::edk_cmd(
    name = "取ZIP条目数",
    eg = "ZipEntryCount",
    category = 0,
    explain = "读取 ZIP 中央目录，返回条目数（包括目录）。空包返回 0，读取失败返回 -1。",
    os = edk::abi::OsFlag::ALL,
    symbol = "ecompress_ZipEntryCount",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "ZIP文件名", explain = "要读取的 ZIP 文件路径。")] path: &str,
) -> i32 {
    File::open(path)
        .ok()
        .and_then(|file| ZipArchive::new(file).ok())
        .and_then(|archive| i32::try_from(archive.len()).ok())
        .unwrap_or(-1)
}

#[cfg(test)]
mod tests {
    use super::*;
    use zip::{write::SimpleFileOptions, ZipWriter};

    #[test]
    fn reads_directory_without_extracting() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("资料.zip");
        let path = file.to_str().unwrap();
        assert_eq!(implement(path), -1);
        std::fs::write(&file, b"invalid").unwrap();
        assert_eq!(implement(path), -1);
        ZipWriter::new(File::create(&file).unwrap())
            .finish()
            .unwrap();
        assert_eq!(implement(path), 0);
        let mut zip = ZipWriter::new(File::create(&file).unwrap());
        zip.add_directory("nested/", SimpleFileOptions::default())
            .unwrap();
        zip.start_file("nested/a", SimpleFileOptions::default())
            .unwrap();
        drop(zip.finish().unwrap());
        assert_eq!(implement(path), 2);
        assert!(!dir.path().join("nested").exists());
    }
}
