//! `DataSourceCore` state machine, observer dispatch, cursor movement, and row transfer.

use super::super::{
    Arc, DataProvider, Mutex, CMB_BOTTOM, CMB_RIGHT, CMB_TOP, DS_STATE_ALLOW_APPEND,
    DS_STATE_ALLOW_DELETE, DS_STATE_READ_ONLY,
};

pub(crate) type SharedProvider = Arc<Mutex<dyn DataProvider>>;
pub(crate) type SharedDataSource = Arc<Mutex<DataSourceCore>>;

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub(crate) enum DsNotifyKind {
    Refresh,
    VisualChanged,
    SaveChange,
    RecordChanged,
    Destroyed,
}

pub(crate) type DsObserverCb = Arc<dyn Fn(DsNotifyKind) + Send + Sync>;
pub(crate) type DataSourceRebind = Arc<dyn Fn(Option<SharedDataSource>) + Send + Sync>;

pub(crate) struct DataSourceCore {
    pub(in super::super) provider: Option<SharedProvider>,
    pub(in super::super) state_flags: u32,
    pub(in super::super) cur_rec: i32,
    pub(in super::super) observers: Vec<(usize, DsObserverCb)>,
}

impl DataSourceCore {
    pub fn new() -> Self {
        Self {
            provider: None,
            state_flags: DS_STATE_ALLOW_APPEND | DS_STATE_ALLOW_DELETE,
            cur_rec: 1,
            observers: Vec::new(),
        }
    }

    pub fn provider(&self) -> Option<SharedProvider> {
        self.provider.clone()
    }

    pub fn set_state_flags(&mut self, flags: u32) {
        self.state_flags = flags;
    }

    pub fn is_read_only(&self) -> bool {
        (self.state_flags & DS_STATE_READ_ONLY) != 0
    }
    pub fn allow_append(&self) -> bool {
        (self.state_flags & DS_STATE_ALLOW_APPEND) != 0
    }
    pub fn allow_delete(&self) -> bool {
        (self.state_flags & DS_STATE_ALLOW_DELETE) != 0
    }

    pub fn data_record_count(&self) -> i32 {
        let Some(ref prov) = self.provider else {
            return 0;
        };
        let p = prov.lock().unwrap_or_else(|e| e.into_inner());
        (p.get_row_count() - p.get_fixed_row_count()).max(0)
    }

    pub fn cur_record_1based(&self) -> i32 {
        let total = self.data_record_count();
        if total <= 0 || self.cur_rec < 1 || self.cur_rec > total {
            0
        } else {
            self.cur_rec
        }
    }

    pub fn clamp_cur_record(&mut self) {
        let total = self.data_record_count();
        if total <= 0 {
            self.cur_rec = 0;
        } else if self.cur_rec < 1 {
            self.cur_rec = 1;
        } else if self.cur_rec > total {
            self.cur_rec = total;
        }
    }

    pub fn add_observer(&mut self, key: usize, cb: DsObserverCb) {
        if !self.observers.iter().any(|(k, _)| *k == key) {
            self.observers.push((key, cb));
        }
    }

    pub fn remove_observer(&mut self, key: usize) {
        self.observers.retain(|(k, _)| *k != key);
    }

    pub(in super::super) fn collect_observers(&self) -> Vec<DsObserverCb> {
        self.observers.iter().map(|(_, cb)| cb.clone()).collect()
    }
}

/// Helper functions operating on `SharedDataSource` without holding locks across observer callbacks.
pub(crate) fn ds_core_set_provider(ds: &SharedDataSource, next: Option<SharedProvider>) {
    let obs = {
        let mut g = ds.lock().unwrap_or_else(|e| e.into_inner());
        let same = match (&g.provider, &next) {
            (Some(a), Some(b)) => Arc::ptr_eq(a, b),
            (None, None) => true,
            _ => false,
        };
        if same {
            return;
        }
        g.provider = next;
        g.clamp_cur_record();
        g.collect_observers()
    };
    for cb in obs {
        cb(DsNotifyKind::Refresh);
    }
}

pub(crate) fn ds_core_notify(ds: &SharedDataSource, kind: DsNotifyKind) {
    let obs = {
        let mut g = ds.lock().unwrap_or_else(|e| e.into_inner());
        if kind == DsNotifyKind::Refresh {
            g.clamp_cur_record();
        }
        let list = g.collect_observers();
        if kind == DsNotifyKind::Destroyed {
            g.observers.clear();
        }
        list
    };
    for cb in obs {
        cb(kind);
    }
}

