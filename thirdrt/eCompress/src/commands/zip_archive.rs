use crate::archive;
use edk::{
    abi::*,
    marshal::{FromArg, IntoRet},
    CmdEntry,
};
use std::ffi::{c_char, c_void, CStr};

struct Receiver(*mut *mut c_char);

impl<'a> FromArg<'a> for Receiver {
    unsafe fn from_arg(args: *mut MDataInf, argc: i32, index: i32) -> Self {
        Self(if !args.is_null() && index < argc {
            args.add(index as usize)
                .read_unaligned()
                .value
                .compound_data
                .cast()
        } else {
            core::ptr::null_mut()
        })
    }
}

impl Receiver {
    fn hint(&self) -> String {
        if self.0.is_null() {
            return String::new();
        }
        let previous = unsafe { self.0.read_unaligned() };
        if previous.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(previous) }
                .to_string_lossy()
                .into_owned()
        }
    }

    fn set_hint(&self, hint: &str) {
        if self.0.is_null() || hint.is_empty() {
            return;
        }
        let next = edk::host::clone_text(hint);
        if !next.is_null() {
            unsafe {
                edk::host::free(self.0.read_unaligned().cast());
                self.0.write_unaligned(next);
            }
        }
    }
}

fn pack(this: Receiver, input: &str, output: &str) -> i32 {
    let mut last = String::new();
    let result = archive::pack(input, output, archive::utf8(), &mut |_, name| {
        if !name.is_empty() {
            last.clear();
            last.push_str(name);
        }
        true
    });
    this.set_hint(&last);
    archive::status(result)
}

fn bytes(this: Receiver, input: &[u8], output: &str, name: &str) -> i32 {
    let result = archive::bytes(input, output, name, archive::utf8());
    if result.is_ok() {
        this.set_hint(name);
    }
    archive::status(result)
}

fn unpack(this: Receiver, input: &str, output: &str) -> i32 {
    let mut last = String::new();
    let result = archive::unpack(input, output, archive::utf8(), &mut |_, name| {
        if !name.is_empty() {
            last.clear();
            last.push_str(name);
        }
        true
    });
    this.set_hint(&last);
    archive::status(result)
}

fn hint(this: Receiver) -> String {
    this.hint()
}

fn submit<W: FnOnce() -> i32 + Send + 'static>(work: W) -> i64 {
    unsafe extern "C" fn run<W: FnOnce() -> i32 + Send + 'static>(
        environment: *mut c_void,
        result: *mut MDataInf,
    ) {
        let work = unsafe { Box::from_raw(environment.cast::<W>()) };
        let status = std::panic::catch_unwind(std::panic::AssertUnwindSafe(work)).unwrap_or(0);
        if !result.is_null() {
            unsafe {
                result.write_unaligned(MDataInf {
                    value: MDataValue { int_val: status },
                    dt_data_type: SDT_INT,
                });
            }
        }
    }

    let Some(runtime) = (unsafe { edk::host::async_vtable().as_ref() }) else {
        return 0;
    };
    let environment = Box::into_raw(Box::new(work));
    let task = unsafe { (runtime.spawn_blocking)(run::<W>, environment.cast()) };
    if task <= 0 {
        // A failed submission does not transfer ownership to the worker pool.
        unsafe { drop(Box::from_raw(environment)) };
    }
    task
}

fn pack_async(_: Receiver, input: &str, output: &str) -> i64 {
    let (input, output, utf8) = (input.to_owned(), output.to_owned(), archive::utf8());
    submit(move || archive::status(archive::pack(&input, &output, utf8, &mut |_, _| true)))
}

fn bytes_async(_: Receiver, input: &[u8], output: &str, name: &str) -> i64 {
    let (input, output, name, utf8) = (
        input.to_vec(),
        output.to_owned(),
        name.to_owned(),
        archive::utf8(),
    );
    submit(move || archive::status(archive::bytes(&input, &output, &name, utf8)))
}

fn unpack_async(_: Receiver, input: &str, output: &str) -> i64 {
    let (input, output, utf8) = (input.to_owned(), output.to_owned(), archive::utf8());
    submit(move || archive::status(archive::unpack(&input, &output, utf8, &mut |_, _| true)))
}

macro_rules! method {
    ($entry:ident, $export:ident, $original:path, $method:ident, $return:ty $(, $index:literal => $arg:ty)*
        $(; async $name:literal, $english:literal, $explain:literal)?) => {
        #[allow(non_snake_case)]
        #[cfg_attr(feature = "static-lib", no_mangle)]
        unsafe extern "C" fn $export(ret: *mut MDataInf, argc: i32, args: *mut MDataInf) {
            let result: $return = std::panic::catch_unwind(|| {
                $method(Receiver::from_arg(args, argc, 0), $(<$arg>::from_arg(args, argc, $index)),*)
            }).unwrap_or_default();
            if let Some(ret) = ret.as_mut() {
                result.into_ret(ret);
            }
        }
        pub const $entry: CmdEntry = {
            let mut entry = $original;
            entry.owner_type = Some(1);
            entry.info.state = cmd_os(OsFlag::ALL);
            $(
                entry.info.name = edk::cstr!($name);
                entry.info.eg_name = edk::cstr!($english);
                entry.info.explain = edk::cstr!($explain);
                // The trampoline returns a task ID. Metadata describes the value obtained after waiting.
                entry.info.state = CommandState(entry.info.state.raw() | CommandState::ASYNC.raw());
            )?
            entry.symbol = edk::cstr!(stringify!($export));
            entry.func = $export;
            entry
        };
    };
}

method!(PACK, ecompress_ZipArchive_Pack, super::class_zip_folder_to_zip::CMD, pack, i32, 1 => &str, 2 => &str);
method!(BYTES, ecompress_ZipArchive_Bytes, super::class_zip_bin_to_zip::CMD, bytes, i32, 1 => &[u8], 2 => &str, 3 => &str);
method!(UNPACK, ecompress_ZipArchive_Unpack, super::class_zip_zip_to_folder::CMD, unpack, i32, 1 => &str, 2 => &str);
method!(
    HINT,
    ecompress_ZipArchive_Hint,
    super::class_zip_get_zip_info::CMD,
    hint,
    String
);
method!(PACK_ASYNC, ecompress_ZipArchive_PackAsync, PACK, pack_async, i64, 1 => &str, 2 => &str;
    async "压缩_异步", "PackAsync", "在后台压缩文件或文件夹。等待后返回 1 成功、0 失败、-1 参数错误。");
method!(BYTES_ASYNC, ecompress_ZipArchive_BytesAsync, BYTES, bytes_async, i64, 1 => &[u8], 2 => &str, 3 => &str;
    async "字节集压缩_异步", "BytesAsync", "在后台将字节集压缩到 ZIP。等待后返回 1 成功、0 失败、-1 参数错误。");
method!(UNPACK_ASYNC, ecompress_ZipArchive_UnpackAsync, UNPACK, unpack_async, i64, 1 => &str, 2 => &str;
    async "解压_异步", "UnpackAsync", "在后台解压 ZIP。等待后返回 1 成功、0 失败、-1 参数错误。");
