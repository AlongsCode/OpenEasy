//! Query the core's optional GUI service. This SDK never links a toolkit into a client.
pub use edk_abi::gui::*;
use edk_abi::NotifySys;

pub fn query() -> Option<&'static Table> {
    let reply = crate::host::notify(NotifySys::NAS_GET_GUI_VTABLE, 0, 0);
    // The host owns a process-lifetime table, shared across support libraries.
    unsafe { checked(reply) }
}
