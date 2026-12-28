//! Local IPC for Linux and Android. Socket files and mapping names are scoped to one UID.
use crate::registry::lock;
use std::ffi::OsStr;
use std::fs::{self, File, OpenOptions, TryLockError};
use std::io::{Read, Write};
use std::os::fd::{AsRawFd, FromRawFd};
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::{DirBuilderExt, MetadataExt, OpenOptionsExt};
use std::os::unix::net::{UnixDatagram, UnixListener, UnixStream};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Condvar, Mutex};
use std::time::{Duration, Instant};

pub type View = memmap2::MmapRaw;

fn directory() -> Option<PathBuf> {
    let uid = unsafe { libc::geteuid() };
    #[cfg(target_os = "linux")]
    let path = PathBuf::from(format!("/tmp/easy-ipc-{uid}"));
    // Android applications use their own cache directory via the host's TMPDIR.
    #[cfg(target_os = "android")]
    let path = std::env::temp_dir().join(format!("easy-ipc-{uid}"));
    match fs::DirBuilder::new().mode(0o700).create(&path) {
        Ok(()) => (),
        Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => (),
        _ => return None,
    }
    let meta = path.symlink_metadata().ok()?;
    (meta.is_dir() && meta.uid() == uid && meta.mode() & 0o077 == 0).then_some(path)
}

fn path_for(kind: &str, name: &str) -> Option<PathBuf> {
    if name.is_empty() {
        return None;
    }
    // Stable between separate executables and compiler versions.
    let hash = name.bytes().fold(0xcbf29ce484222325u64, |h, b| {
        (h ^ u64::from(b)).wrapping_mul(0x100000001b3)
    });
    Some(directory()?.join(format!("{kind}-{hash:016x}")))
}

// Serialize name changes only, never wait on a socket while holding this lock.
fn gate(path: &Path) -> Option<File> {
    let file = File::open(path.parent()?).ok()?;
    file.lock().ok()?;
    Some(file)
}

// Every live owner holds a shared lock. An unlocked entry left by a crashed
// process may be reclaimed but must never be treated as a live mapping.
struct Name {
    path: PathBuf,
    file: File,
}
impl Name {
    fn acquire(path: &Path, create: bool) -> Option<Self> {
        let key = path.with_extension("lock");
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(create)
            .mode(0o600)
            .custom_flags(libc::O_NOFOLLOW)
            .open(key)
            .ok()?;
        match (file.try_lock(), create) {
            (Ok(()), true) => {
                file.set_len(0).ok()?;
            }
            (Err(TryLockError::WouldBlock), false) => (),
            _ => return None,
        }
        file.lock_shared().ok()?;
        Some(Self {
            path: path.into(),
            file,
        })
    }

    fn bind<T>(
        kind: &str,
        name: &str,
        bind: impl FnOnce(&Path) -> std::io::Result<T>,
    ) -> Option<(T, Self)> {
        let path = path_for(kind, name)?;
        let guard = gate(&path)?;
        let entry = Self::acquire(&path, true)?;
        let _ = fs::remove_file(&path);
        let socket = bind(&path);
        drop(guard);
        Some((socket.ok()?, entry))
    }
}
impl Drop for Name {
    fn drop(&mut self) {
        let Some(_guard) = gate(&self.path) else {
            return;
        };
        if self.file.try_lock().is_ok() {
            let _ = fs::remove_file(&self.path);
            let _ = fs::remove_file(self.path.with_extension("lock"));
        }
    }
}

pub struct Pipe {
    listener: Option<(UnixListener, Name)>,
    stream: Mutex<Option<Arc<UnixStream>>>,
    accepting: Mutex<()>,
}

