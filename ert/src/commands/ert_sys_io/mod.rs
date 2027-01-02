//! Implementation submodules backing `commands::ert_sys_io`.
//!
//! Kept in a dedicated module directory so `src/commands/ert_sys_io.rs` remains
//! a compact EDK command descriptor table compatible with `build/commands.rs`
//! provider symbol rewriting.

pub(crate) mod console_io;
pub(crate) mod dir_ops;
pub(crate) mod file_ops;
pub(crate) mod mem_debug;
pub(crate) mod process_env;
#[cfg(test)]
mod tests;

pub(crate) use console_io::{format_console_args, write_console_stream};
pub(crate) use mem_debug::{
    alloc_runtime_mem, format_trace_line, free_runtime_mem, is_verify_zero_value,
};
