//! `PB消息`（`owner_type = 0`）生命周期钩子与全部 43 条成员命令（槽位 `0..=42`）。

mod repeated;
mod scalar;

pub use repeated::*;
pub use scalar::*;

const OS_WL: edk::abi::CommandState = edk::abi::CommandState(
    edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw(),
);
