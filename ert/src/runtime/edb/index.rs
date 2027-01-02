use super::*;

mod mutate;
mod query;
mod storage;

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
                    rd_i64(a, off).cmp(&rd_i64(b, off))
                }
                5 => {
                    sz = 4;
                    let va = rd_f32(a, off);
                    let vb = rd_f32(b, off);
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
}
