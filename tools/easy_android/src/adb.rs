use crate::util::{resolve_path, with_exe, ToolError, ToolResult};
use regex::Regex;
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Condvar, Mutex};
use std::thread;
use std::time::{Duration, Instant};

#[cfg(windows)]
use std::os::windows::process::CommandExt;

#[cfg(windows)]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;

fn adb_command(exe: &Path) -> Command {
    let mut cmd = Command::new(exe);
    #[cfg(windows)]
    {
        cmd.creation_flags(CREATE_NO_WINDOW);
    }
    cmd
}

/// 预先以空标准流拉起 adb daemon，避免首次执行 `adb devices` 等带管道命令时，
/// 后台常驻的 `adb fork-server` 继承捕获管道写端导致父进程读管道永久阻塞。
fn ensure_adb_server_started(exe: &Path) {
    static STARTED: AtomicBool = AtomicBool::new(false);
    if STARTED.swap(true, Ordering::AcqRel) {
        return;
    }
    if let Ok(mut child) = adb_command(exe)
        .arg("start-server")
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()
    {
        let start = Instant::now();
        let limit = Duration::from_secs(10);
        loop {
            match child.try_wait() {
                Ok(Some(_)) | Err(_) => break,
                Ok(None) => {
                    if start.elapsed() >= limit {
                        let _ = child.kill();
                        let _ = child.wait();
                        break;
                    }
                    thread::sleep(Duration::from_millis(25));
                }
            }
        }
    }
}

struct PipeBuf {
    data: Vec<u8>,
    done: bool,
    last_read: Instant,
}

fn spawn_pipe_reader<R: Read + Send + 'static>(pipe: Option<R>) -> Arc<(Mutex<PipeBuf>, Condvar)> {
    let state = Arc::new((
        Mutex::new(PipeBuf {
            data: Vec::new(),
            done: pipe.is_none(),
            last_read: Instant::now(),
        }),
        Condvar::new(),
    ));
    if let Some(mut reader) = pipe {
        let shared = Arc::clone(&state);
        thread::spawn(move || {
            let mut chunk = [0u8; 4096];
            loop {
                match reader.read(&mut chunk) {
                    Ok(0) | Err(_) => break,
                    Ok(n) => {
                        let (lock, cv) = &*shared;
                        if let Ok(mut guard) = lock.lock() {
                            guard.data.extend_from_slice(&chunk[..n]);
                            guard.last_read = Instant::now();
                            cv.notify_all();
                        }
                    }
                }
            }
            let (lock, cv) = &*shared;
            if let Ok(mut guard) = lock.lock() {
                guard.done = true;
                cv.notify_all();
            }
        });
    }
    state
}

fn take_pipe_with_grace(state: &Arc<(Mutex<PipeBuf>, Condvar)>, grace: Duration) -> Vec<u8> {
    let (lock, cv) = &**state;
    let mut guard = match lock.lock() {
        Ok(g) => g,
        Err(poisoned) => poisoned.into_inner(),
    };
    let exited_at = Instant::now();
    while !guard.done {
        let quiet_since = if guard.last_read > exited_at {
            guard.last_read
        } else {
            exited_at
        };
        let elapsed = quiet_since.elapsed();
        if elapsed >= grace {
            break;
        }
        let wait_for = grace - elapsed;
        let (next_guard, _) = match cv.wait_timeout(guard, wait_for) {
            Ok(pair) => pair,
            Err(poisoned) => poisoned.into_inner(),
        };
        guard = next_guard;
    }
    std::mem::take(&mut guard.data)
}

#[derive(Debug, Clone)]
pub struct AdbPrefix {
    pub exe: PathBuf,
    pub serial: Option<String>,
}

impl AdbPrefix {
    fn build_args(&self, extra: &[&str]) -> Vec<String> {
        let mut out = Vec::with_capacity(extra.len() + 2);
        if let Some(s) = &self.serial {
            out.push("-s".to_string());
            out.push(s.clone());
        }
        for a in extra {
            out.push((*a).to_string());
        }
        out
    }
}

pub fn adb_prefix(sdk: &Path, serial: Option<&str>) -> ToolResult<AdbPrefix> {
    let exe = with_exe(&sdk.join("platform-tools"), "adb");
    if !exe.is_file() {
        return Err(ToolError::msg(format!(
            "未找到 {}，请先安装 Android SDK Platform-Tools。",
            exe.display()
        )));
    }
    Ok(AdbPrefix {
        exe,
        serial: serial.map(str::to_string),
    })
}

