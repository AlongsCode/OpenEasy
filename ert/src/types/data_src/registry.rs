use super::*;

// 6. DataSourceCore & Thread-Safe Cross-Unit DataBindingRegistry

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
    pub(super) provider: Option<SharedProvider>,
    pub(super) state_flags: u32,
    pub(super) cur_rec: i32,
    pub(super) observers: Vec<(usize, DsObserverCb)>,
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

    pub(super) fn collect_observers(&self) -> Vec<DsObserverCb> {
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

    // Snapshot source rows first (never lock two providers simultaneously -> zero deadlock!).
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
                let mut snap = snapshots[(r as usize) * (copy_cols as usize) + (c as usize)].clone();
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

pub(super) struct ProviderEntry {
    pub(super) id: usize,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) hunit: HUnit,
    pub(super) prov: SharedProvider,
    pub(super) default_prefix: String,
    pub(super) ordinal: i32,
    pub(super) explicit_name: String,
}

pub(super) struct DataSrcEntry {
    pub(super) id: usize,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) hunit: HUnit,
    pub(super) ds: SharedDataSource,
    pub(super) provider_name: String,
    pub(super) ordinal: i32,
    pub(super) explicit_name: String,
}

pub(super) struct DataSourceBinding {
    pub(super) id: usize,
    pub(super) form_id: u32,
    pub(super) ds_name: String,
    pub(super) rebind_cb: DataSourceRebind,
}

#[derive(Default)]
pub(super) struct RegistryInner {
    pub(super) next_id: usize,
    pub(super) providers: Vec<ProviderEntry>,
    pub(super) datasrcs: Vec<DataSrcEntry>,
    pub(super) bindings: Vec<DataSourceBinding>,
}

impl RegistryInner {
    pub(super) fn alloc_id(&mut self) -> usize {
        self.next_id = self.next_id.wrapping_add(1).max(1);
        self.next_id
    }

    pub(super) fn provider_matches_explicit(p: &ProviderEntry, name: &str) -> bool {
        !name.is_empty() && !p.explicit_name.is_empty() && p.explicit_name.eq_ignore_ascii_case(name)
    }

    pub(super) fn provider_matches_fallback(p: &ProviderEntry, name: &str) -> bool {
        if name.is_empty() || !p.explicit_name.is_empty() {
            return false;
        }
        let fallback = format!("{}{}", p.default_prefix, p.ordinal);
        if fallback.eq_ignore_ascii_case(name) {
            return true;
        }
        p.ordinal == 1 && p.default_prefix.eq_ignore_ascii_case(name)
    }

    pub(super) fn datasrc_matches_explicit(d: &DataSrcEntry, name: &str) -> bool {
        !name.is_empty() && !d.explicit_name.is_empty() && d.explicit_name.eq_ignore_ascii_case(name)
    }

    pub(super) fn datasrc_matches_fallback(d: &DataSrcEntry, name: &str) -> bool {
        if name.is_empty() || !d.explicit_name.is_empty() {
            return false;
        }
        let fallback = format!("数据源{}", d.ordinal);
        if fallback.eq_ignore_ascii_case(name) {
            return true;
        }
        d.ordinal == 1 && "数据源".eq_ignore_ascii_case(name)
    }

    pub(super) fn find_provider_by_name(&self, form_id: u32, name: &str) -> Option<SharedProvider> {
        if name.is_empty() {
            return None;
        }
        for p in &self.providers {
            if p.form_id == form_id && Self::provider_matches_explicit(p, name) {
                return Some(p.prov.clone());
            }
        }
        for p in &self.providers {
            if p.form_id == form_id && Self::provider_matches_fallback(p, name) {
                return Some(p.prov.clone());
            }
        }
        if form_id == 0 {
            for p in &self.providers {
                if Self::provider_matches_explicit(p, name) {
                    return Some(p.prov.clone());
                }
            }
            for p in &self.providers {
                if Self::provider_matches_fallback(p, name) {
                    return Some(p.prov.clone());
                }
            }
        }
        None
    }

