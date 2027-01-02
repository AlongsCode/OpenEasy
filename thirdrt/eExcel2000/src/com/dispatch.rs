//! RAII `ComDispatch`（`IDispatch` 智能指针、ProgID 创建与属性/方法调用封装）。

use core::ffi::c_void;
use core::ptr;

use super::ffi::*;
use super::ole::{
    bstr_to_string, com_add_ref, com_release, ensure_com_initialized, format_hresult, free_bstr,
    ole_api,
};
use super::variant::Variant;

pub struct ComDispatch {
    ptr: *mut IDispatch,
}

impl ComDispatch {
    #[inline]
    pub unsafe fn from_raw_owned(ptr: *mut IDispatch) -> Option<Self> {
        if ptr.is_null() {
            None
        } else {
            Some(Self { ptr })
        }
    }

    #[inline]
    pub unsafe fn from_raw_addref(ptr: *mut IDispatch) -> Option<Self> {
        if ptr.is_null() {
            None
        } else {
            com_add_ref(ptr.cast());
            Some(Self { ptr })
        }
    }

    #[inline]
    pub fn as_raw(&self) -> *mut IDispatch {
        self.ptr
    }

    /// 依次尝试多个 ProgID 创建自动化对象（例如优先尝试 Excel，失败后默认回退到 WPS ET）。
    pub fn create_from_progids(prog_ids: &[&str]) -> Result<Self, (HRESULT, String)> {
        ensure_com_initialized();
        let Some(api) = ole_api() else {
            return Err((E_FAIL, "无法加载 ole32.dll / oleaut32.dll".to_owned()));
        };

        let mut last_hr = CO_E_CLASSSTRING;
        let mut last_err = String::new();

        for &prog_id in prog_ids {
            let wide = edk::ui::to_wide_nul(prog_id);
            let mut clsid = IID_NULL;
            let hr = unsafe { (api.clsid_from_progid)(wide.as_ptr(), &mut clsid) };
            if hr != S_OK {
                last_hr = hr;
                if last_err.is_empty() {
                    let mut msg = format_hresult(hr);
                    if hr == CO_E_CLASSSTRING {
                        msg.push_str(&format!(
                            "(可能没有正确安装Office/WPS，无法创建对象\"{}\")",
                            prog_id
                        ));
                    }
                    last_err = msg;
                }
                continue;
            }
            let mut disp: *mut c_void = ptr::null_mut();
            let hr = unsafe {
                (api.co_create_instance)(
                    &clsid,
                    ptr::null_mut(),
                    CLSCTX_ALL_AUTOMATION,
                    &IID_IDISPATCH,
                    &mut disp,
                )
            };
            if hr == S_OK && !disp.is_null() {
                return Ok(Self {
                    ptr: disp as *mut IDispatch,
                });
            }
            last_hr = hr;
            last_err = format!("{} (ProgID={})", format_hresult(hr), prog_id);
        }

        Err((last_hr, last_err))
    }

    pub fn invoke_raw(
        &self,
        dispid: DISPID,
        flags: u16,
        args: &[Variant],
    ) -> Result<Variant, (HRESULT, String)> {
        let mut rgvarg: Vec<RawVariant> = args.iter().rev().map(|v| v.raw).collect();
        let mut dispid_put = DISPID_PROPERTYPUT;
        let is_put = (flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0;

        let mut params = DISPPARAMS {
            rgvarg: if rgvarg.is_empty() {
                ptr::null_mut()
            } else {
                rgvarg.as_mut_ptr()
            },
            rgdispidNamedArgs: if is_put {
                &mut dispid_put
            } else {
                ptr::null_mut()
            },
            cArgs: rgvarg.len() as u32,
            cNamedArgs: if is_put { 1 } else { 0 },
        };

        let mut result = RawVariant::empty();
        let mut excep = EXCEPINFO::default();
        let mut arg_err: u32 = 0;

        let want_result = !is_put;
        let hr = unsafe {
            ((*(*self.ptr).vtbl).Invoke)(
                self.ptr.cast(),
                dispid,
                &IID_NULL,
                LOCALE_USER_DEFAULT,
                flags,
                &mut params,
                if want_result {
                    &mut result
                } else {
                    ptr::null_mut()
                },
                &mut excep,
                &mut arg_err,
            )
        };

        if hr == S_OK {
            Ok(Variant::from_raw_owned(result))
        } else {
            let mut msg = String::new();
            unsafe {
                if !excep.bstrSource.is_null() {
                    msg.push_str(&bstr_to_string(excep.bstrSource));
                    free_bstr(excep.bstrSource);
                }
                if !excep.bstrDescription.is_null() {
                    if !msg.is_empty() {
                        msg.push_str(" - ");
                    }
                    msg.push_str(&bstr_to_string(excep.bstrDescription));
                    free_bstr(excep.bstrDescription);
                }
                if !excep.bstrHelpFile.is_null() {
                    free_bstr(excep.bstrHelpFile);
                }
            }
            if msg.is_empty() {
                msg = format_hresult(hr);
            }
            Err((hr, msg))
        }
    }

    pub fn get_prop(&self, dispid: DISPID) -> Result<Variant, (HRESULT, String)> {
        self.invoke_raw(dispid, DISPATCH_PROPERTYGET, &[])
    }

    pub fn get_prop_args(
        &self,
        dispid: DISPID,
        args: &[Variant],
    ) -> Result<Variant, (HRESULT, String)> {
        self.invoke_raw(dispid, DISPATCH_PROPERTYGET, args)
    }

    pub fn put_prop(&self, dispid: DISPID, value: Variant) -> Result<(), (HRESULT, String)> {
        let _ = self.invoke_raw(dispid, DISPATCH_PROPERTYPUT, &[value])?;
        Ok(())
    }

    pub fn call_method(
        &self,
        dispid: DISPID,
        args: &[Variant],
    ) -> Result<Variant, (HRESULT, String)> {
        self.invoke_raw(dispid, DISPATCH_METHOD, args)
    }

    pub fn get_disp(&self, dispid: DISPID) -> Option<ComDispatch> {
        self.get_prop(dispid).ok().and_then(|v| v.to_dispatch())
    }

    pub fn get_disp_args(&self, dispid: DISPID, args: &[Variant]) -> Option<ComDispatch> {
        self.get_prop_args(dispid, args)
            .ok()
            .and_then(|v| v.to_dispatch())
    }

    pub fn call_disp(&self, dispid: DISPID, args: &[Variant]) -> Option<ComDispatch> {
        self.call_method(dispid, args)
            .ok()
            .and_then(|v| v.to_dispatch())
    }

    pub fn get_bool(&self, dispid: DISPID) -> bool {
        self.get_prop(dispid).map(|v| v.to_bool()).unwrap_or(false)
    }

    pub fn get_i32(&self, dispid: DISPID) -> i32 {
        self.get_prop(dispid).map(|v| v.to_i32()).unwrap_or(0)
    }

    pub fn get_f64(&self, dispid: DISPID) -> f64 {
        self.get_prop(dispid).map(|v| v.to_f64()).unwrap_or(0.0)
    }

    pub fn get_string(&self, dispid: DISPID) -> String {
        self.get_prop(dispid)
            .map(|v| v.to_string_lossy())
            .unwrap_or_default()
    }
}

impl Clone for ComDispatch {
    fn clone(&self) -> Self {
        unsafe {
            com_add_ref(self.ptr.cast());
        }
        Self { ptr: self.ptr }
    }
}

impl Drop for ComDispatch {
    fn drop(&mut self) {
        unsafe {
            com_release(self.ptr.cast());
        }
    }
}