struct CapturedOutput {
    code: i32,
    stdout: Vec<u8>,
    stderr: Vec<u8>,
    timed_out: bool,
}

fn run_capture_with_timeout(
    exe: &Path,
    args: &[String],
    timeout: Duration,
) -> ToolResult<CapturedOutput> {
    ensure_adb_server_started(exe);
    let mut child = adb_command(exe)
        .args(args)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| ToolError::msg(format!("ADB 启动失败：{e}")))?;

    let out_state = spawn_pipe_reader(child.stdout.take());
    let err_state = spawn_pipe_reader(child.stderr.take());

    let start = Instant::now();
    let mut timed_out = false;
    let status = loop {
        if let Some(st) = child.try_wait().map_err(|e| ToolError::msg(format!("ADB 等待失败：{e}")))? {
            break st;
        }
        if start.elapsed() >= timeout {
            timed_out = true;
            let _ = child.kill();
            break child.wait().map_err(|e| ToolError::msg(format!("ADB 终止失败：{e}")))?;
        }
        thread::sleep(Duration::from_millis(25));
    };

    let grace = Duration::from_millis(250);
    let stdout = take_pipe_with_grace(&out_state, grace);
    let stderr = take_pipe_with_grace(&err_state, grace);
    Ok(CapturedOutput {
        code: status.code().unwrap_or(1),
        stdout,
        stderr,
        timed_out,
    })
}

fn run_adb(
    adb: &AdbPrefix,
    args: &[&str],
    timeout_secs: u64,
    allow_missing: bool,
) -> ToolResult<String> {
    let full = adb.build_args(args);
    let res = run_capture_with_timeout(&adb.exe, &full, Duration::from_secs(timeout_secs))?;
    if res.timed_out {
        return Err(ToolError::msg(format!("ADB 命令超时：{}", args.join(" "))));
    }
    let stdout = String::from_utf8_lossy(&res.stdout).into_owned();
    let stderr = String::from_utf8_lossy(&res.stderr).into_owned();
    if res.code != 0 {
        if allow_missing && res.code == 1 && stdout.is_empty() && stderr.is_empty() {
            return Ok(String::new());
        }
        let reason = if !stderr.trim().is_empty() {
            stderr.trim().to_string()
        } else if !stdout.trim().is_empty() {
            stdout.trim().to_string()
        } else {
            res.code.to_string()
        };
        return Err(ToolError::msg(format!(
            "ADB {} 失败：{reason}",
            args.join(" ")
        )));
    }
    Ok(stdout.trim().to_string())
}

pub fn list_devices(sdk: &Path) -> ToolResult<Vec<(String, String, String)>> {
    let adb = adb_prefix(sdk, None)?;
    let output = run_adb(&adb, &["devices", "-l"], 15, false)?;
    let mut rows = Vec::new();
    for line in output.lines() {
        let fields: Vec<&str> = line.split_whitespace().collect();
        if fields.len() < 2 || line.starts_with("List of devices") || line.starts_with("* ") {
            continue;
        }
        let model = fields[2..]
            .iter()
            .find_map(|f| f.strip_prefix("model:"))
            .unwrap_or("")
            .to_string();
        rows.push((fields[0].to_string(), fields[1].to_string(), model));
    }
    Ok(rows)
}

pub fn print_devices(sdk: &Path) -> ToolResult<()> {
    for (serial, state, model) in list_devices(sdk)? {
        println!("{serial}\t{state}\t{model}");
    }
    Ok(())
}

