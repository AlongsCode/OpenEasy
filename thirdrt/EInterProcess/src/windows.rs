//! Windows uses the same kernel objects as the original Win32 library.
use crate::registry::lock;
use std::fs::{File, OpenOptions};
use std::os::windows::fs::OpenOptionsExt;
use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle};
use std::ptr::{null, null_mut};
use std::sync::{Condvar, Mutex};
use std::time::{Duration, Instant};
use windows_sys::Win32::{
    Foundation::*,
    Storage::FileSystem::*,
    System::{IO::*, Mailslots::*, Memory::*, Pipes::*, Threading::*},
};

const PIPE_BUFFER_SIZES: [u32; 3] = [1024 * 1024, 65536, 4096];
const MAILSLOT_NO_MESSAGE: u32 = u32::MAX;
const MAIL_POLL_WINDOW: Duration = Duration::from_millis(50);
const MAIL_POLL_WAIT_MS: u32 = 15;

fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain([0]).collect()
}
fn owned(h: HANDLE) -> Option<OwnedHandle> {
    if h.is_null() || h == INVALID_HANDLE_VALUE {
        return None;
    }
    Some(unsafe { OwnedHandle::from_raw_handle(h) })
}
fn create_manual_event() -> Option<OwnedHandle> {
    owned(unsafe { CreateEventW(null(), 1, 0, null()) })
}
fn pipe_path(name: &str) -> Vec<u16> {
    if name.starts_with(r"\\") {
        wide(name)
    } else {
        wide(&format!(r"\\.\pipe\{name}"))
    }
}
fn mailslot_server_path(name: &str) -> Vec<u16> {
    if name.starts_with(r"\\") {
        wide(name)
    } else {
        wide(&format!(r"\\.\mailslot\{name}"))
    }
}
fn mailslot_client_path(server: &str, name: &str) -> Vec<u16> {
    if name.starts_with(r"\\") {
        wide(name)
    } else {
        wide(&format!(r"\\{server}\mailslot\{name}"))
    }
}

struct HandleInner {
    handle: Option<OwnedHandle>,
    closed: bool,
    inflight: usize,
}

/// Synchronizes handle lifetime against concurrent blocking/overlapped I/O so
/// `close()` cancels in-flight operations and closes the OS handle synchronously.
struct CloseableHandle {
    state: Mutex<HandleInner>,
    done: Condvar,
    close_event: OwnedHandle,
    disconnect_on_close: bool,
}

struct OpGuard<'a> {
    owner: &'a CloseableHandle,
    raw: HANDLE,
}

impl Drop for OpGuard<'_> {
    fn drop(&mut self) {
        let mut st = lock(&self.owner.state);
        st.inflight -= 1;
        if st.inflight == 0 && st.closed {
            self.owner.done.notify_all();
        }
    }
}

impl CloseableHandle {
    fn new(handle: OwnedHandle, disconnect_on_close: bool) -> Option<Self> {
        Some(Self {
            state: Mutex::new(HandleInner {
                handle: Some(handle),
                closed: false,
                inflight: 0,
            }),
            done: Condvar::new(),
            close_event: create_manual_event()?,
            disconnect_on_close,
        })
    }

    fn native_id(&self) -> Option<i32> {
        let st = lock(&self.state);
        st.handle
            .as_ref()
            .map(|h| h.as_raw_handle() as usize as i32)
    }

    fn begin_op(&self) -> Option<OpGuard<'_>> {
        let mut st = lock(&self.state);
        if st.closed {
            return None;
        }
        let raw = st.handle.as_ref()?.as_raw_handle();
        st.inflight += 1;
        Some(OpGuard { owner: self, raw })
    }

    fn close_event(&self) -> HANDLE {
        self.close_event.as_raw_handle()
    }

    fn close(&self) {
        let raw = {
            let mut st = lock(&self.state);
            st.closed = true;
            unsafe {
                SetEvent(self.close_event.as_raw_handle());
            }
            st.handle.as_ref().map(|h| h.as_raw_handle())
        };
        if let Some(h) = raw {
            unsafe {
                CancelIoEx(h, null());
            }
        }
        let old = {
            let mut st = lock(&self.state);
            while st.inflight > 0 {
                st = self.done.wait(st).unwrap_or_else(|e| e.into_inner());
            }
            st.handle.take()
        };
        if let Some(h) = old {
            if self.disconnect_on_close {
                unsafe {
                    DisconnectNamedPipe(h.as_raw_handle());
                }
            }
            drop(h);
        }
    }
}

