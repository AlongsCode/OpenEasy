use super::*;

// 6. `.ENX` B+ Tree Index Engine (224B Header, 18-Page Write-Back Cache)

#[derive(Clone, PartialEq, Eq)]
pub(super) struct IndexHeader {
    pub(super) magic: u32,
    pub(super) version: u32,
    pub(super) reserved: [u32; 2],
    pub(super) key_flags: [u32; 2],
    pub(super) page_count: i32,
    pub(super) free_page_count: i32,
    pub(super) free_page_head: i32,
    pub(super) root_page: i32,
    pub(super) page_bytes: i32,
    pub(super) key_bytes: i32,
    pub(super) field_count: i32,
    pub(super) names: [[u8; 17]; 8],
    pub(super) types: [i32; 8],
    pub(super) trailing: u32,
}

impl Default for IndexHeader {
    fn default() -> Self {
        Self {
            magic: ENX_MAGIC,
            version: EDB_VERSION,
            reserved: [0; 2],
            key_flags: [0; 2],
            page_count: 0,
            free_page_count: 0,
            free_page_head: 0,
            root_page: 0,
            page_bytes: 0,
            key_bytes: 0,
            field_count: 0,
            names: [[0u8; 17]; 8],
            types: [0; 8],
            trailing: 0,
        }
    }
}

impl IndexHeader {
    pub(super) const BYTE_SIZE: usize = 224;

    pub(super) fn from_bytes(b: &[u8; 224]) -> Self {
        let mut h = Self::default();
        h.magic = rd_u32(b, 0);
        h.version = rd_u32(b, 4);
        h.reserved[0] = rd_u32(b, 8);
        h.reserved[1] = rd_u32(b, 12);
        h.key_flags[0] = rd_u32(b, 16);
        h.key_flags[1] = rd_u32(b, 20);
        h.page_count = rd_i32(b, 24);
        h.free_page_count = rd_i32(b, 28);
        h.free_page_head = rd_i32(b, 32);
        h.root_page = rd_i32(b, 36);
        h.page_bytes = rd_i32(b, 40);
        h.key_bytes = rd_i32(b, 44);
        h.field_count = rd_i32(b, 48);
        for i in 0..8 {
            h.names[i].copy_from_slice(&b[52 + i * 17..52 + (i + 1) * 17]);
        }
        // 52 + 136 = 188
        for i in 0..8 {
            h.types[i] = rd_i32(b, 188 + i * 4);
        }
        h.trailing = rd_u32(b, 220);
        h
    }

    pub(super) fn to_bytes(&self) -> [u8; 224] {
        let mut b = [0u8; 224];
        wr_u32(&mut b, 0, self.magic);
        wr_u32(&mut b, 4, self.version);
        wr_u32(&mut b, 8, self.reserved[0]);
        wr_u32(&mut b, 12, self.reserved[1]);
        wr_u32(&mut b, 16, self.key_flags[0]);
        wr_u32(&mut b, 20, self.key_flags[1]);
        wr_i32(&mut b, 24, self.page_count);
        wr_i32(&mut b, 28, self.free_page_count);
        wr_i32(&mut b, 32, self.free_page_head);
        wr_i32(&mut b, 36, self.root_page);
        wr_i32(&mut b, 40, self.page_bytes);
        wr_i32(&mut b, 44, self.key_bytes);
        wr_i32(&mut b, 48, self.field_count);
        for i in 0..8 {
            b[52 + i * 17..52 + (i + 1) * 17].copy_from_slice(&self.names[i]);
        }
        for i in 0..8 {
            wr_i32(&mut b, 188 + i * 4, self.types[i]);
        }
        wr_u32(&mut b, 220, self.trailing);
        b
    }
}

// Long UTF-8 names do not fit in the fixed legacy ENX name slots.
pub(super) fn index_field_name(name: &str, field_index: usize) -> [u8; 17] {
    let mut bytes = [0u8; 17];
    let encoded;
    let name = if name.len() < bytes.len() {
        name.as_bytes()
    } else {
        encoded = format!("#{field_index}");
        encoded.as_bytes()
    };
    bytes[..name.len()].copy_from_slice(name);
    bytes
}

#[derive(Clone, Default)]
pub struct OpenedIndexInf {
    pub key_flags: [u32; 2],
    pub page_bytes: i32,
    pub key_bytes: i32,
    pub capacity: i32,
    pub half_capacity: i32,
    pub field_count: i32,
    pub field_indexes: [i32; 8],
    pub field_types: [i32; 8],
}

#[derive(Copy, Clone, Default)]
pub(super) struct NodeFrame {
    pub(super) page: i32,
    pub(super) item_count: i32,
    pub(super) item: i32,
}