pub fn select_device(
    sdk: &Path,
    serial: Option<&str>,
    abi: Option<&str>,
) -> ToolResult<String> {
    let devices = list_devices(sdk)?;
    let online: Vec<&str> = devices
        .iter()
        .filter(|(_, state, _)| state == "device")
        .map(|(s, _, _)| s.as_str())
        .collect();
    let pending = devices
        .iter()
        .any(|(_, state, _)| matches!(state.as_str(), "unauthorized" | "offline"));

    let chosen: Option<String> = match serial.filter(|s| !s.is_empty()) {
        Some(s) => Some(s.to_string()),
        None if online.len() == 1 && !pending => Some(online[0].to_string()),
        None => None,
    };

    let chosen_ok = chosen
        .as_deref()
        .is_some_and(|s| online.contains(&s));
    if !chosen_ok {
        let found = if devices.is_empty() {
            "无".to_string()
        } else {
            devices
                .iter()
                .map(|(s, st, _)| format!("{s} ({st})"))
                .collect::<Vec<_>>()
                .join(", ")
        };
        if chosen.is_none() && !online.is_empty() {
            return Err(ToolError::msg(format!(
                "检测到多台设备，请用 --device 指定在线设备序列号。ADB 设备：{found}"
            )));
        }
        return Err(ToolError::msg(format!(
            "设备 {} 未连接或未授权，请检查数据线，解锁手机并允许 USB 调试。ADB 设备：{found}",
            chosen.as_deref().unwrap_or("")
        )));
    }

    let serial = chosen.unwrap();
    if let Some(target_abi) = abi {
        let adb = adb_prefix(sdk, Some(&serial))?;
        let supported = run_adb(&adb, &["shell", "getprop", "ro.product.cpu.abilist"], 15, false)?;
        if !supported.is_empty() && !supported.split(',').any(|a| a == target_abi) {
            return Err(ToolError::msg(format!(
                "设备 {serial} 不支持 {target_abi}，请在 IDE 中切换目标架构。可用架构：{supported}"
            )));
        }
    }
    Ok(serial)
}

fn validate_app(app_id: Option<&str>) -> ToolResult<&str> {
    let re = Regex::new(r"^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$").unwrap();
    match app_id {
        Some(id) if re.is_match(id) => Ok(id),
        _ => Err(ToolError::msg("请指定有效的 Android 应用 ID。")),
    }
}

pub fn stop(sdk: &Path, app_id: Option<&str>, serial: Option<&str>) -> ToolResult<()> {
    let app_id = validate_app(app_id)?;
    let serial = select_device(sdk, serial, None)?;
    let adb = adb_prefix(sdk, Some(&serial))?;
    run_adb(&adb, &["shell", "am", "force-stop", app_id], 15, false)?;
    println!("[ADB] 已停止 {app_id} ({serial})");
    let _ = io::stdout().flush();
    Ok(())
}

fn pid_of(adb: &AdbPrefix, app_id: &str) -> ToolResult<String> {
    let value = run_adb(adb, &["shell", "pidof", "-s", app_id], 15, true)?;
    if !value.is_empty() && value.bytes().all(|b| b.is_ascii_digit()) {
        Ok(value)
    } else {
        Ok(String::new())
    }
}

fn forward_jdwp(adb: &AdbPrefix, pid: &str, port: u16) -> ToolResult<()> {
    let full = adb.build_args(&["jdwp"]);
    let res = run_capture_with_timeout(&adb.exe, &full, Duration::from_millis(1500))?;
    let text = String::from_utf8_lossy(&res.stdout);
    if !text.split_whitespace().any(|tok| tok == pid) {
        return Err(ToolError::msg(format!(
            "进程 {pid} 未开放 JDWP，请检查 APK 的 debuggable 设置。"
        )));
    }
    let local = format!("tcp:{port}");
    let remote = format!("jdwp:{pid}");
    run_adb(adb, &["forward", "--no-rebind", &local, &remote], 15, false)?;
    println!("[ADB] JDWP 127.0.0.1:{port}");
    let _ = io::stdout().flush();
    Ok(())
}

enum FollowOutcome {
    Exited,
    Stopped,
}

fn follow_logcat(
    adb: &AdbPrefix,
    app_id: &str,
    pid: &str,
    since: &str,
    stop_file: Option<&Path>,
) -> ToolResult<FollowOutcome> {
    let pid_arg = format!("--pid={pid}");
    let full = adb.build_args(&["logcat", &pid_arg, "-v", "threadtime", "-T", since]);
    let mut child = adb_command(&adb.exe)
        .args(&full)
        .stdin(Stdio::null())
        .spawn()
        .map_err(|e| ToolError::msg(format!("ADB 启动失败：{e}")))?;

    let outcome = loop {
        if let Some(st) = child.try_wait()? {
            return Err(ToolError::msg(format!(
                "ADB 日志连接中断，退出码 {}",
                st.code().unwrap_or(1)
            )));
        }
        if stop_file.is_some_and(Path::exists) {
            break FollowOutcome::Stopped;
        }
        if pid_of(adb, app_id)? != pid {
            println!("[ADB] 应用进程 {pid} 已退出。");
            let _ = io::stdout().flush();
            break FollowOutcome::Exited;
        }
        thread::sleep(Duration::from_millis(500));
    };

    if child.try_wait()?.is_none() {
        let _ = child.kill();
    }
    let _ = child.wait();
    Ok(outcome)
}

