use super::*;
use std::path::PathBuf;

pub fn drive_root(drv: Option<&str>) -> Option<String> {
    if let Some(s) = drv {
        if let Some(ch) = s.chars().next() {
            if ch.is_ascii_alphabetic() {
                return Some(format!("{}:\\", ch.to_ascii_uppercase()));
            }
            if !s.is_empty() {
                return Some(s.to_string());
            }
        }
    }
    let cur = std::env::current_dir().ok()?;
    let s = cur.to_string_lossy();
    let bytes = s.as_bytes();
    if bytes.len() >= 2 && bytes[0].is_ascii_alphabetic() && bytes[1] == b':' {
        Some(format!("{}:\\", (bytes[0] as char).to_ascii_uppercase()))
    } else {
        Some(s.into_owned())
    }
}

pub fn disk_space_kb(drv: Option<&str>, free: bool) -> i32 {
    #[cfg(windows)]
    {
        let Some(root) = drive_root(drv) else {
            return -1;
        };
        win_api::get_disk_space_kb(&root, free)
    }
    #[cfg(target_os = "linux")]
    {
        linux::disk_space_kb(drv, free)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (drv, free);
        -1
    }
}

pub fn get_disk_label(drv: Option<&str>) -> String {
    #[cfg(windows)]
    {
        let Some(root) = drive_root(drv) else {
            return String::new();
        };
        win_api::get_volume_label(&root)
    }
    #[cfg(target_os = "linux")]
    {
        linux::volume_label(drv, None).or_else(|| linux::disk_label(drv)).unwrap_or_default()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = drv;
        String::new()
    }
}

pub fn set_disk_label(drv: Option<&str>, label: &str) -> bool {
    #[cfg(windows)]
    {
        let Some(root) = drive_root(drv) else {
            return false;
        };
        win_api::set_volume_label(&root, label)
    }
    #[cfg(target_os = "linux")]
    {
        linux::volume_label(drv, Some(label)).is_some()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (drv, label);
        false
    }
}

#[cfg(not(feature = "ert"))]
pub fn ch_drive(drv: &str) -> bool {
    if drv.is_empty() {
        return true;
    }
    let Some(ch) = drv.chars().next() else {
        return true;
    };
    if !ch.is_ascii_alphabetic() {
        return false;
    }
    #[cfg(windows)]
    {
        let target = format!("{}:", ch.to_ascii_uppercase());
        win_api::set_current_directory(&target)
    }
    #[cfg(not(windows))]
    {
        false
    }
}

pub fn get_file_attr(path: &str) -> i32 {
    if path.is_empty() {
        return -1;
    }
    #[cfg(windows)]
    {
        win_api::get_file_attributes(path)
    }
    #[cfg(target_os = "linux")]
    {
        linux::get_attr(path)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let p = Path::new(path);
        let Ok(meta) = std::fs::metadata(p) else {
            return -1;
        };
        let mut attr = 0i32;
        if meta.is_dir() {
            attr |= 16;
        }
        if meta.permissions().readonly() {
            attr |= 1;
        }
        attr
    }
}

pub fn set_file_attr(path: &str, attr: i32) -> bool {
    if path.is_empty() {
        return false;
    }
    #[cfg(windows)]
    {
        win_api::set_file_attributes(path, (attr as u32) & 0x27)
    }
    #[cfg(target_os = "linux")]
    {
        linux::set_attr(path, attr)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (path, attr);
        false
    }
}

pub fn file_datetime(path: &str) -> f64 {
    if path.is_empty() {
        return datetime::MIN_OLE_DATE;
    }
    let Ok(meta) = std::fs::metadata(Path::new(path)) else {
        return datetime::MIN_OLE_DATE;
    };
    let Ok(mod_time) = meta.modified() else {
        return datetime::MIN_OLE_DATE;
    };
    datetime::from_system_time_local(mod_time)
}

pub fn get_temp_file_name(dir_opt: Option<&str>) -> String {
    static SEQ: AtomicU64 = AtomicU64::new(0);
    let base: PathBuf = match dir_opt {
        Some(d) if !d.is_empty() => PathBuf::from(d),
        _ => std::env::temp_dir(),
    };
    let stamp = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_nanos() as u64)
        .unwrap_or(0);
    for _ in 0..1000 {
        let id = stamp
            ^ SEQ
                .fetch_add(1, Ordering::Relaxed)
                .wrapping_mul(0x9E37_79B9_7F4A_7C15);
        let name = format!("ek_{:08x}.tmp", (id & 0xFFFF_FFFF) as u32);
        let cand = base.join(name);
        if File::create_new(&cand).is_ok() {
            return cand.to_string_lossy().into_owned();
        }
    }
    String::new()
}

