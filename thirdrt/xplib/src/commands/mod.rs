//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod fn_set_xp;

pub const COMMANDS: [edk::CmdEntry; 1] = [
    fn_set_xp::CMD,
];