#[derive(Clone)]
pub(super) struct SplitInf {
    pub(super) left_page: i32,
    pub(super) right_page: i32,
    pub(super) key: [u8; 80],
}

impl Default for SplitInf {
    fn default() -> Self {
        Self {
            left_page: 0,
            right_page: 0,
            key: [0u8; 80],
        }
    }
}

pub(super) struct BTreeIndex<'a> {
    pub(super) file: &'a mut EdbFile,
    pub(super) desc: &'a OpenedIndexInf,
    pub(super) work_depth: i32,
    pub(super) header_loaded: bool,
    pub(super) header: IndexHeader,
    pub(super) saved_header: IndexHeader,
    pub(super) cached_count: usize,
    pub(super) cached_pages: [i32; 18],
    pub(super) dirty: [bool; 18],
    pub(super) cache_buf: Vec<u8>,
    pub(super) path: Vec<NodeFrame>,
}

impl<'a> BTreeIndex<'a> {
    pub(super) fn new(file: &'a mut EdbFile, desc: &'a OpenedIndexInf) -> Self {
        Self {
            file,
            desc,
            work_depth: 0,
            header_loaded: false,
            header: IndexHeader::default(),
            saved_header: IndexHeader::default(),
            cached_count: 0,
            cached_pages: [0; 18],
            dirty: [false; 18],
            cache_buf: Vec::new(),
            path: Vec::new(),
        }
    }

    pub(super) fn compare_item(a: &[u8], b: &[u8], desc: &OpenedIndexInf) -> i32 {
        let mut off = 0usize;
        for i in 0..(desc.field_count as usize) {
            let t = desc.field_types[i];
            let sz: usize;
            let cmp = match t {
                1 => {
                    sz = 1;
                    a[off].cmp(&b[off])
                }
                2 => {
                    sz = 2;
                    rd_i16(a, off).cmp(&rd_i16(b, off))
                }
                3 => {
                    sz = 4;
                    rd_i32(a, off).cmp(&rd_i32(b, off))
                }
                4 => {
                    sz = 8;
                    let va = i64::from_le_bytes(a[off..off + 8].try_into().unwrap());
                    let vb = i64::from_le_bytes(b[off..off + 8].try_into().unwrap());
                    va.cmp(&vb)
                }
                5 => {
                    sz = 4;
                    let va = f32::from_le_bytes(a[off..off + 4].try_into().unwrap());
                    let vb = f32::from_le_bytes(b[off..off + 4].try_into().unwrap());
                    if va > vb {
                        Ordering::Greater
                    } else if va < vb {
                        Ordering::Less
                    } else {
                        Ordering::Equal
                    }
                }
                6 => {
                    sz = 8;
                    let va = rd_f64(a, off);
                    let vb = rd_f64(b, off);
                    if va > vb {
                        Ordering::Greater
                    } else if va < vb {
                        Ordering::Less
                    } else {
                        Ordering::Equal
                    }
                }
                7 => {
                    sz = 1;
                    (a[off] != 0).cmp(&(b[off] != 0))
                }
                8 => {
                    sz = 8;
                    let la = datetime::ole_to_linear(rd_f64(a, off));
                    let lb = datetime::ole_to_linear(rd_f64(b, off));
                    if la > lb {
                        Ordering::Greater
                    } else if la < lb {
                        Ordering::Less
                    } else {
                        Ordering::Equal
                    }
                }
                9 => {
                    sz = 4;
                    rd_u32(a, off).cmp(&rd_u32(b, off))
                }
                _ => {
                    sz = (-t) as usize;
                    let mut ord = Ordering::Equal;
                    for k in 0..sz {
                        let ca = a[off + k];
                        let cb = b[off + k];
                        if ca != cb {
                            ord = ca.cmp(&cb);
                            break;
                        }
                        if ca == 0 {
                            break;
                        }
                    }
                    ord
                }
            };
            match cmp {
                Ordering::Greater => return 1,
                Ordering::Less => return -1,
                Ordering::Equal => off += sz,
            }
        }
        0
    }