// ---- Stateful `寻找文件` (cmd 148) ----

#[cfg(windows)]
struct DirState {
    handle: *mut c_void,
    filter_attr: i32,
    include_dirs: bool,
    only_dirs: bool,
}

#[cfg(windows)]
unsafe impl Send for DirState {}

#[cfg(windows)]
impl DirState {
    fn close(&mut self) {
        if !self.handle.is_null() && self.handle != (-1isize as *mut c_void) {
            win_api::find_close(self.handle);
            self.handle = ptr::null_mut();
        }
    }
}

#[cfg(windows)]
fn dir_state() -> &'static Mutex<DirState> {
    static STATE: OnceLock<Mutex<DirState>> = OnceLock::new();
    STATE.get_or_init(|| {
        crate::runtime::core_app::register_teardown_hook(close_dir_search);
        Mutex::new(DirState {
            handle: ptr::null_mut(),
            filter_attr: 0,
            include_dirs: false,
            only_dirs: false,
        })
    })
}

pub fn close_dir_search() {
    #[cfg(target_os = "linux")]
    linux::close_search();
    #[cfg(windows)]
    {
        if let Ok(mut g) = dir_state().lock() {
            g.close();
        }
    }
}

#[cfg(any(windows, target_os = "linux"))]
pub(super) fn dir_entry_matches(attr: u32, name: &str, filter_attr: i32, include_dirs: bool, only_dirs: bool) -> bool {
    const FILE_ATTRIBUTE_DIRECTORY: u32 = 0x10;
    const FILE_ATTRIBUTE_HIDDEN: u32 = 0x02;
    const FILE_ATTRIBUTE_SYSTEM: u32 = 0x04;
    const FILE_ATTRIBUTE_READONLY: u32 = 0x01;
    const FILE_ATTRIBUTE_ARCHIVE: u32 = 0x20;

    if name == "." || name == ".." {
        return false;
    }
    let is_dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if only_dirs {
        return is_dir;
    }
    if is_dir && !include_dirs {
        return false;
    }
    if filter_attr == -1 {
        // Default omitted attr: all non-directory files
        return !is_dir;
    }
    let want = (filter_attr as u32) & 0x37;
    if is_dir {
        return (want & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    // Reject hidden/system files unless explicitly requested
    if (attr & FILE_ATTRIBUTE_HIDDEN) != 0 && (want & FILE_ATTRIBUTE_HIDDEN) == 0 {
        return false;
    }
    if (attr & FILE_ATTRIBUTE_SYSTEM) != 0 && (want & FILE_ATTRIBUTE_SYSTEM) == 0 {
        return false;
    }
    let file_bits = attr & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE);
    let want_file_bits = want & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE);
    if want_file_bits == 0 {
        return false;
    }
    file_bits == 0 || (file_bits & want_file_bits) != 0 || (want_file_bits & FILE_ATTRIBUTE_ARCHIVE) != 0
}

pub fn dir_find(pattern: Option<&str>, attr: Option<i32>) -> String {
    #[cfg(windows)]
    {
        let mut g = dir_state().lock().unwrap_or_else(|e| e.into_inner());
        let new_pat = pattern.filter(|s| !s.is_empty());
        if let Some(pat) = new_pat {
            g.close();
            let filter = attr.unwrap_or(-1);
            let include_dirs = filter != -1 && ((filter as u32) & 0x10) != 0;
            let only_dirs = filter != -1 && ((filter as u32) & 0x37) == 0x10;
            g.filter_attr = filter;
            g.include_dirs = include_dirs;
            g.only_dirs = only_dirs;

            let Some((handle, first_attr, first_name)) = win_api::find_first_file(pat) else {
                return String::new();
            };
            g.handle = handle;
            if dir_entry_matches(first_attr, &first_name, g.filter_attr, g.include_dirs, g.only_dirs) {
                return first_name;
            }
        } else if g.handle.is_null() {
            return String::new();
        }

        loop {
            match win_api::find_next_file(g.handle) {
                Some((fattr, fname)) => {
                    if dir_entry_matches(fattr, &fname, g.filter_attr, g.include_dirs, g.only_dirs) {
                        return fname;
                    }
                }
                None => {
                    g.close();
                    return String::new();
                }
            }
        }
    }
    #[cfg(target_os = "linux")]
    {
        linux::dir_find(pattern, attr).unwrap_or_default()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (pattern, attr);
        String::new()
    }
}
