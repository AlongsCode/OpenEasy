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

    #[inline]
    pub fn id(&self) -> u64 {
        self.id
    }
    #[inline]
    pub fn is_open(&self) -> bool {
        self.db_file.is_some()
    }
    #[inline]
    pub fn is_read_only(&self) -> bool {
        self.read_only
    }
    #[inline]
    pub fn is_encrypted(&self) -> bool {
        self.db_file.as_ref().is_some_and(|f| f.codec.read_active())
    }
    #[inline]
    pub fn file_path(&self) -> &str {
        &self.file_path
    }
    #[inline]
    pub fn table_name(&self) -> &str {
        &self.table_name
    }
    #[inline]
    pub fn table_alias(&self) -> &str {
        &self.table_alias
    }
    #[inline]
    pub fn display_name(&self) -> &str {
        if self.table_alias.is_empty() {
            &self.table_name
        } else {
            &self.table_alias
        }
    }

    pub fn created_date(&self) -> f64 {
        let mut b = [0u8; 8];
        b[0..4].copy_from_slice(&self.header[2].to_le_bytes());
        b[4..8].copy_from_slice(&self.header[3].to_le_bytes());
        f64::from_le_bytes(b)
    }

    #[inline]
    pub fn record_size(&self) -> i32 {
        self.header[6] as i32
    }
    #[inline]
    pub fn field_count(&self) -> usize {
        self.fields.len()
    }
    #[inline]
    pub fn get_field(&self, idx: usize) -> Option<&FieldInf> {
        self.fields.get(idx)
    }

    pub fn find_field(&self, name: &str) -> Option<usize> {
        self.fields.iter().position(|f| ieq_name(f.name_str(), name))
    }

    pub fn resolve_field(&self, arg: &MDataInf) -> Option<usize> {
        let slot = value::copy_slot(arg);
        if slot.dt_data_type == SDT_TEXT {
            let s = value::read_text_lossy(&slot);
            return self.find_field(&s);
        }
        if value::is_numeric_type(slot.dt_data_type) {
            let idx = value::read_i64(&slot) - 1;
            if idx >= 0 && (idx as usize) < self.fields.len() {
                return Some(idx as usize);
            }
        }
        None
    }

    pub(super) fn field_file_offset(&self, rec: i32, fidx: Option<usize>) -> i64 {
        let foff = fidx.map(|i| self.fields[i].offset as i64).unwrap_or(0);
        (self.first_rec_off as i64) + (self.header[6] as i64) * (rec as i64) + foff
    }

    pub fn read_counts(&mut self) -> Result<(i32, i32), i32> {
        let Some(df) = self.db_file.as_mut() else {
            return Err(-27);
        };
        let mut c = [0u8; 8];
        if !df.seek_set(16) || !df.read_exact_ok(&mut c) {
            return Err(-65);
        }
        let cnt = rd_i32(&c, 0).max(0);
        let bm = rd_i32(&c, 4).max(1);
        self.header[4] = cnt as u32;
        self.header[5] = bm as u32;
        Ok((cnt, bm))
    }

    pub fn record_count(&mut self) -> i32 {
        self.read_counts().map(|(c, _)| c).unwrap_or(0)
    }

    // ---- Navigation ----
    #[inline]
    pub fn current_record(&self) -> i32 {
        self.current_rec
    }
    #[inline]
    pub fn set_current_record(&mut self, r: i32) {
        self.current_rec = r;
    }
    pub fn is_bof(&mut self) -> bool {
        let cnt = self.record_count();
        cnt == 0 || self.current_rec < 0
    }
    pub fn is_eof(&mut self) -> bool {
        let cnt = self.record_count();
        cnt == 0 || self.current_rec >= cnt
    }
    pub fn go_top(&mut self) {
        self.current_rec = 0;
    }
    pub fn go_bottom(&mut self) -> i32 {
        let (cnt, _) = match self.read_counts() {
            Ok(v) => v,
            Err(e) => return e,
        };
        self.current_rec = (cnt - 1).max(0);
        0
    }
    pub fn goto_rec(&mut self, zero_based: i32) -> i32 {
        let (cnt, _) = match self.read_counts() {
            Ok(v) => v,
            Err(e) => return e,
        };
        if cnt == 0 {
            self.current_rec = 0;
            return 0;
        }
        self.current_rec = zero_based.clamp(0, cnt - 1);
        0
    }
    pub fn skip(&mut self, delta: i32) -> i32 {
        if delta == 0 {
            return 0;
        }
        let (cnt, _) = match self.read_counts() {
            Ok(v) => v,
            Err(e) => return e,
        };
        if delta < 0 && (cnt == 0 || self.current_rec < 0) {
            return -25;
        }
        if delta > 0 && (cnt == 0 || self.current_rec >= cnt) {
            return -26;
        }
        let nxt = (self.current_rec as i64) + (delta as i64);
        self.current_rec = nxt.clamp(-1, cnt as i64) as i32;
        0
    }

    // ---- Leader / Bookmark / Deleted ----
    pub fn read_leader(&mut self, rec: i32) -> Result<i32, i32> {
        if self.db_file.is_none() {
            return Err(-27);
        }
        let cnt = self.record_count();
        if rec < 0 || rec >= cnt {
            return Err(-60);
        }
        let off = self.field_file_offset(rec, None);
        let df = self.db_file.as_mut().unwrap();
        let mut raw = [0u8; 4];
        if !df.seek_set(off) || !df.read_exact_ok(&mut raw) {
            return Err(-46);
        }
        Ok(i32::from_le_bytes(raw))
    }

    pub fn read_bookmark(&mut self) -> Result<i32, i32> {
        let leader = self.read_leader(self.current_rec)?;
        Ok(leader.unsigned_abs() as i32)
    }

    pub fn is_deleted(&mut self) -> Result<bool, i32> {
        let leader = self.read_leader(self.current_rec)?;
        Ok(leader < 0)
    }

    pub fn set_record_deleted(&mut self, rec: i32, del: bool) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        let leader = match self.read_leader(rec) {
            Ok(v) => v,
            Err(e) => return e,
        };
        let abs_bm = leader.abs();
        let updated = if del { -abs_bm } else { abs_bm };
        if updated == leader {
            return 0;
        }
        let off = self.field_file_offset(rec, None);
        let df = self.db_file.as_mut().unwrap();
        if !df.seek_set(off) || !df.write_all_ok(&updated.to_le_bytes()) {
            return -47;
        }
        0
    }

    pub fn find_bookmark(&mut self, target_bm: i32) -> Option<i32> {
        if self.db_file.is_none() || target_bm <= 0 {
            return None;
        }
        let cnt = self.record_count();
        for r in 0..cnt {
            let Ok(leader) = self.read_leader(r) else {
                break;
            };
            if leader.abs() == target_bm {
                return Some(r);
            }
        }
        None
    }

    // ---- Field Read / Write / Append ----
    pub fn append_blank(&mut self) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        let (cnt, bm) = match self.read_counts() {
            Ok(v) => v,
            Err(e) => return e,
        };
        let rsz = self.record_size() as usize;
        let mut blank = vec![0u8; rsz];
        wr_i32(&mut blank, 0, bm);
        let off = self.field_file_offset(cnt, None);
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(off) || !df.write_all_ok(&blank) {
                return -63;
            }
            let mut nc = [0u8; 8];
            wr_i32(&mut nc, 0, cnt + 1);
            wr_i32(&mut nc, 4, bm + 1);
            if !df.seek_set(16) || !df.write_all_ok(&nc) {
                return -63;
            }
        }
        self.header[4] = (cnt + 1) as u32;
        self.header[5] = (bm + 1) as u32;
        self.current_rec = cnt;

        let mut st = 0;
        let n_idx = self.index_files.len();
        for i in 0..n_idx {
            let kbuf = Self::build_key_from_record(&self.fields, &blank, &self.index_descs[i]);
            let mut ix = BTreeIndex::new(&mut self.index_files[i], &self.index_descs[i]);
            let ist = ix.add_item(&kbuf, cnt, true);
            if ist != 0 {
                st = ist;
            }
        }
        st
    }

    pub fn read_field_raw(&mut self, fidx: usize, rec_override: Option<i32>) -> Result<Vec<u8>, i32> {
        if self.db_file.is_none() {
            return Err(-27);
        }
        if fidx >= self.fields.len() {
            return Err(-61);
        }
        let rec = rec_override.unwrap_or(self.current_rec);
        let cnt = self.record_count();
        if rec < 0 || rec >= cnt {
            return Err(-60);
        }

        let ft = self.fields[fidx].field_type;
        let fw = self.fields[fidx].width;
        let sz = edb_field_size(ft, fw) as usize;
        let foff = self.field_file_offset(rec, Some(fidx));
        let mut out = vec![0u8; sz];
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(foff) || !df.read_exact_ok(&mut out) {
                return Err(-46);
            }
        }

        if ft == 11 || ft == 12 {
            let Some(mf) = self.memo_file.as_mut() else {
                return Err(-46);
            };
            let pos = rd_i32(&out, 0);
            let mut ms = MemoStore { file: mf };
            let st = ms.read_data(pos, &mut out);
            if st != 0 {
                return Err(st);
            }
        }
        if ft == 10 || ft == 12 {
            if let Some(nul) = out.iter().position(|&c| c == 0) {
                out.truncate(nul);
            }
            if self.header[1] <= LEGACY_EDB_VERSION {
                out = legacy_text(&out, self.legacy_gbk).ok_or(-46)?.into_bytes();
            }
        } else if ft == 8 && out.len() >= 8 {
            let d = rd_f64(&out, 0).clamp(-657_434.0, 2_958_465.0);
            out[..8].copy_from_slice(&d.to_le_bytes());
        }
        Ok(out)
    }

    pub fn write_field_raw(
        &mut self,
        fidx: usize,
        data: &[u8],
        rec_override: Option<i32>,
    ) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        if fidx >= self.fields.len() {
            return -61;
        }
        let rec = rec_override.unwrap_or(self.current_rec);
        let cnt = self.record_count();
        if rec < 0 || rec >= cnt {
            return -60;
        }

        let ft = self.fields[fidx].field_type;
        let fw = self.fields[fidx].width;
        let f_offset = self.fields[fidx].offset as usize;
        let width = edb_field_size(ft, fw) as usize;
        let foff = self.field_file_offset(rec, Some(fidx));

        let prepared: Vec<u8> = if ft == 11 || ft == 12 {
            if self.memo_file.is_none() {
                return -46;
            }
            let mut old_raw = [0u8; 4];
            {
                let df = self.db_file.as_mut().unwrap();
                if !df.seek_set(foff) || !df.read_exact_ok(&mut old_raw) {
                    return -46;
                }
            }
            let old_pos = i32::from_le_bytes(old_raw);
            let mut ms = MemoStore {
                file: self.memo_file.as_mut().unwrap(),
            };
            let new_pos = match ms.write_data(data, old_pos) {
                Ok(p) => p,
                Err(e) => return e,
            };
            new_pos.to_le_bytes().to_vec()
        } else if ft == 7 {
            vec![if data.first().copied().unwrap_or(0) != 0 { 1 } else { 0 }]
        } else {
            let mut p = vec![0u8; width];
            let mut cp = data.len().min(width);
            if ft == 10 {
                let Ok(text) = core::str::from_utf8(data) else { return -17 };
                while !text.is_char_boundary(cp) {
                    cp -= 1;
                }
            }
            p[..cp].copy_from_slice(&data[..cp]);
            p
        };

        let indexed = self.is_field_indexed(fidx);
        let mut old_rec = Vec::new();
        if indexed {
            old_rec.resize(self.record_size() as usize, 0);
            let rec_off = self.field_file_offset(rec, None);
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(rec_off) || !df.read_exact_ok(&mut old_rec) {
                return -46;
            }
            if old_rec[f_offset..f_offset + prepared.len()] == prepared[..] {
                return 0;
            }
        }

        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(foff) || !df.write_all_ok(&prepared) {
                return -47;
            }
        }

        if !indexed {
            return 0;
        }

        let mut new_rec = old_rec.clone();
        new_rec[f_offset..f_offset + prepared.len()].copy_from_slice(&prepared);

        let mut st = 0;
        let n_idx = self.index_files.len();
        for i in 0..n_idx {
            let uses = (0..self.index_descs[i].field_count as usize)
                .any(|k| self.index_descs[i].field_indexes[k] == fidx as i32);
            if !uses {
                continue;
            }
            let old_key = Self::build_key_from_record(&self.fields, &old_rec, &self.index_descs[i]);
            let new_key = Self::build_key_from_record(&self.fields, &new_rec, &self.index_descs[i]);
            let mut ix = BTreeIndex::new(&mut self.index_files[i], &self.index_descs[i]);
            let ist = ix.modify_item(&old_key, &new_key, rec);
            if ist != 0 {
                st = ist;
            }
        }
        st
    }

    pub fn append_memo_or_bin(&mut self, fidx: usize, data: &[u8], is_memo: bool) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        if fidx >= self.fields.len() {
            return -61;
        }
        let ft = self.fields[fidx].field_type;
        if (is_memo && ft != 12) || (!is_memo && ft != 11) {
            return -42;
        }
        if self.memo_file.is_none() {
            return -46;
        }
        let cnt = self.record_count();
        if self.current_rec < 0 || self.current_rec >= cnt {
            return -60;
        }

        let foff = self.field_file_offset(self.current_rec, Some(fidx));
        let mut old_raw = [0u8; 4];
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(foff) || !df.read_exact_ok(&mut old_raw) {
                return -46;
            }
        }
        let old_pos = i32::from_le_bytes(old_raw);
        let new_pos = {
            let mut ms = MemoStore {
                file: self.memo_file.as_mut().unwrap(),
            };
            match ms.append_data(data, old_pos) {
                Ok(p) => p,
                Err(e) => return e,
            }
        };
        if new_pos != old_pos {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(foff) || !df.write_all_ok(&new_pos.to_le_bytes()) {
                return -47;
            }
        }
        0
    }

    // ---- Pack & Zap ----
    pub fn pack(&mut self) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        let cnt = self.record_count();
        let rsz = self.record_size() as usize;
        let mut rec_buf = vec![0u8; rsz];
        let mut kept = 0i32;
        let mut changed = false;

        for r in 0..cnt {
            let r_off = self.field_file_offset(r, None);
            {
                let df = self.db_file.as_mut().unwrap();
                if !df.seek_set(r_off) || !df.read_exact_ok(&mut rec_buf) {
                    return -62;
                }
            }
            let leader = rd_i32(&rec_buf, 0);
            if leader < 0 {
                changed = true;
                if let Some(mf) = self.memo_file.as_mut() {
                    let mut ms = MemoStore { file: mf };
                    for fi in &self.fields {
                        if fi.field_type == 11 || fi.field_type == 12 {
                            let pos = rd_i32(&rec_buf, fi.offset as usize);
                            if pos != 0 {
                                let _ = ms.remove_data(pos);
                            }
                        }
                    }
                }
            } else {
                if changed {
                    let k_off = self.field_file_offset(kept, None);
                    let df = self.db_file.as_mut().unwrap();
                    if !df.seek_set(k_off) || !df.write_all_ok(&rec_buf) {
                        return -62;
                    }
                }
                kept += 1;
            }
        }

        if changed {
            let trunc_len = self.field_file_offset(kept, None);
            {
                let df = self.db_file.as_mut().unwrap();
                if !df.seek_set(16) || !df.write_all_ok(&kept.to_le_bytes()) {
                    return -62;
                }
                let _ = df.truncate(trunc_len);
            }
            self.header[4] = kept as u32;
            let n_idx = self.index_files.len();
            for i in 0..n_idx {
                let _ = self.recreate_index(i, false);
            }
        }
        self.current_rec = 0;
        0
    }

    pub fn zap(&mut self) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        let first_off = self.first_rec_off as i64;
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(16) || !df.write_all_ok(&0i32.to_le_bytes()) {
                return -62;
            }
            let _ = df.truncate(first_off);
        }
        self.header[4] = 0;
        if let Some(mf) = self.memo_file.as_mut() {
            let mut mh = [0u8; 12];
            wr_u32(&mut mh, 0, 1);
            let _ = mf.seek_set(16);
            let _ = mf.write_all_ok(&mh);
            let _ = mf.truncate(MEMO_PAGE_SIZE as i64);
        }
        let n_idx = self.index_files.len();
        for i in 0..n_idx {
            let _ = self.recreate_index(i, true);
        }
        self.current_rec = 0;
        0
    }

    pub fn modify_field_name(&mut self, fidx: usize, new_name: &str) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        if fidx >= self.fields.len() {
            return -61;
        }
        if !is_valid_name(new_name, UTF8_FIELD_NAME_BYTES - 1) {
            return -18;
        }
        if ieq_name(self.fields[fidx].name_str(), new_name) {
            return 0;
        }
        for (i, f) in self.fields.iter().enumerate() {
            if i != fidx && ieq_name(f.name_str(), new_name) {
                return -20;
            }
        }

        let fi = &mut self.fields[fidx];
        fi.name.fill(0);
        let nb = new_name.as_bytes();
        fi.name[..nb.len()].copy_from_slice(nb);
        let fi_bytes = fi.to_bytes();
        let def_off = EDB_HEADER_SIZE as i64 + 4 + (fidx as i64) * (FieldInf::BYTE_SIZE as i64);
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(def_off) || !df.write_all_ok(&fi_bytes) {
                return -47;
            }
        }

        // Update any open .ENX index headers referencing this field
        let index_name = index_field_name(new_name, fidx);
        for (ix_file, desc) in self.index_files.iter_mut().zip(self.index_descs.iter()) {
            for k in 0..(desc.field_count as usize) {
                if desc.field_indexes[k] == fidx as i32 {
                    let mut raw = [0u8; IndexHeader::BYTE_SIZE];
                    if ix_file.seek_set(0) && ix_file.read_exact_ok(&mut raw) {
                        let mut ih = IndexHeader::from_bytes(&raw);
                        ih.names[k] = index_name;
                        let _ = ix_file.seek_set(0);
                        let _ = ix_file.write_all_ok(&ih.to_bytes());
                    }
                }
            }
        }
        0
    }

    // ---- Indexes (.ENX) ----
    #[inline]
    pub fn index_count(&self) -> usize {
        self.index_files.len()
    }
    #[inline]
    pub fn current_index(&self) -> i32 {
        self.current_index
    }
    pub fn current_index_name(&self) -> String {
        if self.current_index < 0 || (self.current_index as usize) >= self.index_names.len() {
            String::new()
        } else {
            self.index_names[self.current_index as usize].clone()
        }
    }
    pub fn get_index_name(&self, idx: usize) -> String {
        self.index_names.get(idx).cloned().unwrap_or_default()
    }
    pub fn get_index_fields(&self, idx: usize) -> Vec<String> {
        let mut out = Vec::new();
        let Some(desc) = self.index_descs.get(idx) else {
            return out;
        };
        for k in 0..(desc.field_count as usize) {
            let fidx = desc.field_indexes[k];
            if fidx >= 0 && (fidx as usize) < self.fields.len() {
                out.push(self.fields[fidx as usize].name_str().to_owned());
            }
        }
        out
    }
    pub fn set_current_index(&mut self, name: &str) -> bool {
        if name.is_empty() {
            self.current_index = -1;
            return true;
        }
        for (i, n) in self.index_names.iter().enumerate() {
            if ieq_name(n, name) {
                self.current_index = i as i32;
                return true;
            }
        }
        false
    }
    pub fn cur_index_desc(&self) -> Option<&OpenedIndexInf> {
        if self.current_index < 0 {
            None
        } else {
            self.index_descs.get(self.current_index as usize)
        }
    }

    pub fn create_and_open_index(
        &mut self,
        path_u8: &str,
        field_names: &[String],
        key_type: i32,
        key_opts: u32,
        page_units: i32,
    ) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        if self.index_files.len() >= 10 {
            return -34;
        }
        if path_u8.is_empty() {
            return -3;
        }
        if field_names.is_empty() {
            return -16;
        }
        if field_names.len() > 8 {
            return -39;
        }

        let mut ih = IndexHeader::default();
        let mut desc = OpenedIndexInf::default();
        ih.magic = ENX_MAGIC;
        ih.version = EDB_VERSION;

        for (i, fname) in field_names.iter().enumerate() {
            if fname.is_empty() {
                return -18;
            }
            let Some(fidx) = self.find_field(fname) else {
                return -40;
            };
            let fi = &self.fields[fidx];
            if fi.field_type == 11 || fi.field_type == 12 {
                return -42;
            }
            for p in 0..(ih.field_count as usize) {
                if desc.field_indexes[p] == fidx as i32 {
                    return -20;
                }
            }
            let kt = if fi.field_type == 10 {
                -fi.width
            } else {
                fi.field_type
            };
            ih.names[i] = index_field_name(fi.name_str(), fidx);
            ih.types[i] = kt;
            desc.field_types[i] = kt;
            desc.field_indexes[i] = fidx as i32;
            ih.field_count += 1;
            ih.key_bytes += edb_field_size(fi.field_type, fi.width);
        }
        if ih.key_bytes > 80 {
            return -56;
        }
        if ih.field_count <= 0 || ih.key_bytes <= 0 {
            return -16;
        }

        let mut ip = ensure_default_ext(path_u8, "ENX");
        let p = Path::new(&ip);
        if p.is_relative() {
            let dir = parent_dir_u8(&self.file_path);
            if !dir.is_empty() {
                ip = Path::new(&dir).join(p).to_string_lossy().into_owned();
            }
        }
        let full_ip = resolve_abs_path(&ip, "ENX");
        let Some(mut ix_file) = EdbFile::open(Path::new(&full_ip), true, false, 1, "", 0) else {
            return -41;
        };

        ih.key_flags[0] = key_type as u32;
        ih.key_flags[1] = key_opts;
        desc.key_flags = ih.key_flags;
        ih.page_count = 2;
        ih.root_page = 1;
        ih.page_bytes = page_units.clamp(1, 100) * 512;
        desc.page_bytes = ih.page_bytes;
        desc.key_bytes = ih.key_bytes;
        desc.capacity = (ih.page_bytes - 8) / (ih.key_bytes + 4);
        desc.half_capacity = desc.capacity / 2;
        desc.field_count = ih.field_count;

        let now_dt = datetime::now_local().to_le_bytes();
        ih.reserved[0] = rd_u32(&now_dt, 0);
        ih.reserved[1] = rd_u32(&now_dt, 4);

        let ih_bytes = ih.to_bytes();
        if !ix_file.write_all_ok(&ih_bytes)
            || !ix_file.write_zeros((ih.page_bytes as usize) - ih_bytes.len())
            || !ix_file.write_zeros(ih.page_bytes as usize)
        {
            return -41;
        }

        let st = self.populate_index(&mut ix_file, &desc, &ih);
        if st != 0 {
            return st;
        }

        self.current_index = self.index_files.len() as i32;
        self.index_files.push(ix_file);
        self.index_descs.push(desc);
        self.index_names.push(stem_name_u8(&full_ip));
        0
    }

    pub fn recreate_index(&mut self, idx: usize, empty: bool) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if idx >= self.index_files.len() {
            return -69;
        }
        let ih = {
            let ix_file = &mut self.index_files[idx];
            let mut raw = [0u8; IndexHeader::BYTE_SIZE];
            if !ix_file.seek_set(0) || !ix_file.read_exact_ok(&mut raw) {
                return -52;
            }
            let mut ih = IndexHeader::from_bytes(&raw);
            ih.page_count = 2;
            ih.free_page_count = 0;
            ih.free_page_head = 0;
            ih.root_page = 1;
            let ih_bytes = ih.to_bytes();
            if !ix_file.seek_set(0)
                || !ix_file.write_all_ok(&ih_bytes)
                || !ix_file.write_zeros((ih.page_bytes as usize) - ih_bytes.len())
                || !ix_file.write_zeros(ih.page_bytes as usize)
            {
                return -41;
            }
            let _ = ix_file.truncate((ih.page_bytes as i64) * 2);
            ih
        };
        if empty {
            return 0;
        }
        let cnt = self.record_count();
        if cnt <= 0 {
            return 0;
        }
        let rsz = self.record_size() as usize;
        let mut rec_buf = vec![0u8; rsz];
        let desc = self.index_descs[idx].clone();
        let mut builder = BTreeIndex::new(&mut self.index_files[idx], &desc);
        let st = builder.begin_work(Some(&ih));
        if st != 0 {
            return st;
        }
        let df = self.db_file.as_mut().unwrap();
        if !df.seek_set(self.first_rec_off as i64) {
            return -62;
        }
        for r in 0..cnt {
            if !df.read_exact_ok(&mut rec_buf) {
                return -62;
            }
            let kbuf = Self::build_key_from_record(&self.fields, &rec_buf, &desc);
            let st = builder.add_item(&kbuf, r, true);
            if st != 0 {
                return st;
            }
        }
        builder.end_work()
    }

    pub fn seek_current_index(&mut self, key_bytes: &[u8]) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.current_index < 0 || (self.current_index as usize) >= self.index_files.len() {
            return -69;
        }
        let ci = self.current_index as usize;
        if key_bytes.len() as i32 != self.index_descs[ci].key_bytes {
            return -73;
        }
        let mut ix = BTreeIndex::new(&mut self.index_files[ci], &self.index_descs[ci]);
        let (st, found) = ix.find_item(key_bytes, 0);
        if st != 0 {
            return st;
        }
        if found < 0 {
            return -70;
        }
        self.current_rec = found;
        0
    }

    // ---- Encryption (SetPassword / CopyPassword) ----
    pub fn set_password(&mut self, new_pwd: &str) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        if new_pwd == "?" {
            return -80;
        }
        if !self.db_file.as_mut().unwrap().change_password(new_pwd) {
            return -79;
        }
        if let Some(mf) = self.memo_file.as_mut() {
            if !mf.change_password(new_pwd) {
                return -79;
            }
        }

        let empty = new_pwd.is_empty();
        let magic = if empty { EDB_MAGIC } else { EDB_CRYPT_MAGIC };
        let mut md5_buf = [0u8; 36];
        if !empty {
            let h = easy_password_md5(new_pwd.as_bytes());
            md5_buf[..33].copy_from_slice(&h);
        }

        self.header[0] = magic;
        for i in 0..9 {
            self.header[7 + i] = rd_u32(&md5_buf, i * 4);
        }
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(0) || !df.write_all_ok(&magic.to_le_bytes()) {
                return -79;
            }
            if !df.seek_set(28) || !df.write_all_ok(&md5_buf) {
                return -79;
            }
        }
        self.flush();
        0
    }

    pub(super) fn copy_password_codec(&mut self, write_hash: &[u8; 32], write_key: &Rc4Key, enc: bool) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        if !self
            .db_file
            .as_mut()
            .unwrap()
            .change_password_raw(write_hash, write_key)
        {
            return -79;
        }
        if let Some(mf) = self.memo_file.as_mut() {
            if !mf.change_password_raw(write_hash, write_key) {
                return -79;
            }
        }

        let magic = if enc { EDB_CRYPT_MAGIC } else { EDB_MAGIC };
        let mut md5_buf = [0u8; 36];
        if enc {
            md5_buf[..32].copy_from_slice(write_hash);
        }

        self.header[0] = magic;
        for i in 0..9 {
            self.header[7 + i] = rd_u32(&md5_buf, i * 4);
        }
        {
            let df = self.db_file.as_mut().unwrap();
            if !df.seek_set(0) || !df.write_all_ok(&magic.to_le_bytes()) {
                return -79;
            }
            if !df.seek_set(28) || !df.write_all_ok(&md5_buf) {
                return -79;
            }
        }
        self.flush();
        0
    }

    // ---- Multi-User OS Byte-Range Locking ----
    pub(super) fn try_lock_offset(&mut self, off: u64, len: u64) -> Result<(), DbLockError> {
        let df = self.db_file.as_mut().ok_or(DbLockError::Status(-27))?;
        if !self.locked_ranges.contains(&(off, len)) {
            df.file.try_lock_range(off, len).map_err(|err| match err {
                ErrorKind::WouldBlock => DbLockError::Busy,
                _ => DbLockError::Status(-13),
            })?;
            self.locked_ranges.insert((off, len));
        }
        Ok(())
    }

    pub(super) fn unlock_offset(&mut self, off: u64, len: u64) -> i32 {
        let Some(df) = self.db_file.as_mut() else {
            return -27;
        };
        if !self.locked_ranges.contains(&(off, len)) {
            return 0;
        }
        if !df.file.unlock_range(off, len) {
            return -29;
        }
        self.locked_ranges.remove(&(off, len));
        0
    }

    pub(crate) fn unlock(&mut self, target: LockTarget) -> i32 {
        match target.range(self) {
            Ok((off, len)) => self.unlock_offset(off, len),
            Err(err) => err,
        }
    }
    pub fn unlock_all(&mut self) -> i32 {
        if let Some(df) = self.db_file.as_mut() {
            self.locked_ranges
                .retain(|&(off, len)| !df.file.unlock_range(off, len));
        }
        if self.locked_ranges.is_empty() {
            0
        } else {
            -29
        }
    }

    // ---- Internal Helpers ----
    pub(super) fn is_field_indexed(&self, fidx: usize) -> bool {
        self.index_descs.iter().any(|d| {
            (0..d.field_count as usize).any(|k| d.field_indexes[k] == fidx as i32)
        })
    }

    pub(super) fn build_key_from_record(
        fields: &[FieldInf],
        rec_bytes: &[u8],
        desc: &OpenedIndexInf,
    ) -> Vec<u8> {
        let mut out = Vec::with_capacity(desc.key_bytes as usize);
        for k in 0..(desc.field_count as usize) {
            let fi = &fields[desc.field_indexes[k] as usize];
            let fsz = edb_field_size(fi.field_type, fi.width) as usize;
            let off = fi.offset as usize;
            out.extend_from_slice(&rec_bytes[off..off + fsz]);
        }
        out
    }

    pub(super) fn populate_index(
        &mut self,
        ix_file: &mut EdbFile,
        desc: &OpenedIndexInf,
        ih: &IndexHeader,
    ) -> i32 {
        let cnt = self.record_count();
        if cnt <= 0 {
            return 0;
        }
        let rsz = self.record_size() as usize;
        let mut rec_buf = vec![0u8; rsz];
        let mut builder = BTreeIndex::new(ix_file, desc);
        let st = builder.begin_work(Some(ih));
        if st != 0 {
            return st;
        }
        let df = self.db_file.as_mut().unwrap();
        if !df.seek_set(self.first_rec_off as i64) {
            return -62;
        }
        for r in 0..cnt {
            if !df.read_exact_ok(&mut rec_buf) {
                return -62;
            }
            let kbuf = Self::build_key_from_record(&self.fields, &rec_buf, desc);
            let st = builder.add_item(&kbuf, r, true);
            if st != 0 {
                return st;
            }
        }
        builder.end_work()
    }

    pub(super) fn read_opened_index(
        ix: &mut EdbFile,
        expected_ver: u32,
        fields: &[FieldInf],
    ) -> Result<OpenedIndexInf, i32> {
        let mut raw = [0u8; IndexHeader::BYTE_SIZE];
        if !ix.read_exact_ok(&mut raw) {
            return Err(-31);
        }
        let ih = IndexHeader::from_bytes(&raw);
        if ih.magic != ENX_MAGIC
            || ih.page_count < 2
            || ih.free_page_count < 0
            || ih.free_page_count >= ih.page_count
            || ih.free_page_head < 0
            || ih.free_page_head >= ih.page_count
            || ih.root_page < 1
            || ih.root_page >= ih.page_count
            || ih.page_bytes < 512
            || !(1..=80).contains(&ih.key_bytes)
            || !(1..=8).contains(&ih.field_count)
        {
            return Err(-31);
        }
        if ix.length() / (ih.page_bytes as i64) < (ih.page_count as i64) {
            return Err(-49);
        }
        if ih.version != expected_ver {
            return Err(-32);
        }

        let mut out = OpenedIndexInf {
            key_flags: ih.key_flags,
            page_bytes: ih.page_bytes,
            key_bytes: ih.key_bytes,
            capacity: (ih.page_bytes - 8) / (ih.key_bytes + 4),
            half_capacity: 0,
            field_count: 0,
            field_indexes: [0; 8],
            field_types: [0; 8],
        };
        out.half_capacity = out.capacity / 2;

        let mut total = 0i32;
        for i in 0..(ih.field_count as usize) {
            let t = ih.types[i];
            let name_bytes = &ih.names[i];
            if t == 10 || t == 11 || t == 12 || name_bytes[0] == 0 || !name_bytes.contains(&0) {
                return Err(-31);
            }
            let end = name_bytes.iter().position(|&b| b == 0).unwrap_or(name_bytes.len());
            let name = if ih.version <= LEGACY_EDB_VERSION {
                legacy_text(&name_bytes[..end], false).ok_or(-43)?
            } else {
                cstr_slice(name_bytes).to_owned()
            };
            let index = if ih.version >= EDB_VERSION && name.starts_with('#') {
                name[1..].parse::<usize>().ok().filter(|&idx| idx < fields.len())
            } else {
                fields.iter().position(|f| ieq_name(f.name_str(), &name))
            };
            let Some(fidx) = index else { return Err(-43) };
            let fi = &fields[fidx];
            if fi.field_type != if t < 0 { 10 } else { t } {
                return Err(-54);
            }
            let kb = if t < 0 { -t } else { edb_field_fixed_size(t) };
            let fb = edb_field_size(fi.field_type, fi.width);
            if kb <= 0 || kb != fb {
                return Err(-53);
            }
            total += kb;
            out.field_indexes[i] = fidx as i32;
            out.field_types[i] = t;
            out.field_count += 1;
        }
        if total == ih.key_bytes {
            Ok(out)
        } else {
            Err(-31)
        }
    }
}