    pub(super) fn find_datasrc_by_name(&self, form_id: u32, name: &str) -> Option<SharedDataSource> {
        if name.is_empty() {
            return None;
        }
        for d in &self.datasrcs {
            if d.form_id == form_id && Self::datasrc_matches_explicit(d, name) {
                return Some(d.ds.clone());
            }
        }
        for d in &self.datasrcs {
            if d.form_id == form_id && Self::datasrc_matches_fallback(d, name) {
                return Some(d.ds.clone());
            }
        }
        if form_id == 0 {
            for d in &self.datasrcs {
                if Self::datasrc_matches_explicit(d, name) {
                    return Some(d.ds.clone());
                }
            }
            for d in &self.datasrcs {
                if Self::datasrc_matches_fallback(d, name) {
                    return Some(d.ds.clone());
                }
            }
        }
        None
    }

    pub(super) fn collect_ds_bindings(
        &self,
        form_id: u32,
    ) -> Vec<(SharedDataSource, Option<SharedProvider>)> {
        let mut out = Vec::new();
        for d in &self.datasrcs {
            if d.form_id == form_id || form_id == 0 {
                let p = if d.provider_name.is_empty() {
                    None
                } else {
                    self.find_provider_by_name(d.form_id, &d.provider_name)
                };
                out.push((d.ds.clone(), p));
            }
        }
        out
    }

    pub(super) fn collect_bindings(
        &self,
        form_id: u32,
    ) -> Vec<(DataSourceRebind, Option<SharedDataSource>)> {
        let mut out = Vec::new();
        for g in &self.bindings {
            if g.form_id == form_id || form_id == 0 {
                let d = if g.ds_name.is_empty() {
                    None
                } else {
                    self.find_datasrc_by_name(g.form_id, &g.ds_name)
                };
                out.push((g.rebind_cb.clone(), d));
            }
        }
        out
    }
}

pub(super) fn registry_mutex() -> &'static Mutex<RegistryInner> {
    static REG: OnceLock<Mutex<RegistryInner>> = OnceLock::new();
    REG.get_or_init(|| Mutex::new(RegistryInner::default()))
}

pub(crate) fn reg_register_provider(
    form_id: u32,
    unit_id: u32,
    hunit: HUnit,
    prov: SharedProvider,
    default_prefix: &str,
) -> usize {
    let (id, to_bind) = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let id = reg.alloc_id();
        let ord = 1
            + reg
                .providers
                .iter()
                .filter(|p| p.form_id == form_id && p.default_prefix == default_prefix)
                .count() as i32;
        reg.providers.push(ProviderEntry {
            id,
            form_id,
            unit_id,
            hunit,
            prov,
            default_prefix: default_prefix.to_owned(),
            ordinal: ord,
            explicit_name: String::new(),
        });
        let to_bind = reg.collect_ds_bindings(form_id);
        (id, to_bind)
    };
    for (ds, p) in to_bind {
        ds_core_set_provider(&ds, p);
    }
    id
}

pub(crate) fn reg_notify_provider_changed(prov_id: usize) {
    if prov_id == 0 {
        return;
    }
    let targets: Vec<(SharedDataSource, HUnit)> = {
        let reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let Some(target) = reg
            .providers
            .iter()
            .find(|p| p.id == prov_id)
            .map(|p| p.prov.clone())
        else {
            return;
        };
        reg.datasrcs
            .iter()
            .filter_map(|d| {
                let g = d.ds.lock().unwrap_or_else(|e| e.into_inner());
                if g.provider().is_some_and(|cur| Arc::ptr_eq(&cur, &target)) {
                    Some((d.ds.clone(), d.hunit))
                } else {
                    None
                }
            })
            .collect()
    };
    for (ds, hunit) in targets {
        ds_core_notify(&ds, DsNotifyKind::Refresh);
        #[cfg(windows)]
        unsafe {
            let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                w32::InvalidateRect(hwnd, ptr::null(), 0);
            }
        }
        #[cfg(not(windows))]
        let _ = hunit;
    }
}

