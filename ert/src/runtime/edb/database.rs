mod maintenance;
mod records;

use super::*;

// 8. Core `.EDB` Database Engine

pub struct Database {
    pub(super) id: u64,
    pub(super) db_file: Option<EdbFile>,
    pub(super) memo_file: Option<EdbFile>,
    pub(super) read_only: bool,
    pub(super) file_path: String,
    pub(super) table_name: String,
    pub(super) table_alias: String,
    pub(super) header: [u32; 28],
    pub(super) fields: Vec<FieldInf>,
    pub(super) first_rec_off: i32,
    pub(super) current_rec: i32,
    pub(super) current_index: i32,
    pub(super) index_files: Vec<EdbFile>,
    pub(super) index_descs: Vec<OpenedIndexInf>,
    pub(super) index_names: Vec<String>,
    pub(super) legacy_gbk: bool,
    pub(super) locked_ranges: BTreeSet<(u64, u64)>,
}

/// Adjacent staged files keep the final renames on the volume of the source.
pub(super) struct EdbUpgrade {
    pub(super) directory: PathBuf,
    pub(super) table: PathBuf,
    pub(super) memo: PathBuf,
    pub(super) old_table: PathBuf,
    pub(super) old_memo: PathBuf,
    pub(super) index: PathBuf,
}

impl EdbUpgrade {
    pub(super) fn new(parent: &Path) -> Option<Self> {
        static NEXT: AtomicUsize = AtomicUsize::new(0);
        loop {
            let id = NEXT.fetch_add(1, AtomicOrdering::Relaxed);
            let directory = parent.join(format!(".edb-upgrade-{}-{id}", std::process::id()));
            match std::fs::create_dir(&directory) {
                Ok(()) => return Some(Self {
                    table: directory.join("table.EDB"),
                    memo: directory.join("table.EDT"),
                    old_table: directory.join("original.EDB"),
                    old_memo: directory.join("original.EDT"),
                    index: directory.join("index.ENX"),
                    directory,
                }),
                Err(err) if err.kind() == ErrorKind::AlreadyExists => continue,
                Err(_) => return None,
            }
        }
    }

    pub(super) fn save_backup(&self, source: &mut EdbFile, path: &Path, staged: &Path) -> Option<()> {
        let backup = legacy_backup(path);
        if backup.is_file() && !backup.is_symlink() {
            return Some(());
        }
        let mut target = std::fs::OpenOptions::new().write(true).create_new(true).open(staged).ok()?;
        source.file.seek(SeekFrom::Start(0)).ok()?;
        std::io::copy(&mut *source.file, &mut target).ok()?;
        target.sync_all().ok()?;
        drop(target);
        // An existing backup must never be overwritten, even by another process.
        std::fs::hard_link(staged, backup).ok()
    }
}

impl Drop for EdbUpgrade {
    fn drop(&mut self) {
        for path in [&self.table, &self.memo, &self.old_table, &self.old_memo, &self.index] {
            let _ = std::fs::remove_file(path);
        }
        let _ = std::fs::remove_dir(&self.directory);
    }
}

impl Default for Database {
    fn default() -> Self {
        Self::new(0)
    }
}

impl Drop for Database {
    fn drop(&mut self) {
        self.close();
    }
}

impl Database {
    pub(super) fn new(id: u64) -> Self {
        let mut header = [0u32; 28];
        header[0] = EDB_MAGIC;
        header[1] = EDB_VERSION;
        Self {
            id,
            db_file: None,
            memo_file: None,
            read_only: false,
            file_path: String::new(),
            table_name: String::new(),
            table_alias: String::new(),
            header,
            fields: Vec::new(),
            first_rec_off: 0,
            current_rec: 0,
            current_index: -1,
            index_files: Vec::new(),
            index_descs: Vec::new(),
            index_names: Vec::new(),
            legacy_gbk: false,
            locked_ranges: BTreeSet::new(),
        }
    }

