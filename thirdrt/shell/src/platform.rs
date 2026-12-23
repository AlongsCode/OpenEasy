use std::ffi::OsStr;
use std::mem::size_of;
use std::os::windows::ffi::OsStrExt;
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use windows::core::{Interface, PCWSTR, PWSTR};
use windows::Win32::{
    Foundation::{
        CloseHandle, GetLastError, SetLastError, ERROR_SUCCESS, HANDLE, RPC_E_CHANGED_MODE,
    },
    Security::{
        AdjustTokenPrivileges, LookupPrivilegeValueW, SE_PRIVILEGE_ENABLED, SE_SHUTDOWN_NAME,
        TOKEN_ADJUST_PRIVILEGES, TOKEN_PRIVILEGES, TOKEN_QUERY,
    },
    Storage::FileSystem::GetTempPathW,
    System::{
        Com::{
            CoCreateInstance, CoInitializeEx, CoTaskMemFree, CoUninitialize, IPersistFile,
            CLSCTX_INPROC_SERVER, COINIT_APARTMENTTHREADED, STGM_READ,
        },
        Power::SetSystemPowerState,
        Shutdown::{
            ExitWindowsEx, EWX_FORCE, EWX_LOGOFF, EWX_POWEROFF, EWX_REBOOT, SHUTDOWN_REASON,
        },
        SystemInformation::{GetSystemDirectoryW, GetWindowsDirectoryW},
        Threading::{GetCurrentProcess, OpenProcessToken},
    },
    UI::{
        Input::KeyboardAndMouse::GetActiveWindow,
        Shell::{
            IShellLinkW, SHBrowseForFolderW, SHGetPathFromIDListEx, SHGetSpecialFolderPathW,
            ShellExecuteW, ShellLink, BIF_BROWSEINCLUDEFILES, BIF_EDITBOX, BIF_RETURNONLYFSDIRS,
            BROWSEINFOW, CSIDL_APPDATA, CSIDL_DESKTOPDIRECTORY, CSIDL_FAVORITES, CSIDL_FONTS,
            CSIDL_PERSONAL, CSIDL_PROGRAMS, CSIDL_STARTMENU, CSIDL_STARTUP, GPFIDL_DEFAULT,
        },
        WindowsAndMessaging::{
            SW_HIDE, SW_MINIMIZE, SW_SHOW, SW_SHOWMAXIMIZED, SW_SHOWMINIMIZED, SW_SHOWNA,
            SW_SHOWNORMAL,
        },
    },
};

pub(crate) struct Apartment(bool);

impl Apartment {
    pub(crate) fn enter() -> windows::core::Result<Self> {
        let status = unsafe { CoInitializeEx(None, COINIT_APARTMENTTHREADED) };
        if status == RPC_E_CHANGED_MODE {
            return Ok(Self(false));
        }
        status.ok()?;
        Ok(Self(true))
    }
}

impl Drop for Apartment {
    fn drop(&mut self) {
        if self.0 {
            unsafe { CoUninitialize() };
        }
    }
}

pub(crate) fn wide(text: impl AsRef<OsStr>) -> Vec<u16> {
    text.as_ref().encode_wide().chain(Some(0)).collect()
}

fn from_wide(text: &[u16]) -> String {
    let end = text.iter().position(|&ch| ch == 0).unwrap_or(text.len());
    String::from_utf16_lossy(&text[..end])
}

fn link_path(name: &str) -> PathBuf {
    let path = Path::new(name);
    if path.extension().is_none() {
        path.with_extension("lnk")
    } else {
        path.to_owned()
    }
}

pub(crate) fn create_shortcut(
    name: &str,
    target: &str,
    description: Option<&str>,
    arguments: Option<&str>,
    working_directory: Option<&str>,
) -> bool {
    fn save(
        name: &str,
        target: &str,
        description: Option<&str>,
        arguments: Option<&str>,
        working_directory: Option<&str>,
    ) -> windows::core::Result<()> {
        let _apartment = Apartment::enter()?;
        unsafe {
            let link: IShellLinkW = CoCreateInstance(&ShellLink, None, CLSCTX_INPROC_SERVER)?;
            link.SetPath(PCWSTR(wide(target).as_ptr()))?;
            link.SetShowCmd(SW_SHOW)?;
            if let Some(value) = description {
                link.SetDescription(PCWSTR(wide(value).as_ptr()))?;
            }
            if let Some(value) = arguments {
                link.SetArguments(PCWSTR(wide(value).as_ptr()))?;
            }
            if let Some(value) = working_directory {
                link.SetWorkingDirectory(PCWSTR(wide(value).as_ptr()))?;
            }
            link.cast::<IPersistFile>()?
                .Save(PCWSTR(wide(link_path(name)).as_ptr()), true)
        }
    }
    !name.is_empty()
        && !target.is_empty()
        && save(name, target, description, arguments, working_directory).is_ok()
}

pub(crate) fn shortcut_target(name: &str) -> String {
    fn load(name: &str) -> windows::core::Result<String> {
        let _apartment = Apartment::enter()?;
        unsafe {
            let link: IShellLinkW = CoCreateInstance(&ShellLink, None, CLSCTX_INPROC_SERVER)?;
            link.cast::<IPersistFile>()?
                .Load(PCWSTR(wide(link_path(name)).as_ptr()), STGM_READ)?;
            let mut path = vec![0u16; 32768];
            link.GetPath(&mut path, std::ptr::null_mut(), 0)?;
            Ok(from_wide(&path))
        }
    }
    if name.is_empty() {
        return String::new();
    }
    load(name).unwrap_or_default()
}

