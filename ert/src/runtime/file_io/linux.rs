//! Linux implementations of the non-graphical core commands.
use std::cell::RefCell;
use std::ffi::{CStr, CString};
use std::fs::{self, Metadata, ReadDir};
use std::net::{IpAddr, ToSocketAddrs};
use std::os::unix::fs::{FileTypeExt, MetadataExt, PermissionsExt};
use std::path::Path;
use std::process::{Command, Stdio};
use std::time::Instant;

fn path_or_cwd(path: Option<&str>) -> &str {
    path.filter(|p| !p.is_empty()).unwrap_or(".")
}

pub(super) fn disk_space_kb(path: Option<&str>, free: bool) -> i32 {
    let Ok(path) = CString::new(path_or_cwd(path)) else {
        return -1;
    };
    let mut info = std::mem::MaybeUninit::<libc::statvfs>::uninit();
    let info = unsafe {
        if libc::statvfs(path.as_ptr(), info.as_mut_ptr()) != 0 {
            return -1;
        }
        info.assume_init()
    };
    let blocks = if free { info.f_bavail } else { info.f_blocks };
    // Keep the signed 32-bit KB ABI. Saturate large volumes instead of wrapping.
    (u128::from(blocks) * u128::from(info.f_frsize) / 1024).min(i32::MAX as u128) as i32
}

pub(super) fn disk_label(path: Option<&str>) -> Option<String> {
    let meta = fs::metadata(path_or_cwd(path)).ok()?;
    let dev = if meta.file_type().is_block_device() {
        meta.rdev()
    } else {
        meta.dev()
    };
    for entry in fs::read_dir("/dev/disk/by-label").ok()?.flatten() {
        let Ok(target) = fs::metadata(entry.path()) else {
            continue;
        };
        if target.file_type().is_block_device() && target.rdev() == dev {
            let name = entry.file_name();
            let mut bytes = name.as_encoded_bytes();
            let mut result = Vec::new();
            while !bytes.is_empty() {
                if let [b'\\', b'x', a, b, rest @ ..] = bytes {
                    let n = (*a as char).to_digit(16)? * 16 + (*b as char).to_digit(16)?;
                    result.push(n as u8);
                    bytes = rest;
                } else {
                    result.push(bytes[0]);
                    bytes = &bytes[1..];
                }
            }
            return String::from_utf8(result).ok();
        }
    }
    None
}

fn attributes(path: &Path, meta: &Metadata) -> i32 {
    let hidden = path
        .file_name()
        .is_some_and(|name| name.as_encoded_bytes().starts_with(b"."));
    i32::from(meta.permissions().readonly())
        | (i32::from(hidden) << 1)
        | (i32::from(meta.is_dir()) << 4)
}

pub(super) fn get_attr(path: &str) -> i32 {
    fs::metadata(path).map_or(-1, |meta| attributes(Path::new(path), &meta))
}

pub(super) fn set_attr(path: &str, attr: i32) -> bool {
    let Ok(meta) = fs::metadata(path) else {
        return false;
    };
    // Hidden names require a rename. Do not silently accept a request to set
    // unsupported DOS attributes or change a directory into a regular file.
    if attr & !0x13 != 0 || attr & 0x12 & !attributes(Path::new(path), &meta) != 0 {
        return false;
    }
    let mut permissions = meta.permissions();
    let mode = permissions.mode();
    let new_mode = if attr & 1 != 0 {
        mode & !0o222
    } else if mode & 0o222 == 0 {
        mode | 0o200
    } else {
        mode
    };
    if mode == new_mode {
        return true;
    }
    permissions.set_mode(new_mode);
    fs::set_permissions(path, permissions).is_ok()
}

struct Search {
    dir: ReadDir,
    pattern: String,
    filter: i32,
}

thread_local! {
    static SEARCH: RefCell<Option<Search>> = const { RefCell::new(None) };
}

pub(super) fn close_search() {
    SEARCH.with(|s| s.borrow_mut().take());
    CURSORS.with(|s| s.borrow_mut().clear());
}

// Only '*' and '?' are special. Match Unicode scalar values independently of
// the process locale, including when the host uses the default C locale.
fn tail(s: &str) -> &str {
    let mut chars = s.chars();
    chars.next();
    chars.as_str()
}

fn matches_name(mut pat: &str, mut name: &str) -> bool {
    let mut star = None;
    while !name.is_empty() {
        if let Some(after) = pat.strip_prefix('*') {
            pat = after;
            star = Some((after, name));
        } else if let Some(c) = pat
            .chars()
            .next()
            .filter(|&c| c == '?' || name.starts_with(c))
        {
            pat = &pat[c.len_utf8()..];
            name = tail(name);
        } else if let Some((after, remaining)) = star {
            if remaining.is_empty() {
                return false;
            }
            name = tail(remaining);
            star = Some((after, name));
            pat = after;
        } else {
            return false;
        }
    }
    pat.trim_matches('*').is_empty()
}