struct SourceRouteGuard<'a> {
    adb: &'a AdbPrefix,
    remote: Option<String>,
    local: Option<String>,
}

impl<'a> SourceRouteGuard<'a> {
    fn open(adb: &'a AdbPrefix, port: Option<u16>, token: Option<&str>) -> ToolResult<Self> {
        let Some(port) = port else {
            return Ok(Self {
                adb,
                remote: None,
                local: None,
            });
        };
        let token_re = Regex::new(r"^[0-9a-f]{32}$").unwrap();
        let tok = token.unwrap_or("");
        if port == 0 || !token_re.is_match(tok) {
            return Err(ToolError::msg("无效的源码调试会话。"));
        }
        let remote = format!("localabstract:oe_dbg_{}", &tok[..16]);
        let local = format!("tcp:{port}");
        if let Err(err) = run_adb(adb, &["reverse", "--no-rebind", &remote, &local], 15, false) {
            return Err(ToolError::msg(format!(
                "无法建立源码调试连接，请确认设备在线且支持 adb reverse。{err}"
            )));
        }
        Ok(Self {
            adb,
            remote: Some(remote),
            local: Some(local),
        })
    }
}

impl Drop for SourceRouteGuard<'_> {
    fn drop(&mut self) {
        let (Some(remote), Some(local)) = (&self.remote, &self.local) else {
            return;
        };
        match run_adb(self.adb, &["reverse", "--list"], 15, false) {
            Ok(rows) => {
                let owned = rows.lines().any(|row| {
                    let parts: Vec<&str> = row.split_whitespace().collect();
                    parts.len() >= 2
                        && parts[parts.len() - 2] == remote.as_str()
                        && parts[parts.len() - 1] == local.as_str()
                });
                if owned {
                    if let Err(e) = run_adb(self.adb, &["reverse", "--remove", remote], 15, false) {
                        eprintln!("清理源码调试连接时出错：{e}");
                    }
                }
            }
            Err(e) => eprintln!("清理源码调试连接时出错：{e}"),
        }
    }
}

#[allow(clippy::too_many_arguments)]
pub fn deploy(
    sdk: &Path,
    apk: &Path,
    app_id: &str,
    activity: &str,
    abi: &str,
    serial: Option<&str>,
    debug: bool,
    debug_port: Option<u16>,
    stop_file: Option<&Path>,
    source_port: Option<u16>,
    token: Option<&str>,
) -> ToolResult<()> {
    let app_id = validate_app(Some(app_id))?;
    let act_re = Regex::new(r"^[A-Za-z0-9_.]+$").unwrap();
    if !act_re.is_match(activity) {
        return Err(ToolError::msg("Android 启动 Activity 名称无效。"));
    }
    if let Some(p) = debug_port {
        if !debug || p == 0 {
            return Err(ToolError::msg(
                "--debug-port 需配合 --adb-debug 使用，端口范围为 1 到 65535。",
            ));
        }
    }
    if stop_file.is_some_and(Path::exists) {
        return Ok(());
    }
    let serial = select_device(sdk, serial, Some(abi))?;
    let adb = adb_prefix(sdk, Some(&serial))?;
    println!("[ADB] 安装 {} ({serial}, {abi})", apk.display());
    let _ = io::stdout().flush();
    if stop_file.is_some_and(Path::exists) {
        return Ok(());
    }

    let emu_re = Regex::new(r"^emulator-\d+$").unwrap();
    let apk_abs = resolve_path(apk).to_string_lossy().into_owned();
    let install_args: Vec<&str> = if emu_re.is_match(&serial) {
        vec!["install", "--no-streaming", "-r", &apk_abs]
    } else {
        vec!["install", "-r", &apk_abs]
    };
    let installed = match run_adb(&adb, &install_args, 180, false) {
        Ok(out) => {
            if out.contains("Failure [") {
                return Err(ToolError::msg(out));
            }
            out
        }
        Err(err) => {
            let msg = err.to_string();
            if msg.contains("INSTALL_FAILED_USER_RESTRICTED") {
                return Err(ToolError::msg(format!(
                    "手机拒绝安装，请在设备上确认允许通过 USB 安装。{msg}"
                )));
            }
            if msg.contains("INSTALL_FAILED_UPDATE_INCOMPATIBLE") {
                return Err(ToolError::msg(format!(
                    "已安装应用的签名不同，请使用原签名密钥或更换调试应用 ID。{msg}"
                )));
            }
            return Err(err);
        }
    };
    let _ = installed;

    let since = if debug {
        run_adb(&adb, &["shell", "date", "+%s.%N"], 15, false)?
    } else {
        String::new()
    };
    if stop_file.is_some_and(Path::exists) {
        return Ok(());
    }

    let _route = SourceRouteGuard::open(&adb, source_port, token)?;
    launch(
        &adb,
        app_id,
        activity,
        &serial,
        debug,
        debug_port,
        stop_file,
        &since,
        source_port.is_some(),
    )
}