    pub fn create(path_u8: &str, in_fields: &[CreateFieldInf]) -> i32 {
        if path_u8.is_empty() {
            return -3;
        }
        let mut rec_bytes = 4i32;
        let mut needs_memo = false;
        let mut valid_fields: Vec<&CreateFieldInf> = Vec::new();

        for f in in_fields {
            if f.name.is_empty() {
                break;
            }
            if !is_valid_name(&f.name, UTF8_FIELD_NAME_BYTES - 1) {
                return -18;
            }
            if f.field_type == 10 && !(1..=MAX_UTF8_TEXT_WIDTH).contains(&f.width) {
                return -19;
            }
            let fsz = edb_field_size(f.field_type, f.width);
            if fsz <= 0 {
                return -17;
            }
            if valid_fields.iter().any(|prev| ieq_name(&prev.name, &f.name)) {
                return -20;
            }
            let Some(next_size) = rec_bytes.checked_add(fsz) else { return -19 };
            rec_bytes = next_size;
            if f.field_type == 11 || f.field_type == 12 {
                needs_memo = true;
            }
            valid_fields.push(f);
        }
        if valid_fields.is_empty() {
            return -16;
        }

        let db_path = ensure_default_ext(path_u8, "EDB");
        let mut file = match EdbFile::reserve_output(Path::new(&db_path), -2) {
            Ok(file) => file,
            Err(code) => return code,
        };
        let mut memo = if needs_memo {
            let memo_path = replace_ext(&db_path, "EDT");
            match EdbFile::reserve_output(Path::new(&memo_path), -50) {
                Ok(file) => Some(file),
                Err(code) => return code,
            }
        } else {
            None
        };
        if !file.truncate(0) {
            return -2;
        }

        let mut hdr_bytes = [0u8; EDB_HEADER_SIZE];
        let now_dt = datetime::now_local();
        wr_u32(&mut hdr_bytes, 0, EDB_MAGIC);
        wr_u32(&mut hdr_bytes, 4, EDB_VERSION);
        hdr_bytes[8..16].copy_from_slice(&now_dt.to_le_bytes());
        wr_u32(&mut hdr_bytes, 16, 0); // record count
        wr_u32(&mut hdr_bytes, 20, 1); // next bookmark
        wr_u32(&mut hdr_bytes, 24, rec_bytes as u32);

        let fcnt = valid_fields.len() as i32;
        if !file.write_all_ok(&hdr_bytes) || !file.write_all_ok(&fcnt.to_le_bytes()) {
            return -2;
        }

        let mut off = 4i32;
        for f in &valid_fields {
            let mut def = FieldInf::default();
            let nb = f.name.as_bytes();
            def.name[..nb.len()].copy_from_slice(nb);
            def.field_type = f.field_type;
            def.offset = off;
            def.width = if f.field_type == 10 { f.width } else { 0 };
            if !file.write_all_ok(&def.to_bytes()) {
                return -2;
            }
            off += edb_field_size(f.field_type, f.width);
        }

        if let Some(memo) = memo.as_mut() {
            if !memo.truncate(0) {
                return -50;
            }
            let dt_bytes = now_dt.to_le_bytes();
            let mhdr = MemoHeader {
                magic: EDT_MAGIC,
                version: EDB_VERSION,
                timestamp: [rd_u32(&dt_bytes, 0), rd_u32(&dt_bytes, 4)],
                page_count: 1,
                free_count: 0,
                free_head: 0,
                reserved: 0,
            };
            let mb = mhdr.to_bytes();
            if !memo.write_all_ok(&mb) || !memo.write_zeros(MEMO_PAGE_SIZE - mb.len()) {
                return -50;
            }
        }
        0
    }

