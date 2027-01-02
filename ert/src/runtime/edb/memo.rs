use super::*;

// 5. `.EDT` Memo / Blob Store Engine (512B Doubly-Linked Pages)

#[derive(Copy, Clone, Default)]
pub(super) struct MemoHeader {
    pub(super) magic: u32,
    pub(super) version: u32,
    pub(super) timestamp: [u32; 2],
    pub(super) page_count: i32,
    pub(super) free_count: i32,
    pub(super) free_head: i32,
    pub(super) reserved: u32,
}

impl MemoHeader {
    pub(super) fn from_bytes(b: &[u8; 32]) -> Self {
        Self {
            magic: rd_u32(b, 0),
            version: rd_u32(b, 4),
            timestamp: [rd_u32(b, 8), rd_u32(b, 12)],
            page_count: rd_i32(b, 16),
            free_count: rd_i32(b, 20),
            free_head: rd_i32(b, 24),
            reserved: rd_u32(b, 28),
        }
    }

    pub(super) fn to_bytes(self) -> [u8; 32] {
        let mut b = [0u8; 32];
        wr_u32(&mut b, 0, self.magic);
        wr_u32(&mut b, 4, self.version);
        wr_u32(&mut b, 8, self.timestamp[0]);
        wr_u32(&mut b, 12, self.timestamp[1]);
        wr_i32(&mut b, 16, self.page_count);
        wr_i32(&mut b, 20, self.free_count);
        wr_i32(&mut b, 24, self.free_head);
        wr_u32(&mut b, 28, self.reserved);
        b
    }
}

#[derive(Clone)]
pub(super) struct MemoPage {
    pub(super) previous: i32,
    pub(super) next: i32,
    pub(super) bytes: i32,
    pub(super) data: [u8; MEMO_PAYLOAD_CAP],
}

impl Default for MemoPage {
    fn default() -> Self {
        Self {
            previous: 0,
            next: 0,
            bytes: 0,
            data: [0u8; MEMO_PAYLOAD_CAP],
        }
    }
}

impl MemoPage {
    pub(super) fn header_from_bytes(b: &[u8; 12]) -> (i32, i32, i32) {
        (rd_i32(b, 0), rd_i32(b, 4), rd_i32(b, 8))
    }

    pub(super) fn header_to_bytes(&self) -> [u8; 12] {
        let mut b = [0u8; 12];
        wr_i32(&mut b, 0, self.previous);
        wr_i32(&mut b, 4, self.next);
        wr_i32(&mut b, 8, self.bytes);
        b
    }

    pub(super) fn to_bytes(&self) -> [u8; MEMO_PAGE_SIZE] {
        let mut b = [0u8; MEMO_PAGE_SIZE];
        b[..12].copy_from_slice(&self.header_to_bytes());
        b[12..].copy_from_slice(&self.data);
        b
    }

    pub(super) fn from_bytes(b: &[u8; MEMO_PAGE_SIZE]) -> Self {
        let mut pg = Self::default();
        pg.previous = rd_i32(b, 0);
        pg.next = rd_i32(b, 4);
        pg.bytes = rd_i32(b, 8);
        pg.data.copy_from_slice(&b[12..]);
        pg
    }
}

pub(super) struct MemoStore<'a> {
    pub(super) file: &'a mut EdbFile,
}

impl<'a> MemoStore<'a> {
    #[inline]
    pub(super) fn page_offset(page_id: i32) -> i64 {
        (page_id as i64) << 9
    }

    pub(super) fn read_header(&mut self) -> Result<MemoHeader, i32> {
        let mut buf = [0u8; 32];
        if !self.file.seek_set(0) || !self.file.read_exact_ok(&mut buf) {
            return Err(-59);
        }
        Ok(MemoHeader::from_bytes(&buf))
    }

    pub(super) fn write_header(&mut self, hdr: &MemoHeader) -> Result<(), i32> {
        let buf = hdr.to_bytes();
        if !self.file.seek_set(0) || !self.file.write_all_ok(&buf) {
            return Err(-59);
        }
        Ok(())
    }

