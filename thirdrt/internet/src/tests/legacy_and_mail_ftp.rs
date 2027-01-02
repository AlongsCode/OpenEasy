//! 原版互联网支持库 25 槽位（HTTP/SMTP/FTP/RAS）与现代多实例并发 SMTP/FTP 客户端及嵌入式 FTP 服务器测试。

use core::ffi::{c_char, c_void, CStr};
use std::collections::HashMap;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::TcpListener;
use std::sync::{Arc, Mutex};

use edk::abi::*;

use crate::{commands, ftp_client, ftp_server, legacy, runtime, smtp_client};

use super::harness::mock_notify_sys;

#[test]
fn legacy_http_smtp_ftp_ras_end_to_end() {
    edk::host::set_notify_sys(Some(mock_notify_sys));

    // 1. 原版 HTTP读文件 + 置代理服务器 (slots 6, 7)
    let http_listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let http_port = http_listener.local_addr().unwrap().port();
    let http_thread = std::thread::spawn(move || {
        for _ in 0..2 {
            if let Ok((mut s, _)) = http_listener.accept() {
                let mut buf = [0u8; 512];
                let _ = s.read(&mut buf);
                let body = "你好 HTTP读文件".as_bytes();
                let resp = format!(
                    "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                    body.len()
                );
                let _ = s.write_all(resp.as_bytes());
                let _ = s.write_all(body);
                let _ = s.flush();
            }
        }
    });
    legacy::set_proxy_name(None, None, None);
    let b1 = legacy::get_http_file(&format!("http://127.0.0.1:{http_port}/hello.txt"));
    assert_eq!(b1, "你好 HTTP读文件".as_bytes());
    let b2 = legacy::get_http_file(&format!("127.0.0.1:{http_port}/no_scheme.txt"));
    assert_eq!(b2, "你好 HTTP读文件".as_bytes());
    let _ = http_thread.join();

    // 2. 原版 SMTP 发信流程 (slots 0..=5): AUTH LOGIN + 友好地址(全角〈〉) + 文件附件 + 数据附件
    let smtp_listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let smtp_port = smtp_listener.local_addr().unwrap().port();
    let smtp_captured = Arc::new(Mutex::new(Vec::<String>::new()));
    let smtp_cap_clone = Arc::clone(&smtp_captured);
    let smtp_thread = std::thread::spawn(move || {
        let (stream, _) = smtp_listener.accept().unwrap();
        let mut writer = stream.try_clone().unwrap();
        let mut reader = BufReader::new(stream);
        let _ = writer.write_all(b"220 mock-smtp ready\r\n");
        let mut line = String::new();
        let mut auth_step = 0u8;
        let mut in_data = false;
        let mut data_buf = String::new();
        loop {
            line.clear();
            if reader.read_line(&mut line).unwrap_or(0) == 0 {
                break;
            }
            let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
            if in_data {
                if trimmed == "." {
                    in_data = false;
                    smtp_cap_clone
                        .lock()
                        .unwrap()
                        .push(format!("DATA_BODY:{data_buf}"));
                    let _ = writer.write_all(b"250 OK queued\r\n");
                } else {
                    data_buf.push_str(trimmed);
                    data_buf.push('\n');
                }
                continue;
            }
            smtp_cap_clone.lock().unwrap().push(trimmed.to_string());
            if auth_step == 1 {
                auth_step = 2;
                let _ = writer.write_all(b"334 UGFzc3dvcmQ6\r\n");
            } else if auth_step == 2 {
                auth_step = 0;
                let _ = writer.write_all(b"235 Auth OK\r\n");
            } else if trimmed.starts_with("EHLO") {
                let _ = writer.write_all(b"250-mock-smtp\r\n250 AUTH LOGIN PLAIN\r\n");
            } else if trimmed == "AUTH LOGIN" {
                auth_step = 1;
                let _ = writer.write_all(b"334 VXNlcm5hbWU6\r\n");
            } else if trimmed.starts_with("MAIL FROM:") || trimmed.starts_with("RCPT TO:") {
                let _ = writer.write_all(b"250 OK\r\n");
            } else if trimmed == "DATA" {
                in_data = true;
                let _ = writer.write_all(b"354 End data with .\r\n");
            } else if trimmed == "QUIT" {
                let _ = writer.write_all(b"221 Bye\r\n");
                break;
            } else {
                let _ = writer.write_all(b"250 OK\r\n");
            }
        }
    });

    assert!(legacy::connect_smtp_server(
        "127.0.0.1",
        Some(smtp_port as i32),
        Some("sender@test.local"),
        Some("secret123"),
        Some(5000),
    ));
    let tmp_att = std::env::temp_dir().join("internet_v3_smtp_att.txt");
    std::fs::write(&tmp_att, b"file-attachment-body").unwrap();
    assert!(legacy::attach_file(tmp_att.to_str().unwrap()));
    assert!(legacy::attach_data(b"mem-attachment-body", "note.bin"));
    let mail_err = legacy::send_mail(
        "测试主题",
        "你好，这是邮件正文",
        "客服〈a@test.local〉;b@test.local",
        Some("cc@test.local"),
        Some("bcc@test.local"),
        "发件人〈sender@test.local〉",
        None,
    );
    assert_eq!(
        mail_err, "",
        "send_mail should succeed with empty error string"
    );
    legacy::empty_attachment();
    legacy::disconnect_smtp_server();
    let _ = std::fs::remove_file(&tmp_att);
    let _ = smtp_thread.join();

    let cap = smtp_captured.lock().unwrap();
    assert!(cap.iter().any(|l| l == "MAIL FROM:<sender@test.local>"));
    assert!(cap.iter().any(|l| l == "RCPT TO:<a@test.local>"));
    assert!(cap.iter().any(|l| l == "RCPT TO:<b@test.local>"));
    assert!(cap.iter().any(|l| l == "RCPT TO:<cc@test.local>"));
    assert!(cap.iter().any(|l| l == "RCPT TO:<bcc@test.local>"));
    let body_entry = cap.iter().find(|l| l.starts_with("DATA_BODY:")).unwrap();
    assert!(body_entry.contains("multipart/mixed"));
    assert!(body_entry.contains("note.bin"));
    assert!(body_entry.contains("internet_v3_smtp_att.txt"));

    // 3. 原版 FTP 完整流程 (slots 8..=18): 连接/目录/上传/列表(4数组出参)/下载/改名/删文件/删目录/断开
    let ftp_listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let ftp_port = ftp_listener.local_addr().unwrap().port();
    let ftp_thread = std::thread::spawn(move || {
        let (stream, _) = ftp_listener.accept().unwrap();
        let mut writer = stream.try_clone().unwrap();
        let mut reader = BufReader::new(stream);
        let _ = writer.write_all(b"220 mock-ftp ready\r\n");
        let mut cwd = "/".to_string();
        let mut files: HashMap<String, Vec<u8>> = HashMap::new();
        let mut rename_from = String::new();
        let mut data_listener: Option<TcpListener> = None;
        let mut line = String::new();
        loop {
            line.clear();
            if reader.read_line(&mut line).unwrap_or(0) == 0 {
                break;
            }
            let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
            let (verb, arg) = match trimmed.split_once(' ') {
                Some((v, a)) => (v.to_ascii_uppercase(), a.trim().to_string()),
                None => (trimmed.to_ascii_uppercase(), String::new()),
            };
            match verb.as_str() {
                "USER" => {
                    let _ = writer.write_all(b"331 Password required\r\n");
                }
                "PASS" => {
                    let _ = writer.write_all(b"230 Logged in\r\n");
                }
                "TYPE" => {
                    let _ = writer.write_all(b"200 Type set\r\n");
                }
                "PWD" => {
                    let _ = writer.write_all(format!("257 \"{cwd}\" is current dir\r\n").as_bytes());
                }
                "MKD" => {
                    let _ = writer.write_all(format!("257 \"{arg}\" created\r\n").as_bytes());
                }
                "CWD" => {
                    cwd = if arg.starts_with('/') {
                        arg
                    } else {
                        format!("/{arg}")
                    };
                    let _ = writer.write_all(b"250 CWD OK\r\n");
                }
                "RMD" => {
                    let _ = writer.write_all(b"250 RMD OK\r\n");
                }
                "PASV" => {
                    let dl = TcpListener::bind("127.0.0.1:0").unwrap();
                    let p = dl.local_addr().unwrap().port();
                    data_listener = Some(dl);
                    let _ = writer.write_all(
                        format!("227 Entering Passive Mode (127,0,0,1,{},{})\r\n", p >> 8, p & 0xFF)
                            .as_bytes(),
                    );
                }
                "STOR" => {
                    let _ = writer.write_all(b"150 Opening data\r\n");
                    if let Some(dl) = data_listener.take() {
                        let (mut ds, _) = dl.accept().unwrap();
                        let mut buf = Vec::new();
                        let _ = ds.read_to_end(&mut buf);
                        files.insert(arg, buf);
                    }
                    let _ = writer.write_all(b"226 Transfer complete\r\n");
                }
                "RETR" => {
                    let _ = writer.write_all(b"150 Opening data\r\n");
                    if let Some(dl) = data_listener.take() {
                        let (mut ds, _) = dl.accept().unwrap();
                        if let Some(data) = files.get(&arg) {
                            let _ = ds.write_all(data);
                        }
                    }
                    let _ = writer.write_all(b"226 Transfer complete\r\n");
                }
                "LIST" => {
                    let _ = writer.write_all(b"150 Listing\r\n");
                    if let Some(dl) = data_listener.take() {
                        let (mut ds, _) = dl.accept().unwrap();
                        let _ = ds.write_all(b"drwxr-xr-x 2 root root 4096 Dec 11 12:00 sub\r\n");
                        for (name, data) in &files {
                            let _ = ds.write_all(
                                format!(
                                    "-rw-r--r-- 1 root root {} Dec 11 12:00 {}\r\n",
                                    data.len(),
                                    name
                                )
                                .as_bytes(),
                            );
                        }
                    }
                    let _ = writer.write_all(b"226 List done\r\n");
                }
                "RNFR" => {
                    rename_from = arg;
                    let _ = writer.write_all(b"350 Ready for RNTO\r\n");
                }
                "RNTO" => {
                    if let Some(v) = files.remove(&rename_from) {
                        files.insert(arg, v);
                    }
                    let _ = writer.write_all(b"250 Renamed\r\n");
                }
                "DELE" => {
                    files.remove(&arg);
                    let _ = writer.write_all(b"250 Deleted\r\n");
                }
                "QUIT" => {
                    let _ = writer.write_all(b"221 Bye\r\n");
                    break;
                }
                _ => {
                    let _ = writer.write_all(b"500 Unknown\r\n");
                }
            }
        }
    });

    assert!(legacy::connect_ftp_server(
        "127.0.0.1",
        Some("ftpuser"),
        Some("ftppass"),
        Some(ftp_port as i32),
        Some(true),
    ));
    assert!(legacy::create_ftp_dir("work"));
    assert!(legacy::set_current_ftp_dir("work"));
    assert_eq!(legacy::get_current_ftp_dir(), "/work");

    let up_local = std::env::temp_dir().join("internet_v3_ftp_up.bin");
    let down_local = std::env::temp_dir().join("internet_v3_ftp_down.bin");
    std::fs::write(&up_local, b"hello-ftp-payload-12345").unwrap();
    assert!(legacy::put_ftp_file(
        up_local.to_str().unwrap(),
        "demo.bin",
        Some(false)
    ));

    // 通过原版原始 ABI 槽位 18 (FTP目录列表) 验证 4 个引用数组出参
    unsafe {
        let pat = b"*\0";
        let mut a0 = MDataInf::zeroed();
        a0.dt_data_type = SDT_TEXT;
        a0.value.text_ptr = pat.as_ptr() as *mut c_char;
        let mut a1 = MDataInf::zeroed();
        a1.dt_data_type = SDT_INT;
        a1.value.int_val = 0;

        let mut names_ary: *mut c_void = core::ptr::null_mut();
        let mut attrs_ary: *mut c_void = core::ptr::null_mut();
        let mut sizes_ary: *mut c_void = core::ptr::null_mut();
        let mut times_ary: *mut c_void = core::ptr::null_mut();

        let mut a2 = MDataInf::zeroed();
        a2.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_TEXT;
        a2.value.pp_ary_data = &mut names_ary;
        let mut a3 = MDataInf::zeroed();
        a3.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_INT;
        a3.value.pp_ary_data = &mut attrs_ary;
        let mut a4 = MDataInf::zeroed();
        a4.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_INT;
        a4.value.pp_ary_data = &mut sizes_ary;
        let mut a5 = MDataInf::zeroed();
        a5.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_DATE_TIME;
        a5.value.pp_ary_data = &mut times_ary;

        let mut args = [a0, a1, a2, a3, a4, a5];
        let mut ret = MDataInf::zeroed();
        (commands::COMMANDS[18].func)(&mut ret, args.len() as i32, args.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 2);
        assert!(
            !names_ary.is_null()
                && !attrs_ary.is_null()
                && !sizes_ary.is_null()
                && !times_ary.is_null()
        );

        let cnt = i32::from_ne_bytes(core::ptr::read_unaligned(
            (names_ary as *const u8).add(4) as *const [u8; 4],
        ));
        assert_eq!(cnt, 2);
        let name_ptrs = (names_ary as *const u8).add(8) as *const *mut c_char;
        let n0 = CStr::from_ptr(*name_ptrs).to_str().unwrap().to_string();
        let n1 = CStr::from_ptr(*name_ptrs.add(1)).to_str().unwrap().to_string();
        assert!(n0 == "sub" || n1 == "sub");
        assert!(n0 == "demo.bin" || n1 == "demo.bin");

        // 释放测试分配的数组
        edk::host::free(*name_ptrs as *mut c_void);
        edk::host::free(*name_ptrs.add(1) as *mut c_void);
        edk::host::free(names_ary);
        edk::host::free(attrs_ary);
        edk::host::free(sizes_ary);
        edk::host::free(times_ary);
    }

    assert!(legacy::get_ftp_file(
        "demo.bin",
        down_local.to_str().unwrap(),
        Some(false)
    ));
    assert_eq!(std::fs::read(&down_local).unwrap(), b"hello-ftp-payload-12345");
    assert!(legacy::rename_ftp_file("demo.bin", "demo2.bin"));
    assert!(legacy::delete_ftp_file("demo2.bin"));
    assert!(legacy::remove_ftp_dir("work"));
    legacy::disconnect_ftp_server();
    let _ = std::fs::remove_file(&up_local);
    let _ = std::fs::remove_file(&down_local);
    let _ = ftp_thread.join();

    // 4. 原版 RAS 拨号与在线状态基础自检 (slots 19..=24)
    let cnt = legacy::get_entries_count();
    assert!(cnt >= 0);
    let _ = legacy::get_entry_name(0);
    let _ = legacy::get_user_name(0);
    let _ = legacy::is_online();
    legacy::ras_hang_up();
}