    pub fn open(
        &mut self,
        path_u8: &str,
        password: &str,
        read_only: bool,
        share_mode: i32,
        alias: &str,
        index_paths: &[String],
    ) -> i32 {
        let mut effective_password = password.to_owned();
        let status = if password == "?" {
            if path_u8.is_empty() {
                return -3;
            }
            if !alias.is_empty() && !is_valid_name(alias, 16) {
                return -24;
            }
            let abs_path = resolve_abs_path(path_u8, "EDB");
            let magic = {
                let Some(mut probe) =
                    EdbFile::open(Path::new(&abs_path), false, true, 1, "", 0)
                else {
                    return -3;
                };
                let mut m = [0u8; 4];
                if !probe.read_exact_ok(&mut m) {
                    return -22;
                }
                u32::from_le_bytes(m)
            };
            if magic == EDB_MAGIC {
                effective_password.clear();
                self.open_file(path_u8, "", read_only, share_mode, alias, index_paths)
            } else if magic == EDB_CRYPT_MAGIC {
                let mut last_st = -78;
                for attempts in 0..3 {
                    let Some(entered) = super::show_password_dialog(attempts) else {
                        return -78;
                    };
                    let st = self.open_file(
                        path_u8,
                        &entered,
                        read_only,
                        share_mode,
                        alias,
                        index_paths,
                    );
                    if st == 0 {
                        effective_password = entered;
                        last_st = 0;
                        break;
                    }
                    if st != -78 {
                        return st;
                    }
                    last_st = st;
                }
                last_st
            } else {
                return -22;
            }
        } else {
            self.open_file(path_u8, password, read_only, share_mode, alias, index_paths)
        };
        if status != 0 || read_only || self.header[1] > LEGACY_EDB_VERSION {
            return status;
        }

        let path = self.file_path.clone();
        let upgrade_indexes: Vec<_> = index_paths.iter().filter(|name| !name.is_empty())
            .map(|name| resolve_index_path(&path, name)).collect();
        // Legacy ENX files contain ordered raw keys. Only rebuild indexes associated
        // with this table by the caller, never an unrelated file in the same folder.
        if self.has_unlisted_index(&upgrade_indexes) {
            return 0;
        }

        self.close();
        let mut source = Self::default();
        if source.open_file(
            &path,
            &effective_password,
            false,
            SHARE_EXCLUSIVE_REPLACE,
            "",
            index_paths,
        ) == 0
            && source.header[1] <= LEGACY_EDB_VERSION
        {
            let _ = source.upgrade_to_utf8(&effective_password, &upgrade_indexes);
        }
        source.close();
        self.open_file(
            &path,
            &effective_password,
            false,
            share_mode,
            alias,
            index_paths,
        )
    }