    pub(super) fn read_page_hdr(&mut self, pos: i32) -> Result<MemoPage, i32> {
        let mut buf = [0u8; 12];
        if !self.file.seek_set(Self::page_offset(pos)) || !self.file.read_exact_ok(&mut buf) {
            return Err(-59);
        }
        let (previous, next, bytes) = MemoPage::header_from_bytes(&buf);
        Ok(MemoPage {
            previous,
            next,
            bytes,
            data: [0u8; MEMO_PAYLOAD_CAP],
        })
    }

    pub(super) fn write_page_hdr(&mut self, pos: i32, pg: &MemoPage) -> Result<(), i32> {
        let buf = pg.header_to_bytes();
        if !self.file.seek_set(Self::page_offset(pos)) || !self.file.write_all_ok(&buf) {
            return Err(-59);
        }
        Ok(())
    }

    pub(super) fn write_page_full(&mut self, pos: i32, pg: &MemoPage) -> Result<(), i32> {
        let buf = pg.to_bytes();
        if !self.file.seek_set(Self::page_offset(pos)) || !self.file.write_all_ok(&buf) {
            return Err(-59);
        }
        Ok(())
    }

    pub(super) fn read_data(&mut self, position: i32, out: &mut Vec<u8>) -> i32 {
        out.clear();
        if position == 0 {
            return 0;
        }
        let mut cur = position;
        let mut guard = 0u32;
        let mut raw = [0u8; MEMO_PAGE_SIZE];
        while cur > 0 {
            guard += 1;
            if guard > 1_000_000 {
                return -59;
            }
            if !self.file.seek_set(Self::page_offset(cur)) || !self.file.read_exact_ok(&mut raw) {
                return -59;
            }
            let pg = MemoPage::from_bytes(&raw);
            if pg.bytes < 0 || pg.bytes as usize > MEMO_PAYLOAD_CAP {
                return -59;
            }
            if pg.bytes > 0 {
                out.extend_from_slice(&pg.data[..pg.bytes as usize]);
            }
            cur = pg.next;
        }
        0
    }

    pub(super) fn remove_data(&mut self, position: i32) -> i32 {
        if position == 0 {
            0
        } else {
            self.write_data(&[], position).err().unwrap_or(0)
        }
    }

    pub(super) fn write_data(&mut self, data: &[u8], mut old_pos: i32) -> Result<i32, i32> {
        let mut new_pos = 0i32;
        let mut hdr_opt: Option<MemoHeader> = None;

        let mut cur_pg = MemoPage::default();
        let mut prev = 0i32;
        let mut offset = 0usize;

        while offset < data.len() {
            let pos = if old_pos == 0 {
                let hdr = match hdr_opt.as_mut() {
                    Some(h) => h,
                    None => hdr_opt.insert(self.read_header()?),
                };
                if hdr.free_count <= 0 {
                    let p = hdr.page_count;
                    hdr.page_count += 1;
                    p
                } else {
                    let p = hdr.free_head;
                    let fp = self.read_page_hdr(p)?;
                    hdr.free_head = fp.next;
                    hdr.free_count -= 1;
                    p
                }
            } else {
                let p = old_pos;
                let op = self.read_page_hdr(p)?;
                old_pos = op.next;
                p
            };

            if new_pos == 0 {
                new_pos = pos;
            }
            if prev != 0 {
                cur_pg.next = pos;
                self.write_page_full(prev, &cur_pg)?;
            }

            cur_pg = MemoPage::default();
            cur_pg.previous = prev;
            let chunk = (data.len() - offset).min(MEMO_PAYLOAD_CAP);
            cur_pg.bytes = chunk as i32;
            cur_pg.data[..chunk].copy_from_slice(&data[offset..offset + chunk]);
            offset += chunk;
            prev = pos;
        }
        if prev != 0 {
            self.write_page_full(prev, &cur_pg)?;
        }

        // Recycle remaining pages from old chain
        if old_pos != 0 {
            let hdr = match hdr_opt.as_mut() {
                Some(h) => h,
                None => hdr_opt.insert(self.read_header()?),
            };
            let mut removed = 0i32;
            let mut reached_end = false;
            let mut pos = old_pos;
            while pos != 0 {
                if pos == hdr.page_count - 1 {
                    reached_end = true;
                }
                let mut pg = self.read_page_hdr(pos)?;
                pg.bytes = 0;
                if removed == 0 {
                    pg.previous = 0;
                }
                let nxt = pg.next;
                if nxt == 0 && hdr.free_head != 0 {
                    pg.next = hdr.free_head;
                    let mut fh = self.read_page_hdr(hdr.free_head)?;
                    fh.previous = pos;
                    self.write_page_hdr(hdr.free_head, &fh)?;
                }
                self.write_page_full(pos, &pg)?;
                removed += 1;
                pos = nxt;
            }
            hdr.free_head = old_pos;
            hdr.free_count += removed;

            if reached_end {
                let mut last = hdr.page_count - 1;
                while last > 0 {
                    let pg = self.read_page_hdr(last)?;
                    if pg.bytes > 0 {
                        break;
                    }
                    let mut p_free = pg.previous;
                    if last == hdr.free_head {
                        hdr.free_head = pg.next;
                        p_free = 0;
                    } else if p_free != 0 {
                        let mut prec = self.read_page_hdr(p_free)?;
                        prec.next = pg.next;
                        self.write_page_hdr(p_free, &prec)?;
                    }
                    if pg.next != 0 {
                        let mut foll = self.read_page_hdr(pg.next)?;
                        foll.previous = p_free;
                        self.write_page_hdr(pg.next, &foll)?;
                    }
                    if hdr.free_count > 0 {
                        hdr.free_count -= 1;
                    }
                    last -= 1;
                }
                if hdr.page_count != last + 1 {
                    hdr.page_count = last + 1;
                    let _ = self.file.truncate(Self::page_offset(hdr.page_count));
                }
            }
        }

        if let Some(hdr) = hdr_opt {
            self.write_header(&hdr)?;
        }
        Ok(new_pos)
    }