fn read_sync(h: HANDLE, count: u32) -> Option<Vec<u8>> {
    if count > i32::MAX as u32 {
        return None;
    }
    if count == 0 {
        let mut dummy = [0u8; 1];
        let mut received = 0;
        let ok = unsafe { ReadFile(h, dummy.as_mut_ptr(), 1, &mut received, null_mut()) };
        return (ok != 0).then(Vec::new);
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
fn write_sync(h: HANDLE, bytes: &[u8]) -> Option<i32> {
    let n = i32::try_from(bytes.len()).ok()?;
    let mut sent = 0;
    let ok = unsafe { WriteFile(h, bytes.as_ptr(), n as u32, &mut sent, null_mut()) };
    (ok != 0).then_some(sent as i32)
}

pub struct Pipe {
    io: CloseableHandle,
    is_server: bool,
    reader: Mutex<()>,
}
impl Pipe {
    pub fn native_id(&self) -> Option<i32> {
        // Windows kernel handles are interoperable between 32/64-bit clients.
        self.io.native_id()
    }
    pub fn is_server(&self) -> bool {
        self.is_server
    }
    pub fn create(name: &str) -> Option<Self> {
        let path = pipe_path(name);
        let mut h = None;
        for size in PIPE_BUFFER_SIZES {
            h = owned(unsafe {
                CreateNamedPipeW(
                    path.as_ptr(),
                    PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_WRITE_THROUGH,
                    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                    PIPE_UNLIMITED_INSTANCES,
                    size,
                    size,
                    0,
                    null(),
                )
            });
            if h.is_some() {
                break;
            }
        }
        Some(Self {
            io: CloseableHandle::new(h?, true)?,
            is_server: true,
            reader: Mutex::new(()),
        })
    }
    pub fn connect(name: &str, timeout: i32) -> Option<Self> {
        let path = pipe_path(name);
        let open = || unsafe {
            CreateFileW(
                path.as_ptr(),
                GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                null(),
                OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED | FILE_FLAG_WRITE_THROUGH,
                null_mut(),
            )
        };
        let deadline = (timeout > 0).then(|| Instant::now() + Duration::from_millis(timeout as u64));
        let mut default_waited = false;
        let h = loop {
            let h = open();
            if h != INVALID_HANDLE_VALUE {
                break h;
            }
            if unsafe { GetLastError() } != ERROR_PIPE_BUSY {
                return None;
            }
            let wait_ms = if timeout == -1 {
                NMPWAIT_WAIT_FOREVER
            } else if let Some(end) = deadline {
                let Some(rem) = end.checked_duration_since(Instant::now()) else {
                    return None;
                };
                (rem.as_millis().min(u32::MAX as u128) as u32).max(1)
            } else {
                if default_waited {
                    return None;
                }
                default_waited = true;
                NMPWAIT_USE_DEFAULT_WAIT
            };
            if unsafe { WaitNamedPipeW(path.as_ptr(), wait_ms) } == 0 {
                return None;
            }
        };
        Some(Self {
            io: CloseableHandle::new(owned(h)?, false)?,
            is_server: false,
            reader: Mutex::new(()),
        })
    }
    pub fn listen(&self) -> bool {
        let Some(guard) = self.io.begin_op() else {
            return false;
        };
        let Some(ev) = create_manual_event() else {
            return false;
        };
        let mut ov: OVERLAPPED = unsafe { std::mem::zeroed() };
        ov.hEvent = ev.as_raw_handle();
        if unsafe { ConnectNamedPipe(guard.raw, &mut ov) } != 0 {
            return true;
        }
        match unsafe { GetLastError() } {
            ERROR_PIPE_CONNECTED => true,
            ERROR_IO_PENDING => {
                let handles = [ev.as_raw_handle(), self.io.close_event()];
                let wait = unsafe { WaitForMultipleObjects(2, handles.as_ptr(), 0, INFINITE) };
                let mut dummy = 0u32;
                if wait == WAIT_OBJECT_0 {
                    unsafe { GetOverlappedResult(guard.raw, &ov, &mut dummy, 0) != 0 }
                } else {
                    unsafe {
                        CancelIoEx(guard.raw, &ov);
                        let _ = GetOverlappedResult(guard.raw, &ov, &mut dummy, 1);
                    }
                    false
                }
            }
            _ => false,
        }
    }
    fn read_chunk(&self, h: HANDLE, count: u32) -> Option<Vec<u8>> {
        if count == 0 || count > i32::MAX as u32 {
            return None;
        }
        let mut buf = Vec::new();
        buf.try_reserve_exact(count as usize).ok()?;
        let ev = create_manual_event()?;
        let mut ov: OVERLAPPED = unsafe { std::mem::zeroed() };
        ov.hEvent = ev.as_raw_handle();
        let mut received = 0u32;
        let ok = unsafe { ReadFile(h, buf.as_mut_ptr(), count, &mut received, &mut ov) };
        if ok == 0 {
            if unsafe { GetLastError() } != ERROR_IO_PENDING {
                return None;
            }
            let handles = [ev.as_raw_handle(), self.io.close_event()];
            let wait = unsafe { WaitForMultipleObjects(2, handles.as_ptr(), 0, INFINITE) };
            if wait == WAIT_OBJECT_0 {
                if unsafe { GetOverlappedResult(h, &ov, &mut received, 0) } == 0 {
                    return None;
                }
            } else {
                unsafe {
                    CancelIoEx(h, &ov);
                    let _ = GetOverlappedResult(h, &ov, &mut received, 1);
                }
                return None;
            }
        }
        unsafe {
            buf.set_len(received as usize);
        }
        Some(buf)
    }
    pub fn read(&self) -> Option<Vec<u8>> {
        let _reader = lock(&self.reader);
        let guard = self.io.begin_op()?;
        let mut out = Vec::new();
        loop {
            let mut available = 0u32;
            if unsafe {
                PeekNamedPipe(
                    guard.raw,
                    null_mut(),
                    0,
                    null_mut(),
                    &mut available,
                    null_mut(),
                )
            } == 0
            {
                return (!out.is_empty()).then_some(out);
            }
            if available == 0 {
                break;
            }
            let max_left = (i32::MAX as usize).saturating_sub(out.len());
            if max_left == 0 {
                break;
            }
            let to_read = (available as usize).min(max_left) as u32;
            let Some(chunk) = self.read_chunk(guard.raw, to_read) else {
                return (!out.is_empty()).then_some(out);
            };
            if chunk.is_empty() {
                break;
            }
            if out.is_empty() {
                out = chunk;
            } else {
                out.extend_from_slice(&chunk);
            }
        }
        (!out.is_empty()).then_some(out)
    }
    pub fn write(&self, bytes: &[u8]) -> i32 {
        let Some(guard) = self.io.begin_op() else {
            return 0;
        };
        let Ok(total) = i32::try_from(bytes.len()) else {
            return 0;
        };
        let Some(ev) = create_manual_event() else {
            return 0;
        };
        let mut offset = 0usize;
        let total = total as usize;
        loop {
            unsafe {
                ResetEvent(ev.as_raw_handle());
            }
            let chunk = &bytes[offset..total];
            let mut ov: OVERLAPPED = unsafe { std::mem::zeroed() };
            ov.hEvent = ev.as_raw_handle();
            let mut sent = 0u32;
            let ok = unsafe {
                WriteFile(
                    guard.raw,
                    chunk.as_ptr(),
                    chunk.len() as u32,
                    &mut sent,
                    &mut ov,
                )
            };
            if ok == 0 {
                if unsafe { GetLastError() } != ERROR_IO_PENDING {
                    break;
                }
                let handles = [ev.as_raw_handle(), self.io.close_event()];
                let wait = unsafe { WaitForMultipleObjects(2, handles.as_ptr(), 0, INFINITE) };
                if wait == WAIT_OBJECT_0 {
                    if unsafe { GetOverlappedResult(guard.raw, &ov, &mut sent, 0) } == 0 {
                        break;
                    }
                } else {
                    unsafe {
                        CancelIoEx(guard.raw, &ov);
                        let _ = GetOverlappedResult(guard.raw, &ov, &mut sent, 1);
                    }
                    break;
                }
            }
            offset += sent as usize;
            if offset >= total || sent == 0 {
                break;
            }
        }
        offset as i32
    }
    pub fn disconnect(&self) {
        if self.is_server {
            if let Some(guard) = self.io.begin_op() {
                unsafe {
                    CancelIoEx(guard.raw, null());
                    DisconnectNamedPipe(guard.raw);
                }
            }
        } else {
            self.close();
        }
    }
    pub fn close(&self) {
        self.io.close();
    }
}

enum MailAttempt {
    Data(Vec<u8>),
    Empty,
    Error,
}

pub struct MailServer {
    io: CloseableHandle,
    reader: Mutex<()>,
    last_empty: Mutex<Option<Instant>>,
}
impl MailServer {
    pub fn create(name: &str) -> Option<Self> {
        let path = mailslot_server_path(name);
        let h = owned(unsafe { CreateMailslotW(path.as_ptr(), 0, 0, null()) })?;
        Some(Self {
            io: CloseableHandle::new(h, false)?,
            reader: Mutex::new(()),
            last_empty: Mutex::new(None),
        })
    }
    fn try_read_once(h: HANDLE) -> MailAttempt {
        let mut next = 0u32;
        if unsafe { GetMailslotInfo(h, null_mut(), &mut next, null_mut(), null_mut()) } == 0 {
            return MailAttempt::Error;
        }
        if next == MAILSLOT_NO_MESSAGE {
            return MailAttempt::Empty;
        }
        match read_sync(h, next) {
            Some(data) => MailAttempt::Data(data),
            None => MailAttempt::Error,
        }
    }
    pub fn read(&self) -> Option<Vec<u8>> {
        let _reader = lock(&self.reader);
        let guard = self.io.begin_op()?;
        match Self::try_read_once(guard.raw) {
            MailAttempt::Data(data) => {
                *lock(&self.last_empty) = None;
                return Some(data);
            }
            MailAttempt::Error => return None,
            MailAttempt::Empty => {}
        }
        let tight_poll = {
            let last = lock(&self.last_empty);
            last.is_some_and(|t| t.elapsed() < MAIL_POLL_WINDOW)
        };
        if tight_poll {
            let wait = unsafe { WaitForSingleObject(self.io.close_event(), MAIL_POLL_WAIT_MS) };
            if wait == WAIT_OBJECT_0 {
                return None;
            }
            if let MailAttempt::Data(data) = Self::try_read_once(guard.raw) {
                *lock(&self.last_empty) = None;
                return Some(data);
            }
        }
        *lock(&self.last_empty) = Some(Instant::now());
        None
    }
    pub fn close(&self) {
        self.io.close();
    }
}
pub struct MailClient {
    io: CloseableHandle,
}
impl MailClient {
    pub fn open(server: &str, name: &str) -> Option<Self> {
        let path = mailslot_client_path(server, name);
        let h = owned(unsafe {
            CreateFileW(
                path.as_ptr(),
                GENERIC_WRITE,
                FILE_SHARE_READ,
                null(),
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                null_mut(),
            )
        })?;
        Some(Self {
            io: CloseableHandle::new(h, false)?,
        })
    }
    pub fn write(&self, bytes: &[u8]) -> bool {
        let Some(guard) = self.io.begin_op() else {
            return false;
        };
        write_sync(guard.raw, bytes) == Some(bytes.len() as i32)
    }
    pub fn close(&self) {
        self.io.close();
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
