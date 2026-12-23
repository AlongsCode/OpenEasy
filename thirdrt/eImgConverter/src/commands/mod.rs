//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod convert_to_bmp;
pub mod convert_to_jpeg;
pub mod convert_to_pbm;
pub mod convert_to_pcx;
pub mod convert_to_pgm;
pub mod convert_to_pics;
pub mod convert_to_png;
pub mod convert_to_ppm;
pub mod convert_to_sgi;
pub mod convert_to_tiff;

pub const COMMANDS: [edk::CmdEntry; 10] = [
    convert_to_jpeg::CMD,
    convert_to_bmp::CMD,
    convert_to_tiff::CMD,
    convert_to_png::CMD,
    convert_to_ppm::CMD,
    convert_to_pgm::CMD,
    convert_to_pbm::CMD,
    convert_to_pcx::CMD,
    convert_to_pics::CMD,
    convert_to_sgi::CMD,
];
