"""Deploy one APK and follow its own Android process, without clearing device logs."""
from contextlib import contextmanager
import os
from pathlib import Path
import re
import subprocess
import sys
import time


def _adb(sdk, serial=None):
    exe = Path(sdk) / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb")
    if not exe.is_file():
        raise SystemExit(f"未找到 {exe}，请先安装 Android SDK Platform-Tools。")
    return [str(exe), "-s", serial] if serial else [str(exe)]


def _run(adb, *args, timeout=15, allow_missing=False):
    try:
        result = subprocess.run([*adb, *args], capture_output=True, encoding="utf-8",
                                errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired:
        raise SystemExit(f"ADB 命令超时：{' '.join(args)}") from None
    except OSError as error:
        raise SystemExit(f"ADB 启动失败：{error}") from None
    if result.returncode:
        if allow_missing and result.returncode == 1 and not (result.stdout or result.stderr):
            return ""
        reason = (result.stderr or result.stdout).strip()
        raise SystemExit(f"ADB {' '.join(args)} 失败：{reason or result.returncode}")
    return result.stdout.strip()


def list_devices(sdk):
    rows = []
    for line in _run(_adb(sdk), "devices", "-l").splitlines():
        fields = line.split()
        if len(fields) < 2 or line.startswith(("List of devices", "* ")):
            continue
        model = next((f[6:] for f in fields[2:] if f.startswith("model:")), "")
        rows.append((fields[0], fields[1], model))
    return rows


def print_devices(sdk):
    for row in list_devices(sdk):
        print("\t".join(row))


def select_device(sdk, serial=None, abi=None):
    devices = list_devices(sdk)
    online = [s for s, state, _ in devices if state == "device"]
    pending = any(state in ("unauthorized", "offline") for _, state, _ in devices)
    if not serial and len(online) == 1 and not pending:
        serial = online[0]
    if not serial or serial not in online:
        found = ", ".join(f"{s} ({state})" for s, state, _ in devices) or "无"
        if not serial and online:
            raise SystemExit(f"检测到多台设备，请用 --device 指定在线设备序列号。ADB 设备：{found}")
        raise SystemExit(f"设备 {serial or ''} 未连接或未授权，请检查数据线，解锁手机并允许 USB 调试。ADB 设备：{found}")
    if abi:
        adb = _adb(sdk, serial)
        # Emulators can support ARM64 by translation while reporting x86_64
        # as the primary CPU. Use Android's full list of supported ABIs.
        supported = _run(adb, "shell", "getprop", "ro.product.cpu.abilist")
        if supported and abi not in supported.split(","):
            raise SystemExit(f"设备 {serial} 不支持 {abi}，请在 IDE 中切换目标架构。可用架构：{supported}")
    return serial


def _validate_app(app_id):
    if not app_id or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+", app_id):
        raise SystemExit("请指定有效的 Android 应用 ID。")


def stop(sdk, app_id, serial=None):
    _validate_app(app_id)
    serial = select_device(sdk, serial)
    _run(_adb(sdk, serial), "shell", "am", "force-stop", app_id)
    print(f"[ADB] 已停止 {app_id} ({serial})", flush=True)


def _pid(adb, app_id):
    value = _run(adb, "shell", "pidof", "-s", app_id, allow_missing=True)
    return value if value.isdecimal() else ""


def _forward(adb, pid, port):
    # Some versions of adb jdwp keep streaming process changes. Take a
    # bounded snapshot before advertising a debugger port to the user.
    try:
        snapshot = subprocess.run([*adb, "jdwp"], capture_output=True, timeout=1.5).stdout
    except subprocess.TimeoutExpired as error:
        snapshot = error.stdout or b""
    if pid.encode() not in snapshot.split():
        raise SystemExit(f"进程 {pid} 未开放 JDWP，请检查 APK 的 debuggable 设置。")
    _run(adb, "forward", "--no-rebind", f"tcp:{port}", f"jdwp:{pid}")
    print(f"[ADB] JDWP 127.0.0.1:{port}", flush=True)


def _follow(adb, app_id, pid, since, stop_file):
    # Inherit the IDE's output pipe. Poll liveness independently so a quiet
    # application can still be stopped without waiting for the next log line.
    log = subprocess.Popen([*adb, "logcat", f"--pid={pid}", "-v", "threadtime", "-T", since])
    try:
        while log.poll() is None:
            if stop_file and stop_file.exists():
                raise KeyboardInterrupt
            if _pid(adb, app_id) != pid:
                print(f"[ADB] 应用进程 {pid} 已退出。", flush=True)
                return
            time.sleep(0.5)
        raise SystemExit(f"ADB 日志连接中断，退出码 {log.returncode}")
    finally:
        if log.poll() is None:
            log.terminate()
        log.wait()


@contextmanager
def _source_route(adb, port, token):
    """Publish only this IDE session's temporary Unix socket on the chosen device."""
    if port is None:
        yield
        return
    if not 1 <= port <= 65535 or not re.fullmatch(r"[0-9a-f]{32}", token or ""):
        raise SystemExit("无效的源码调试会话。")
    remote, local = "localabstract:oe_dbg_" + token[:16], f"tcp:{port}"
    try:
        _run(adb, "reverse", "--no-rebind", remote, local)
    except SystemExit as error:
        raise SystemExit(f"无法建立源码调试连接，请确认设备在线且支持 adb reverse。{error}") from None
    try:
        yield
    finally:
        try:
            rows = _run(adb, "reverse", "--list").splitlines()
            if any(row.split()[-2:] == [remote, local] for row in rows):
                _run(adb, "reverse", "--remove", remote)
        except SystemExit as error:
            print(f"清理源码调试连接时出错：{error}", file=sys.stderr)


def deploy(sdk, apk, app_id, activity, abi, *, serial=None, debug=False, debug_port=None, stop_file=None,
           source_port=None, token=None):
    _validate_app(app_id)
    if not re.fullmatch(r"[A-Za-z0-9_.]+", activity):
        raise SystemExit("Android 启动 Activity 名称无效。")
    if debug_port is not None and (not debug or not 1 <= debug_port <= 65535):
        raise SystemExit("--debug-port 需配合 --adb-debug 使用，端口范围为 1 到 65535。")
    stop_file = Path(stop_file) if stop_file else None
    if stop_file and stop_file.exists():
        return
    serial = select_device(sdk, serial, abi)
    adb = _adb(sdk, serial)
    print(f"[ADB] 安装 {apk} ({serial}, {abi})", flush=True)
    if stop_file and stop_file.exists():
        return
    try:
        # Some emulators drop a streamed install when replacing an APK built
        # for another ABI. Let adb manage the temporary file and its cleanup.
        transport = ["--no-streaming"] if re.fullmatch(r"emulator-\d+", serial) else []
        installed = _run(adb, "install", *transport, "-r", str(Path(apk).resolve()), timeout=180)
        if "Failure [" in installed:
            raise SystemExit(installed)
    except SystemExit as error:
        if "INSTALL_FAILED_USER_RESTRICTED" in str(error):
            raise SystemExit(f"手机拒绝安装，请在设备上确认允许通过 USB 安装。{error}") from None
        if "INSTALL_FAILED_UPDATE_INCOMPATIBLE" in str(error):
            raise SystemExit(f"已安装应用的签名不同，请使用原签名密钥或更换调试应用 ID。{error}") from None
        raise
    since = _run(adb, "shell", "date", "+%s.%N") if debug else ""
    if stop_file and stop_file.exists():
        return
    with _source_route(adb, source_port, token):
        _launch(adb, app_id, activity, serial, debug, debug_port, stop_file, since, source_port is not None)


def _launch(adb, app_id, activity, serial, debug, debug_port, stop_file, since, source_debug):
    # The first breakpoint may suspend the application before its first frame.
    # A debug APK carries a fresh session token. Never reuse the previous process.
    launch_flags = ["-S"] if source_debug else ["-W"]
    status = _run(adb, "shell", "am", "start", *launch_flags, "-n", f"{app_id}/{activity}", timeout=60)
    if re.search(r"^Error", status, re.MULTILINE) or (not source_debug and not re.search(r"^Status:\s*ok\s*$", status, re.MULTILINE)):
        raise SystemExit(f"Android 启动失败：{status}")
    pid = _pid(adb, app_id)
    if source_debug:
        until = time.monotonic() + 10
        while not pid and time.monotonic() < until:
            time.sleep(0.1)
            pid = _pid(adb, app_id)
    if not pid:
        raise SystemExit(f"{app_id} 启动后未找到主进程，请检查启动日志。")
    print(f"[ADB] serial={serial} app={app_id} pid={pid}", flush=True)
    if not debug:
        return
    forwarded = False
    try:
        if debug_port is not None:
            _forward(adb, pid, debug_port)
            forwarded = True
        _follow(adb, app_id, pid, since if re.fullmatch(r"\d+\.\d+", since) else "100", stop_file)
    except KeyboardInterrupt:
        if _pid(adb, app_id) == pid:
            _run(adb, "shell", "am", "force-stop", app_id)
        print("[ADB] 调试已停止。", flush=True)
    finally:
        if forwarded:
            # Leave a binding replaced by a different debugger alone.
            try:
                forwards = _run(adb, "forward", "--list").splitlines()
                if any(line.split() == [serial, f"tcp:{debug_port}", f"jdwp:{pid}"] for line in forwards):
                    _run(adb, "forward", "--remove", f"tcp:{debug_port}")
            except SystemExit as error:
                print(f"检查 JDWP 转发时出错：{error}", file=sys.stderr)