#[test]
fn modern_smtp_client_and_ftp_server_client_concurrent() {
    edk::host::set_notify_sys(Some(mock_notify_sys));

    // 1. 嵌入式 FTP服务器 + 多实例 FTP客户端 并发操作 + 只读权限校验 + 沙箱防穿越
    let sandbox = std::env::temp_dir().join(format!(
        "easy_ftp_srv_test_{}",
        uuid::Uuid::new_v4().simple()
    ));
    let srv = Arc::new(ftp_server::FtpServerInner::new());
    assert!(srv.set_root_dir(sandbox.to_str().unwrap()));
    srv.add_user("alice", "pass123", "", true);
    srv.add_user("bob", "readonly", "", false);
    srv.set_allow_anonymous(false, false);
    assert!(srv.start(0, "127.0.0.1"));
    assert!(srv.is_running());
    let port = srv.bound_port();
    assert!(port > 0);

    runtime::tokio_rt().block_on(async {
        let c1 = Arc::new(ftp_client::FtpClientInner::new());
        let c2 = Arc::new(ftp_client::FtpClientInner::new());
        let c_ro = Arc::new(ftp_client::FtpClientInner::new());

        // 两个读写客户端同时在各自目录并发操作（零全局状态冲突）
        let (r1, r2, r3) = tokio::join!(
            async {
                c1.connect_impl("127.0.0.1".into(), "alice".into(), "pass123".into(), port)
                    .await?;
                assert!(c1.is_connected());
                c1.simple_cmd_impl("MKD /dir_a".into(), &[257, 250]).await?;
                c1.simple_cmd_impl("CWD /dir_a".into(), &[250]).await?;
                assert_eq!(c1.pwd_impl().await?, "/dir_a");
                c1.upload_bytes_impl(b"payload-A-123".to_vec(), "a.bin".into(), false)
                    .await?;
                assert_eq!(c1.size_impl("a.bin".into()).await?, 13);
                let got = c1.download_bytes_impl("a.bin".into(), false).await?;
                assert_eq!(got, b"payload-A-123");
                let list = c1.list_json_impl("*.bin".into()).await?;
                assert_eq!(list.as_array().unwrap().len(), 1);
                assert_eq!(list[0]["name"], "a.bin");
                c1.rename_impl("a.bin".into(), "a2.bin".into()).await?;
                c1.simple_cmd_impl("DELE a2.bin".into(), &[250]).await?;
                c1.disconnect_impl().await;
                Ok::<(), (i32, String)>(())
            },
            async {
                c2.connect_impl("127.0.0.1".into(), "alice".into(), "pass123".into(), port)
                    .await?;
                c2.simple_cmd_impl("MKD /dir_b".into(), &[257, 250]).await?;
                c2.simple_cmd_impl("CWD /dir_b".into(), &[250]).await?;
                assert_eq!(c2.pwd_impl().await?, "/dir_b");
                // 尝试路径穿越 ../../ 应被钳制在沙箱根目录内
                c2.simple_cmd_impl("CWD /../../../../".into(), &[250]).await?;
                assert_eq!(c2.pwd_impl().await?, "/");
                c2.upload_bytes_impl(b"payload-B".to_vec(), "dir_b/b.txt".into(), false)
                    .await?;
                let got = c2.download_bytes_impl("dir_b/b.txt".into(), false).await?;
                assert_eq!(got, b"payload-B");
                c2.disconnect_impl().await;
                Ok::<(), (i32, String)>(())
            },
            async {
                c_ro.connect_impl("127.0.0.1".into(), "bob".into(), "readonly".into(), port)
                    .await?;
                // 只读账号写入必须被拒绝 (550)
                let wr_res = c_ro
                    .upload_bytes_impl(b"hack".to_vec(), "nope.txt".into(), false)
                    .await;
                assert!(wr_res.is_err());
                assert_eq!(wr_res.unwrap_err().0, 550);
                c_ro.disconnect_impl().await;
                Ok::<(), (i32, String)>(())
            }
        );
        r1.unwrap();
        r2.unwrap();
        r3.unwrap();
    });

    srv.stop();
    let _ = std::fs::remove_dir_all(&sandbox);

    // 2. 多实例 邮件客户端 (SmtpClient) 并发隔离发信（含 HTML 与独立附件）
    let smtp_listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let smtp_port = smtp_listener.local_addr().unwrap().port();
    let received_mails = Arc::new(Mutex::new(Vec::<String>::new()));
    let rec_clone = Arc::clone(&received_mails);
    let smtp_srv = std::thread::spawn(move || {
        let mut handles = Vec::new();
        for _ in 0..2 {
            if let Ok((stream, _)) = smtp_listener.accept() {
                let rec = Arc::clone(&rec_clone);
                handles.push(std::thread::spawn(move || {
                    let mut writer = stream.try_clone().unwrap();
                    let mut reader = BufReader::new(stream);
                    let _ = writer.write_all(b"220 concurrent-smtp ready\r\n");
                    let mut line = String::new();
                    let mut in_data = false;
                    let mut data_buf = String::new();
                    loop {
                        line.clear();
                        if reader.read_line(&mut line).unwrap_or(0) == 0 {
                            break;
                        }
                        let t = line.trim_end_matches(&['\r', '\n'][..]);
                        if in_data {
                            if t == "." {
                                in_data = false;
                                rec.lock().unwrap().push(data_buf.clone());
                                data_buf.clear();
                                let _ = writer.write_all(b"250 OK\r\n");
                            } else {
                                data_buf.push_str(t);
                                data_buf.push('\n');
                            }
                            continue;
                        }
                        if t.starts_with("EHLO") {
                            let _ = writer
                                .write_all(b"250-concurrent-smtp\r\n250 SIZE 10485760\r\n");
                        } else if t.starts_with("MAIL FROM:") || t.starts_with("RCPT TO:") {
                            let _ = writer.write_all(b"250 OK\r\n");
                        } else if t == "DATA" {
                            in_data = true;
                            let _ = writer.write_all(b"354 Go ahead\r\n");
                        } else if t == "QUIT" {
                            let _ = writer.write_all(b"221 Bye\r\n");
                            break;
                        } else {
                            let _ = writer.write_all(b"250 OK\r\n");
                        }
                    }
                }));
            }
        }
        for h in handles {
            let _ = h.join();
        }
    });

    runtime::tokio_rt().block_on(async {
        let m1 = Arc::new(smtp_client::SmtpClientInner::new());
        let m2 = Arc::new(smtp_client::SmtpClientInner::new());
        m1.set_tls_mode(smtp_client::TLS_PLAIN);
        m2.set_tls_mode(smtp_client::TLS_PLAIN);
        assert!(m1.add_attachment_data(b"att-1", "report1.pdf"));
        assert!(m2.add_attachment_data(b"att-2", "invoice2.csv"));

        let (s1, s2) = tokio::join!(
            async {
                m1.connect_impl("127.0.0.1".into(), smtp_port as i32, String::new(), String::new())
                    .await?;
                m1.send_impl(
                    "报表1".into(),
                    "<h1>HTML正文</h1>".into(),
                    "u1@test.local".into(),
                    "sys@test.local".into(),
                    String::new(),
                    String::new(),
                    String::new(),
                    true,
                )
                .await?;
                m1.disconnect_impl().await;
                Ok::<(), (i32, String)>(())
            },
            async {
                m2.connect_impl("127.0.0.1".into(), smtp_port as i32, String::new(), String::new())
                    .await?;
                m2.send_impl(
                    "账单2".into(),
                    "纯文本正文".into(),
                    "u2@test.local".into(),
                    "sys@test.local".into(),
                    String::new(),
                    String::new(),
                    String::new(),
                    false,
                )
                .await?;
                m2.disconnect_impl().await;
                Ok::<(), (i32, String)>(())
            }
        );
        s1.unwrap();
        s2.unwrap();
    });

    let _ = smtp_srv.join();
    let mails = received_mails.lock().unwrap();
    assert_eq!(mails.len(), 2);
    let m_html = mails.iter().find(|m| m.contains("report1.pdf")).unwrap();
    assert!(m_html.contains("text/html"));
    assert!(
        !m_html.contains("invoice2.csv"),
        "attachments must be isolated per SmtpClient instance"
    );
    let m_txt = mails.iter().find(|m| m.contains("invoice2.csv")).unwrap();
    assert!(m_txt.contains("text/plain"));
    assert!(
        !m_txt.contains("report1.pdf"),
        "attachments must be isolated per SmtpClient instance"
    );
}
