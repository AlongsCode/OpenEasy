//! Shared Pure-Win32 2D Drawing Infrastructure.
//! Consumed by `draw_panel` (`[7] 画板`), `label` (`[9] 标签`), and `printer` (`[32] 打印机`).

#[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
pub(crate) mod gdi;

mod bitmap;
mod gradient;
mod picture;
mod resources;

pub(crate) use bitmap::*;
pub(crate) use gradient::*;
pub(crate) use picture::*;
pub(crate) use resources::*;
