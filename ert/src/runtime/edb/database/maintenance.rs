use super::super::*;
use super::Database;

impl Database {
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
                let Some(df) = self.db_file.as_mut() else {
                    return -27;
                };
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
                    let Some(df) = self.db_file.as_mut() else {
                        return -27;
                    };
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
                let Some(df) = self.db_file.as_mut() else {
                    return -27;
                };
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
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
        let Some(df) = self.db_file.as_mut() else {
            return -27;
        };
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
        let Some(df) = self.db_file.as_mut() else {
            return -27;
        };
        if !df.change_password(new_pwd) {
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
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

    pub(in crate::runtime::edb) fn copy_password_codec(&mut self, write_hash: &[u8; 32], write_key: &Rc4Key, enc: bool) -> i32 {
        if self.db_file.is_none() {
            return -27;
        }
        if self.read_only {
            return -74;
        }
        let Some(df) = self.db_file.as_mut() else {
            return -27;
        };
        if !df.change_password_raw(write_hash, write_key) {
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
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
    #[cfg_attr(feature = "win32-provider", allow(dead_code))]
    pub(in crate::runtime::edb) fn try_lock_offset(&mut self, off: u64, len: u64) -> Result<(), DbLockError> {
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

    #[cfg_attr(feature = "win32-provider", allow(dead_code))]
    pub(in crate::runtime::edb) fn unlock_offset(&mut self, off: u64, len: u64) -> i32 {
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

    #[cfg_attr(feature = "win32-provider", allow(dead_code))]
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
    pub(in crate::runtime::edb) fn is_field_indexed(&self, fidx: usize) -> bool {
        self.index_descs.iter().any(|d| {
            (0..d.field_count as usize).any(|k| d.field_indexes[k] == fidx as i32)
        })
    }

    pub(in crate::runtime::edb) fn build_key_from_record(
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

    pub(in crate::runtime::edb) fn populate_index(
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
        let Some(df) = self.db_file.as_mut() else {
            return -27;
        };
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

    pub(in crate::runtime::edb) fn read_opened_index(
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
