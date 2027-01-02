//! `.ENX` B+ 树查询、遍历与子树极值定位。

use super::{BTreeIndex, NodeFrame};
use crate::runtime::edb::rd_i16;

impl<'a> BTreeIndex<'a> {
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
            let Some(cnt) = self.path.last().map(|n| n.item_count) else {
                return -64;
            };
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
                if let Some(last) = self.path.last_mut() {
                    last.item = item;
                }
                return 0;
            }
            if cnt == 0
                || Self::compare_item(key, &data[self.item_data_off(cnt - 1)..], self.desc) > 0
            {
                if let Some(last) = self.path.last_mut() {
                    last.item = cnt;
                }
                page = self.left_int(data, cnt);
                continue;
            }
            for item in 0..cnt {
                if Self::compare_item(key, &data[self.item_data_off(item)..], self.desc) <= 0 {
                    if let Some(last) = self.path.last_mut() {
                        last.item = item;
                    }
                    page = self.left_int(data, item);
                    break;
                }
            }
        }
    }

    pub(super) fn get_next_key(&mut self, data: &mut [u8]) -> i32 {
        {
            let Some(last) = self.path.last_mut() else {
                return -57;
            };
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
        let top_page = {
            let Some(top) = self.path.last_mut() else {
                return -57;
            };
            top.item += 1;
            top.page
        };
        let mut st = self.read_node(top_page, data);
        while st == 0 && (data[0] & 1) != 0 {
            let Some(item) = self.path.last().map(|n| n.item) else {
                return -57;
            };
            let child = self.left_int(data, item);
            st = self.push_node(child, data);
            if st == 0 {
                if let Some(last) = self.path.last_mut() {
                    last.item = 0;
                }
            }
        }
        st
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

    pub(in crate::runtime::edb) fn find_item(&mut self, key: &[u8], min_rec: i32) -> (i32, i32) {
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
                let Some(it) = self.path.last().map(|n| n.item) else {
                    break;
                };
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
}
