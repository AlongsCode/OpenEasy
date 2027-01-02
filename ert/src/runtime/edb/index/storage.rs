//! `.ENX` 索引头加载、18 页回写缓存与空闲页分配/回收。

use super::{BTreeIndex, IndexHeader};
use crate::runtime::edb::{rd_i32, wr_i32};

impl<'a> BTreeIndex<'a> {
    pub(in crate::runtime::edb) fn begin_work(&mut self, initial: Option<&IndexHeader>) -> i32 {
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

    pub(in crate::runtime::edb) fn end_work(&mut self) -> i32 {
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

    pub(in crate::runtime::edb) fn read_node(&mut self, page: i32, data: &mut [u8]) -> i32 {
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

    pub(in crate::runtime::edb) fn write_node(&mut self, page: i32, data: &[u8]) -> i32 {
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
}
