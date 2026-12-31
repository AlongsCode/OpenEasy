//! Construct owned text and binary command results directly in the host heap.

use core::{mem::MaybeUninit, ptr, slice};
use edk::abi::{DataType, MDataInf, SDT_BIN, SDT_TEXT};

pub type HostText = HostBuffer<SDT_TEXT>;
pub type HostBinary = HostBuffer<SDT_BIN>;
pub struct HostBuffer<const KIND: DataType>(*mut u8);

pub struct Writer<'a> {
    data: &'a mut [MaybeUninit<u8>],
    used: usize,
}

impl Writer<'_> {
    pub fn push(&mut self, bytes: &[u8]) -> &mut [u8] {
        let dest = &mut self.data[self.used..][..bytes.len()];
        self.used += bytes.len();
        unsafe {
            let p = dest.as_mut_ptr().cast::<u8>();
            ptr::copy_nonoverlapping(bytes.as_ptr(), p, bytes.len());
            slice::from_raw_parts_mut(p, bytes.len())
        }
    }

    pub fn fill(&mut self, byte: u8, count: usize) {
        let dest = &mut self.data[self.used..][..count];
        unsafe { ptr::write_bytes(dest.as_mut_ptr(), byte, count) };
        self.used += count;
    }
}

pub fn find_bytes(data: &[u8], needle: &[u8]) -> Option<usize> {
    match needle {
        [byte] => {
            #[cfg(windows)]
            {
                extern "C" {
                    fn memchr(
                        s: *const core::ffi::c_void,
                        c: core::ffi::c_int,
                        n: usize,
                    ) -> *const core::ffi::c_void;
                }
                let p = unsafe { memchr(data.as_ptr().cast(), *byte as core::ffi::c_int, data.len()) };
                if p.is_null() {
                    None
                } else {
                    Some(p as usize - data.as_ptr() as usize)
                }
            }
            #[cfg(not(windows))]
            {
                memx::memchr(data, *byte)
            }
        }
        _ => memx::memmem(data, needle),
    }
}

