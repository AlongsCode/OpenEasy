//! Windows native example. Run with cargo run --example gui.
#![cfg_attr(windows, windows_subsystem = "windows")]

use edk::gui::{self, GuiId, Rect, Table};
use std::cell::Cell;
use std::ffi::c_void;
use std::process::ExitCode;

struct Form {
    api: &'static Table,
    input: Cell<GuiId>,
    output: Cell<GuiId>,
    apply: Cell<GuiId>,
    close: Cell<GuiId>,
}

fn rect(x: i32, y: i32, width: i32, height: i32) -> Rect {
    Rect {
        x,
        y,
        width,
        height,
    }
}

unsafe extern "system" fn event(user: *mut c_void, id: GuiId, event: u32) -> i32 {
    let form = &*user.cast::<Form>();
    let api = form.api;
    match event {
        gui::READY => {
            let frame = (api.create)(gui::FRAME, 0, rect(80, 80, 440, 240), c"Easy EDK".as_ptr());
            form.input.set((api.create)(
                gui::EDIT,
                frame,
                rect(20, 20, 380, 36),
                c"你好，易语言".as_ptr(),
            ));
            form.output.set((api.create)(
                gui::LABEL,
                frame,
                rect(20, 72, 380, 36),
                c"修改上方文字，然后点击「显示」。".as_ptr(),
            ));
            form.apply.set((api.create)(
                gui::BUTTON,
                frame,
                rect(20, 120, 110, 36),
                c"显示".as_ptr(),
            ));
            form.close.set((api.create)(
                gui::BUTTON,
                frame,
                rect(290, 120, 110, 36),
                c"关闭".as_ptr(),
            ));
            if [
                frame,
                form.input.get(),
                form.output.get(),
                form.apply.get(),
                form.close.get(),
            ]
            .contains(&0)
            {
                form.input.set(0);
                (api.quit)();
            } else {
                (api.show)(frame, 1);
            }
        }
        gui::CLICK if id == form.apply.get() => {
            let input = form.input.get();
            let n = (api.copy_text)(input, std::ptr::null_mut(), 0);
            let mut text = vec![0; n];
            if n > 0 && (api.copy_text)(input, text.as_mut_ptr(), n) == n {
                (api.set_text)(form.output.get(), text.as_ptr());
            }
        }
        gui::CLICK if id == form.close.get() => (api.quit)(),
        _ => {}
    }
    1 // Allow a user-initiated close.
}

fn main() -> ExitCode {
    // Only the standalone example installs a host. Real support libraries inherit it.
    edk::host::set_notify_sys(Some(krnln::runtime::core_app::process_notify_sys));
    let Some(api) = gui::query() else {
        eprintln!("GUI service unavailable. Check the provider beside the executable.");
        return ExitCode::FAILURE;
    };
    let form = Form {
        api,
        input: Cell::new(0),
        output: Cell::new(0),
        apply: Cell::new(0),
        close: Cell::new(0),
    };
    let ok = unsafe { (api.run)(Some(event), std::ptr::from_ref(&form).cast_mut().cast()) };
    if ok == 0 || form.input.get() == 0 {
        ExitCode::FAILURE
    } else {
        ExitCode::SUCCESS
    }
}
