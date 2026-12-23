//! Windows uses the same kernel objects as the original Win32 library.
use crate::registry::lock;
use std::fs::{File, OpenOptions};
use std::os::windows::fs::OpenOptionsExt;
use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle};
use std::ptr::{null, null_mut};
use std::sync::Mutex;
use windows_sys::Win32::{
    Foundation::*,
    Storage::FileSystem::*,
    System::{Mailslots::*, Memory::*, Pipes::*},
};

fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain([0]).collect()
}
fn owned(h: HANDLE) -> Option<OwnedHandle> {
    if h.is_null() || h == INVALID_HANDLE_VALUE {
        return None;
    }
    Some(unsafe { OwnedHandle::from_raw_handle(h) })
}
fn read(h: HANDLE, count: u32) -> Option<Vec<u8>> {
    if count == 0 || count > i32::MAX as u32 {
        return None;
    }
    let mut buf = Vec::new();
    buf.try_reserve_exact(count as usize).ok()?;
    let mut received = 0;
    unsafe {
        if ReadFile(h, buf.as_mut_ptr(), count, &mut received, null_mut()) == 0 {
            return None;
        }
        buf.set_len(received as usize);
    }
    Some(buf)
}
fn write(h: HANDLE, bytes: &[u8]) -> Option<i32> {
    let n = i32::try_from(bytes.len()).ok()?;
    let mut sent = 0;
    let ok = unsafe { WriteFile(h, bytes.as_ptr(), n as u32, &mut sent, null_mut()) };
    (ok != 0).then_some(sent as i32)
}

pub struct Pipe {
    h: OwnedHandle,
    reader: Mutex<()>,
}
impl Pipe {
    pub fn native_id(&self) -> Option<i32> {
        // Windows kernel handles are interoperable between 32/64-bit clients.
        Some(self.h.as_raw_handle() as usize as i32)
    }
    pub fn create(name: &str) -> Option<Self> {
        let path = wide(&format!(r"\\.\pipe\{name}"));
        let h = owned(unsafe {
            CreateNamedPipeW(
                path.as_ptr(),
                PIPE_ACCESS_DUPLEX,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                PIPE_UNLIMITED_INSTANCES,
                128,
                128,
                0,
                null(),
            )
        })?;
        Some(Self {
            h,
            reader: Mutex::new(()),
        })
    }
    pub fn connect(name: &str, timeout: i32) -> Option<Self> {
        let path = wide(&format!(r"\\.\pipe\{name}"));
        let open = || unsafe {
            CreateFileW(
                path.as_ptr(),
                GENERIC_READ | GENERIC_WRITE,
                0,
                null(),
                OPEN_EXISTING,
                0,
                null_mut(),
            )
        };
        let mut h = open();
        if h == INVALID_HANDLE_VALUE && unsafe { GetLastError() } == ERROR_PIPE_BUSY {
            if unsafe { WaitNamedPipeW(path.as_ptr(), timeout as u32) } == 0 {
                return None;
            }
            h = open();
        }
        Some(Self {
            h: owned(h)?,
            reader: Mutex::new(()),
        })
    }
    pub fn listen(&self) -> bool {
        unsafe {
            ConnectNamedPipe(self.h.as_raw_handle(), null_mut()) != 0
                || GetLastError() == ERROR_PIPE_CONNECTED
        }
    }
    pub fn read(&self) -> Option<Vec<u8>> {
        let _guard = lock(&self.reader);
        let h = self.h.as_raw_handle();
        let mut available = 0;
        if unsafe { PeekNamedPipe(h, null_mut(), 0, null_mut(), &mut available, null_mut()) } == 0 {
            return None;
        }
        read(h, available)
    }
    pub fn write(&self, bytes: &[u8]) -> i32 {
        write(self.h.as_raw_handle(), bytes).unwrap_or(0)
    }
    pub fn disconnect(&self) {
        unsafe {
            DisconnectNamedPipe(self.h.as_raw_handle());
        }
    }
}