    pub(super) fn open_file(
        &mut self,
        path_u8: &str,
        password: &str,
        read_only: bool,
        share_mode: i32,
        alias: &str,
        index_paths: &[String],
    ) -> i32 {
        if path_u8.is_empty() {
            return -3;
        }
        if !alias.is_empty() && !is_valid_name(alias, 16) {
            return -24;
        }
        if password == "?" {
            return -78;
        }

        let abs_path = resolve_abs_path(path_u8, "EDB");
        let Some(mut df) =
            EdbFile::open(Path::new(&abs_path), false, read_only, share_mode, password, 4)
        else {
            return -3;
        };

        let mut hdr_raw = [0u8; EDB_HEADER_SIZE];
        if !df.read_exact_ok(&mut hdr_raw) {
            return -22;
        }
        let mut hdr = [0u32; 28];
        for i in 0..28 {
            hdr[i] = rd_u32(&hdr_raw, i * 4);
        }

        if hdr[0] == EDB_MAGIC {
            if !password.is_empty() {
                return -78;
            }
        } else if hdr[0] == EDB_CRYPT_MAGIC {
            if password.is_empty() {
                return -78;
            }
            let expected = easy_password_md5(password.as_bytes());
            let stored = &hdr_raw[28..61];
            if !stored.contains(&0)
                || !ieq_name(cstr_slice(&expected), cstr_slice(stored))
            {
                return -78;
            }
        } else {
            return -22;
        }

        if (hdr[6] as i32) <= 0 || (hdr[4] as i32) < 0 || (hdr[5] as i32) < 1 {
            return -22;
        }
        if hdr[1] > EDB_VERSION {
            return -23;
        }

        let mut fcnt_raw = [0u8; 4];
        if !df.read_exact_ok(&mut fcnt_raw) {
            return -22;
        }
        let fcnt = i32::from_le_bytes(fcnt_raw);
        if !(1..=4096).contains(&fcnt) {
            return -22;
        }

        let mut fdefs_raw = vec![0u8; (fcnt as usize) * FieldInf::BYTE_SIZE];
        if !df.read_exact_ok(&mut fdefs_raw) {
            return -22;
        }
        let mut fdefs = Vec::with_capacity(fcnt as usize);
        for bytes in fdefs_raw.chunks_exact(FieldInf::BYTE_SIZE) {
            fdefs.push(FieldInf::from_bytes(bytes, hdr[1]));
        }
        let legacy_gbk = hdr[1] <= LEGACY_EDB_VERSION && fdefs.iter().any(|field| {
            let end = field.name.iter().position(|&b| b == 0).unwrap_or(field.name.len());
            core::str::from_utf8(&field.name[..end]).is_err()
        });
        for field in &mut fdefs {
            let limit = if hdr[1] <= LEGACY_EDB_VERSION { LEGACY_FIELD_NAME_BYTES } else { field.name.len() };
            let Some(end) = field.name[..limit].iter().position(|&b| b == 0) else {
                return -22;
            };
            if hdr[1] <= LEGACY_EDB_VERSION {
                let Some(name) = legacy_text(&field.name[..end], legacy_gbk) else {
                    return -22;
                };
                if name.len() >= field.name.len() {
                    return -22;
                }
                field.name.fill(0);
                field.name[..name.len()].copy_from_slice(name.as_bytes());
            } else if core::str::from_utf8(&field.name[..end]).is_err() {
                return -22;
            }
        }

        let start_off = df.tell();
        let file_len = df.length();
        if file_len < start_off {
            return -22;
        }
        let avail_recs = ((file_len - start_off) as u64) / (hdr[6] as u64);
        if avail_recs < (hdr[4] as u64) {
            if read_only || hdr[1] <= LEGACY_EDB_VERSION {
                return -48;
            }
            hdr[4] = avail_recs as u32;
            let _ = df.seek_set(16);
            let _ = df.write_all_ok(&hdr[4].to_le_bytes());
        }

        let mut needs_memo = false;
        for fd in &fdefs {
            if !fd.name.contains(&0)
                || fd.offset < 0
                || edb_field_size(fd.field_type, fd.width) <= 0
            {
                return -22;
            }
            if fd.field_type == 11 || fd.field_type == 12 {
                needs_memo = true;
            }
        }

        let mut mf = None;
        if needs_memo {
            let path = memo_path(&abs_path);
            let result = Self::open_memo(&path, read_only, share_mode, password, hdr[1]);
            mf = match result {
                Ok(file) => Some(file),
                Err(code) if hdr[1] <= LEGACY_EDB_VERSION && legacy_backup(&path).is_file() => {
                    match Self::open_memo(&legacy_backup(&path), read_only, share_mode, password, hdr[1]) {
                        Ok(file) => Some(file),
                        Err(_) => return code,
                    }
                }
                Err(code) => return code,
            };
        }

        if index_paths.len() > 10 {
            return -34;
        }
        let mut idx_files = Vec::new();
        let mut idx_descs = Vec::new();
        let mut idx_names = Vec::new();
        let mut idx_full_paths: Vec<String> = Vec::new();

        for raw_ip in index_paths {
            if raw_ip.is_empty() {
                continue;
            }
            let full_ip = resolve_index_path(&abs_path, raw_ip);
            if idx_full_paths.iter().any(|s| ieq_name(s, &full_ip)) {
                return -33;
            }
            let path = Path::new(&full_ip);
            let opened = Self::open_index(path, read_only, share_mode, hdr[1], &fdefs);
            let (ix, desc) = match opened {
                Ok(result) => result,
                Err(code) if hdr[1] <= LEGACY_EDB_VERSION && legacy_backup(path).is_file() => {
                    match Self::open_index(&legacy_backup(path), read_only, share_mode, hdr[1], &fdefs) {
                        Ok(result) => result,
                        Err(_) => return code,
                    }
                }
                Err(code) => return code,
            };
            idx_full_paths.push(full_ip.clone());
            idx_names.push(stem_name_u8(&full_ip));
            idx_descs.push(desc);
            idx_files.push(ix);
        }

        self.close();
        self.db_file = Some(df);
        self.memo_file = mf;
        self.read_only = read_only || hdr[1] <= LEGACY_EDB_VERSION;
        self.file_path = abs_path.clone();
        self.table_name = stem_name_u8(&abs_path);
        self.table_alias = alias.to_owned();
        self.header = hdr;
        self.legacy_gbk = legacy_gbk;
        self.fields = fdefs;
        self.first_rec_off = start_off as i32;
        self.current_rec = 0;
        self.current_index = if idx_files.is_empty() { -1 } else { 0 };
        self.index_files = idx_files;
        self.index_descs = idx_descs;
        self.index_names = idx_names;
        0
    }

