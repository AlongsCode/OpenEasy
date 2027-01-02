use super::super::*;
use super::Database;

impl Database {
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

    pub(in crate::runtime::edb) fn field_file_offset(&self, rec: i32, fidx: Option<usize>) -> i64 {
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
        let Some(df) = self.db_file.as_mut() else {
            return Err(-27);
        };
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
        let Some(df) = self.db_file.as_mut() else {
            return -27;
        };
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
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
            let Some(df) = self.db_file.as_mut() else {
                return Err(-27);
            };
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
                let Some(df) = self.db_file.as_mut() else {
                    return -27;
                };
                if !df.seek_set(foff) || !df.read_exact_ok(&mut old_raw) {
                    return -46;
                }
            }
            let old_pos = i32::from_le_bytes(old_raw);
            let Some(mf) = self.memo_file.as_mut() else {
                return -46;
            };
            let mut ms = MemoStore { file: mf };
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
            if !df.seek_set(rec_off) || !df.read_exact_ok(&mut old_rec) {
                return -46;
            }
            if old_rec[f_offset..f_offset + prepared.len()] == prepared[..] {
                return 0;
            }
        }

        {
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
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
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
            if !df.seek_set(foff) || !df.read_exact_ok(&mut old_raw) {
                return -46;
            }
        }
        let old_pos = i32::from_le_bytes(old_raw);
        let new_pos = {
            let Some(mf) = self.memo_file.as_mut() else {
                return -46;
            };
            let mut ms = MemoStore { file: mf };
            match ms.append_data(data, old_pos) {
                Ok(p) => p,
                Err(e) => return e,
            }
        };
        if new_pos != old_pos {
            let Some(df) = self.db_file.as_mut() else {
                return -27;
            };
            if !df.seek_set(foff) || !df.write_all_ok(&new_pos.to_le_bytes()) {
                return -47;
            }
        }
        0
    }

}