    pub(super) fn convert_key(key: &[u8], desc: &OpenedIndexInf) -> Option<Vec<u8>> {
        let flags = desc.key_flags[1];
        if (flags & 3) == 0 {
            return Some(key.to_vec());
        }
        let has_text = (0..desc.field_count as usize).any(|i| desc.field_types[i] < 0);
        if !has_text {
            return Some(key.to_vec());
        }

        let mut out = Vec::with_capacity(desc.key_bytes as usize);
        let mut p = 0usize;
        for i in 0..(desc.field_count as usize) {
            let t = desc.field_types[i];
            if t >= 0 {
                let sz = edb_field_fixed_size(t);
                if sz < 0 {
                    return None;
                }
                let s = sz as usize;
                out.extend_from_slice(&key[p..p + s]);
                p += s;
                continue;
            }
            let width = (-t) as usize;
            let start = out.len();
            out.resize(start + width, 0);
            let mut wi = 0usize;
            let mut ri = 0usize;
            while ri < width && wi < width {
                let mut c = key[p + ri];
                if c == 0 {
                    break;
                }
                if (flags & 2) != 0 {
                    if c == b' ' {
                        ri += 1;
                        continue;
                    }
                    if c == 0xE3 && ri + 2 < width && key[p + ri + 1] == 0x80 && key[p + ri + 2] == 0x80 {
                        ri += 3;
                        continue;
                    }
                }
                if (flags & 1) != 0 && c.is_ascii_lowercase() {
                    c -= b'a' - b'A';
                }
                out[start + wi] = c;
                wi += 1;
                ri += 1;
            }
            p += width;
        }
        Some(out)
    }

    #[inline]
    pub(super) fn item_begin_off(&self, idx: i32) -> usize {
        4 + (idx as usize) * ((self.desc.key_bytes as usize) + 4)
    }

    #[inline]
    pub(super) fn item_data_off(&self, idx: i32) -> usize {
        self.item_begin_off(idx) + 4
    }

    #[inline]
    pub(super) fn left_int(&self, data: &[u8], idx: i32) -> i32 {
        rd_i32(data, self.item_begin_off(idx))
    }

    pub(super) fn begin_work(&mut self, initial: Option<&IndexHeader>) -> i32 {
        self.work_depth += 1;
        if self.header_loaded {
            return 0;
        }
        if let Some(ih) = initial {
            self.header = ih.clone();
        } else {
            let mut buf = [0u8; IndexHeader::BYTE_SIZE];
            if !self.file.seek_set(0) || !self.file.read_exact_ok(&mut buf) {
                return -52;
            }
            self.header = IndexHeader::from_bytes(&buf);
        }
        self.saved_header = self.header.clone();
        self.header_loaded = true;
        0
    }

    pub(super) fn end_work(&mut self) -> i32 {
        let mut st = 0;
        if self.header_loaded && self.header != self.saved_header {
            let buf = self.header.to_bytes();
            if !self.file.seek_set(0) || !self.file.write_all_ok(&buf) {
                st = -52;
            } else {
                self.saved_header = self.header.clone();
            }
        }
        if self.work_depth == 1 {
            let pb = self.desc.page_bytes as usize;
            for i in 0..self.cached_count {
                if self.dirty[i] {
                    let off = (self.cached_pages[i] as i64) * (pb as i64);
                    if !self.file.seek_set(off)
                        || !self.file.write_all_ok(&self.cache_buf[i * pb..(i + 1) * pb])
                    {
                        st = -52;
                    }
                    self.dirty[i] = false;
                }
            }
        }
        if self.work_depth > 0 {
            self.work_depth -= 1;
        }
        st
    }

    pub(super) fn evict_cache_if_full(&mut self) -> i32 {
        if self.cached_count < 18 {
            return 0;
        }
        let pb = self.desc.page_bytes as usize;
        const EVICT: usize = 3;
        for i in 0..EVICT {
            if self.dirty[i] {
                let off = (self.cached_pages[i] as i64) * (pb as i64);
                if !self.file.seek_set(off)
                    || !self.file.write_all_ok(&self.cache_buf[i * pb..(i + 1) * pb])
                {
                    return -52;
                }
            }
        }
        let rem = self.cached_count - EVICT;
        for i in 0..rem {
            self.cached_pages[i] = self.cached_pages[i + EVICT];
            self.dirty[i] = self.dirty[i + EVICT];
        }
        self.cache_buf.drain(0..EVICT * pb);
        self.cached_count = rem;
        0
    }

    pub(super) fn find_cached(&self, page: i32) -> Option<usize> {
        (0..self.cached_count).find(|&i| self.cached_pages[i] == page)
    }

    pub(super) fn read_node(&mut self, page: i32, data: &mut [u8]) -> i32 {
        let pb = self.desc.page_bytes as usize;
        if let Some(slot) = self.find_cached(page) {
            data[..pb].copy_from_slice(&self.cache_buf[slot * pb..(slot + 1) * pb]);
            return 0;
        }
        let off = (page as i64) * (pb as i64);
        if !self.file.seek_set(off) || !self.file.read_exact_ok(&mut data[..pb]) {
            return -52;
        }
        let st = self.evict_cache_if_full();
        if st != 0 {
            return st;
        }
        self.cache_buf.extend_from_slice(&data[..pb]);
        self.cached_pages[self.cached_count] = page;
        self.dirty[self.cached_count] = false;
        self.cached_count += 1;
        0
    }