#[allow(clippy::too_many_arguments)]
fn launch(
    adb: &AdbPrefix,
    app_id: &str,
    activity: &str,
    serial: &str,
    debug: bool,
    debug_port: Option<u16>,
    stop_file: Option<&Path>,
    since: &str,
    source_debug: bool,
) -> ToolResult<()> {
    let component = format!("{app_id}/{activity}");
    let launch_flag = if source_debug { "-S" } else { "-W" };
    let status = run_adb(adb, &["shell", "am", "start", launch_flag, "-n", &component], 60, false)?;
    let has_error = status.lines().any(|l| l.starts_with("Error"));
    let status_ok_re = Regex::new(r"(?m)^Status:\s*ok\s*$").unwrap();
    if has_error || (!source_debug && !status_ok_re.is_match(&status)) {
        return Err(ToolError::msg(format!("Android 启动失败：{status}")));
    }

    let mut pid = pid_of(adb, app_id)?;
    if source_debug {
        let deadline = Instant::now() + Duration::from_secs(10);
        while pid.is_empty() && Instant::now() < deadline {
            thread::sleep(Duration::from_millis(100));
            pid = pid_of(adb, app_id)?;
        }
    }
    if pid.is_empty() {
        return Err(ToolError::msg(format!(
            "{app_id} 启动后未找到主进程，请检查启动日志。"
        )));
    }
    println!("[ADB] serial={serial} app={app_id} pid={pid}");
    let _ = io::stdout().flush();
    if !debug {
        return Ok(());
    }

    let mut forwarded = false;
    let res = (|| -> ToolResult<()> {
        if let Some(port) = debug_port {
            forward_jdwp(adb, &pid, port)?;
            forwarded = true;
        }
        let since_re = Regex::new(r"^\d+\.\d+$").unwrap();
        let since_val = if since_re.is_match(since) { since } else { "100" };
        if let FollowOutcome::Stopped = follow_logcat(adb, app_id, &pid, since_val, stop_file)? {
            if pid_of(adb, app_id)? == pid {
                let _ = run_adb(adb, &["shell", "am", "force-stop", app_id], 15, false);
            }
            println!("[ADB] 调试已停止。");
            let _ = io::stdout().flush();
        }
        Ok(())
    })();

    if forwarded {
        if let Some(port) = debug_port {
            match run_adb(adb, &["forward", "--list"], 15, false) {
                Ok(forwards) => {
                    let tcp = format!("tcp:{port}");
                    let jdwp = format!("jdwp:{pid}");
                    let still_mine = forwards.lines().any(|line| {
                        let parts: Vec<&str> = line.split_whitespace().collect();
                        parts.len() == 3
                            && parts[0] == serial
                            && parts[1] == tcp
                            && parts[2] == jdwp
                    });
                    if still_mine {
                        if let Err(e) = run_adb(adb, &["forward", "--remove", &tcp], 15, false) {
                            eprintln!("检查 JDWP 转发时出错：{e}");
                        }
                    }
                }
                Err(e) => eprintln!("检查 JDWP 转发时出错：{e}"),
            }
        }
    }
    res
}