impl Pipe {
    pub fn native_id(&self) -> Option<i32> {
        None
    }
    pub fn is_server(&self) -> bool {
        self.listener.is_some()
    }
    pub fn create(name: &str) -> Option<Self> {
        let listener = Name::bind("pipe", name, |p| UnixListener::bind(p))?;
        Some(Self {
            listener: Some(listener),
            stream: Mutex::new(None),
            accepting: Mutex::new(()),
        })
    }
    pub fn listen(&self) -> bool {
        let Ok(_accept) = self.accepting.try_lock() else {
            return false;
        };
        let Some((listener, _)) = &self.listener else {
            return false;
        };
        if lock(&self.stream).is_some() {
            return false;
        }
        let Ok((stream, _)) = listener.accept() else {
            return false;
        };
        *lock(&self.stream) = Some(Arc::new(stream));
        true
    }
    pub fn connect(name: &str, timeout: i32) -> Option<Self> {
        let path = path_for("pipe", name)?;
        let bytes = path.as_os_str().as_bytes();
        let mut addr: libc::sockaddr_un = unsafe { std::mem::zeroed() };
        if bytes.len() >= addr.sun_path.len() {
            return None;
        }
        addr.sun_family = libc::AF_UNIX as _;
        for (dst, src) in addr.sun_path.iter_mut().zip(bytes) {
            *dst = *src as _;
        }
        // A full AF_UNIX backlog reports EAGAIN. Respect the caller's timeout
        // even then, without imposing a timeout on subsequent reads/writes.
        let started = Instant::now();
        let stream = loop {
            let fd = unsafe {
                libc::socket(
                    libc::AF_UNIX,
                    libc::SOCK_STREAM | libc::SOCK_NONBLOCK | libc::SOCK_CLOEXEC,
                    0,
                )
            };
            if fd < 0 {
                return None;
            }
            let stream = unsafe { UnixStream::from_raw_fd(fd) };
            let result = unsafe {
                libc::connect(
                    fd,
                    (&addr as *const libc::sockaddr_un).cast(),
                    std::mem::size_of_val(&addr) as _,
                )
            };
            if result == 0 {
                stream.set_nonblocking(false).ok()?;
                break stream;
            }
            if std::io::Error::last_os_error().raw_os_error() != Some(libc::EAGAIN)
                || (timeout >= 0 && started.elapsed() >= Duration::from_millis(timeout as u64))
            {
                return None;
            }
            std::thread::sleep(Duration::from_millis(1));
        };
        Some(Self {
            listener: None,
            stream: Mutex::new(Some(Arc::new(stream))),
            accepting: Mutex::new(()),
        })
    }
    pub fn read(&self) -> Option<Vec<u8>> {
        let stream = lock(&self.stream).clone()?;
        let fd = stream.as_raw_fd();
        let mut count: libc::c_int = 0;
        if unsafe { libc::ioctl(fd, libc::FIONREAD, &mut count) } != 0 || count <= 0 {
            return None;
        }
        let mut data = vec![0; count as usize];
        let got =
            unsafe { libc::recv(fd, data.as_mut_ptr().cast(), data.len(), libc::MSG_DONTWAIT) };
        if got <= 0 {
            return None;
        }
        data.truncate(got as usize);
        Some(data)
    }
    pub fn write(&self, bytes: &[u8]) -> i32 {
        let stream = lock(&self.stream).clone();
        let Some(socket) = stream else {
            return 0;
        };
        let mut sent = 0;
        let mut stream = socket.as_ref();
        while sent < bytes.len() {
            match stream.write(&bytes[sent..]) {
                Ok(0) | Err(_) => break,
                Ok(n) => sent += n,
            }
        }
        sent as i32
    }
    pub fn disconnect(&self) {
        if let Some(s) = lock(&self.stream).take() {
            let _ = s.shutdown(std::net::Shutdown::Both);
        }
    }
    pub fn close(&self) {
        self.disconnect();
        if let Some((listener, _)) = &self.listener {
            unsafe {
                libc::shutdown(listener.as_raw_fd(), libc::SHUT_RDWR);
            }
        }
    }
}