    pub(super) fn write_node(&mut self, page: i32, data: &[u8]) -> i32 {
        let pb = self.desc.page_bytes as usize;
        if let Some(slot) = self.find_cached(page) {
            self.dirty[slot] = true;
            self.cache_buf[slot * pb..(slot + 1) * pb].copy_from_slice(&data[..pb]);
            return 0;
        }
        let st = self.evict_cache_if_full();
        if st != 0 {
            return st;
        }
        self.cache_buf.extend_from_slice(&data[..pb]);
        self.cached_pages[self.cached_count] = page;
        self.dirty[self.cached_count] = true;
        self.cached_count += 1;
        0
    }

    pub(super) fn new_node(&mut self, scratch: &mut [u8]) -> Result<i32, i32> {
        if self.header.free_page_count <= 0 {
            let p = self.header.page_count;
            self.header.page_count += 1;
            return Ok(p);
        }
        let st = self.read_node(self.header.free_page_head, scratch);
        if st != 0 {
            return Err(st);
        }
        let p = self.header.free_page_head;
        self.header.free_page_head = rd_i32(scratch, 8);
        self.header.free_page_count -= 1;
        Ok(p)
    }

    pub(super) fn remove_node(&mut self, page: i32, data: &mut [u8]) -> i32 {
        let pb = self.desc.page_bytes as usize;
        if page != self.header.page_count - 1 {
            if self.header.free_page_count > 0 {
                let st = self.read_node(self.header.free_page_head, data);
                if st != 0 {
                    return st;
                }
                wr_i32(data, 4, page);
                let st = self.write_node(self.header.free_page_head, data);
                if st != 0 {
                    return st;
                }
            }
            data[..pb].fill(0);
            wr_i32(data, 0, 2);
            wr_i32(data, 8, self.header.free_page_head);
            let st = self.write_node(page, data);
            if st == 0 {
                self.header.free_page_head = page;
                self.header.free_page_count += 1;
            }
            return st;
        }

        let mut last = page - 1;
        while last > 1 {
            let st = self.read_node(last, data);
            if st != 0 {
                return st;
            }
            if (data[0] & 2) == 0 {
                break;
            }
            let mut newer = rd_i32(data, 4);
            let older = rd_i32(data, 8);
            if last == self.header.free_page_head {
                self.header.free_page_head = older;
                newer = 0;
            } else if newer != 0 {
                let st = self.read_node(newer, data);
                if st != 0 {
                    return st;
                }
                wr_i32(data, 8, older);
                let st = self.write_node(newer, data);
                if st != 0 {
                    return st;
                }
            }
            if older != 0 {
                let st = self.read_node(older, data);
                if st != 0 {
                    return st;
                }
                wr_i32(data, 4, newer);
                let st = self.write_node(older, data);
                if st != 0 {
                    return st;
                }
            }
            if self.header.free_page_count > 0 {
                self.header.free_page_count -= 1;
            }
            last -= 1;
        }
        self.header.page_count = last + 1;
        let mut s = self.cached_count;
        while s > 0 {
            s -= 1;
            if self.cached_pages[s] < self.header.page_count {
                continue;
            }
            for k in s..self.cached_count - 1 {
                self.cached_pages[k] = self.cached_pages[k + 1];
                self.dirty[k] = self.dirty[k + 1];
            }
            self.cache_buf.drain(s * pb..(s + 1) * pb);
            self.cached_count -= 1;
        }
        if self
            .file
            .truncate((self.header.page_count as i64) * (pb as i64))
        {
            0
        } else {
            -52
        }
    }

    pub(super) fn push_node(&mut self, page: i32, data: &mut [u8]) -> i32 {
        let st = self.read_node(page, data);
        if st != 0 {
            return st;
        }
        self.path.push(NodeFrame {
            page,
            item_count: rd_i16(data, 2) as i32,
            item: 0,
        });
        0
    }

    pub(super) fn find_internal(&mut self, key: &[u8], out_rec: &mut i32, data: &mut [u8]) -> i32 {
        *out_rec = -1;
        self.path.clear();
        let mut page = self.header.root_page;
        loop {
            let st = self.push_node(page, data);
            if st != 0 {
                return st;
            }
            let cnt = self.path.last().unwrap().item_count;
            if (data[0] & 1) == 0 {
                let mut item = 0;
                while item < cnt {
                    let off = self.item_data_off(item);
                    let ord = Self::compare_item(&data[off..], key, self.desc);
                    if ord >= 0 {
                        if ord == 0 {
                            *out_rec = self.left_int(data, item);
                        }
                        break;
                    }
                    item += 1;
                }
                self.path.last_mut().unwrap().item = item;
                return 0;
            }
            if cnt == 0
                || Self::compare_item(key, &data[self.item_data_off(cnt - 1)..], self.desc) > 0
            {
                self.path.last_mut().unwrap().item = cnt;
                page = self.left_int(data, cnt);
                continue;
            }
            for item in 0..cnt {
                if Self::compare_item(key, &data[self.item_data_off(item)..], self.desc) <= 0 {
                    self.path.last_mut().unwrap().item = item;
                    page = self.left_int(data, item);
                    break;
                }
            }
        }
    }