    pub(super) fn has_unlisted_index(&self, indexes: &[String]) -> bool {
        let Some(parent) = Path::new(&self.file_path).parent() else { return true };
        let Ok(entries) = std::fs::read_dir(parent) else { return true };
        entries.filter_map(Result::ok).any(|entry| {
            let path = entry.path();
            path.extension().and_then(|ext| ext.to_str()).is_some_and(|ext| ext.eq_ignore_ascii_case("ENX"))
                && !indexes.iter().any(|known| ieq_name(known, &path.to_string_lossy()))
        })
    }

    pub(super) fn upgrade_to_utf8(&mut self, password: &str, index_paths: &[String]) -> Option<()> {
        let path = PathBuf::from(&self.file_path);
        // Recheck after taking the exclusive handles.
        if path.is_symlink() || self.has_unlisted_index(index_paths) {
            return None;
        }
        let memo = self.memo_file.as_ref().map(|_| memo_path(&self.file_path));
        if memo.as_deref().is_some_and(Path::is_symlink) {
            return None;
        }

        let (count, next_bookmark) = self.read_counts().ok()?;
        let mut defs: Vec<_> = self.fields.iter().map(|field| CreateFieldInf {
            name: field.name_str().to_owned(),
            field_type: field.field_type,
            width: field.width,
        }).collect();

        // A fixed-width legacy text column can grow after transcoding. Measure
        // it before creating the new database, including deleted records.
        for (index, field) in defs.iter_mut().enumerate() {
            if field.field_type == 10 {
                for record in 0..count {
                    let text = self.read_field_raw(index, Some(record)).ok()?;
                    field.width = field.width.max(i32::try_from(text.len()).ok()?);
                }
            }
        }

        let staged = EdbUpgrade::new(path.parent()?)?;
        let table_path = staged.table.to_str()?;
        if Self::create(table_path, &defs) != 0 {
            return None;
        }
        let mut output = Self::default();
        if output.open_file(table_path, "", false, SHARE_EXCLUSIVE_REPLACE, "", &[]) != 0 {
            return None;
        }

        for record in 0..count {
            let leader = self.read_leader(record).ok()?;
            if output.append_blank() != 0 {
                return None;
            }
            for index in 0..defs.len() {
                let bytes = self.read_field_raw(index, Some(record)).ok()?;
                if output.write_field_raw(index, &bytes, Some(record)) != 0 {
                    return None;
                }
            }
            let offset = output.field_file_offset(record, None);
            let file = output.db_file.as_mut()?;
            if !file.seek_set(offset) || !file.write_all_ok(&leader.to_le_bytes()) {
                return None;
            }
        }
        {
            let file = output.db_file.as_mut()?;
            if !file.seek_set(8) || !file.write_all_ok(&self.header[2].to_le_bytes())
                || !file.write_all_ok(&self.header[3].to_le_bytes())
                || !file.seek_set(20) || !file.write_all_ok(&next_bookmark.to_le_bytes())
            {
                return None;
            }
        }
        let mut staged_indexes = Vec::with_capacity(index_paths.len());
        for (path, desc) in index_paths.iter().zip(&self.index_descs) {
            let path = Path::new(path);
            if path.is_symlink() {
                return None;
            }
            let temporary = EdbUpgrade::new(path.parent()?)?;
            let fields: Vec<_> = desc.field_indexes[..desc.field_count as usize].iter()
                .map(|&index| defs[index as usize].name.clone()).collect();
            if output.create_and_open_index(temporary.index.to_str()?, &fields,
                desc.key_flags[0] as i32, desc.key_flags[1], desc.page_bytes / 512) != 0
            {
                return None;
            }
            output.index_files.last()?.file.sync_all().ok()?;
            staged_indexes.push((path, temporary));
        }
        if !password.is_empty() && output.set_password(password) != 0 {
            return None;
        }
        output.db_file.as_mut()?.file.sync_all().ok()?;
        if let Some(file) = &mut output.memo_file {
            file.file.sync_all().ok()?;
        }
        output.close();
        let check_indexes: Vec<_> = staged_indexes.iter()
            .map(|(_, stage)| stage.index.to_string_lossy().into_owned()).collect();
        let mut check = Self::default();
        if check.open_file(table_path, password, true, 0, "", &check_indexes) != 0
            || check.record_count() != count
        {
            return None;
        }
        check.close();

        // Install all backups first. The EDB rename commits the upgrade. Until
        // then, the legacy loader can reopen the original EDT and ENX backups.
        staged.save_backup(self.db_file.as_mut()?, &path, &staged.old_table)?;
        if let Some(path) = &memo {
            staged.save_backup(self.memo_file.as_mut()?, path, &staged.old_memo)?;
        }
        for ((path, temp), original) in staged_indexes.iter().zip(&mut self.index_files) {
            temp.save_backup(original, path, &temp.old_table)?;
        }
        if let Some(path) = &memo {
            std::fs::rename(&staged.memo, path).ok()?;
        }
        for (path, temp) in &staged_indexes {
            std::fs::rename(&temp.index, path).ok()?;
        }
        std::fs::rename(&staged.table, &path).ok()?;
        Some(())
    }

