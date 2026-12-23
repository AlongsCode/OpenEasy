use crate::{ftp::Ftp, task::*};
use edk::{abi::*, host};
use std::{
    collections::HashMap,
    ffi::{c_char, c_void, CStr},
    sync::{
        atomic::{AtomicI32, Ordering::*},
        Arc, LazyLock, Mutex,
    },
    time::Duration,
};
static IDS: AtomicI32 = AtomicI32::new(32);
// Only copies of the Easy object count as owners. The worker and short-lived
// command lookups also hold Arcs, but must not prevent last-owner cancellation.
struct Entry {
    task: Arc<Task>,
    owners: usize,
}
static TASKS: LazyLock<Mutex<HashMap<i32, Entry>>> = LazyLock::new(Default::default);
static CONNECTIONS: LazyLock<Mutex<HashMap<i32, Arc<Mutex<Ftp>>>>> =
    LazyLock::new(Default::default);
pub fn total_rate() -> i32 {
    lock(&TASKS)
        .values()
        .map(|entry| &entry.task)
        .filter(|v| !v.config.upload)
        .map(|v| v.rate.load(Acquire))
        .fold(0, i32::saturating_add)
}
fn lookup(id: i32) -> Option<Arc<Task>> {
    lock(&TASKS).get(&id).map(|entry| entry.task.clone())
}
fn release(id: i32) {
    let last = {
        let mut tasks = lock(&TASKS);
        let Some(entry) = tasks.get_mut(&id) else { return };
        entry.owners -= 1;
        if entry.owners != 0 {
            return;
        }
        tasks.remove(&id)
    };
    if let Some(entry) = last {
        entry.task.cancel();
    }
}

pub fn copy_task(_: *mut MDataInf, args: &[MDataInf]) {
    let [dest, src, ..] = args else { return };
    unsafe {
        let dest = record(*dest).cast::<i32>();
        let src = record(*src).cast::<i32>();
        if dest.is_null() || src.is_null() || dest == src {
            return;
        }
        let id = src.read_unaligned();
        if let Some(entry) = lock(&TASKS).get_mut(&id) {
            entry.owners += 1;
        }
        dest.write_unaligned(id);
    }
}

