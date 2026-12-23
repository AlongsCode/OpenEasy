use crate::ftp::Ftp;
use edk::host::AsyncTask;
use reqwest::{
    blocking::{Client, Response},
    header, Url,
};
use std::{
    fs::{File, OpenOptions},
    io::{self, Read, Seek, SeekFrom, Write},
    path::PathBuf,
    sync::{
        atomic::{AtomicBool, AtomicI32, AtomicU64, Ordering::*},
        Arc, Mutex, MutexGuard,
    },
    thread,
    time::{Duration, Instant},
};
type Result<T> = io::Result<T>;
fn err(e: impl std::fmt::Display) -> io::Error {
    io::Error::other(e.to_string())
}
pub fn lock<T>(x: &Mutex<T>) -> MutexGuard<'_, T> {
    x.lock().unwrap_or_else(|e| e.into_inner())
}
pub static BLOCK: AtomicI32 = AtomicI32::new(20480);
pub static RETRIES: AtomicI32 = AtomicI32::new(0);
pub static DELAY: AtomicI32 = AtomicI32::new(0);
pub struct Config {
    pub url: Url,
    pub path: PathBuf,
    pub user: String,
    pub password: String,
    pub proxy: String,
    pub referer: String,
    pub mode: i32,
    pub upload: bool,
    pub connect: Duration,
    pub timeout: Duration,
    pub block: usize,
    pub alt: String,
    pub ascii: bool,
    pub callback: usize,
    pub log: usize,
}
pub struct Task {
    pub id: i32,
    pub config: Config,
    pub path: Mutex<PathBuf>,
    pub rename: Mutex<String>,
    pub stop: AtomicBool,
    pub active: AtomicBool,
    pub total: AtomicU64,
    pub done: AtomicU64,
    pub rate: AtomicI32,
    pub limit: AtomicI32,
    pub workers: AtomicI32,
    pub retry: AtomicI32,
    pub resume: bool,
    pub worker: Mutex<Option<thread::JoinHandle<()>>>,
    clock: Mutex<(Instant, u64, Instant)>,
    pub live: Mutex<Vec<i32>>,
    completion: Mutex<Completion>,
}