pub(crate) fn reg_unregister_provider(prov_id: usize) {
    if prov_id == 0 {
        return;
    }
    let to_unbind: Vec<SharedDataSource> = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let removed_prov = reg
            .providers
            .iter()
            .find(|p| p.id == prov_id)
            .map(|p| p.prov.clone());
        reg.providers.retain(|p| p.id != prov_id);
        let Some(dead) = removed_prov else {
            return;
        };
        reg.datasrcs
            .iter()
            .filter_map(|d| {
                let g = d.ds.lock().unwrap_or_else(|e| e.into_inner());
                if g.provider().is_some_and(|cur| Arc::ptr_eq(&cur, &dead)) {
                    Some(d.ds.clone())
                } else {
                    None
                }
            })
            .collect()
    };
    for ds in to_unbind {
        ds_core_set_provider(&ds, None);
    }
}

pub(crate) fn reg_set_provider_name(prov_id: usize, name: &str) {
    if prov_id == 0 {
        return;
    }
    let to_bind = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let mut fid = None;
        for p in &mut reg.providers {
            if p.id == prov_id {
                p.explicit_name = name.to_owned();
                fid = Some(p.form_id);
                break;
            }
        }
        match fid {
            Some(f) => reg.collect_ds_bindings(f),
            None => Vec::new(),
        }
    };
    for (ds, p) in to_bind {
        ds_core_set_provider(&ds, p);
    }
}

pub(crate) fn reg_register_datasrc(
    form_id: u32,
    unit_id: u32,
    hunit: HUnit,
    ds: SharedDataSource,
    provider_name: &str,
) -> usize {
    let (id, matched_prov, bindings) = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let id = reg.alloc_id();
        let ord = 1 + reg.datasrcs.iter().filter(|d| d.form_id == form_id).count() as i32;
        reg.datasrcs.push(DataSrcEntry {
            id,
            form_id,
            unit_id,
            hunit,
            ds: ds.clone(),
            provider_name: provider_name.to_owned(),
            ordinal: ord,
            explicit_name: String::new(),
        });
        let mp = reg.find_provider_by_name(form_id, provider_name);
        let gb = reg.collect_bindings(form_id);
        (id, mp, gb)
    };
    ds_core_set_provider(&ds, matched_prov);
    for (cb, d) in bindings {
        cb(d);
    }
    id
}

pub(crate) fn reg_update_datasrc_provider_name(ds_id: usize, provider_name: &str) {
    if ds_id == 0 {
        return;
    }
    let found = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let mut res = None;
        let mut target_fid = 0u32;
        for d in &mut reg.datasrcs {
            if d.id == ds_id {
                d.provider_name = provider_name.to_owned();
                target_fid = d.form_id;
                res = Some(d.ds.clone());
                break;
            }
        }
        res.map(|ds| {
            let mp = reg.find_provider_by_name(target_fid, provider_name);
            (ds, mp)
        })
    };
    if let Some((ds, mp)) = found {
        ds_core_set_provider(&ds, mp);
    }
}

pub(crate) fn reg_set_datasrc_name(ds_id: usize, name: &str) {
    if ds_id == 0 {
        return;
    }
    let bindings = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let mut fid = None;
        for d in &mut reg.datasrcs {
            if d.id == ds_id {
                d.explicit_name = name.to_owned();
                fid = Some(d.form_id);
                break;
            }
        }
        match fid {
            Some(f) => reg.collect_bindings(f),
            None => Vec::new(),
        }
    };
    for (cb, d) in bindings {
        cb(d);
    }
}

pub(crate) fn reg_unregister_datasrc(ds_id: usize) {
    if ds_id == 0 {
        return;
    }
    let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
    reg.datasrcs.retain(|d| d.id != ds_id);
}

pub(crate) fn reg_register_binding(
    form_id: u32,
    ds_name: &str,
    rebind_cb: DataSourceRebind,
) -> usize {
    let (id, matched) = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let id = reg.alloc_id();
        reg.bindings.push(DataSourceBinding {
            id,
            form_id,
            ds_name: ds_name.to_owned(),
            rebind_cb: rebind_cb.clone(),
        });
        let m = reg.find_datasrc_by_name(form_id, ds_name);
        (id, m)
    };
    rebind_cb(matched);
    id
}