    pub(super) fn get_next_key(&mut self, data: &mut [u8]) -> i32 {
        if self.path.is_empty() {
            return -57;
        }
        {
            let last = self.path.last_mut().unwrap();
            if last.item < last.item_count - 1 {
                last.item += 1;
                return 0;
            }
            if last.page == self.header.root_page {
                return -57;
            }
        }
        let mut idx = self.path.len() - 2;
        while idx > 0 && self.path[idx].item >= self.path[idx].item_count {
            idx -= 1;
        }
        if idx == 0 && self.path[0].item >= self.path[0].item_count {
            return -57;
        }

        self.path.truncate(idx + 1);
        self.path.last_mut().unwrap().item += 1;
        let top_page = self.path.last().unwrap().page;
        let mut st = self.read_node(top_page, data);
        while st == 0 && (data[0] & 1) != 0 {
            let item = self.path.last().unwrap().item;
            let child = self.left_int(data, item);
            st = self.push_node(child, data);
            if st == 0 {
                self.path.last_mut().unwrap().item = 0;
            }
        }
        st
    }

    pub(super) fn insert_into_leaf(
        &mut self,
        page: i32,
        item: i32,
        key: &[u8],
        rec: i32,
        data: &mut [u8],
    ) -> i32 {
        let cnt = rd_i16(data, 2) as i32;
        let kb = self.desc.key_bytes as usize;
        let stride = kb + 4;
        let entry_off = self.item_begin_off(item);
        if item < cnt {
            let move_len = ((cnt - item) as usize) * stride;
            data.copy_within(entry_off..entry_off + move_len, entry_off + stride);
        }
        wr_i32(data, entry_off, rec);
        data[entry_off + 4..entry_off + 4 + kb].copy_from_slice(&key[..kb]);
        wr_i16(data, 0, 0);
        wr_i16(data, 2, (cnt + 1) as i16);
        self.write_node(page, data)
    }

    pub(super) fn insert_into_tree(&mut self, page: i32, item: i32, sp: &SplitInf) -> i32 {
        let mut buf = vec![0u8; self.desc.page_bytes as usize];
        let st = self.read_node(page, &mut buf);
        if st != 0 {
            return st;
        }
        let cnt = rd_i16(&buf, 2) as i32;
        let kb = self.desc.key_bytes as usize;
        let stride = kb + 4;
        let k_off = self.item_data_off(item);
        if item < cnt {
            let move_len = ((cnt - item) as usize) * stride;
            buf.copy_within(k_off..k_off + move_len, k_off + stride);
        }
        buf[k_off..k_off + kb].copy_from_slice(&sp.key[..kb]);
        wr_i32(&mut buf, k_off + kb, sp.right_page);
        wr_i16(&mut buf, 0, 1);
        wr_i16(&mut buf, 2, (cnt + 1) as i16);
        self.write_node(page, &buf)
    }

    pub(super) fn split_leaf(
        &mut self,
        sp: &mut SplitInf,
        left: &mut [u8],
        item: i32,
        key: &[u8],
        rec: i32,
        right: &mut [u8],
    ) -> i32 {
        let cnt = rd_i16(left, 2) as i32;
        let kb = self.desc.key_bytes as usize;
        let stride = kb + 4;
        let entry_off = self.item_begin_off(item);
        if item < cnt {
            let move_len = ((cnt - item) as usize) * stride;
            left.copy_within(entry_off..entry_off + move_len, entry_off + stride);
        }
        wr_i32(left, entry_off, rec);
        left[entry_off + 4..entry_off + 4 + kb].copy_from_slice(&key[..kb]);

        let lcnt = self.desc.half_capacity;
        let rcnt = cnt + 1 - lcnt;
        let moved_off = self.item_begin_off(lcnt);
        let mbytes = (rcnt as usize) * stride;
        let pb = self.desc.page_bytes as usize;
        right[..pb].fill(0);
        right[4..4 + mbytes].copy_from_slice(&left[moved_off..moved_off + mbytes]);
        left[moved_off..moved_off + mbytes].fill(0);
        wr_i16(left, 0, 0);
        wr_i16(left, 2, lcnt as i16);
        wr_i16(right, 0, 0);
        wr_i16(right, 2, rcnt as i16);
        let sep_off = self.item_data_off(lcnt - 1);
        sp.key[..kb].copy_from_slice(&left[sep_off..sep_off + kb]);

        let st = self.write_node(sp.left_page, left);
        if st != 0 {
            st
        } else {
            self.write_node(sp.right_page, right)
        }
    }