type Outcome = std::result::Result<i64, (i32, &'static str)>;

enum Completion {
    Pending(Vec<AsyncTask>),
    Finished(Outcome),
}

fn deliver(waiter: AsyncTask, result: Outcome) {
    match result {
        Ok(bytes) => waiter.complete_i64(bytes),
        Err((code, message)) => waiter.fail(code, message),
    }
}
pub fn checked_name(s: &str) -> bool {
    !s.is_empty() && !s.contains(['/', '\\', ':', '\0', '\r', '\n']) && s != "." && s != ".."
}
thread_local! {pub static IN_CALLBACK:std::cell::Cell<i32>=const {std::cell::Cell::new(0)};}
impl Task {
    pub fn new(
        id: i32,
        config: Config,
        resume: Option<(u64, u64)>,
        workers: i32,
        rate: i32,
    ) -> Arc<Self> {
        let (total, done) = resume.unwrap_or_default();
        let now = Instant::now();
        Arc::new(Self {
            id,
            path: Mutex::new(config.path.clone()),
            config,
            resume: resume.is_some(),
            rename: Mutex::new(String::new()),
            stop: false.into(),
            active: true.into(),
            total: total.into(),
            done: done.into(),
            rate: 0.into(),
            limit: rate.max(0).into(),
            workers: workers.clamp(1, 16).into(),
            retry: 0.into(),
            worker: Mutex::new(None),
            clock: Mutex::new((now, 0, now)),
            live: Mutex::new(vec![id]),
            completion: Mutex::new(Completion::Pending(Vec::new())),
        })
    }
    pub fn subscribe(&self, waiter: AsyncTask) {
        let result = {
            let mut completion = lock(&self.completion);
            match &mut *completion {
                Completion::Finished(result) => *result,
                Completion::Pending(_) if IN_CALLBACK.with(|slot| slot.get() == self.id) => {
                    Err((409, "不能在传输回调内等待当前任务"))
                }
                Completion::Pending(waiters) => {
                    waiters.retain(|w| !w.is_done());
                    waiters.push(waiter);
                    return;
                }
            }
        };
        deliver(waiter, result);
    }

    pub(crate) fn finish(&self, result: Outcome) {
        let waiters = {
            let mut completion = lock(&self.completion);
            let Completion::Pending(waiters) = &mut *completion else {
                return;
            };
            let pending = std::mem::take(waiters);
            *completion = Completion::Finished(result);
            pending
        };
        // A resumed coroutine can synchronously release the transfer object.
        for waiter in waiters {
            deliver(waiter, result);
        }
    }

    pub fn cancel(&self) {
        self.stop.store(true, Release);
        if IN_CALLBACK.with(|v| v.get() != self.id) {
            let handle = lock(&self.worker).take();
            if let Some(h) = handle {
                if h.thread().id() != thread::current().id() {
                    let _ = h.join();
                }
            }
        }
    }
    fn notify(&self, kind: i32, tid: i32, a: u64, b: u64) -> i32 {
        if self.config.callback == 0 || self.stop.load(Acquire) {
            return 0;
        }
        let f: extern "system" fn(i32, i32, i32, i32, i32) -> i32 =
            unsafe { std::mem::transmute(self.config.callback) };
        IN_CALLBACK.with(|slot| {
            let old = slot.replace(self.id);
            let answer = f(kind, tid, a as i32, b as i32, self.id);
            slot.set(old);
            answer
        })
    }
    fn log(&self, kind: i32, text: &str) {
        if self.config.log == 0 || self.stop.load(Acquire) {
            return;
        }
        let f: extern "system" fn(i32, *const u8, *const u8, i32, i32) =
            unsafe { std::mem::transmute(self.config.log) };
        let Ok(text) = std::ffi::CString::new(text) else {
            return;
        };
        let time = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_secs();
        let stamp = format!(
            "{:02}:{:02}:{:02}\0",
            time / 3600 % 24,
            time / 60 % 60,
            time % 60
        );
        IN_CALLBACK.with(|slot| {
            let old = slot.replace(self.id);
            f(self.id, stamp.as_ptr(), text.as_ptr().cast(), kind, self.id);
            slot.set(old);
        });
    }
    fn running(&self) -> Result<()> {
        if self.stop.load(Acquire) {
            Err(io::ErrorKind::Interrupted.into())
        } else {
            Ok(())
        }
    }
    fn wait(&self, until: Instant) -> Result<()> {
        while let Some(d) = until.checked_duration_since(Instant::now()) {
            self.running()?;
            thread::sleep(d.min(Duration::from_millis(25)));
        }
        self.running()
    }
    fn record(&self, n: usize, tid: i32) -> Result<()> {
        self.done.fetch_add(n as u64, Release);
        let until = {
            let mut state = lock(&self.clock);
            state.1 += n as u64;
            let dt = state.0.elapsed().as_secs_f64();
            if dt >= 0.1 {
                self.rate.store((state.1 as f64 / dt) as i32, Release);
                state.0 = Instant::now();
                state.1 = 0;
            }
            let limit = self.limit.load(Acquire);
            let now = Instant::now();
            if limit > 0 {
                state.2 = state.2.max(now) + Duration::from_secs_f64(n as f64 / limit as f64);
            } else {
                state.2 = now;
            }
            state.2
        };
        self.notify(if self.config.upload { 17 } else { 16 }, tid, n as u64, 0);
        if self.limit.load(Acquire) > 0 {
            self.wait(until)?;
        }
        Ok(())
    }
    fn copy(
        &self,
        mut input: impl Read,
        mut out: impl Write,
        mut left: Option<u64>,
        tid: i32,
    ) -> Result<()> {
        let mut chunk = vec![0; self.config.block];
        while left != Some(0) {
            self.running()?;
            let size = chunk
                .len()
                .min(left.unwrap_or(u64::MAX).min(usize::MAX as u64) as usize);
            let n = input.read(&mut chunk[..size])?;
            if n == 0 {
                if left.is_some() {
                    return Err(io::ErrorKind::UnexpectedEof.into());
                }
                break;
            }
            out.write_all(&chunk[..n])?;
            self.record(n, tid)?;
            left = left.map(|v| v - n as u64);
        }
        out.flush()
    }
    fn dest(&self, total: u64, offset: u64) -> Result<File> {
        let mut path = lock(&self.path).clone();
        if self.resume || offset > 0 {
            if self.total.load(Acquire) != 0 && total != self.total.load(Acquire) {
                return Err(err("file size changed"));
            }
            let mut f = OpenOptions::new().write(true).open(path)?;
            if f.metadata()?.len() != offset {
                return Err(err("partial length changed"));
            }
            f.seek(SeekFrom::Start(offset))?;
            return Ok(f);
        }
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent)?;
        }
        if let Ok(meta) = path.metadata() {
            match self.notify(18, self.id, meta.len(), total) {
                1 => return Err(err("cancelled")),
                2 => {
                    let name = lock(&self.rename).clone();
                    if !checked_name(&name) {
                        return Err(err("invalid filename"));
                    }
                    path.set_file_name(name);
                }
                _ => {
                    let stem = path
                        .file_stem()
                        .unwrap_or_default()
                        .to_string_lossy()
                        .to_string();
                    let ext = path
                        .extension()
                        .map(|x| format!(".{}", x.to_string_lossy()))
                        .unwrap_or_default();
                    for n in 1..=99 {
                        path.set_file_name(format!("{stem}({n}){ext}"));
                        if !path.exists() {
                            break;
                        }
                    }
                }
            }
        }
        self.running()?;
        let file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&path)?;
        *lock(&self.path) = path;
        Ok(file)
    }
    fn begin(&self, total: u64, offset: u64) {
        self.total.store(total, Release);
        self.done.store(offset, Release);
        self.notify(1, self.id, total, 0);
        self.notify(3, self.id, total, 0);
        self.notify(5, self.id, offset, total.saturating_sub(1));
        self.notify(6, self.id, offset, total.saturating_sub(1));
    }
    fn request(&self, client: &Client, start: u64, end: Option<u64>) -> Result<Response> {
        let c = &self.config;
        let mut req = client.get(c.url.clone());
        if !c.referer.is_empty() {
            req = req.header(header::REFERER, &c.referer);
        }
        if start != 0 || end.is_some() {
            req = req.header(
                header::RANGE,
                format!(
                    "bytes={start}-{}",
                    end.map(|v| v.to_string()).unwrap_or_default()
                ),
            );
        }
        let response = req
            .send()
            .and_then(|x| x.error_for_status())
            .map_err(|_| err("HTTP transfer failed"))?;
        if start != 0 || end.is_some() {
            let range = response
                .headers()
                .get(header::CONTENT_RANGE)
                .and_then(|x| x.to_str().ok())
                .unwrap_or_default();
            if response.status() != 206 || !range.starts_with(&format!("bytes {start}-")) {
                return Err(err("invalid HTTP range"));
            }
            if let Some(last) = end {
                if range != format!("bytes {start}-{last}/{}", self.total.load(Acquire)) {
                    return Err(err("range changed"));
                }
            }
        }
        Ok(response)
    }
    // Commit completed ranges in file order. A saved checkpoint always names a contiguous prefix.
    fn http(&self) -> Result<()> {
        let c = &self.config;
        let mut b = Client::builder()
            .connect_timeout(c.connect)
            .timeout(c.timeout)
            .no_proxy();
        if !c.proxy.is_empty() {
            b = b.proxy(reqwest::Proxy::http(&c.proxy).map_err(err)?);
        }
        let client = b.build().map_err(err)?;
        let offset = self.done.load(Acquire);
        let res = self.request(&client, offset, None)?;
        let size = res
            .content_length()
            .and_then(|n| offset.checked_add(n))
            .unwrap_or(0);
        let can_range = res
            .headers()
            .get(header::ACCEPT_RANGES)
            .is_some_and(|x| x == "bytes");
        let mut file = self.dest(size, offset)?;
        self.begin(size, offset);
        let block = c.block.max(65536) as u64;
        if !can_range || size.saturating_sub(offset) < block * 2 || self.workers.load(Acquire) < 2 {
            return self.copy(res, &mut file, (size != 0).then(|| size - offset), self.id);
        }
        drop(res);
        while self.done.load(Acquire) < size {
            self.running()?;
            let start = self.done.load(Acquire);
            let n = (self.workers.load(Acquire) as u64).min((size - start).div_ceil(block));
            let parts = thread::scope(|scope| {
                let mut jobs = vec![];
                for k in 0..n {
                    let lo = start + k * block;
                    let hi = (lo + block).min(size) - 1;
                    let client = &client;
                    let id = self.id + k as i32;
                    jobs.push(scope.spawn(move || -> Result<_> {
                        if k > 0 {
                            lock(&self.live).push(id);
                            self.notify(5, id, lo, hi);
                        }
                        self.notify(6, id, lo, hi);
                        let part = (|| -> Result<_> {
                            let mut v = vec![0; (hi - lo + 1) as usize];
                            self.request(client, lo, Some(hi))?.read_exact(&mut v)?;
                            Ok(v)
                        })();
                        if k > 0 {
                            lock(&self.live).retain(|&x| x != id);
                            self.notify(if part.is_ok() { 8 } else { 9 }, id, hi, 0);
                        }
                        part.map(|v| (id, v))
                    }));
                }
                jobs.into_iter()
                    .map(|j| j.join().map_err(|_| err("worker"))?)
                    .collect::<Result<Vec<_>>>()
            })?;
            for (tid, bytes) in parts {
                self.running()?;
                file.write_all(&bytes)?;
                self.record(bytes.len(), tid)?;
            }
        }
        file.flush()
    }
    fn ftp(&self) -> Result<()> {
        let c = &self.config;
        let mut ftp = Ftp::login(
            c.url.host_str().ok_or_else(|| err("host"))?,
            c.url.port().unwrap_or(21),
            &c.user,
            &c.password,
            c.connect,
        )?;
        let mut remote = percent_encoding::percent_decode_str(c.url.path())
            .decode_utf8_lossy()
            .into_owned();
        if c.ascii {
            ftp.ok("TYPE A", &[200])?;
        }
        if c.upload {
            let mut file = File::open(&c.path)?;
            let size = file.metadata()?.len();
            let mut offset = 0;
            if let Some(existing) = ftp.size(&remote) {
                let mode = if c.mode & 16 != 0 {
                    self.notify(2, self.id, existing, 0)
                } else {
                    c.mode
                };
                if mode & 8 != 0 {
                    return Err(err("skip"));
                }
                if mode & 4 != 0 {
                    let alt = lock(&self.rename).clone();
                    let alt = if alt.is_empty() { &c.alt } else { &alt };
                    if !checked_name(alt) {
                        return Err(err("invalid filename"));
                    }
                    remote = remote
                        .rsplit_once('/')
                        .map(|(d, _)| format!("{d}/{alt}"))
                        .unwrap_or_else(|| alt.clone());
                }
                if mode & 2 != 0 {
                    offset = existing.min(size);
                    file.seek(SeekFrom::Start(offset))?;
                }
            }
            self.begin(size, offset);
            let stream = ftp.data(&format!("STOR {remote}"), offset)?;
            self.copy(file, stream, Some(size - offset), self.id)?;
        } else {
            let offset = self.done.load(Acquire);
            let total = if c.ascii {
                0
            } else {
                ftp.size(&remote).unwrap_or(0)
            };
            let stream = ftp.data(&format!("RETR {remote}"), offset)?;
            let file = self.dest(total, offset)?;
            self.begin(total, offset);
            self.copy(
                stream,
                file,
                (total > 0).then(|| total.saturating_sub(offset)),
                self.id,
            )?;
        }
        ftp.finish()
    }
    fn transfer(&self) -> Outcome {
        let ok = loop {
            if self.running().is_err() {
                break false;
            }
            let r = if self.config.url.scheme() == "ftp" {
                self.ftp()
            } else {
                self.http()
            };
            match r {
                Ok(()) => break true,
                Err(e) => {
                    self.log(3, &e.to_string());
                    if self.retry.load(Acquire) >= RETRIES.load(Acquire) || self.stop.load(Acquire)
                    {
                        break false;
                    }
                    self.retry.fetch_add(1, Release);
                    if self
                        .wait(Instant::now() + Duration::from_millis(DELAY.load(Acquire) as u64))
                        .is_err()
                    {
                        break false;
                    }
                }
            }
        };
        let done = self.done.load(Acquire);
        let result = if self.stop.load(Acquire) {
            Err((499, "传输任务已停止"))
        } else if ok {
            Ok(done as i64)
        } else if self.config.upload {
            Err((503, "FTP 上传失败"))
        } else {
            Err((503, "下载失败"))
        };
        self.rate.store(0, Release);
        self.notify(if ok { 8 } else { 9 }, self.id, done, 0);
        if ok {
            self.total.store(done, Release);
            self.notify(4, self.id, done, 0);
        }
        result
    }

    pub fn run(&self) {
        let result = std::panic::catch_unwind(|| self.transfer())
            .unwrap_or(Err((503, "传输线程异常退出")));
        lock(&self.live).clear();
        self.active.store(false, Release);
        self.finish(result);
    }
}