    pub(super) fn append_data(&mut self, data: &[u8], old_pos: i32) -> Result<i32, i32> {
        if old_pos == 0 {
            return self.write_data(data, 0);
        }
        if data.is_empty() {
            return Ok(old_pos);
        }

        let mut tail = old_pos;
        let mut pg;
        loop {
            pg = self.read_page_hdr(tail)?;
            if pg.next == 0 {
                break;
            }
            tail = pg.next;
        }
        if pg.bytes < 0 || pg.bytes as usize > MEMO_PAYLOAD_CAP {
            return Err(-59);
        }

        let mut offset = 0usize;
        if (pg.bytes as usize) < MEMO_PAYLOAD_CAP {
            let room = MEMO_PAYLOAD_CAP - (pg.bytes as usize);
            let take = data.len().min(room);
            let write_off =
                Self::page_offset(tail) + (MEMO_PAGE_HEADER_SIZE as i64) + (pg.bytes as i64);
            if !self.file.seek_set(write_off) || !self.file.write_all_ok(&data[..take]) {
                return Err(-59);
            }
            offset += take;
            pg.bytes += take as i32;
        }
        if offset == data.len() {
            self.write_page_hdr(tail, &pg)?;
            return Ok(old_pos);
        }

        let mut hdr = self.read_header()?;
        let mut write_full = false;
        while offset < data.len() {
            let pos = if hdr.free_count <= 0 {
                let p = hdr.page_count;
                hdr.page_count += 1;
                p
            } else {
                let p = hdr.free_head;
                let fp = self.read_page_hdr(p)?;
                hdr.free_head = fp.next;
                hdr.free_count -= 1;
                p
            };
            pg.next = pos;
            if write_full {
                self.write_page_full(tail, &pg)?;
            } else {
                self.write_page_hdr(tail, &pg)?;
            }

            pg = MemoPage::default();
            pg.previous = tail;
            let chunk = (data.len() - offset).min(MEMO_PAYLOAD_CAP);
            pg.bytes = chunk as i32;
            pg.data[..chunk].copy_from_slice(&data[offset..offset + chunk]);
            offset += chunk;
            tail = pos;
            write_full = true;
        }
        if write_full {
            self.write_page_full(tail, &pg)?;
        } else {
            self.write_page_hdr(tail, &pg)?;
        }
        self.write_header(&hdr)?;
        Ok(old_pos)
    }
}