    pub(super) fn split_tree(
        &mut self,
        sp: &mut SplitInf,
        item: i32,
        child: &SplitInf,
        left: &mut [u8],
        right: &mut [u8],
    ) -> i32 {
        let st = self.read_node(sp.left_page, left);
        if st != 0 {
            return st;
        }
        let cnt = rd_i16(left, 2) as i32;
        let kb = self.desc.key_bytes as usize;
        let stride = kb + 4;
        let entry_off = self.item_data_off(item);
        if item < cnt {
            let move_len = ((cnt - item) as usize) * stride;
            left.copy_within(entry_off..entry_off + move_len, entry_off + stride);
        }
        left[entry_off..entry_off + kb].copy_from_slice(&child.key[..kb]);
        wr_i32(left, entry_off + kb, child.right_page);

        let lcnt = self.desc.half_capacity;
        let rcnt = cnt - lcnt;
        let sep_off = self.item_data_off(lcnt);
        sp.key[..kb].copy_from_slice(&left[sep_off..sep_off + kb]);
        let moved_off = self.item_begin_off(lcnt + 1);
        let mbytes = (rcnt as usize) * stride + 4;
        let pb = self.desc.page_bytes as usize;
        right[..pb].fill(0);
        right[4..4 + mbytes].copy_from_slice(&left[moved_off..moved_off + mbytes]);
        left[sep_off..sep_off + kb + mbytes].fill(0);
        wr_i16(left, 0, 1);
        wr_i16(left, 2, lcnt as i16);
        wr_i16(right, 0, 1);
        wr_i16(right, 2, rcnt as i16);

        let st = self.write_node(sp.left_page, left);
        if st != 0 {
            st
        } else {
            self.write_node(sp.right_page, right)
        }
    }

    pub(super) fn add_internal(&mut self, key: &[u8], rec: i32) -> i32 {
        let scratch_sz = (self.desc.page_bytes + self.desc.key_bytes + 4) as usize;
        let mut left = vec![0u8; scratch_sz];
        let mut existing = -1;
        let mut st = self.find_internal(key, &mut existing, &mut left);
        if st != 0 {
            return st;
        }

        if existing != -1 && rec >= existing {
            if rec == existing {
                return 0;
            }
            loop {
                st = self.get_next_key(&mut left);
                if st == -57 {
                    self.path.last_mut().unwrap().item += 1;
                    break;
                }
                if st != 0 {
                    return st;
                }
                let it = self.path.last().unwrap().item;
                existing = self.left_int(&left, it);
                if rec == existing {
                    return 0;
                }
                let off = self.item_data_off(it);
                if Self::compare_item(key, &left[off..], self.desc) != 0 || rec < existing {
                    break;
                }
            }
        }

        let leaf = *self.path.last().unwrap();
        if leaf.item_count < self.desc.capacity {
            return self.insert_into_leaf(leaf.page, leaf.item, key, rec, &mut left);
        }

        let mut right = vec![0u8; scratch_sz];
        let mut sp = SplitInf {
            left_page: leaf.page,
            ..SplitInf::default()
        };
        sp.right_page = match self.new_node(&mut right) {
            Ok(p) => p,
            Err(e) => return e,
        };
        st = self.split_leaf(&mut sp, &mut left, leaf.item, key, rec, &mut right);
        if st != 0 {
            return st;
        }

        let mut p = self.path.len() as isize - 2;
        while p >= 0 {
            let parent = self.path[p as usize];
            if parent.item_count < self.desc.capacity {
                return self.insert_into_tree(parent.page, parent.item, &sp);
            }
            let mut psp = SplitInf {
                left_page: parent.page,
                ..SplitInf::default()
            };
            psp.right_page = match self.new_node(&mut right) {
                Ok(pg) => pg,
                Err(e) => return e,
            };
            st = self.split_tree(&mut psp, parent.item, &sp, &mut left, &mut right);
            if st != 0 {
                return st;
            }
            sp = psp;
            p -= 1;
        }

        let root = match self.new_node(&mut left) {
            Ok(pg) => pg,
            Err(e) => return e,
        };
        let pb = self.desc.page_bytes as usize;
        let kb = self.desc.key_bytes as usize;
        left[..pb].fill(0);
        wr_i16(&mut left, 0, 1);
        wr_i16(&mut left, 2, 1);
        let b0 = self.item_begin_off(0);
        let d0 = self.item_data_off(0);
        let b1 = self.item_begin_off(1);
        wr_i32(&mut left, b0, sp.left_page);
        left[d0..d0 + kb].copy_from_slice(&sp.key[..kb]);
        wr_i32(&mut left, b1, sp.right_page);
        st = self.write_node(root, &left);
        if st == 0 {
            self.header.root_page = root;
        }
        st
    }

