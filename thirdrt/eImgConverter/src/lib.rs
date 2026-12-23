//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod codec;
pub mod commands;
mod legacy;
#[cfg(test)]
mod tests;

use edk::abi::MDataInf;
use edk::marshal::{FromArg, IntoRet};

// Preserve the original default-value metadata, including nonzero defaults.
// Direct FNE callers can also omit trailing arguments or pass an empty slot.
fn arg<'a, T: FromArg<'a>>(args: &'a [MDataInf], index: i32, default: T) -> T {
    unsafe { Option::<T>::from_arg(args.as_ptr().cast_mut(), args.len() as i32, index) }
        .unwrap_or(default)
}

fn dispatch(ret: *mut MDataInf, args: &[MDataInf], format: codec::Format) {
    let status = codec::convert(arg(args, 0, ""), arg(args, 1, ""), format);
    if let Some(out) = unsafe { ret.as_mut() } {
        unsafe { status.into_ret(out) };
    }
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);

edk::edk_scaffold_library! {
    notify_name: "eimgconverter_ProcessNotifyLib",
    guid: "8FA3AA46276847db8F28E57E7FB97B7F",
    name: "图像格式转换支持库",
    version: (2, 0, 4),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "读取 JPEG、BMP、TIFF、PNG、PCX 和 Kodak Photo CD 第三幅图像，可转换为 JPG、BMP、TIF、PNG、PPM、PGM、PBM、PCX、Softimage PIC 或 SGI。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "OpenEasy",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000图像转换\0"),
    commands: EXPORTED_COMMANDS,
}
