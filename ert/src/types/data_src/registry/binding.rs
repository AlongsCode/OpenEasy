//! Win32 `RecordBinding` helper for data-bound controls (`EditBox`, `Label`, `ComboBox`, etc.).

use super::super::{w32, Arc, DataProvider, Handle, Mutex};
use super::ds_core::{DsNotifyKind, SharedDataSource};
use super::hub::{reg_register_binding, reg_unregister_binding, reg_update_binding};

/// Queues a control update after the data-source locks have been released.
pub(crate) const WM_BOUND_RECORD_CHANGED: u32 = 0x8401;

#[derive(Default)]
pub(crate) struct RecordBinding {
    hwnd: usize,
    form_id: u32,
    registration: usize,
    observed: Option<Arc<Mutex<Option<SharedDataSource>>>>,
}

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
        self.registration = reg_register_binding(
            self.form_id,
            source,
            Arc::new(move |next| {
                let Some(observed) = observed.upgrade() else { return };
                let mut current = observed.lock().unwrap_or_else(|e| e.into_inner());
                if matches!((&*current, &next), (Some(old), Some(new)) if Arc::ptr_eq(old, new)) {
                    return;
                }
                if let Some(old) = current.take() {
                    old.lock().unwrap_or_else(|e| e.into_inner()).remove_observer(key);
                }
                if let Some(ds) = &next {
                    ds.lock().unwrap_or_else(|e| e.into_inner()).add_observer(
                        key,
                        Arc::new(move |kind| {
                            if kind != DsNotifyKind::SaveChange {
                                post_record_refresh(hwnd);
                            }
                        }),
                    );
                }
                *current = next;
                post_record_refresh(hwnd);
            }),
        );
    }

    pub(crate) fn refresh(&self) {
        if self.registration != 0 {
            post_record_refresh(self.hwnd);
        }
    }

    fn read<T>(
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
            if row < 0 {
                String::new()
            } else {
                provider.get_text(row, col)
            }
        })
        .or_else(|| self.empty_value(column))
    }

    pub(crate) fn data(&self, column: &str) -> Option<Vec<u8>> {
        self.read(column, |provider, row, col| {
            if row < 0 {
                Vec::new()
            } else {
                provider.get_data(row, col)
            }
        })
        .or_else(|| self.empty_value(column))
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
        })
        .or_else(|| self.empty_value::<Vec<String>>(column).map(|items| (items, -1)))
    }

    fn empty_value<T: Default>(&self, column: &str) -> Option<T> {
        (self.registration != 0 && !column.is_empty()).then(T::default)
    }

    fn detach(&mut self) {
        if self.registration != 0 {
            reg_unregister_binding(self.registration);
            self.registration = 0;
        }
        if let Some(observed) = self.observed.take() {
            let ds = observed.lock().unwrap_or_else(|e| e.into_inner()).take();
            if let Some(ds) = ds {
                ds.lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .remove_observer(Arc::as_ptr(&observed) as usize);
            }
        }
    }
}

fn provider_row(record: i32, fixed_rows: i32) -> i32 {
    if record == 0 {
        -1
    } else {
        fixed_rows + record - 1
    }
}

impl Drop for RecordBinding {
    fn drop(&mut self) {
        self.detach();
    }
}

fn post_record_refresh(hwnd: usize) {
    unsafe {
        w32::PostMessageW(hwnd as Handle, WM_BOUND_RECORD_CHANGED, 0, 0);
    }
}