    pub(super) fn update_parent_key(&mut self, depth_idx: usize, key: &[u8]) -> i32 {
        let mut p = depth_idx as isize - 1;
        while p >= 0 && self.path[p as usize].item >= self.path[p as usize].item_count {
            p -= 1;
        }
        if p < 0 {
            return 0;
        }
        let pf = self.path[p as usize];
        let mut buf = vec![0u8; self.desc.page_bytes as usize];
        let st = self.read_node(pf.page, &mut buf);
        if st != 0 {
            return st;
        }
        let kb = self.desc.key_bytes as usize;
        let dst_off = self.item_data_off(pf.item);
        if &buf[dst_off..dst_off + kb] == &key[..kb] {
            return 0;
        }
        buf[dst_off..dst_off + kb].copy_from_slice(&key[..kb]);
        self.write_node(pf.page, &buf)
    }

    pub(super) fn find_last_key_in_subtree(&mut self, mut page: i32, out_key: &mut [u8]) -> i32 {
        let mut buf = vec![0u8; self.desc.page_bytes as usize];
        let kb = self.desc.key_bytes as usize;
        loop {
            let st = self.read_node(page, &mut buf);
            if st != 0 {
                return st;
            }
            let cnt = rd_i16(&buf, 2) as i32;
            if (buf[0] & 1) == 0 {
                if cnt > 0 {
                    let off = self.item_data_off(cnt - 1);
                    out_key[..kb].copy_from_slice(&buf[off..off + kb]);
                }
                return 0;
            }
            page = self.left_int(&buf, cnt);
        }
    }

    pub(super) fn delete_from_leaf(&mut self, idx: usize, data: &mut [u8]) -> i32 {
        let nf = self.path[idx];
        let pb = self.desc.page_bytes as usize;
        if nf.item_count <= 1 {
            if nf.page == self.header.root_page {
                data[..pb].fill(0);
                return self.write_node(nf.page, data);
            }
            let st = self.remove_node(nf.page, data);
            if st != 0 {
                return st;
            }
            return if idx > 0 {
                self.delete_from_tree(idx - 1)
            } else {
                0
            };
        }
        let kb = self.desc.key_bytes as usize;
        let stride = kb + 4;
        let entry_off = self.item_begin_off(nf.item);
        let foll = nf.item_count - nf.item - 1;
        if foll > 0 {
            let move_len = (foll as usize) * stride;
            data.copy_within(entry_off + stride..entry_off + stride + move_len, entry_off);
        } else if nf.item > 0 {
            let prev_key = data[entry_off - kb..entry_off].to_vec();
            let st = self.update_parent_key(idx, &prev_key);
            if st != 0 {
                return st;
            }
        }
        let new_cnt = nf.item_count - 1;
        self.path[idx].item_count = new_cnt;
        wr_i16(data, 2, new_cnt as i16);
        let tail_off = self.item_begin_off(new_cnt);
        data[tail_off..tail_off + stride].fill(0);
        self.write_node(nf.page, data)
    }

    pub(super) fn delete_from_tree(&mut self, idx: usize) -> i32 {
        let pb = self.desc.page_bytes as usize;
        let kb = self.desc.key_bytes as usize;
        let stride = kb + 4;
        let mut data = vec![0u8; pb];
        let mut nf = self.path[idx];
        let st = self.read_node(nf.page, &mut data);
        if st != 0 {
            return st;
        }

        if nf.item_count > 1 {
            if nf.item < nf.item_count {
                let entry_off = self.item_begin_off(nf.item);
                let mv = ((nf.item_count - nf.item - 1) as usize) * stride + 4;
                data.copy_within(entry_off + stride..entry_off + stride + mv, entry_off);
            }
            nf.item_count -= 1;
            if nf.item > nf.item_count {
                nf.item = nf.item_count;
            }
            self.path[idx] = nf;
            wr_i16(&mut data, 2, nf.item_count as i16);
            let clear_off = self.item_data_off(nf.item_count);
            data[clear_off..clear_off + stride].fill(0);
            let mut st = self.write_node(nf.page, &data);
            if st == 0 && nf.item == nf.item_count {
                let mut lkey = [0u8; 80];
                if self.find_last_key_in_subtree(nf.page, &mut lkey) == 0 {
                    st = self.update_parent_key(idx, &lkey);
                }
            }
            return st;
        }

        let survivor = self.left_int(&data, if nf.item == 0 { 1 } else { 0 });
        if nf.page == self.header.root_page {
            self.header.root_page = survivor;
            return self.remove_node(nf.page, &mut data);
        }

        let pf = self.path[idx - 1];
        let mut tmp = vec![0u8; pb];
        let st = self.read_node(pf.page, &mut tmp);
        if st != 0 {
            return st;
        }
        let p_off = self.item_begin_off(pf.item);
        wr_i32(&mut tmp, p_off, survivor);
        let st = self.write_node(pf.page, &tmp);
        if st != 0 {
            return st;
        }
        self.remove_node(nf.page, &mut data)
    }