pub(crate) fn browse(title: &str, include_files: bool) -> String {
    let Ok(_apartment) = Apartment::enter() else {
        return String::new();
    };
    let title = wide(title);
    let mut display = [0u16; 260];
    let mut path = vec![0u16; 32768];
    unsafe {
        let options = BROWSEINFOW {
            hwndOwner: GetActiveWindow(),
            pszDisplayName: PWSTR(display.as_mut_ptr()),
            lpszTitle: PCWSTR(title.as_ptr()),
            ulFlags: BIF_EDITBOX
                | if include_files {
                    BIF_BROWSEINCLUDEFILES
                } else {
                    BIF_RETURNONLYFSDIRS
                },
            ..Default::default()
        };
        let item = SHBrowseForFolderW(&options);
        if item.is_null() {
            return String::new();
        }
        let found = SHGetPathFromIDListEx(item, &mut path, GPFIDL_DEFAULT).as_bool();
        CoTaskMemFree(Some(item.cast()));
        if found {
            from_wide(&path)
        } else {
            String::new()
        }
    }
}

pub(crate) fn execute(
    mode: i32,
    file: &str,
    arguments: Option<&str>,
    directory: Option<&str>,
    show: i32,
) {
    if file.is_empty() {
        return;
    }
    let _apartment = Apartment::enter();
    let verb = match mode {
        1 => windows::core::w!("edit"),
        2 => windows::core::w!("explore"),
        3 => windows::core::w!("find"),
        4 => windows::core::w!("open"),
        5 => windows::core::w!("print"),
        _ => PCWSTR::null(),
    };
    let show = match show {
        1 => SW_HIDE,
        3 => SW_SHOWMINIMIZED,
        4 => SW_SHOWMAXIMIZED,
        5 => SW_SHOWNA,
        6 => SW_MINIMIZE,
        _ => SW_SHOWNORMAL,
    };
    let arguments = arguments.map(wide);
    let directory = directory.map(wide);
    let ptr =
        |buf: &Option<Vec<u16>>| PCWSTR(buf.as_ref().map_or(std::ptr::null(), |v| v.as_ptr()));
    unsafe {
        ShellExecuteW(
            None,
            verb,
            PCWSTR(wide(file).as_ptr()),
            ptr(&arguments),
            ptr(&directory),
            show,
        );
    }
}

pub(crate) fn special_folder(kind: i32) -> String {
    let ids = [
        CSIDL_PERSONAL,
        CSIDL_FAVORITES,
        CSIDL_DESKTOPDIRECTORY,
        CSIDL_FONTS,
        CSIDL_STARTMENU,
        CSIDL_PROGRAMS,
        CSIDL_STARTUP,
        CSIDL_APPDATA,
    ];
    let mut special = [0u16; 260];
    let mut path = vec![0u16; 32768];
    let mut result = unsafe {
        match kind {
            1..=8
                if SHGetSpecialFolderPathW(
                    None,
                    &mut special,
                    ids[(kind - 1) as usize] as i32,
                    false,
                )
                .as_bool() =>
            {
                from_wide(&special)
            }
            9..=11 => {
                let count = match kind {
                    9 => GetWindowsDirectoryW(Some(&mut path)),
                    10 => GetSystemDirectoryW(Some(&mut path)),
                    _ => GetTempPathW(Some(&mut path)),
                };
                if count != 0 && (count as usize) < path.len() {
                    from_wide(&path)
                } else {
                    String::new()
                }
            }
            _ => String::new(),
        }
    };
    if !result.is_empty() && !result.ends_with('\\') {
        result.push('\\');
    }
    result
}

struct Token {
    handle: HANDLE,
    previous: Option<TOKEN_PRIVILEGES>,
}

impl Token {
    fn for_shutdown() -> windows::core::Result<Self> {
        unsafe {
            let mut handle = HANDLE::default();
            OpenProcessToken(
                GetCurrentProcess(),
                TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
                &mut handle,
            )?;
            let mut token = Self {
                handle,
                previous: None,
            };
            let mut requested = TOKEN_PRIVILEGES {
                PrivilegeCount: 1,
                ..Default::default()
            };
            LookupPrivilegeValueW(
                PCWSTR::null(),
                SE_SHUTDOWN_NAME,
                &mut requested.Privileges[0].Luid,
            )?;
            requested.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            let mut previous = TOKEN_PRIVILEGES::default();
            let mut returned = 0;
            SetLastError(ERROR_SUCCESS);
            AdjustTokenPrivileges(
                handle,
                false,
                Some(&requested),
                size_of::<TOKEN_PRIVILEGES>() as u32,
                Some(&mut previous),
                Some(&mut returned),
            )?;
            token.previous = Some(previous);
            GetLastError().ok()?;
            Ok(token)
        }
    }
}

impl Drop for Token {
    fn drop(&mut self) {
        unsafe {
            if let Some(previous) = &self.previous {
                let _ = AdjustTokenPrivileges(self.handle, false, Some(previous), 0, None, None);
            }
            let _ = CloseHandle(self.handle);
        }
    }
}

pub(crate) fn exit_windows(kind: i32, force: bool) -> bool {
    if !(1..=5).contains(&kind) {
        return false;
    }
    static LOCK: Mutex<()> = Mutex::new(());
    let Ok(_lock) = LOCK.lock() else {
        return false;
    };
    let _token = if kind == 3 {
        None
    } else {
        let Ok(token) = Token::for_shutdown() else {
            return false;
        };
        Some(token)
    };
    unsafe {
        if kind >= 4 {
            return SetSystemPowerState(kind == 4, force).is_ok();
        }
        let mut flags = match kind {
            1 => EWX_POWEROFF,
            2 => EWX_REBOOT,
            _ => EWX_LOGOFF,
        };
        if force {
            flags |= EWX_FORCE;
        }
        ExitWindowsEx(flags, SHUTDOWN_REASON(0)).is_ok()
    }
}