pub fn wait_task(ret: *mut MDataInf, args: &[MDataInf], source: &'static str) {
    if ret.is_null() {
        return;
    }
    let mut result = MDataInf::zeroed();
    result.dt_data_type = SDT_INT64;
    if let Some(waiter) = host::AsyncTask::new(source) {
        result.value.int64_val = waiter.id();
        let id = args.first().and_then(|arg| unsafe {
            let p = record(*arg).cast::<i32>();
            (!p.is_null()).then(|| p.read_unaligned())
        });
        match id.and_then(lookup) {
            Some(task) => task.subscribe(waiter),
            None => waiter.fail(409, "没有可等待的传输任务"),
        }
    }
    unsafe { ret.write_unaligned(result) };
}
// EDK records use packed fields, also on x64. Never take a reference to a packed pointer.
#[repr(C, packed)]
#[derive(Clone, Copy)]
struct Params {
    mode: i32,
    url: *const c_char,
    local: *const c_char,
    user: *const c_char,
    password: *const c_char,
    threads: i32,
    speed: i32,
    connect: i32,
    send: i32,
    recv: i32,
    wait: i32,
    read: i32,
    write: i32,
    log: usize,
    callback: usize,
    alt: *const c_char,
    kind: i32,
    extensions: *const c_char,
    proxy: *const c_char,
    referer: *const c_char,
}
unsafe fn text(p: *const c_char) -> String {
    if p.is_null() {
        return String::new();
    }
    CStr::from_ptr(p).to_string_lossy().into_owned()
}
unsafe fn record(x: MDataInf) -> *mut c_void {
    if x.dt_data_type & DT_IS_VAR != 0 {
        let p = x.value.pp_compound_data;
        if !p.is_null() {
            return p.read_unaligned();
        }
        return std::ptr::null_mut();
    }
    x.value.compound_data
}
fn ms(n: i32, fallback: i32) -> Duration {
    Duration::from_millis(if n > 0 { n } else { fallback } as u64)
}
unsafe fn config(p: Params, upload: bool) -> Option<Config> {
    let url = reqwest::Url::parse(&text(p.url)).ok()?;
    if !matches!(url.scheme(), "http" | "https" | "ftp") || upload && url.scheme() != "ftp" {
        return None;
    }
    let name = text(p.local);
    if name.is_empty() {
        return None;
    }
    let mut path = std::path::PathBuf::from(&name);
    if !upload && (name.ends_with(['\\', '/']) || path.is_dir()) {
        let base = percent_encoding::percent_decode_str(url.path_segments()?.next_back()?)
            .decode_utf8_lossy();
        path.push(if checked_name(&base) {
            base.as_ref()
        } else {
            "index.html"
        });
    }
    let block = if upload { p.write } else { p.read };
    let ext = path.extension().unwrap_or_default().to_string_lossy();
    let ascii = p.kind == 2
        || p.kind == 3
            && !text(p.extensions)
                .split('|')
                .any(|v| v.trim_start_matches('.').eq_ignore_ascii_case(&ext));
    Some(Config {
        url,
        path,
        user: text(p.user),
        password: text(p.password),
        proxy: text(p.proxy),
        referer: text(p.referer),
        alt: text(p.alt),
        ascii,
        mode: p.mode,
        upload,
        connect: ms(p.connect, 20000),
        timeout: ms(if upload { p.send } else { p.recv }, 20000),
        block: (if block <= 0 {
            BLOCK.load(Relaxed)
        } else {
            block
        })
        .clamp(1, 1048576) as usize,
        callback: p.callback,
        log: p.log,
    })
}
fn checkpoint(t: &Task) -> Vec<u8> {
    let mut bytes = b"DLR1".to_vec();
    for v in [t.total.load(Acquire), t.done.load(Acquire)] {
        bytes.extend_from_slice(&v.to_le_bytes());
    }
    bytes
}
fn parse(b: &[u8]) -> Option<(u64, u64)> {
    if b.len() != 20 || &b[..4] != b"DLR1" {
        return None;
    }
    let total = u64::from_le_bytes(b[4..12].try_into().ok()?);
    let done = u64::from_le_bytes(b[12..20].try_into().ok()?);
    (total == 0 || total >= done).then_some((total, done))
}
unsafe fn replace(slot: *mut *mut c_void, value: *mut c_void, strings: bool) {
    if slot.is_null() || value.is_null() {
        return;
    }
    let old = slot.read_unaligned();
    if strings && !old.is_null() {
        let header = old.cast::<u32>();
        let rank = header.read_unaligned() as usize;
        if (1..=32).contains(&rank) {
            let size = (1..=rank).fold(1usize, |a, i| {
                a.saturating_mul(header.add(i).read_unaligned() as usize)
            });
            let data = header.add(1 + rank).cast::<*mut c_void>();
            for i in 0..size {
                let p = data.add(i).read_unaligned();
                if !p.is_null() {
                    host::free(p);
                }
            }
        }
    }
    if !old.is_null() {
        host::free(old);
    }
    slot.write_unaligned(value);
}
pub unsafe fn run(cmd: i32, r: *mut MDataInf, args: &[MDataInf]) {
    let mut tmp = MDataInf::zeroed();
    let out = if r.is_null() {
        &mut tmp
    } else {
        r.write_unaligned(MDataInf::zeroed());
        &mut *r
    };
    let at = |i: usize| args.get(i).copied().unwrap_or_else(MDataInf::zeroed);
    let int = |i| at(i).value.int_val;
    let strarg = |i| text(at(i).value.text_ptr);
    let bytes = |i| edk::marshal::bin_to_slice(at(i).value.bin_ptr);

    match cmd {
        0 => {
            BLOCK.store(int(0).clamp(1, 1048576), Relaxed);
            DELAY.store(int(1).max(0), Relaxed);
            RETRIES.store(int(2).max(0), Relaxed);
            out.value.bool_val = 1;
            return;
        }
        1 => {
            DELAY.store(int(0).max(0), Relaxed);
            return;
        }
        31 => {
            out.value.int_val = -1;
            if let Some((size, done)) = parse(bytes(1)) {
                out.value.int_val = match int(2) {
                    1 => size as i32,
                    2 => done as i32,
                    3 => 1,
                    4 if int(3) == 1 => 0,
                    5 if int(3) == 1 => size as i32,
                    6 if int(3) == 1 => done as i32,
                    _ => -1,
                };
            }
            return;
        }
        29 | 47 | 62 => out.value.int_val = -1,
        _ => {}
    }
    let slot = record(at(0)).cast::<i32>();
    if slot.is_null() {
        return;
    }
    let id = slot.read_unaligned();
    if cmd >= 54 {
        if cmd == 54 {
            let host = strarg(1);
            let port = if int(4) == 0 { 21 } else { int(4) };
            if let Ok(ftp) =
                Ftp::login(&host, port as u16, &strarg(2), &strarg(3), ms(int(6), 2000))
            {
                let next = IDS.fetch_add(32, Relaxed);
                let mut all = lock(&CONNECTIONS);
                all.remove(&id);
                all.insert(next, Arc::new(Mutex::new(ftp)));
                slot.write_unaligned(next);
                out.value.bool_val = 1;
            }
            return;
        }
        if cmd == 55 {
            out.value.bool_val = lock(&CONNECTIONS).remove(&id).is_some() as i32;
            slot.write_unaligned(0);
            return;
        }
        let conn = lock(&CONNECTIONS).get(&id).cloned();
        let Some(conn) = conn else { return };
        let mut ftp = lock(&conn);
        let name = strarg(1);
        match cmd {
            56 | 58 | 59 | 60 => {
                let op = match cmd {
                    56 => "DELE",
                    58 => "MKD",
                    59 => "RMD",
                    _ => "CWD",
                };
                out.value.bool_val = ftp.ok(&format!("{op} {name}"), &[200, 250, 257]).is_ok() as i32;
            }
            57 | 63 => out.value.bool_val = ftp.rename(&name, &strarg(2)).is_ok() as i32,
            61 => {
                if let Ok(p) = ftp.ok("PWD", &[257]) {
                    out.value.text_ptr = host::clone_text(p.split('"').nth(1).unwrap_or(""));
                }
            }
            62 => {
                if let Ok(list) = ftp.list(&name) {
                    out.value.int_val = list.len() as i32;
                    for j in 2..=5 {
                        let dest = at(j).value.pp_ary_data;
                        if dest.is_null() {
                            continue;
                        }
                        let array = match j {
                            2 => host::clone_text_array(
                                &list.iter().map(|v| &v.name).collect::<Vec<_>>(),
                            ),
                            3 => {
                                host::clone_array(&list.iter().map(|v| v.attr).collect::<Vec<_>>())
                            }
                            4 => {
                                host::clone_array(&list.iter().map(|v| v.size).collect::<Vec<_>>())
                            }
                            _ => {
                                host::clone_array(&list.iter().map(|v| v.date).collect::<Vec<_>>())
                            }
                        };
                        replace(dest, array, j == 2);
                    }
                }
            }
            64 => {
                if let Ok((code, s)) = ftp.command(&name) {
                    out.value.int_val = code;
                    let dest = at(2).value.pp_text;
                    if !dest.is_null() {
                        replace(dest.cast(), host::clone_text(&s).cast(), false);
                    }
                }
            }
            65 => out.value.int_val = id,
            _ => {}
        }
        return;
    }
    if matches!(cmd, 19 | 21 | 40) {
        let param = record(at(1)).cast::<Params>();
        if param.is_null() {
            return;
        }
        let p = param.read_unaligned();
        let Some(config) = config(p, cmd == 40) else {
            return;
        };
        let resume = if cmd == 21 {
            let Some(state) = parse(bytes(2)) else { return };
            Some(state)
        } else {
            None
        };
        release(id);
        let next = IDS.fetch_add(32, Relaxed);
        let t = Task::new(next, config, resume, p.threads, p.speed);
        slot.write_unaligned(next);
        lock(&TASKS).insert(next, Entry { task: t.clone(), owners: 1 });
        let work = t.clone();
        let mut handle = lock(&t.worker);
        match std::thread::Builder::new().spawn(move || work.run()) {
            Ok(h) => {
                *handle = Some(h);
                out.value.bool_val = 1;
            }
            Err(_) => {
                lock(&TASKS).remove(&next);
                t.finish(Err((503, "无法启动传输线程")));
                slot.write_unaligned(0);
            }
        }
        return;
    }
    if cmd == 39 {
        release(id);
        slot.write_unaligned(0);
        return;
    }
    let Some(t) = lookup(id) else {
        return;
    };
    match cmd {
        20 | 27 | 41 => {
            if cmd != 27 {
                t.cancel();
            }
            if cmd != 41 {
                let dest = at(1).value.pp_bin;
                if !dest.is_null() {
                    replace(dest.cast(), host::clone_bin(&checkpoint(&t)).cast(), false);
                }
            }
            out.value.bool_val = 1;
            if cmd == 41 {
                release(id);
                slot.write_unaligned(0);
            }
        }
        22 | 23 => {
            if t.active.load(Acquire) && t.config.url.scheme() != "ftp" {
                out.value.bool_val = t
                    .workers
                    .try_update(AcqRel, Acquire, |x| {
                        let n = if cmd == 22 { x + 1 } else { x - 1 };
                        (1..=16).contains(&n).then_some(n)
                    })
                    .is_ok() as i32;
            }
        }
        24 | 42 => {
            t.limit.store(int(1).max(0), Release);
            out.value.bool_val = 1;
        }
        25 | 43 => out.value.int_val = t.rate.load(Acquire),
        26 | 44 => out.value.int_val = t.done.load(Acquire) as i32,
        28 | 45 => out.value.int_val = t.retry.load(Acquire),
        29 | 47 => out.value.int_val = id,
        30 => {
            let dest = at(1).value.pp_ary_data;
            if !dest.is_null() {
                let ids = lock(&t.live).clone();
                replace(dest, host::clone_array(&ids), false);
                out.value.bool_val = 1;
            }
        }
        32 => out.value.text_ptr = host::clone_text(&lock(&t.path).to_string_lossy()),
        33 | 46 => {
            let name = strarg(1);
            if checked_name(&name) {
                *lock(&t.rename) = name;
                out.value.bool_val = 1;
            }
        }
        _ => {}
    }
}