pub(crate) fn reg_update_binding(grid_id: usize, ds_name: &str) {
    if grid_id == 0 {
        return;
    }
    let found = {
        let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        let mut cb_opt = None;
        let mut target_fid = 0u32;
        for g in &mut reg.bindings {
            if g.id == grid_id {
                g.ds_name = ds_name.to_owned();
                target_fid = g.form_id;
                cb_opt = Some(g.rebind_cb.clone());
                break;
            }
        }
        cb_opt.map(|cb| {
            let m = reg.find_datasrc_by_name(target_fid, ds_name);
            (cb, m)
        })
    };
    if let Some((cb, m)) = found {
        cb(m);
    }
}

pub(crate) fn reg_unregister_binding(grid_id: usize) {
    if grid_id == 0 {
        return;
    }
    let mut reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
    reg.bindings.retain(|g| g.id != grid_id);
}

/// Queues a control update after the data-source locks have been released.
#[cfg(windows)]
pub(crate) const WM_BOUND_RECORD_CHANGED: u32 = 0x8401;

#[cfg(windows)]
#[derive(Default)]
pub(crate) struct RecordBinding {
    pub(super) hwnd: usize,
    pub(super) form_id: u32,
    pub(super) registration: usize,
    pub(super) observed: Option<Arc<Mutex<Option<SharedDataSource>>>>,
}

#[cfg(windows)]
impl RecordBinding {
    pub(crate) fn new(hwnd: Handle, form_id: u32, in_design: bool, source: &str) -> Self {
        if in_design {
            return Self::default();
        }
        let mut binding = Self::default();
        binding.hwnd = hwnd as usize;
        binding.form_id = form_id;
        binding.set_source(source);
        binding
    }

    pub(crate) fn set_source(&mut self, source: &str) {
        if self.hwnd == 0 {
            return;
        }
        if source.is_empty() {
            self.detach();
            return;
        }
        if self.registration != 0 {
            reg_update_binding(self.registration, source);
            return;
        }
        let current = Arc::new(Mutex::new(None));
        let observed = Arc::downgrade(&current);
        let hwnd = self.hwnd;
        // Grid observers use HUNITs. Record controls key their observers by the binding allocation.
        let key = Arc::as_ptr(&current) as usize;
        self.observed = Some(current);
        self.registration = reg_register_binding(self.form_id, source, Arc::new(move |next| {
            let Some(observed) = observed.upgrade() else { return };
            let mut current = observed.lock().unwrap_or_else(|e| e.into_inner());
            if matches!((&*current, &next), (Some(old), Some(new)) if Arc::ptr_eq(old, new)) {
                return;
            }
            if let Some(old) = current.take() {
                old.lock().unwrap_or_else(|e| e.into_inner()).remove_observer(key);
            }
            if let Some(ds) = &next {
                ds.lock().unwrap_or_else(|e| e.into_inner()).add_observer(key, Arc::new(move |kind| {
                    if kind != DsNotifyKind::SaveChange {
                        post_record_refresh(hwnd);
                    }
                }));
            }
            *current = next;
            post_record_refresh(hwnd);
        }));
    }

    pub(crate) fn refresh(&self) {
        if self.registration != 0 {
            post_record_refresh(self.hwnd);
        }
    }

    pub(super) fn read<T>(
        &self,
        column: &str,
        get: impl FnOnce(&mut dyn DataProvider, i32, i32) -> T,
    ) -> Option<T> {
        let ds = self.observed.as_ref()?.lock().unwrap_or_else(|e| e.into_inner()).clone()?;
        let (provider, record) = {
            let core = ds.lock().unwrap_or_else(|e| e.into_inner());
            (core.provider()?, core.cur_record_1based())
        };
        let mut provider = provider.lock().unwrap_or_else(|e| e.into_inner());
        let column = column.trim();
        let count = provider.get_col_count();
        let col = if let Ok(index) = column.parse::<i32>() {
            (1..=count).contains(&index).then(|| index - 1)?
        } else if !column.is_empty() && provider.get_fixed_row_count() > 0 {
            (0..count).find(|&col| provider.get_text(0, col).eq_ignore_ascii_case(column))?
        } else {
            return None;
        };
        let row = provider_row(record, provider.get_fixed_row_count());
        Some(get(&mut *provider, row, col))
    }

