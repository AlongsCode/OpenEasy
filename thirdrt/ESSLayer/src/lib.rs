//! 保密通讯支持库（ESSLayer）入口与元数据注册。
//!
//! 基于 Tokio 异步协程，兼容原版协议（RSA 握手 + DES/RC4 会话加密 + MD5 校验 + 客户端防重放序号）。

pub mod client;
pub mod commands;
pub mod constants;
pub mod crypto;
pub mod protocol;
pub mod runtime;
pub mod server;
pub mod types;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "esslayer_ProcessNotifyLib",
    guid: "931A3D5BC194493f97A2830FE4D7A32D",
    name: "保密通讯支持库",
    version: (2, 1, 0),
    rq_sys_ver: (3, 7),
    explain: "本支持库实现在网络上保密通讯的目的。基于 Rust + Tokio 异步协程（Windows IOCP / Linux epoll）跨平台重构，与原版 ESSLayer 协议 100% 字节级互通，支持高并发连接与 32/64 位安全句柄。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大连大有吴涛易语言软件开发有限公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
}

#[cfg(test)]
mod abi_tests {
    use core::ffi::{c_char, c_void, CStr};
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::atomic::{AtomicI32, AtomicUsize, Ordering};
    use std::sync::{Mutex, OnceLock};
    use std::time::{Duration, Instant};

