use crate::platform::{wide, Apartment};
use edk::{
    abi::{MDataInf, DT_IS_ARY, SDT_TEXT},
    marshal::{ArrayRef, FromArg},
};
use std::ffi::OsString;
use std::os::windows::ffi::OsStringExt;
use std::path::{Path, PathBuf};
use windows::core::{Error, PCWSTR};
use windows::Win32::{
    Foundation::{ERROR_NO_MORE_FILES, HANDLE},
    Storage::FileSystem::{FindClose, FindFirstFileW, FindNextFileW, WIN32_FIND_DATAW},
    System::Com::{CoCreateInstance, CLSCTX_INPROC_SERVER},
    UI::{
        Input::KeyboardAndMouse::GetActiveWindow,
        Shell::{
            FileOperation, IFileOperation, IFileOperationProgressSink, IShellItem,
            SHCreateItemFromParsingName, SHFileOperationW, FOFX_RECYCLEONDELETE, FOF_ALLOWUNDO,
            FOF_NOCONFIRMATION, FOF_NOERRORUI, FOF_SILENT, FO_COPY, FO_MOVE, SHFILEOPSTRUCTW,
        },
    },
};

fn path_list(args: &[MDataInf]) -> Option<Vec<&str>> {
    let mut paths = Vec::new();
    for arg in args {
        let slot = std::ptr::from_ref(arg).cast_mut();
        let kind = arg.dt_data_type;
        unsafe {
            if kind == SDT_TEXT {
                paths.push(<&str>::from_arg(slot, 1, 0));
            } else if kind == SDT_TEXT | DT_IS_ARY {
                let array = ArrayRef::<&str>::from_arg(slot, 1, 0);
                paths.extend(array.iter());
            } else {
                return None;
            }
        }
    }
    if paths.is_empty() || paths.iter().any(|s| !Path::new(s).is_absolute()) {
        return None;
    }
    Some(paths)
}

pub(crate) fn transfer(args: &[MDataInf], moving: bool) -> bool {
    let Some((destination, sources)) = args.split_first() else {
        return false;
    };
    let destination = unsafe { <&str>::from_arg(std::ptr::from_ref(destination).cast_mut(), 1, 0) };
    let Some(sources) = path_list(sources) else {
        return false;
    };
    if destination.is_empty() {
        return false;
    }
    let Ok(destination) = std::path::absolute(destination) else {
        return false;
    };
    let mut source: Vec<u16> = sources.into_iter().flat_map(wide).collect();
    source.push(0);
    let mut dest = wide(destination);
    dest.push(0);
    let Ok(_apartment) = Apartment::enter() else {
        return false;
    };
    unsafe {
        let mut job = SHFILEOPSTRUCTW {
            hwnd: GetActiveWindow(),
            wFunc: if moving { FO_MOVE } else { FO_COPY },
            pFrom: PCWSTR(source.as_ptr()),
            pTo: PCWSTR(dest.as_ptr()),
            fFlags: FOF_ALLOWUNDO.0 as u16,
            ..Default::default()
        };
        SHFileOperationW(&mut job) == 0 && !job.fAnyOperationsAborted.as_bool()
    }
}

struct Search(HANDLE);

impl Drop for Search {
    fn drop(&mut self) {
        let _ = unsafe { FindClose(self.0) };
    }
}

fn expand(path: &Path) -> windows::core::Result<Vec<PathBuf>> {
    if !path.as_os_str().to_string_lossy().contains(['*', '?']) {
        return Ok(vec![path.to_owned()]);
    }
    let mut result = Vec::new();
    let Some(parent) = path.parent() else {
        return Err(Error::from_hresult(windows::core::HRESULT(
            0x80070057u32 as i32,
        )));
    };
    let mut data = WIN32_FIND_DATAW::default();
    let search = Search(unsafe { FindFirstFileW(PCWSTR(wide(path).as_ptr()), &mut data)? });
    loop {
        let name = OsString::from_wide(
            &data.cFileName[..data
                .cFileName
                .iter()
                .position(|&ch| ch == 0)
                .unwrap_or(data.cFileName.len())],
        );
        if name != "." && name != ".." {
            result.push(parent.join(name));
        }
        if let Err(error) = unsafe { FindNextFileW(search.0, &mut data) } {
            if error.code() == ERROR_NO_MORE_FILES.to_hresult() {
                return Ok(result);
            }
            return Err(error);
        }
    }
}

pub(crate) fn recycle(args: &[MDataInf]) -> bool {
    let Some((options, sources)) = args.split_first() else {
        return false;
    };
    let options = unsafe { i32::from_arg(std::ptr::from_ref(options).cast_mut(), 1, 0) };
    let Some(sources) = path_list(sources) else {
        return false;
    };
    recycle_paths(&sources, options).unwrap_or(false)
}

fn recycle_paths(sources: &[&str], options: i32) -> windows::core::Result<bool> {
    let _apartment = Apartment::enter()?;
    let mut flags = FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE;
    if options & 1 != 0 {
        flags |= FOF_NOCONFIRMATION;
    }
    if options & 2 != 0 {
        flags |= FOF_NOERRORUI;
    }
    if options & 4 != 0 {
        flags |= FOF_SILENT;
    }
    unsafe {
        let operation: IFileOperation =
            CoCreateInstance(&FileOperation, None, CLSCTX_INPROC_SERVER)?;
        operation.SetOperationFlags(flags)?;
        let mut items = 0usize;
        for pattern in sources {
            for path in expand(Path::new(pattern))? {
                let item: IShellItem =
                    SHCreateItemFromParsingName(PCWSTR(wide(path).as_ptr()), None)?;
                operation.DeleteItem(&item, None::<&IFileOperationProgressSink>)?;
                items += 1;
            }
        }
        if items == 0 {
            return Ok(false);
        }
        operation.PerformOperations()?;
        Ok(!operation.GetAnyOperationsAborted()?.as_bool())
    }
}