    pub(super) fn open_index(
        path: &Path, read_only: bool, share_mode: i32, version: u32, fields: &[FieldInf],
    ) -> Result<(EdbFile, OpenedIndexInf), i32> {
        let mut file = EdbFile::open(path, false, read_only, share_mode, "", 0).ok_or(-30)?;
        let index = Self::read_opened_index(&mut file, version, fields)?;
        Ok((file, index))
    }

    pub(super) fn open_memo(path: &Path, read_only: bool, share_mode: i32, password: &str, version: u32) -> Result<EdbFile, i32> {
        let mut file = EdbFile::open(path, false, read_only, share_mode, password, 4).ok_or(-35)?;
        let mut raw = [0u8; 32];
        if !file.read_exact_ok(&mut raw) {
            return Err(-35);
        }
        let header = MemoHeader::from_bytes(&raw);
        if header.magic != EDT_MAGIC || header.page_count < 1
            || header.free_count >= header.page_count || header.free_head >= header.page_count
        {
            return Err(-35);
        }
        if header.version != version {
            return Err(-36);
        }
        Ok(file)
    }

    pub fn close(&mut self) {
        let _ = self.unlock_all();
        self.index_files.clear();
        self.index_descs.clear();
        self.index_names.clear();
        self.current_index = -1;
        self.memo_file = None;
        self.db_file = None;
        self.locked_ranges.clear();
        self.fields.clear();
        self.file_path.clear();
        self.table_name.clear();
        self.table_alias.clear();
        self.first_rec_off = 0;
        self.current_rec = 0;
        self.read_only = false;
        self.legacy_gbk = false;
    }

    pub fn flush(&mut self) {
        if let Some(f) = self.db_file.as_mut() {
            f.flush();
        }
        if let Some(f) = self.memo_file.as_mut() {
            f.flush();
        }
        for ix in &mut self.index_files {
            ix.flush();
        }
    }

}