pub(crate) fn ds_core_go_top(ds: &SharedDataSource) -> bool {
    let obs = {
        let mut g = ds.lock().unwrap_or_else(|e| e.into_inner());
        let total = g.data_record_count();
        let next = if total > 0 { 1 } else { 0 };
        if next == g.cur_rec {
            return false;
        }
        g.cur_rec = next;
        g.collect_observers()
    };
    for cb in obs {
        cb(DsNotifyKind::RecordChanged);
    }
    true
}

pub(crate) fn ds_core_go_bottom(ds: &SharedDataSource) -> bool {
    let obs = {
        let mut g = ds.lock().unwrap_or_else(|e| e.into_inner());
        let next = g.data_record_count();
        if next == g.cur_rec {
            return false;
        }
        g.cur_rec = next;
        g.collect_observers()
    };
    for cb in obs {
        cb(DsNotifyKind::RecordChanged);
    }
    true
}

pub(crate) fn ds_core_skip(ds: &SharedDataSource, delta: i32) -> bool {
    let obs = {
        let mut g = ds.lock().unwrap_or_else(|e| e.into_inner());
        let total = g.data_record_count();
        if total <= 0 {
            return false;
        }
        let base = if g.cur_rec < 1 { 1 } else { g.cur_rec };
        let next = base.saturating_add(delta).clamp(1, total);
        if next == g.cur_rec {
            return false;
        }
        g.cur_rec = next;
        g.collect_observers()
    };
    for cb in obs {
        cb(DsNotifyKind::RecordChanged);
    }
    true
}

pub(crate) fn ds_core_go_to(ds: &SharedDataSource, rec1: i32) -> bool {
    let obs = {
        let mut g = ds.lock().unwrap_or_else(|e| e.into_inner());
        let total = g.data_record_count();
        if total <= 0 {
            return false;
        }
        let next = rec1.clamp(1, total);
        if next == g.cur_rec {
            return false;
        }
        g.cur_rec = next;
        g.collect_observers()
    };
    for cb in obs {
        cb(DsNotifyKind::RecordChanged);
    }
    true
}

pub(crate) fn ds_core_append_from_provider(
    ds: &SharedDataSource,
    src: &SharedProvider,
    start_row_0based: i32,
    count: i32,
) -> bool {
    let dst = {
        let g = ds.lock().unwrap_or_else(|e| e.into_inner());
        match g.provider() {
            Some(p) => p,
            None => return false,
        }
    };
    if Arc::ptr_eq(&dst, src) {
        return false;
    }

    // Snapshot source rows first so two providers are never locked simultaneously.
    let (copy_rows, copy_cols, heights, snapshots) = {
        let mut s = src.lock().unwrap_or_else(|e| e.into_inner());
        let src_rows = s.get_row_count();
        let src_cols = s.get_col_count();
        if start_row_0based < 0 || start_row_0based >= src_rows {
            return false;
        }
        let actual_rows = if count < 0 {
            src_rows - start_row_0based
        } else {
            count.min(src_rows - start_row_0based)
        };
        if actual_rows <= 0 {
            return true;
        }
        let mut heights = Vec::with_capacity(actual_rows as usize);
        let mut snaps = Vec::with_capacity((actual_rows as usize) * (src_cols.max(0) as usize));
        for r in 0..actual_rows {
            heights.push(s.get_row_height(start_row_0based + r));
            for c in 0..src_cols {
                snaps.push(s.snapshot_cell(start_row_0based + r, c));
            }
        }
        (actual_rows, src_cols, heights, snaps)
    };

    {
        let mut d = dst.lock().unwrap_or_else(|e| e.into_inner());
        let dst_start = d.get_row_count();
        if !d.append_row(copy_rows) {
            return false;
        }
        let cols_to_copy = d.get_col_count().min(copy_cols);
        for r in 0..copy_rows {
            d.set_row_height(dst_start + r, 1, heights[r as usize]);
            for c in 0..cols_to_copy {
                let mut snap =
                    snapshots[(r as usize) * (copy_cols as usize) + (c as usize)].clone();
                if r == 0 {
                    snap.cmb_flags &= !CMB_TOP;
                }
                if r == copy_rows - 1 {
                    snap.cmb_flags &= !CMB_BOTTOM;
                }
                if c == cols_to_copy - 1 {
                    snap.cmb_flags &= !CMB_RIGHT;
                }
                d.apply_cell_snapshot(dst_start + r, c, &snap);
            }
        }
    }
    ds_core_notify(ds, DsNotifyKind::Refresh);
    true
}
