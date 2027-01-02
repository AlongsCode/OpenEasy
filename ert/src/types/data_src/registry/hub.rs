//! Thread-safe cross-unit registry linking providers, data sources, and bound controls.

#[cfg(windows)]
use super::super::{ptr, ui_host, w32};
use super::super::{Arc, HUnit, Mutex, OnceLock};
use super::ds_core::{
    ds_core_notify, ds_core_set_provider, DataSourceRebind, DsNotifyKind, SharedDataSource,
    SharedProvider,
};

struct ProviderEntry {
    id: usize,
    form_id: u32,
    unit_id: u32,
    hunit: HUnit,
    prov: SharedProvider,
    default_prefix: String,
    ordinal: i32,
    explicit_name: String,
}

struct DataSrcEntry {
    id: usize,
    form_id: u32,
    unit_id: u32,
    hunit: HUnit,
    ds: SharedDataSource,
    provider_name: String,
    ordinal: i32,
    explicit_name: String,
}

struct DataSourceBinding {
    id: usize,
    form_id: u32,
    ds_name: String,
    rebind_cb: DataSourceRebind,
}

#[derive(Default)]
struct RegistryInner {
    next_id: usize,
    providers: Vec<ProviderEntry>,
    datasrcs: Vec<DataSrcEntry>,
    bindings: Vec<DataSourceBinding>,
}

impl RegistryInner {
    fn alloc_id(&mut self) -> usize {
        self.next_id = self.next_id.wrapping_add(1).max(1);
        self.next_id
    }

    fn provider_matches_explicit(p: &ProviderEntry, name: &str) -> bool {
        !name.is_empty() && !p.explicit_name.is_empty() && p.explicit_name.eq_ignore_ascii_case(name)
    }

    fn provider_matches_fallback(p: &ProviderEntry, name: &str) -> bool {
        if name.is_empty() || !p.explicit_name.is_empty() {
            return false;
        }
        let fallback = format!("{}{}", p.default_prefix, p.ordinal);
        if fallback.eq_ignore_ascii_case(name) {
            return true;
        }
        p.ordinal == 1 && p.default_prefix.eq_ignore_ascii_case(name)
    }

    fn datasrc_matches_explicit(d: &DataSrcEntry, name: &str) -> bool {
        !name.is_empty() && !d.explicit_name.is_empty() && d.explicit_name.eq_ignore_ascii_case(name)
    }

    fn datasrc_matches_fallback(d: &DataSrcEntry, name: &str) -> bool {
        if name.is_empty() || !d.explicit_name.is_empty() {
            return false;
        }
        let fallback = format!("数据源{}", d.ordinal);
        if fallback.eq_ignore_ascii_case(name) {
            return true;
        }
        d.ordinal == 1 && "数据源".eq_ignore_ascii_case(name)
    }

    fn find_provider_by_name(&self, form_id: u32, name: &str) -> Option<SharedProvider> {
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

    fn find_datasrc_by_name(&self, form_id: u32, name: &str) -> Option<SharedDataSource> {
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

    fn collect_ds_bindings(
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

    fn collect_bindings(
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

fn registry_mutex() -> &'static Mutex<RegistryInner> {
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

#[cfg(windows)]
pub(crate) fn register_unit_name(form_id: u32, unit_id: u32, name: &str) {
    if name.is_empty() {
        return;
    }
    let (provider, source) = {
        let reg = registry_mutex().lock().unwrap_or_else(|e| e.into_inner());
        (
            reg.providers
                .iter()
                .find(|p| p.form_id == form_id && p.unit_id == unit_id)
                .map(|p| p.id),
            reg.datasrcs
                .iter()
                .find(|d| d.form_id == form_id && d.unit_id == unit_id)
                .map(|d| d.id),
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
