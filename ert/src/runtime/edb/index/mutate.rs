//! `.ENX` B+ 树插入、页分裂、删除与键值更新维护。

use super::{BTreeIndex, SplitInf};
use crate::runtime::edb::{rd_i16, wr_i16, wr_i32};

impl<'a> BTreeIndex<'a> {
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
                    if let Some(last) = self.path.last_mut() {
                        last.item += 1;
                    }
                    break;
                }
                if st != 0 {
                    return st;
                }
                let Some(it) = self.path.last().map(|n| n.item) else {
                    return -64;
                };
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

        let Some(&leaf) = self.path.last() else {
            return -64;
        };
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

    pub(in crate::runtime::edb) fn add_item(&mut self, key: &[u8], phys_rec: i32, convert: bool) -> i32 {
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

    pub(in crate::runtime::edb) fn remove_item(&mut self, key: &[u8], phys_rec: i32, convert: bool) -> i32 {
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
                let Some(it) = self.path.last().map(|n| n.item) else {
                    st = -58;
                    break;
                };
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
                && self.path.last().is_some_and(|n| n.item < n.item_count)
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

    pub(in crate::runtime::edb) fn modify_item(&mut self, old_key: &[u8], new_key: &[u8], phys_rec: i32) -> i32 {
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