impl<const KIND: DataType> HostBuffer<KIND> {
    pub fn build(capacity: usize, fill: impl FnOnce(&mut Writer<'_>)) -> Self {
        Self::build_with(capacity, super::core_app::alloc_command_output, fill)
    }

    pub fn filled(len: usize, byte: u8) -> Self {
        if len > i32::MAX as usize - 16 {
            return Self::build_with(0, super::core_app::alloc_command_output, |_| {});
        }
        Self::build_with(len, super::core_app::alloc_command_output, |out| out.fill(byte, len))
    }

    fn build_with(
        capacity: usize,
        alloc: impl FnOnce(usize) -> *mut core::ffi::c_void,
        fill: impl FnOnce(&mut Writer<'_>),
    ) -> Self {
        let (header, suffix) = if KIND == SDT_BIN { (8, 0) } else { (0, 1) };
        if capacity > i32::MAX as usize - 16 || capacity + header + suffix > isize::MAX as usize {
            edk::host::report_error("command result exceeds ABI size limit");
            return Self(ptr::null_mut());
        }
        let buf = Self(alloc(capacity + header + suffix).cast());
        if !buf.0.is_null() {
            unsafe {
                let data = buf.0.add(header).cast::<MaybeUninit<u8>>();
                let mut writer = Writer {
                    data: slice::from_raw_parts_mut(data, capacity),
                    used: 0,
                };
                fill(&mut writer);
                if KIND == SDT_BIN {
                    buf.0.cast::<i32>().write_unaligned(1);
                    buf.0
                        .add(4)
                        .cast::<i32>()
                        .write_unaligned(writer.used as i32);
                } else {
                    buf.0.add(writer.used).write(0);
                }
            }
        }
        buf
    }

    pub fn copy(bytes: &[u8]) -> Self {
        Self::build(bytes.len(), |out| {
            out.push(bytes);
        })
    }

    pub fn repeat(bytes: &[u8], count: i32) -> Self {
        if bytes.is_empty() || count <= 0 {
            return Self::copy(&[]);
        }
        let Some(len) = bytes.len().checked_mul(count as usize) else {
            return Self::copy(&[]);
        };
        if len > i32::MAX as usize - 16 {
            return Self::copy(&[]);
        }
        Self::build(len, |out| {
            if bytes.len() == 1 {
                out.fill(bytes[0], len);
                return;
            }
            out.push(bytes);
            // Each copy reads only the initialized prefix and at most doubles it.
            while out.used < len {
                let count = out.used.min(len - out.used);
                let (prefix, tail) = out.data.split_at_mut(out.used);
                tail[..count].copy_from_slice(&prefix[..count]);
                out.used += count;
            }
        })
    }

    pub fn replace(data: &[u8], needle: &[u8], rep: &[u8], start: usize, limit: usize) -> Self {
        if needle.is_empty() || limit == 0 || start >= data.len() {
            return Self::copy(data);
        }
        let Some(first) = find_bytes(&data[start..], needle).map(|i| start + i) else {
            return Self::copy(data);
        };
        if rep.len() == needle.len() {
            return Self::build(data.len(), |out| {
                let mut cursor = 0;
                let mut pos = first;
                let mut remaining = limit;
                loop {
                    out.push(&data[cursor..pos]);
                    out.push(rep);
                    cursor = pos + needle.len();
                    remaining -= 1;
                    if remaining == 0 {
                        break;
                    }
                    let Some(rel) = find_bytes(&data[cursor..], needle) else {
                        break;
                    };
                    pos = cursor + rel;
                }
                out.push(&data[cursor..]);
            });
        }
        let mut hits = smallvec::SmallVec::<[usize; 64]>::new();
        hits.push(first);
        let mut next = first + needle.len();
        while hits.len() < limit {
            let Some(rel) = find_bytes(&data[next..], needle) else {
                break;
            };
            let pos = next + rel;
            hits.push(pos);
            next = pos + needle.len();
        }
        let count = hits.len();
        let len = (data.len() - count * needle.len()).saturating_add(count.saturating_mul(rep.len()));
        Self::build(len, |out| {
            let mut cursor = 0;
            for pos in hits {
                out.push(&data[cursor..pos]);
                out.push(rep);
                cursor = pos + needle.len();
            }
            out.push(&data[cursor..]);
        })
    }

    pub fn write_to(self, ret: *mut MDataInf) {
        if !ret.is_null() {
            unsafe {
                (*ret).dt_data_type = KIND;
                edk::IntoRet::into_ret(self, &mut *ret);
            }
        }
    }
}

impl HostText {
    pub fn slice(text: &str, range: core::ops::Range<usize>) -> Self {
        match text.get(range.clone()) {
            Some(part) => Self::copy(part.as_bytes()),
            None => Self::copy(String::from_utf8_lossy(&text.as_bytes()[range]).as_bytes()),
        }
    }
}

impl<const KIND: DataType> Drop for HostBuffer<KIND> {
    fn drop(&mut self) {
        edk::host::free(self.0.cast());
    }
}

impl<const KIND: DataType> edk::RetMeta for HostBuffer<KIND> {
    const RET_TYPE: DataType = KIND;
}

impl<const KIND: DataType> edk::IntoRet for HostBuffer<KIND> {
    unsafe fn into_ret(self, out: &mut MDataInf) {
        if KIND == SDT_BIN {
            out.value.bin_ptr = self.0;
        } else {
            out.value.text_ptr = self.0.cast();
        }
        core::mem::forget(self);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::CStr;
    use core::sync::atomic::{AtomicUsize, Ordering};
    use edk::abi::{NotifyParam, NotifyRet, NotifySys};
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    static ERR_HITS: AtomicUsize = AtomicUsize::new(0);

    fn map() -> &'static Mutex<HashMap<usize, Layout>> {
        static M: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
        M.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let layout = Layout::from_size_align(p1.max(1), 8).unwrap();
                let p = alloc_zeroed(layout);
                map().lock().unwrap().insert(p as usize, layout);
                p as usize
            }
            NotifySys::NRS_MFREE => {
                if let Some(layout) = map().lock().unwrap().remove(&p1) {
                    dealloc(p1 as *mut u8, layout);
                }
                0
            }
            NotifySys::NRS_RUNTIME_ERR => {
                ERR_HITS.fetch_add(1, Ordering::SeqCst);
                0
            }
            _ => 0,
        }
    }

    #[test]
    fn repeat_overflow_returns_empty_without_runtime_error() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        let before = ERR_HITS.load(Ordering::SeqCst);

        let text = HostText::repeat(b"ABC", i32::MAX);
        assert!(!text.0.is_null());
        assert_eq!(unsafe { CStr::from_ptr(text.0.cast()).to_bytes() }, b"");

        let bin = HostBinary::repeat(&[1, 2, 3], i32::MAX);
        assert!(!bin.0.is_null());
        assert_eq!(unsafe { edk::marshal::bin_to_slice(bin.0) }, &[]);

        assert_eq!(ERR_HITS.load(Ordering::SeqCst), before);
        drop(text);
        drop(bin);
        edk::host::set_notify_sys(prev);
    }

    #[cfg(not(feature = "win32-provider"))]
    #[test]
    fn mid_returns_empty_for_non_positive_start() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));

        let r0 = crate::commands::ert_text::fn_mid("Normal", 0, 4);
        assert_eq!(unsafe { CStr::from_ptr(r0.0.cast()).to_bytes() }, b"");
        let rneg = crate::commands::ert_text::fn_mid("Normal", -2, 4);
        assert_eq!(unsafe { CStr::from_ptr(rneg.0.cast()).to_bytes() }, b"");
        let rok = crate::commands::ert_text::fn_mid("Normal", 2, 3);
        assert_eq!(unsafe { CStr::from_ptr(rok.0.cast()).to_bytes() }, b"orm");

        drop(r0);
        drop(rneg);
        drop(rok);
        edk::host::set_notify_sys(prev);
    }
}