    use edk::abi::*;
    use num_bigint_dig::{BigInt, BigUint, Sign};

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
        if msg == NotifySys::NRS_MALLOC {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                heap.lock().unwrap().insert(ptr as usize, layout);
            }
            return ptr as NotifyRet;
        }
        if msg == NotifySys::NRS_MFREE {
            if let Some(layout) = heap.lock().unwrap().remove(&p1) {
                dealloc(p1 as *mut u8, layout);
            }
            return 1;
        }
        0
    }

    fn test_rsa_keypair() -> (String, String, String) {
        let p = BigUint::parse_bytes(b"ffffffffffffffffffffffffffffff61", 16).unwrap();
        let q = BigUint::parse_bytes(b"ffffffffffffffffffffffffffffff53", 16).unwrap();
        let n = &p * &q;
        let phi = (&p - 1u32) * (&q - 1u32);
        let e = BigUint::from(65537u32);
        let mut t = BigInt::from(0);
        let mut new_t = BigInt::from(1);
        let mut r = BigInt::from_biguint(Sign::Plus, phi.clone());
        let mut new_r = BigInt::from_biguint(Sign::Plus, e.clone());
        while new_r != BigInt::from(0) {
            let quot = &r / &new_r;
            let nt = &t - &quot * &new_t;
            t = new_t;
            new_t = nt;
            let nr = &r - &quot * &new_r;
            r = new_r;
            new_r = nr;
        }
        if t < BigInt::from(0) {
            t += BigInt::from_biguint(Sign::Plus, phi);
        }
        let d = t.to_biguint().unwrap();
        (
            e.to_str_radix(16).to_uppercase(),
            d.to_str_radix(16).to_uppercase(),
            n.to_str_radix(16).to_uppercase(),
        )
    }

    fn make_obj_self(slot: &mut i32, dt: DataType) -> (MDataInf, *mut c_void) {
        let raw_ptr = (slot as *mut i32) as *mut c_void;
        let mut inf = MDataInf::zeroed();
        inf.dt_data_type = dt;
        inf.value.compound_data = raw_ptr;
        (inf, raw_ptr)
    }

    fn make_text_arg(cstr: &[u8]) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_TEXT;
        a.value.text_ptr = cstr.as_ptr() as *mut c_char;
        a
    }

    fn make_int_arg(v: i32) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_INT;
        a.value.int_val = v;
        a
    }

    fn make_sub_arg(addr: usize) -> MDataInf {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = SDT_SUB_PTR;
        a.value.sub_code_adr = addr as _;
        a
    }

    fn read_easy_bin(ptr_bin: *mut u8) -> Vec<u8> {
        if ptr_bin.is_null() {
            return Vec::new();
        }
        unsafe {
            let len = i32::from_ne_bytes(ptr::read_unaligned(ptr_bin.add(4) as *const [u8; 4]));
            if len <= 0 {
                return Vec::new();
            }
            core::slice::from_raw_parts(ptr_bin.add(8), len as usize).to_vec()
        }
    }

    fn wait_until(timeout: Duration, mut pred: impl FnMut() -> bool) -> bool {
        let start = Instant::now();
        while start.elapsed() < timeout {
            if pred() {
                return true;
            }
            std::thread::sleep(Duration::from_millis(10));
        }
        pred()
    }

    #[test]
    fn metadata_and_edk_abi_end_to_end() {
        assert_eq!(crate::commands::COMMANDS.len(), 27);
        let command = &crate::commands::COMMANDS[26].info;
        assert!(command.state.intersects(CommandState::ASYNC));
        assert!(command.state.intersects(CommandState::FALLIBLE));
        assert_eq!((command.ret_val_type, command.arg_count), (SDT_BOOL, 5));
        assert_eq!(crate::types::TYPES.len(), 2);
        unsafe {
            assert_eq!(crate::types::TYPES[0].cmd_count, 14);
            assert_eq!(crate::types::TYPES[0].element_count, 1);
            assert_eq!((*crate::types::TYPES[0].element_begin).data_type, SDT_INT);

            assert_eq!(crate::types::TYPES[1].cmd_count, 13);
            assert_eq!(crate::types::TYPES[1].element_count, 1);
            assert_eq!((*crate::types::TYPES[1].element_begin).data_type, SDT_INT);
        }

        edk::host::set_notify_sys(Some(mock_notify_sys));
        let (pub_hex, priv_hex, mod_hex) = test_rsa_keypair();
        let pub_c = format!("{pub_hex}\0");
        let priv_c = format!("{priv_hex}\0");
        let mod_c = format!("{mod_hex}\0");

        static SRV_SLOT_PTR: AtomicUsize = AtomicUsize::new(0);
        static CLI_SLOT_PTR: AtomicUsize = AtomicUsize::new(0);
        static SRV_EVENTS: OnceLock<Mutex<Vec<(i32, i32, String, Vec<u8>)>>> = OnceLock::new();
        static CLI_EVENTS: OnceLock<Mutex<Vec<(i32, i32, Vec<u8>)>>> = OnceLock::new();

        unsafe extern "system" fn srv_cb() {
            let slot_ptr = SRV_SLOT_PTR.load(Ordering::Acquire) as *mut i32;
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = 0x0001_0001;
            self_arg.value.compound_data = slot_ptr as *mut c_void;

            let mut ret = MDataInf::zeroed();
            (crate::commands::COMMANDS[5].func)(&mut ret, 1, &mut self_arg);
            let code = ret.value.int_val;

            (crate::commands::COMMANDS[6].func)(&mut ret, 1, &mut self_arg);
            let ch = ret.value.int_val;

            let mut ip_args = [self_arg, make_int_arg(ch)];
            (crate::commands::COMMANDS[7].func)(&mut ret, 2, ip_args.as_mut_ptr());
            let ip = if !ret.value.text_ptr.is_null() {
                let s = CStr::from_ptr(ret.value.text_ptr)
                    .to_string_lossy()
                    .into_owned();
                edk::host::free(ret.value.text_ptr as *mut c_void);
                s
            } else {
                String::new()
            };

            let mut payload = Vec::new();
            if code == 3 {
                let mut bin_ptr: *mut u8 = ptr::null_mut();
                let mut bin_arg = MDataInf::zeroed();
                bin_arg.dt_data_type = DT_IS_VAR | SDT_BIN;
                bin_arg.value.pp_bin = &mut bin_ptr as *mut *mut u8;
                let mut recv_args = [self_arg, bin_arg];
                (crate::commands::COMMANDS[8].func)(&mut ret, 2, recv_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);
                payload = read_easy_bin(bin_ptr);
                if !bin_ptr.is_null() {
                    edk::host::free(bin_ptr as *mut c_void);
                }

                // 服务端把收到的数据加上 "srv:" 前缀回发给客户端
                let mut reply = b"srv:".to_vec();
                reply.extend_from_slice(&payload);
                let reply_bin = edk::host::clone_bin(&reply);
                let mut data_arg = MDataInf::zeroed();
                data_arg.dt_data_type = SDT_BIN;
                data_arg.value.bin_ptr = reply_bin;
                let mut send_args = [self_arg, make_int_arg(ch), data_arg];
                (crate::commands::COMMANDS[4].func)(&mut ret, 3, send_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);
                edk::host::free(reply_bin as *mut c_void);
            }

            SRV_EVENTS
                .get_or_init(|| Mutex::new(Vec::new()))
                .lock()
                .unwrap()
                .push((code, ch, ip, payload));
        }

        unsafe extern "system" fn cli_cb_1arg(user_param: i32) {
            let slot_ptr = CLI_SLOT_PTR.load(Ordering::Acquire) as *mut i32;
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = 0x0001_0002;
            self_arg.value.compound_data = slot_ptr as *mut c_void;

            let mut ret = MDataInf::zeroed();
            (crate::commands::COMMANDS[19].func)(&mut ret, 1, &mut self_arg);
            let code = ret.value.int_val;

            let mut payload = Vec::new();
            if code == 2 {
                let mut bin_ptr: *mut u8 = ptr::null_mut();
                let mut bin_arg = MDataInf::zeroed();
                bin_arg.dt_data_type = DT_IS_VAR | SDT_BIN;
                bin_arg.value.pp_bin = &mut bin_ptr as *mut *mut u8;
                let mut recv_args = [self_arg, bin_arg];
                (crate::commands::COMMANDS[20].func)(&mut ret, 2, recv_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);
                payload = read_easy_bin(bin_ptr);
                if !bin_ptr.is_null() {
                    edk::host::free(bin_ptr as *mut c_void);
                }
            }

            CLI_EVENTS
                .get_or_init(|| Mutex::new(Vec::new()))
                .lock()
                .unwrap()
                .push((code, user_param, payload));
        }

        for style in [0i32, 1i32] {
            SRV_EVENTS.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();
            CLI_EVENTS.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();

            let mut srv_slot: i32 = 0;
            let mut cli_slot: i32 = 0;
            SRV_SLOT_PTR.store(&mut srv_slot as *mut i32 as usize, Ordering::Release);
            CLI_SLOT_PTR.store(&mut cli_slot as *mut i32 as usize, Ordering::Release);

            let (mut srv_self, _) = make_obj_self(&mut srv_slot, 0x0001_0001);
            let (mut cli_self, _) = make_obj_self(&mut cli_slot, 0x0001_0002);
            let mut ret = MDataInf::zeroed();

            unsafe {
                // CreateServer + SetLinkPrivateKey + StartServer(port=0)
                (crate::commands::COMMANDS[0].func)(&mut ret, 1, &mut srv_self);
                assert!(srv_slot > 0);

                let mut pk_args = [
                    srv_self,
                    make_text_arg(priv_c.as_bytes()),
                    make_text_arg(mod_c.as_bytes()),
                ];
                (crate::commands::COMMANDS[3].func)(&mut ret, 3, pk_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);

                let mut st_args = [
                    srv_self,
                    make_int_arg(0),
                    make_sub_arg(srv_cb as *const () as usize),
                ];
                (crate::commands::COMMANDS[1].func)(&mut ret, 3, st_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);

                let port = crate::server::lookup_server(srv_slot)
                    .unwrap()
                    .local_port() as i32;
                assert!(port > 0);

                // CreateClient + SetLinkPublicKey + SetEncryptStyle + ClientConnect (1-arg cb)
                (crate::commands::COMMANDS[14].func)(&mut ret, 1, &mut cli_self);
                assert!(cli_slot > 0);

                let mut pub_args = [
                    cli_self,
                    make_text_arg(pub_c.as_bytes()),
                    make_text_arg(mod_c.as_bytes()),
                ];
                (crate::commands::COMMANDS[15].func)(&mut ret, 3, pub_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);

                let mut sty_args = [cli_self, make_int_arg(style)];
                (crate::commands::COMMANDS[16].func)(&mut ret, 2, sty_args.as_mut_ptr());

                let host_c = b"127.0.0.1\0";
                let mut conn_args = [
                    cli_self,
                    make_text_arg(host_c),
                    make_int_arg(port),
                    make_sub_arg(cli_cb_1arg as *const () as usize),
                    make_int_arg(7788),
                ];
                (crate::commands::COMMANDS[17].func)(&mut ret, 5, conn_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1, "client connect failed for style={style}");

                assert!(wait_until(Duration::from_secs(3), || {
                    SRV_EVENTS.get().unwrap().lock().unwrap().iter().any(|e| e.0 == 1)
                }));

                // 发送 SDT_TEXT 与 SDT_INT 两种负载
                let msg_text = format!("hello-esslayer-style-{style}\0");
                let mut send_t = [cli_self, make_text_arg(msg_text.as_bytes())];
                (crate::commands::COMMANDS[21].func)(&mut ret, 2, send_t.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);

                let mut send_i = [cli_self, make_int_arg(0x1122_3344)];
                (crate::commands::COMMANDS[21].func)(&mut ret, 2, send_i.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);

                assert!(wait_until(Duration::from_secs(3), || {
                    CLI_EVENTS.get().unwrap().lock().unwrap().len() >= 2
                }));

                {
                    let ce = CLI_EVENTS.get().unwrap().lock().unwrap();
                    assert_eq!(ce[0].0, 2);
                    assert_eq!(ce[0].1, 7788);
                    assert_eq!(
                        ce[0].2,
                        format!("srv:hello-esslayer-style-{style}").as_bytes()
                    );
                    assert_eq!(ce[1].0, 2);
                    assert_eq!(ce[1].1, 7788);
                    let mut exp_i = b"srv:".to_vec();
                    exp_i.extend_from_slice(&0x1122_3344i32.to_le_bytes());
                    assert_eq!(ce[1].2, exp_i);
                }

                // 客户端主动断开 -> 服务端应收到 msg_code = 2 且取客户IP 仍非空
                (crate::commands::COMMANDS[18].func)(&mut ret, 1, &mut cli_self);
                assert!(wait_until(Duration::from_secs(3), || {
                    SRV_EVENTS.get().unwrap().lock().unwrap().iter().any(|e| e.0 == 2)
                }));
                {
                    let se = SRV_EVENTS.get().unwrap().lock().unwrap();
                    let disc = se.iter().find(|e| e.0 == 2).unwrap();
                    assert!(disc.2.starts_with("127.0.0.1:"), "disconnect ip={}", disc.2);
                }

                // 释放资源
                (crate::commands::COMMANDS[22].func)(&mut ret, 1, &mut cli_self);
                assert_eq!(cli_slot, 0);
                (crate::commands::COMMANDS[2].func)(&mut ret, 1, &mut srv_self);
                (crate::commands::COMMANDS[10].func)(&mut ret, 1, &mut srv_self);
                assert_eq!(srv_slot, 0);
            }
        }
    }

    #[test]
    fn tokio_high_concurrency_16_clients() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        let (pub_hex, priv_hex, mod_hex) = test_rsa_keypair();

        static ECHO_SRV_ID: AtomicI32 = AtomicI32::new(0);
        static RECV_COUNT: AtomicI32 = AtomicI32::new(0);

        unsafe extern "system" fn echo_srv_cb() {
            let sid = ECHO_SRV_ID.load(Ordering::Acquire);
            if let Some(srv) = crate::server::lookup_server(sid) {
                if srv.get_msg_code() == 3 {
                    let ch = srv.get_client_handle();
                    if let Some(data) = srv.get_msg_data() {
                        srv.send_data(ch, data);
                    }
                }
            }
        }

        unsafe extern "system" fn cli_echo_cb(tag: i32) {
            if let Some(cli) = crate::client::lookup_client(tag) {
                if cli.get_msg_code() == 2 && cli.get_msg_data().is_some() {
                    RECV_COUNT.fetch_add(1, Ordering::AcqRel);
                }
            }
        }

        RECV_COUNT.store(0, Ordering::Release);
        let srv = crate::server::create_server_obj();
        ECHO_SRV_ID.store(srv.id, Ordering::Release);
        assert!(srv.set_private_key(&priv_hex, &mod_hex));
        assert!(srv.start(0, echo_srv_cb as *const () as usize));
        let port = srv.local_port() as i32;

        let mut threads = Vec::new();
        for idx in 0..16i32 {
            let pk = pub_hex.clone();
            let mk = mod_hex.clone();
            threads.push(std::thread::spawn(move || {
                let cli = crate::client::create_client_obj();
                assert!(cli.set_public_key(&pk, &mk));
                cli.set_encrypt_style(idx % 2);
                assert!(cli.connect(
                    "127.0.0.1",
                    port,
                    cli_echo_cb as *const () as usize,
                    Some(cli.id),
                ));
                assert!(cli.send_data(format!("concurrent-msg-{idx}").into_bytes()));
                cli.id
            }));
        }
        let client_ids: Vec<i32> = threads.into_iter().map(|h| h.join().unwrap()).collect();

        assert!(
            wait_until(Duration::from_secs(5), || RECV_COUNT.load(Ordering::Acquire) >= 16),
            "received {} / 16",
            RECV_COUNT.load(Ordering::Acquire)
        );

        for cid in client_ids {
            crate::client::remove_client(cid);
        }
        crate::server::remove_server(srv.id);
    }

    #[test]
    fn tokio_handle_singleton_is_idempotent() {
        let h1 = crate::runtime::tokio_handle();
        let h2 = crate::runtime::tokio_handle();
        assert!(core::ptr::eq(h1, h2));
        let sum = h1.block_on(async { 17 + 25 });
        assert_eq!(sum, 42);
    }

    /// 真实跨实现双向协议互通测试（仅 Win32 且本机存在 `D:\e595\lib\ESSLayer.fne` 时运行）：
    /// 1) 原版 ESSLayer.fne 服务器 <-> 新 Rust Tokio 客户端（RC4 + DES 双向收发）
    /// 2) 新 Rust Tokio 服务器 <-> 原版 ESSLayer.fne 客户端（RC4 + DES 双向收发）
    #[cfg(all(target_os = "windows", target_arch = "x86"))]
    #[test]
    fn interop_with_original_esslayer_fne_bidirectional() {
        use std::path::Path;

        let orig_path = r"D:\e595\lib\ESSLayer.fne";
        if !Path::new(orig_path).is_file() {
            return;
        }

        #[link(name = "kernel32")]
        extern "system" {
            fn LoadLibraryA(lpLibFileName: *const c_char) -> *mut c_void;
            fn GetProcAddress(hModule: *mut c_void, lpProcName: *const c_char) -> *mut c_void;
            fn FreeLibrary(hLibModule: *mut c_void) -> i32;
        }

        edk::host::set_notify_sys(Some(mock_notify_sys));
        let path_c = format!("{orig_path}\0");
        let hmod = unsafe { LoadLibraryA(path_c.as_ptr() as *const c_char) };
        assert!(!hmod.is_null(), "LoadLibraryA(ESSLayer.fne) failed");

        let get_new_inf_ptr =
            unsafe { GetProcAddress(hmod, b"GetNewInf\0".as_ptr() as *const c_char) };
        assert!(!get_new_inf_ptr.is_null(), "GetProcAddress(GetNewInf) failed");

        type PfnGetNewInf = unsafe extern "system" fn() -> *const LibInfo;
        let get_new_inf: PfnGetNewInf = unsafe { core::mem::transmute(get_new_inf_ptr) };
        let lib_info = unsafe { &*get_new_inf() };
        assert_eq!(lib_info.cmd_count, 26);

        if let Some(notify) = lib_info.notify {
            unsafe {
                notify(
                    NotifyLib::SYS_NOTIFY_FUNCTION,
                    mock_notify_sys as *const () as usize,
                    0,
                );
            }
        }
        let orig_cmds: &[PfnExecuteCmd] =
            unsafe { core::slice::from_raw_parts(lib_info.cmds_func, lib_info.cmd_count as usize) };

        let (pub_hex, priv_hex, mod_hex) = test_rsa_keypair();
        let pub_c = format!("{pub_hex}\0");
        let priv_c = format!("{priv_hex}\0");
        let mod_c = format!("{mod_hex}\0");

        // --------------------------------------------------------------------
        // 方向 A: 原版 ESSLayer.fne 服务器 <-> 新 Rust Tokio 客户端 (RC4 & DES)
        // --------------------------------------------------------------------
        static ORIG_SRV_CMDS_PTR: AtomicUsize = AtomicUsize::new(0);
        static ORIG_SRV_SLOT_PTR: AtomicUsize = AtomicUsize::new(0);
        static ORIG_SRV_RECV: OnceLock<Mutex<Vec<Vec<u8>>>> = OnceLock::new();
        static RUST_CLI_RECV: OnceLock<Mutex<Vec<Vec<u8>>>> = OnceLock::new();
        static RUST_CLI_ID: AtomicI32 = AtomicI32::new(0);

        unsafe extern "system" fn orig_srv_cb() {
            let cmds = core::slice::from_raw_parts(
                ORIG_SRV_CMDS_PTR.load(Ordering::Acquire) as *const PfnExecuteCmd,
                26,
            );
            let slot_ptr = ORIG_SRV_SLOT_PTR.load(Ordering::Acquire) as *mut i32;
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = 0x0001_0001;
            self_arg.value.compound_data = slot_ptr as *mut c_void;

            let mut ret = MDataInf::zeroed();
            (cmds[5])(&mut ret, 1, &mut self_arg);
            let code = ret.value.int_val;
            if code == 3 {
                (cmds[6])(&mut ret, 1, &mut self_arg);
                let ch = ret.value.int_val;

                let mut bin_ptr: *mut u8 = ptr::null_mut();
                let mut bin_arg = MDataInf::zeroed();
                bin_arg.dt_data_type = DT_IS_VAR | SDT_BIN;
                bin_arg.value.pp_bin = &mut bin_ptr as *mut *mut u8;
                let mut rargs = [self_arg, bin_arg];
                (cmds[8])(&mut ret, 2, rargs.as_mut_ptr());
                let data = read_easy_bin(bin_ptr);
                if !bin_ptr.is_null() {
                    edk::host::free(bin_ptr as *mut c_void);
                }
                ORIG_SRV_RECV
                    .get_or_init(|| Mutex::new(Vec::new()))
                    .lock()
                    .unwrap()
                    .push(data.clone());

                let mut reply = b"from-orig-srv:".to_vec();
                reply.extend_from_slice(&data);
                let rbin = edk::host::clone_bin(&reply);
                let mut darg = MDataInf::zeroed();
                darg.dt_data_type = SDT_BIN;
                darg.value.bin_ptr = rbin;
                let mut sargs = [self_arg, make_int_arg(ch), darg];
                (cmds[4])(&mut ret, 3, sargs.as_mut_ptr());
                edk::host::free(rbin as *mut c_void);
            }
        }

        unsafe extern "system" fn rust_cli_cb() {
            let cid = RUST_CLI_ID.load(Ordering::Acquire);
            if let Some(cli) = crate::client::lookup_client(cid) {
                if cli.get_msg_code() == 2 {
                    if let Some(d) = cli.get_msg_data() {
                        RUST_CLI_RECV
                            .get_or_init(|| Mutex::new(Vec::new()))
                            .lock()
                            .unwrap()
                            .push(d);
                    }
                }
            }
        }

        ORIG_SRV_CMDS_PTR.store(orig_cmds.as_ptr() as usize, Ordering::Release);
        let mut orig_srv_slot: i32 = 0;
        ORIG_SRV_SLOT_PTR.store(&mut orig_srv_slot as *mut i32 as usize, Ordering::Release);
        let (mut orig_srv_self, _) = make_obj_self(&mut orig_srv_slot, 0x0001_0001);
        let mut ret = MDataInf::zeroed();

        // 挑一个未占用端口给原版服务器绑定
        let probe_port = {
            let l = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
            l.local_addr().unwrap().port() as i32
        };

        unsafe {
            (orig_cmds[0])(&mut ret, 1, &mut orig_srv_self);
            let mut pk = [
                orig_srv_self,
                make_text_arg(priv_c.as_bytes()),
                make_text_arg(mod_c.as_bytes()),
            ];
            (orig_cmds[3])(&mut ret, 3, pk.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1, "orig SetLinkPrivateKey failed");

            let mut st = [
                orig_srv_self,
                make_int_arg(probe_port),
                make_sub_arg(orig_srv_cb as *const () as usize),
            ];
            (orig_cmds[1])(&mut ret, 3, st.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1, "orig StartServer failed");
        }

        for style in [0i32, 1i32] {
            ORIG_SRV_RECV.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();
            RUST_CLI_RECV.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();

            let rcli = crate::client::create_client_obj();
            RUST_CLI_ID.store(rcli.id, Ordering::Release);
            assert!(rcli.set_public_key(&pub_hex, &mod_hex));
            rcli.set_encrypt_style(style);
            assert!(
                rcli.connect("127.0.0.1", probe_port, rust_cli_cb as *const () as usize, None),
                "Rust client failed to handshake with ORIGINAL ESSLayer.fne server (style={style})"
            );

            let msg = format!("rust-to-orig-style-{style}");
            assert!(rcli.send_data(msg.as_bytes().to_vec()));

            assert!(
                wait_until(Duration::from_secs(5), || {
                    !RUST_CLI_RECV.get().unwrap().lock().unwrap().is_empty()
                }),
                "Rust client did not receive reply from ORIGINAL server (style={style})"
            );
            assert_eq!(
                ORIG_SRV_RECV.get().unwrap().lock().unwrap()[0],
                msg.as_bytes()
            );
            assert_eq!(
                RUST_CLI_RECV.get().unwrap().lock().unwrap()[0],
                format!("from-orig-srv:{msg}").as_bytes()
            );
            crate::client::remove_client(rcli.id);
        }

        unsafe {
            (orig_cmds[2])(&mut ret, 1, &mut orig_srv_self);
            (orig_cmds[10])(&mut ret, 1, &mut orig_srv_self);
        }

        // --------------------------------------------------------------------
        // 方向 B: 新 Rust Tokio 服务器 <-> 原版 ESSLayer.fne 客户端 (RC4 & DES)
        // --------------------------------------------------------------------
        static RUST_SRV_ID: AtomicI32 = AtomicI32::new(0);
        static RUST_SRV_RECV: OnceLock<Mutex<Vec<Vec<u8>>>> = OnceLock::new();
        static ORIG_CLI_SLOT_PTR: AtomicUsize = AtomicUsize::new(0);
        static ORIG_CLI_RECV: OnceLock<Mutex<Vec<Vec<u8>>>> = OnceLock::new();

        unsafe extern "system" fn rust_srv_cb() {
            let sid = RUST_SRV_ID.load(Ordering::Acquire);
            if let Some(srv) = crate::server::lookup_server(sid) {
                if srv.get_msg_code() == 3 {
                    let ch = srv.get_client_handle();
                    if let Some(d) = srv.get_msg_data() {
                        RUST_SRV_RECV
                            .get_or_init(|| Mutex::new(Vec::new()))
                            .lock()
                            .unwrap()
                            .push(d.clone());
                        let mut reply = b"from-rust-srv:".to_vec();
                        reply.extend_from_slice(&d);
                        srv.send_data(ch, reply);
                    }
                }
            }
        }

        unsafe extern "system" fn orig_cli_cb() {
            let cmds = core::slice::from_raw_parts(
                ORIG_SRV_CMDS_PTR.load(Ordering::Acquire) as *const PfnExecuteCmd,
                26,
            );
            let slot_ptr = ORIG_CLI_SLOT_PTR.load(Ordering::Acquire) as *mut i32;
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = 0x0001_0002;
            self_arg.value.compound_data = slot_ptr as *mut c_void;

            let mut ret = MDataInf::zeroed();
            (cmds[19])(&mut ret, 1, &mut self_arg);
            if ret.value.int_val == 2 {
                let mut bin_ptr: *mut u8 = ptr::null_mut();
                let mut bin_arg = MDataInf::zeroed();
                bin_arg.dt_data_type = DT_IS_VAR | SDT_BIN;
                bin_arg.value.pp_bin = &mut bin_ptr as *mut *mut u8;
                let mut rargs = [self_arg, bin_arg];
                (cmds[20])(&mut ret, 2, rargs.as_mut_ptr());
                let data = read_easy_bin(bin_ptr);
                if !bin_ptr.is_null() {
                    edk::host::free(bin_ptr as *mut c_void);
                }
                ORIG_CLI_RECV
                    .get_or_init(|| Mutex::new(Vec::new()))
                    .lock()
                    .unwrap()
                    .push(data);
            }
        }

        let rsrv = crate::server::create_server_obj();
        RUST_SRV_ID.store(rsrv.id, Ordering::Release);
        assert!(rsrv.set_private_key(&priv_hex, &mod_hex));
        assert!(rsrv.start(0, rust_srv_cb as *const () as usize));
        let rsrv_port = rsrv.local_port() as i32;

        for style in [0i32, 1i32] {
            RUST_SRV_RECV.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();
            ORIG_CLI_RECV.get_or_init(|| Mutex::new(Vec::new())).lock().unwrap().clear();

            let mut orig_cli_slot: i32 = 0;
            ORIG_CLI_SLOT_PTR.store(&mut orig_cli_slot as *mut i32 as usize, Ordering::Release);
            let (mut orig_cli_self, _) = make_obj_self(&mut orig_cli_slot, 0x0001_0002);

            unsafe {
                (orig_cmds[14])(&mut ret, 1, &mut orig_cli_self);
                let mut puba = [
                    orig_cli_self,
                    make_text_arg(pub_c.as_bytes()),
                    make_text_arg(mod_c.as_bytes()),
                ];
                (orig_cmds[15])(&mut ret, 3, puba.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1, "orig SetLinkPublicKey failed");

                let mut sty = [orig_cli_self, make_int_arg(style)];
                (orig_cmds[16])(&mut ret, 2, sty.as_mut_ptr());

                let host_c = b"127.0.0.1\0";
                let mut opt_empty = MDataInf::zeroed();
                opt_empty.dt_data_type = SDT_NULL;
                let mut conn = [
                    orig_cli_self,
                    make_text_arg(host_c),
                    make_int_arg(rsrv_port),
                    make_sub_arg(orig_cli_cb as *const () as usize),
                    opt_empty,
                ];
                (orig_cmds[17])(&mut ret, 5, conn.as_mut_ptr());
                assert_eq!(
                    { ret.value.bool_val },
                    1,
                    "ORIGINAL client failed to handshake with Rust Tokio server (style={style})"
                );

                let msg = format!("orig-to-rust-style-{style}\0");
                let mut sargs = [orig_cli_self, make_text_arg(msg.as_bytes())];
                (orig_cmds[21])(&mut ret, 2, sargs.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);

                assert!(
                    wait_until(Duration::from_secs(5), || {
                        !ORIG_CLI_RECV.get().unwrap().lock().unwrap().is_empty()
                    }),
                    "ORIGINAL client did not receive reply from Rust server (style={style})"
                );

                let msg_trimmed = format!("orig-to-rust-style-{style}");
                assert_eq!(
                    RUST_SRV_RECV.get().unwrap().lock().unwrap()[0],
                    msg_trimmed.as_bytes()
                );
                assert_eq!(
                    ORIG_CLI_RECV.get().unwrap().lock().unwrap()[0],
                    format!("from-rust-srv:{msg_trimmed}").as_bytes()
                );

                (orig_cmds[18])(&mut ret, 1, &mut orig_cli_self);
                (orig_cmds[22])(&mut ret, 1, &mut orig_cli_self);
            }
        }

        crate::server::remove_server(rsrv.id);
        unsafe {
            FreeLibrary(hmod);
        }
    }
}
