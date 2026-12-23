use edk::{abi::*, ui::win32 as win};
use std::{cell::RefCell, ptr};

thread_local! {
    static HINT: RefCell<String> = const { RefCell::new(String::new()) };
}

pub fn hint() -> String {
    HINT.with(|text| text.borrow().clone())
}

pub fn progress(unit: UnitRef, id: i32, percent: i32, name: &str) -> bool {
    if !name.is_empty() {
        HINT.with(|text| *text.borrow_mut() = name.to_owned());
    }
    if edk::ui::resolve_unit_hwnd(unit).is_null() {
        return true;
    }
    let mut event = EventNotify2::new(unit.form_id, unit.unit_id, id);
    event.arg_count = 1;
    event.args[0].inf = MDataInf {
        value: MDataValue { int_val: percent },
        dt_data_type: SDT_INT,
    };
    let handled = edk::host::fire_unit_event2(&mut event);
    !handled || event.has_ret_val == 0 || unsafe { event.ret_data.value.bool_val != 0 }
}

unsafe extern "system" fn destroy(
    hwnd: Handle,
    msg: u32,
    wp: usize,
    lp: isize,
    id: usize,
    data: usize,
) -> isize {
    if msg == win::WM_NCDESTROY {
        let unit = Box::from_raw(data as *mut UnitRef);
        edk::ui::unregister_unit(id);
        edk::host::notify_unit_destroyed(unit.form_id, unit.unit_id);
    }
    win::DefSubclassProc(hwnd, msg, wp, lp)
}

unsafe extern "system" fn create(
    _: *mut Byte,
    _: i32,
    style: Dword,
    parent: Handle,
    id: u32,
    _: Handle,
    x: i32,
    y: i32,
    width: i32,
    height: i32,
    form_id: Dword,
    unit_id: Dword,
    _: Handle,
    _: Bool,
) -> HUnit {
    let class = edk::ui::to_wide_nul("STATIC");
    let caption = edk::ui::to_wide_nul("ZIP压缩");
    let hwnd = win::CreateWindowExW(
        0,
        class.as_ptr(),
        caption.as_ptr(),
        style | win::WS_CHILD | win::WS_CLIPSIBLINGS | 1,
        x,
        y,
        width,
        height,
        parent,
        id as usize as Handle,
        ptr::null_mut(),
        ptr::null_mut(),
    );
    if hwnd.is_null() {
        return 0;
    }
    let state = Box::into_raw(Box::new(UnitRef { form_id, unit_id }));
    let hunit = edk::ui::wrap_hwnd_or_fallback_with_id(hwnd, state.cast(), 0, form_id, unit_id);
    if hunit == 0 || win::SetWindowSubclass(hwnd, destroy, hunit, state as usize) == 0 {
        edk::ui::unregister_unit(hunit);
        drop(Box::from_raw(state));
        win::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

unsafe extern "system" fn property_data(_: HUnit) -> Handle {
    ptr::null_mut()
}

unsafe extern "system" fn changed(
    _: HUnit,
    _: i32,
    _: *mut UnitPropertyValue,
    _: *mut *mut core::ffi::c_char,
) -> Bool {
    0
}

unsafe extern "system" fn get_property(_: HUnit, _: i32, _: *mut UnitPropertyValue) -> Bool {
    0
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = ecompress,
    eg = ZIP,
    |id| {
        match id {
            InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create)),
            InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(changed)),
            InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(property_data)),
            InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property)),
            _ => None,
        }
    }
}