    pub(super) fn find_item(&mut self, key: &[u8], min_rec: i32) -> (i32, i32) {
        let mut out_rec = -1;
        let st = self.begin_work(None);
        if st != 0 {
            return (st, -1);
        }
        let Some(conv) = Self::convert_key(key, self.desc) else {
            self.end_work();
            return (-45, -1);
        };
        let mut page = vec![0u8; self.desc.page_bytes as usize];
        self.path.clear();
        let mut st = self.find_internal(&conv, &mut out_rec, &mut page);
        if st == 0 && out_rec != -1 && out_rec < min_rec {
            out_rec = -1;
            loop {
                st = self.get_next_key(&mut page);
                if st != 0 {
                    break;
                }
                let it = self.path.last().unwrap().item;
                let off = self.item_data_off(it);
                if Self::compare_item(&conv, &page[off..], self.desc) != 0 {
                    break;
                }
                let cand = self.left_int(&page, it);
                if cand >= min_rec {
                    out_rec = cand;
                    break;
                }
            }
            if st == -57 {
                st = 0;
            }
        }
        self.path.clear();
        let est = self.end_work();
        (if st != 0 { st } else { est }, out_rec)
    }

    pub(super) fn add_item(&mut self, key: &[u8], phys_rec: i32, convert: bool) -> i32 {
        let st = self.begin_work(None);
        if st != 0 {
            return st;
        }
        let owned;
        let eff_key = if convert {
            match Self::convert_key(key, self.desc) {
                Some(v) => {
                    owned = v;
                    owned.as_slice()
                }
                None => {
                    self.end_work();
                    return -45;
                }
            }
        } else {
            key
        };
        self.path.clear();
        let st = self.add_internal(eff_key, phys_rec);
        self.path.clear();
        let est = self.end_work();
        if st != 0 {
            st
        } else {
            est
        }
    }

    pub(super) fn remove_item(&mut self, key: &[u8], phys_rec: i32, convert: bool) -> i32 {
        let st = self.begin_work(None);
        if st != 0 {
            return st;
        }
        let owned;
        let eff_key = if convert {
            match Self::convert_key(key, self.desc) {
                Some(v) => {
                    owned = v;
                    owned.as_slice()
                }
                None => {
                    self.end_work();
                    return -45;
                }
            }
        } else {
            key
        };
        let mut page = vec![0u8; self.desc.page_bytes as usize];
        self.path.clear();
        let mut rec = -1;
        let mut st = self.find_internal(eff_key, &mut rec, &mut page);
        while st == 0 && rec != -1 && rec < phys_rec {
            st = self.get_next_key(&mut page);
            if st == -57 {
                st = -58;
                break;
            }
            if st == 0 {
                let it = self.path.last().unwrap().item;
                let off = self.item_data_off(it);
                if Self::compare_item(eff_key, &page[off..], self.desc) != 0 {
                    st = -58;
                    break;
                }
                rec = self.left_int(&page, it);
            }
        }
        if st == 0 {
            if rec == phys_rec
                && !self.path.is_empty()
                && self.path.last().unwrap().item < self.path.last().unwrap().item_count
            {
                let last_idx = self.path.len() - 1;
                st = self.delete_from_leaf(last_idx, &mut page);
            } else {
                st = -58;
            }
        }
        self.path.clear();
        let est = self.end_work();
        if st != 0 {
            st
        } else {
            est
        }
    }

    pub(super) fn modify_item(&mut self, old_key: &[u8], new_key: &[u8], phys_rec: i32) -> i32 {
        let kb = self.desc.key_bytes as usize;
        if old_key[..kb] == new_key[..kb] {
            return 0;
        }
        let (Some(oc), Some(nc)) = (
            Self::convert_key(old_key, self.desc),
            Self::convert_key(new_key, self.desc),
        ) else {
            return -45;
        };
        if oc[..kb] == nc[..kb] {
            return 0;
        }
        let st = self.begin_work(None);
        if st != 0 {
            return st;
        }
        let _ = self.remove_item(&oc, phys_rec, false);
        let st = self.add_item(&nc, phys_rec, false);
        let est = self.end_work();
        if st != 0 {
            st
        } else {
            est
        }
    }
}
