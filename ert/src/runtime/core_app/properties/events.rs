//! 窗口与组件事件分发（`NRS_EVENT_NOTIFY` 与 `NRS_EVENT_NOTIFY2`）。

use crate::runtime::core_app::*;

fn begin_process_event(form_id: u32, unit_id: u32, event_index: i32) -> Option<usize> {
    if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
        return None;
    }
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    let Some(form) = g.forms.find_form(form_id) else {
        return None;
    };
    let effective_uid = if unit_id != 0 {
        unit_id
    } else {
        form.main_unit_id()
    };
    let address = form.find_event_handler(unit_id, event_index)?;
    g.event_form_id = form_id;
    g.event_unit_id = effective_uid;
    Some(address)
}

fn end_process_event() {
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.event_form_id = 0;
}

/// Unified C-ABI event adapter invocation shared across all architectures.
/// A zero `dt_data_type` (`SDT_NULL`) means the handler returned without an explicit value.
fn invoke_typed_event(address: usize, args: &mut [EventArgValue]) -> MDataInf {
    type Adapter = unsafe extern "C" fn(u32, *mut EventArgValue, *mut MDataInf);
    let adapter: Adapter = unsafe { core::mem::transmute(address) };
    let mut result = MDataInf::zeroed();
    unsafe { adapter(args.len() as u32, args.as_mut_ptr(), &mut result) };
    result
}

pub fn process_event1(notify: &mut EventNotify) -> i32 {
    if notify.arg_count < 0 || notify.arg_count > 5 {
        return 0;
    }
    let Some(address) = begin_process_event(notify.form_id, notify.unit_id, notify.event_index) else {
        return 0;
    };
    let count = notify.arg_count as usize;
    let mut slots = [EventArgValue::zeroed(); 5];
    for (slot, value) in slots[..count].iter_mut().zip(&notify.arg_value) {
        slot.inf.dt_data_type = SDT_INT;
        slot.inf.value.int_val = *value;
    }
    let result = invoke_typed_event(address, &mut slots[..count]);
    notify.has_ret_val = (result.dt_data_type != SDT_NULL) as i32;
    notify.ret_val = unsafe { result.value.int_val };
    end_process_event();
    1
}

pub fn process_event2(notify: &mut EventNotify2) -> i32 {
    if notify.arg_count < 0 || notify.arg_count > MAX_EVENT2_ARG_COUNT as i32 {
        return 0;
    }
    let Some(address) = begin_process_event(notify.form_id, notify.unit_id, notify.event_index) else {
        return 0;
    };
    notify.ret_data = invoke_typed_event(address, &mut notify.args[..notify.arg_count as usize]);
    notify.has_ret_val = (notify.ret_data.dt_data_type != SDT_NULL) as i32;
    end_process_event();
    1
}