pub struct MailServer(OwnedHandle);
impl MailServer {
    pub fn create(name: &str) -> Option<Self> {
        let path = wide(&format!(r"\\.\mailslot\{name}"));
        owned(unsafe { CreateMailslotW(path.as_ptr(), crate::bridge::MAX_MAIL as u32, 0, null()) })
            .map(Self)
    }
    pub fn read(&self) -> Option<Vec<u8>> {
        let h = self.0.as_raw_handle();
        let mut next = 0;
        if unsafe { GetMailslotInfo(h, null_mut(), &mut next, null_mut(), null_mut()) } == 0
            || next == u32::MAX
        {
            return None;
        }
        read(h, next)
    }
}
pub struct MailClient(OwnedHandle);
impl MailClient {
    pub fn open(server: &str, name: &str) -> Option<Self> {
        let path = wide(&format!(r"\\{server}\mailslot\{name}"));
        owned(unsafe {
            CreateFileW(
                path.as_ptr(),
                GENERIC_WRITE,
                FILE_SHARE_READ,
                null(),
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                null_mut(),
            )
        })
        .map(Self)
    }
    pub fn write(&self, bytes: &[u8]) -> bool {
        write(self.0.as_raw_handle(), bytes) == Some(bytes.len() as i32)
    }
}

pub struct Mapping {
    handle: OwnedHandle,
    // Allow readers but prevent another writer or delete while the creator is alive.
    // Other writers join via the mapping name.
    _backing: Option<File>,
    size: Option<u64>,
}
impl Mapping {
    pub fn create(path: &str, create: bool, size: u64, name: Option<&str>) -> Option<Self> {
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .share_mode(FILE_SHARE_READ)
            .create(create)
            .truncate(create)
            .open(path)
            .ok()?;
        let len = if size == 0 {
            file.metadata().ok()?.len()
        } else {
            size
        };
        if len == 0 {
            return None;
        }
        let title = name.map(wide);
        let h = unsafe {
            CreateFileMappingW(
                file.as_raw_handle(),
                null(),
                PAGE_READWRITE,
                (len >> 32) as u32,
                len as u32,
                title.as_ref().map_or(null(), |v| v.as_ptr()),
            )
        };
        let existing = title.is_some() && unsafe { GetLastError() } == ERROR_ALREADY_EXISTS;
        Some(Self {
            handle: owned(h)?,
            _backing: Some(file),
            size: (!existing).then_some(len),
        })
    }
    pub fn open(name: &str) -> Option<Self> {
        if name.is_empty() {
            return None;
        }
        let handle = owned(unsafe {
            OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, 0, wide(name).as_ptr())
        })?;
        Some(Self {
            handle,
            size: None,
            _backing: None,
        })
    }
    pub fn view(&self, offset: u64, size: usize) -> Option<View> {
        let mut len = size;
        if let Some(total) = self.size {
            let remaining = total.checked_sub(offset)?;
            if remaining == 0 || size as u64 > remaining {
                return None;
            }
            if size == 0 {
                len = usize::try_from(remaining).ok()?;
            }
        }
        if len > isize::MAX as usize {
            return None;
        }
        let base = unsafe {
            MapViewOfFile(
                self.handle.as_raw_handle(),
                FILE_MAP_WRITE | FILE_MAP_READ,
                (offset >> 32) as u32,
                offset as u32,
                len,
            )
        };
        if base.Value.is_null() {
            return None;
        }
        let mut view = View { base, len };
        if len == 0 {
            // OpenFileMapping does not return a length. Limit access to the
            // actual mapped region when another process owns the section.
            let mut info: MEMORY_BASIC_INFORMATION = unsafe { std::mem::zeroed() };
            if unsafe { VirtualQuery(base.Value, &mut info, std::mem::size_of_val(&info)) } == 0 {
                return None;
            }
            view.len = info.RegionSize.min(isize::MAX as usize);
        }
        Some(view)
    }
}

pub struct View {
    base: MEMORY_MAPPED_VIEW_ADDRESS,
    len: usize,
}
// The owning FileState serializes view access, remapping and unmapping.
unsafe impl Send for View {}
impl View {
    pub fn len(&self) -> usize {
        self.len
    }
    pub fn as_mut_ptr(&self) -> *mut u8 {
        self.base.Value.cast()
    }
}
impl Drop for View {
    fn drop(&mut self) {
        unsafe {
            UnmapViewOfFile(self.base);
        }
    }
}