fn search(state: &mut Option<Search>, pattern: Option<&str>, attr: Option<i32>) -> Option<String> {
    if let Some(pat) = pattern.filter(|s| !s.is_empty()) {
        state.take();
        let path = Path::new(pat);
        let parent = path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or(Path::new("."));
        let pattern = path.file_name()?.to_str()?;
        *state = Some(Search {
            dir: fs::read_dir(parent).ok()?,
            pattern: if pattern == "*.*" { "*" } else { pattern }.to_owned(),
            filter: attr.unwrap_or(-1),
        });
    }
    let s = state.as_mut()?;
    for entry in s.dir.by_ref().flatten() {
        let Ok(name) = entry.file_name().into_string() else {
            continue;
        };
        if !matches_name(&s.pattern, &name) {
            continue;
        }
        let path = entry.path();
        let Ok(meta) = fs::metadata(&path) else {
            continue;
        };
        let flags = attributes(&path, &meta) as u32;
        if super::disk::dir_entry_matches(
            flags,
            &name,
            s.filter,
            s.filter != -1 && s.filter & 16 != 0,
            s.filter != -1 && s.filter & 0x37 == 16,
        ) {
            return Some(name);
        }
    }
    state.take();
    None
}

pub(super) fn dir_find(pattern: Option<&str>, attr: Option<i32>) -> Option<String> {
    SEARCH.with(|cell| search(&mut cell.borrow_mut(), pattern, attr))
}

// easycl emits a separate opaque cursor in every procedure's stack frame.
// Keep those searches independent from the direct command and from each other.
thread_local! {
    static CURSORS: RefCell<std::collections::HashMap<usize,Search>> = RefCell::new(std::collections::HashMap::new());
}

pub(crate) fn find_next(cursor: &mut usize, pattern: Option<&str>, attr: i32) -> Option<String> {
    CURSORS.with(|slot| {
        let mut cursors = slot.borrow_mut();
        let mut state = cursors.remove(cursor);
        let name = search(&mut state, pattern, Some(attr));
        if let Some(s) = state {
            if *cursor == 0 {
                static NEXT: std::sync::atomic::AtomicUsize =
                    std::sync::atomic::AtomicUsize::new(1);
                *cursor = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
            }
            cursors.insert(*cursor, s);
        } else {
            *cursor = 0;
        }
        name
    })
}

pub(crate) fn find_close(cursor: usize) {
    CURSORS.with(|slot| slot.borrow_mut().remove(&cursor));
}

pub(crate) fn command(line: &str) -> Option<Command> {
    // As for CreateProcess, invoking a shell must be explicit.
    let words = shlex::split(line)?;
    let (exe, args) = words.split_first()?;
    if exe.is_empty() {
        return None;
    }
    let mut cmd = Command::new(exe);
    cmd.args(args);
    Some(cmd)
}

pub(super) fn run(line: &str, wait: bool) -> bool {
    let Some(mut cmd) = command(line) else {
        return false;
    };
    if wait {
        return cmd.status().is_ok();
    }
    // Create the waiter before spawning the process so a failed thread
    // allocation never strands an unreapable child.
    let (tx, rx) = std::sync::mpsc::sync_channel(1);
    std::thread::Builder::new()
        .spawn(move || {
            let child = cmd.spawn();
            let _ = tx.send(child.is_ok());
            if let Ok(mut child) = child {
                let _ = child.wait();
            }
        })
        .is_ok()
        && rx.recv().unwrap_or(false)
}

pub(super) fn uptime_ms() -> i32 {
    let mut time = libc::timespec {
        tv_sec: 0,
        tv_nsec: 0,
    };
    if unsafe { libc::clock_gettime(libc::CLOCK_BOOTTIME, &mut time) } != 0 {
        return 0;
    }
    (time.tv_sec * 1000 + time.tv_nsec / 1_000_000) as i32
}

pub(super) fn hostname() -> String {
    let mut name = [0u8; 256];
    if unsafe { libc::gethostname(name.as_mut_ptr().cast(), name.len()) } != 0 {
        return String::new();
    }
    CStr::from_bytes_until_nul(&name)
        .map_or_else(|_| String::new(), |s| s.to_string_lossy().into_owned())
}

fn resolve(host: &str) -> Option<IpAddr> {
    let mut addresses = (host, 0).to_socket_addrs().ok()?;
    let first = addresses.next()?.ip();
    if first.is_ipv4() {
        return Some(first);
    }
    Some(
        addresses
            .map(|a| a.ip())
            .find(IpAddr::is_ipv4)
            .unwrap_or(first),
    )
}