pub struct MailServer {
    socket: UnixDatagram,
    _name: Name,
    closed: Mutex<bool>,
    wake: Condvar,
    last_empty: Mutex<Option<Instant>>,
}
impl MailServer {
    pub fn create(name: &str) -> Option<Self> {
        let (socket, key) = Name::bind("mail", name, |p| UnixDatagram::bind(p))?;
        socket.set_nonblocking(true).ok()?;
        Some(Self {
            socket,
            _name: key,
            closed: Mutex::new(false),
            wake: Condvar::new(),
            last_empty: Mutex::new(None),
        })
    }
    fn try_recv(&self) -> Option<Vec<u8>> {
        let mut bytes = vec![0; crate::bridge::MAX_MAIL];
        let n = self.socket.recv(&mut bytes).ok()?;
        bytes.truncate(n);
        Some(bytes)
    }
    pub fn read(&self) -> Option<Vec<u8>> {
        if *lock(&self.closed) {
            return None;
        }
        if let Some(bytes) = self.try_recv() {
            *lock(&self.last_empty) = None;
            return Some(bytes);
        }
        let tight = lock(&self.last_empty).is_some_and(|t| t.elapsed() < Duration::from_millis(50));
        if tight {
            let closed = lock(&self.closed);
            let (closed, _) = self
                .wake
                .wait_timeout_while(closed, Duration::from_millis(15), |c| !*c)
                .unwrap_or_else(|e| e.into_inner());
            if *closed {
                return None;
            }
            drop(closed);
            if let Some(bytes) = self.try_recv() {
                *lock(&self.last_empty) = None;
                return Some(bytes);
            }
        }
        *lock(&self.last_empty) = Some(Instant::now());
        None
    }
    pub fn close(&self) {
        *lock(&self.closed) = true;
        self.wake.notify_all();
    }
}
pub struct MailClient(UnixDatagram);
impl MailClient {
    pub fn open(host: &str, name: &str) -> Option<Self> {
        if host != "." && !host.eq_ignore_ascii_case("localhost") {
            return None;
        }
        let s = UnixDatagram::unbound().ok()?;
        s.connect(path_for("mail", name)?).ok()?;
        s.set_nonblocking(true).ok()?;
        Some(Self(s))
    }
    pub fn write(&self, bytes: &[u8]) -> bool {
        self.0.send(bytes).ok() == Some(bytes.len())
    }
    pub fn close(&self) {}
}

// Keep the actual data in the caller's ordinary file. The private registration
// holds only the path, length and identity. Check identity again on open.
pub struct Mapping {
    file: File,
    len: u64,
    _name: Option<Name>,
}

impl Mapping {
    pub fn create(path: &str, create: bool, size: u64, name: Option<&str>) -> Option<Self> {
        let mut entry = if let Some(name) = name {
            let path = path_for("map", name)?;
            let _guard = gate(&path)?;
            Some(Name::acquire(&path, true)?)
        } else {
            None
        };
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(create)
            .mode(0o600)
            .open(path)
            .ok()?;
        // Match CREATE_ALWAYS but do not truncate a file still held by a
        // cooperating mapper. Shrinking its live view could cause SIGBUS.
        if create {
            file.try_lock().ok()?;
            file.set_len(0).ok()?;
        }
        file.try_lock_shared().ok()?;
        let meta = file.metadata().ok()?;
        let len = if size == 0 { meta.len() } else { size };
        if !meta.is_file() || len == 0 {
            return None;
        }
        if len > meta.len() {
            file.set_len(len).ok()?;
        }
        if let Some(key) = &mut entry {
            let absolute = fs::canonicalize(path).ok()?;
            let _guard = gate(&key.path)?;
            for value in [len, meta.dev(), meta.ino()] {
                key.file.write_all(&value.to_le_bytes()).ok()?;
            }
            key.file.write_all(absolute.as_os_str().as_bytes()).ok()?;
        }
        Some(Self {
            file,
            len,
            _name: entry,
        })
    }
    pub fn open(name: &str) -> Option<Self> {
        let path = path_for("map", name)?;
        let guard = gate(&path)?;
        let mut key = Name::acquire(&path, false)?;
        drop(guard);
        let mut read_u64 = || {
            let mut bytes = [0; 8];
            key.file.read_exact(&mut bytes).ok()?;
            Some(u64::from_le_bytes(bytes))
        };
        let (len, dev, ino) = (read_u64()?, read_u64()?, read_u64()?);
        let mut bytes = Vec::new();
        (&mut key.file).take(4096).read_to_end(&mut bytes).ok()?;
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK)
            .open(OsStr::from_bytes(&bytes))
            .ok()?;
        file.try_lock_shared().ok()?;
        let meta = file.metadata().ok()?;
        if !meta.is_file() || meta.dev() != dev || meta.ino() != ino || meta.len() < len {
            return None;
        }
        Some(Self {
            file,
            len,
            _name: Some(key),
        })
    }

    pub fn view(&self, offset: u64, size: usize) -> Option<View> {
        let left = self.len.checked_sub(offset)?;
        if left == 0 || size as u64 > left || self.file.metadata().ok()?.len() < self.len {
            return None;
        }
        let len = if size == 0 {
            usize::try_from(left).ok()?
        } else {
            size
        };
        if len > isize::MAX as usize {
            return None;
        }
        memmap2::MmapOptions::new()
            .offset(offset)
            .len(len)
            .map_raw(&self.file)
            .ok()
    }
}