    pub(crate) fn text(&self, column: &str) -> Option<String> {
        self.read(column, |provider, row, col| {
            if row < 0 { String::new() } else { provider.get_text(row, col) }
        }).or_else(|| self.empty_value(column))
    }

    pub(crate) fn data(&self, column: &str) -> Option<Vec<u8>> {
        self.read(column, |provider, row, col| {
            if row < 0 { Vec::new() } else { provider.get_data(row, col) }
        }).or_else(|| self.empty_value(column))
    }

    pub(crate) fn items(&self, column: &str, deduplicate: bool) -> Option<(Vec<String>, i32)> {
        self.read(column, |provider, current, col| {
            let mut values = Vec::new();
            let mut seen = std::collections::HashMap::new();
            let mut selected = -1;
            for row in provider.get_fixed_row_count()..provider.get_row_count() {
                let text = provider.get_text(row, col);
                let index = if deduplicate {
                    *seen.entry(text.clone()).or_insert_with(|| {
                        let index = values.len() as i32;
                        values.push(text);
                        index
                    })
                } else {
                    let index = values.len() as i32;
                    values.push(text);
                    index
                };
                if row == current {
                    selected = index;
                }
            }
            (values, selected)
        }).or_else(|| self.empty_value::<Vec<String>>(column).map(|items| (items, -1)))
    }

    pub(super) fn empty_value<T: Default>(&self, column: &str) -> Option<T> {
        (self.registration != 0 && !column.is_empty()).then(T::default)
    }

    pub(super) fn detach(&mut self) {
        if self.registration != 0 {
            reg_unregister_binding(self.registration);
            self.registration = 0;
        }
        if let Some(observed) = self.observed.take() {
            let ds = observed.lock().unwrap_or_else(|e| e.into_inner()).take();
            if let Some(ds) = ds {
                ds.lock().unwrap_or_else(|e| e.into_inner())
                    .remove_observer(Arc::as_ptr(&observed) as usize);
            }
        }
    }
}

#[cfg(windows)]
pub(super) fn provider_row(record: i32, fixed_rows: i32) -> i32 {
    if record == 0 { -1 } else { fixed_rows + record - 1 }
}

#[cfg(windows)]
impl Drop for RecordBinding {
    fn drop(&mut self) {
        self.detach();
    }
}

#[cfg(windows)]
pub(super) fn post_record_refresh(hwnd: usize) {
    unsafe { w32::PostMessageW(hwnd as Handle, WM_BOUND_RECORD_CHANGED, 0, 0); }
}

#[cfg(windows)]
pub(crate) fn register_unit_name(form_id: u32, unit_id: u32, name: &str) {
    if name.is_empty() {
        return;
    }
    let (provider, source) = {
        let reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        (
            reg.providers.iter().find(|p| p.form_id == form_id && p.unit_id == unit_id).map(|p| p.id),
            reg.datasrcs.iter().find(|d| d.form_id == form_id && d.unit_id == unit_id).map(|d| d.id),
        )
    };
    if let Some(id) = provider {
        reg_set_provider_name(id, name);
    }
    if let Some(id) = source {
        reg_set_datasrc_name(id, name);
    }
}

pub(crate) fn reg_find_provider_by_unit_id(form_id: u32, unit_id: u32) -> Option<SharedProvider> {
    let reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
    for p in &reg.providers {
        if p.form_id == form_id && p.unit_id == unit_id {
            return Some(p.prov.clone());
        }
    }
    for d in &reg.datasrcs {
        if d.form_id == form_id && d.unit_id == unit_id {
            let g = d.ds.lock().unwrap_or_else(|e| e.into_inner());
            return g.provider();
        }
    }
    None
}

pub(crate) fn reg_find_provider_by_hunit(hunit: HUnit) -> Option<SharedProvider> {
    if hunit == 0 {
        return None;
    }
    let reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
    for p in &reg.providers {
        if p.hunit == hunit {
            return Some(p.prov.clone());
        }
    }
    for d in &reg.datasrcs {
        if d.hunit == hunit {
            let g = d.ds.lock().unwrap_or_else(|e| e.into_inner());
            return g.provider();
        }
    }
    None
}