pub(super) fn to_ip(host: &str) -> String {
    resolve(host).map(|ip| ip.to_string()).unwrap_or_default()
}

pub(super) fn reverse(ip: &str) -> Option<String> {
    let mut addr: libc::sockaddr_storage = unsafe { std::mem::zeroed() };
    let ptr = std::ptr::addr_of_mut!(addr);
    let len = match ip.parse::<IpAddr>().ok()? {
        IpAddr::V4(ip) => {
            let a = unsafe { &mut *ptr.cast::<libc::sockaddr_in>() };
            a.sin_family = libc::AF_INET as _;
            a.sin_addr.s_addr = u32::from_ne_bytes(ip.octets());
            std::mem::size_of_val(a)
        }
        IpAddr::V6(ip) => {
            let a = unsafe { &mut *ptr.cast::<libc::sockaddr_in6>() };
            a.sin6_family = libc::AF_INET6 as _;
            a.sin6_addr.s6_addr = ip.octets();
            std::mem::size_of_val(a)
        }
    };
    let mut name = [0u8; 1025];
    if unsafe {
        libc::getnameinfo(
            ptr.cast(),
            len as _,
            name.as_mut_ptr().cast(),
            name.len() as _,
            std::ptr::null_mut(),
            0,
            libc::NI_NAMEREQD,
        )
    } != 0
    {
        return None;
    }
    Some(
        CStr::from_bytes_until_nul(&name)
            .ok()?
            .to_string_lossy()
            .into_owned(),
    )
}

pub(super) fn ping(host: &str, timeout_ms: i32) -> Option<i32> {
    let address = resolve(host)?.to_string();
    let timeout = std::time::Duration::from_millis(timeout_ms as u64);
    let start = Instant::now();
    // Use the system ICMP utility with a single numeric host and no shell.
    let mut child = ["/usr/bin/ping", "/bin/ping"].iter().find_map(|path| {
        Command::new(path)
            .env("LC_ALL", "C")
            .args(["-n", "-c", "1", &address])
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()
            .ok()
    })?;
    loop {
        match child.try_wait() {
            Ok(Some(status)) if status.success() => break,
            Ok(Some(_)) => return None,
            Ok(None) if start.elapsed() < timeout => {
                std::thread::sleep(std::time::Duration::from_millis(1))
            }
            _ => {
                let _ = child.kill();
                let _ = child.wait();
                return None;
            }
        }
    }
    let output = child.wait_with_output().ok()?;
    let text = std::str::from_utf8(&output.stdout).ok()?;
    let millis = text
        .split_once("time=")
        .and_then(|(_, s)| s.split_whitespace().next()?.parse::<f64>().ok());
    Some(millis.unwrap_or_else(|| start.elapsed().as_secs_f64() * 1000.0) as i32)
}

pub(crate) fn disk_code(root: &Path) -> i32 {
    let Ok(entries) = fs::read_dir(root) else {
        return 0;
    };
    let mut disks: Vec<_> = entries
        .flatten()
        .map(|e| e.path())
        .filter(|p| {
            p.join("device").is_dir()
                && fs::read_to_string(p.join("removable")).is_ok_and(|v| v.trim() == "0")
        })
        .collect();
    disks.sort();
    let Some(disk) = disks.first() else { return 0 };
    let mut hash = 0x811c9dc5u32;
    for key in [
        "device/vendor",
        "device/model",
        "device/rev",
        "device/serial",
    ] {
        let value = fs::read_to_string(disk.join(key)).unwrap_or_default();
        let mut data = value.trim().to_owned();
        if key == "device/serial" && data.is_empty() {
            data = fs::read_to_string(disk.join("wwid"))
                .unwrap_or_default()
                .trim()
                .to_owned();
            if data.is_empty() {
                return 0;
            }
        }
        for byte in data.bytes() {
            hash = (hash ^ u32::from(byte)).wrapping_mul(0x0100_0193);
        }
    }
    hash.max(1) as i32
}

pub(super) fn volume_label(path: Option<&str>, set: Option<&str>) -> Option<String> {
    extern "C" {
        fn oe_runtime_fs_label(path: *const libc::c_char, label: *mut u8, size: usize, set: i32) -> i32;
    }
    let path = CString::new(path_or_cwd(path)).ok()?;
    let mut data = [0u8; 256];
    if let Some(label) = set {
        if label.len() >= data.len() || label.as_bytes().contains(&0) {
            return None;
        }
        data[..label.len()].copy_from_slice(label.as_bytes());
    }
    if unsafe {
        oe_runtime_fs_label(
            path.as_ptr(),
            data.as_mut_ptr(),
            data.len(),
            set.is_some().into(),
        )
    } != 0
    {
        return None;
    }
    Some(
        CStr::from_bytes_until_nul(&data)
            .ok()?
            .to_string_lossy()
            .into_owned(),
    )
}
