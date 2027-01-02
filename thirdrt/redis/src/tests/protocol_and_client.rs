//! Metadata, AttrSchema v2, URL/RESP2/RESP3 codec, connection pool, locks, and pipeline tests.

use core::ffi::CStr;
use core::mem::size_of;

use edk::abi::*;
use tokio::io::BufReader;

use crate::mock_server::MockRedisServer;
use crate::{client, commands, edk_lib_info, redis_on_notify, resp, runtime, types, url};

// ========================================================================
// Test 1: Metadata, commands.tsv 1-to-1 Parity, AttrSchema v2 & Tokio Singleton
// ========================================================================

#[test]
fn verify_metadata_commands_tsv_and_attr_schema_v2() {
    let info = unsafe { &*edk_lib_info() };
    let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
    let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
    assert_eq!(guid, "d2b8e5417a9c40f3b6182c9e50a4f302");
    assert_eq!(name, "Redis支持库");
    assert_eq!((info.major_version, info.minor_version, info.build_number), (1, 0, 0));
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
    assert_eq!((info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver), (1, 0));
    assert_eq!(info.data_type_count, 1);
    assert_eq!(info.cmd_count, 55);
    assert_eq!(commands::COMMANDS.len(), 55);

    // Verify Redis客户端 type metadata
    let cli_ty = &types::TYPES[0];
    assert_eq!(cli_ty.cmd_count, 54);
    assert_eq!(cli_ty.element_count, 1);
    unsafe {
        assert_eq!((*cli_ty.element_begin).data_type, SDT_INT_PTR);
        let slots = core::slice::from_raw_parts(cli_ty.cmds_index, cli_ty.cmd_count as usize);
        for (i, &slot) in slots.iter().enumerate() {
            assert_eq!(slot, i as i32);
        }
    }
    assert!(commands::COMMANDS[0].info.state.contains(CommandState::OBJECT_CONSTRUCT));
    assert!(commands::COMMANDS[1].info.state.contains(CommandState::OBJECT_FREE));
    assert!(commands::COMMANDS[2].info.state.contains(CommandState::OBJECT_COPY));

    // Verify hook command slot matches COMMANDS[HOOK_REGISTER_CMD_SLOT]
    let hook_slot = commands::HOOK_REGISTER_CMD_SLOT as usize;
    assert_eq!(hook_slot, 54);
    let hook_cmd = &commands::COMMANDS[hook_slot];
    assert_eq!(
        unsafe { CStr::from_ptr(hook_cmd.info.name).to_str().unwrap() },
        "_Redis钩子注册"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(hook_cmd.symbol).to_str().unwrap() },
        "redis_fnHookRegister"
    );
    assert!(hook_cmd.info.state.contains(CommandState::HIDDEN));

    // Verify AttrSchema v2 table via NAS_GET_ATTR_SCHEMA
    let ret_ptr = redis_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
    assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
    unsafe {
        let tbl = &*(ret_ptr as *const AttrSchemaTable);
        assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
        assert_eq!(tbl.struct_size, size_of::<AttrSchemaTable>() as u32);
        assert_eq!(tbl.item_size, size_of::<AttrSchemaItem>() as u32);
        assert_eq!(tbl.count, 2);
        let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);

        // Item 0: @订阅频道
        assert_eq!(CStr::from_ptr(items[0].name_utf8).to_str().unwrap(), "订阅频道");
        assert_eq!(CStr::from_ptr(items[0].alias_utf8).to_str().unwrap(), "redis_subscribe");
        assert_eq!(items[0].target_mask, attr_target_mask::HANDLER);
        assert_eq!(items[0].value_kind, attr_value_kind::STRING);
        assert_eq!(
            items[0].flags,
            attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED
        );
        assert_eq!(items[0].hook_cmd_slot, commands::HOOK_REGISTER_CMD_SLOT);
        assert_eq!(
            items[0].hook_flags,
            attr_hook_flags::STARTUP_REGISTER
                | attr_hook_flags::ALLOW_ASYNC
                | attr_hook_flags::ALLOW_FALLIBLE
        );

        // Item 1: @Redis前缀
        assert_eq!(CStr::from_ptr(items[1].name_utf8).to_str().unwrap(), "Redis前缀");
        assert_eq!(CStr::from_ptr(items[1].alias_utf8).to_str().unwrap(), "redis_prefix");
        assert_eq!(items[1].target_mask, attr_target_mask::DATA_TYPE);
        assert_eq!(items[1].value_kind, attr_value_kind::STRING);
        assert_eq!(items[1].hook_cmd_slot, NO_HOOK_CMD_SLOT);
        assert_eq!(items[1].hook_flags, 0);
    }

    // Verify commands.tsv 1-to-1 symbol parity
    let tsv_path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
    let tsv = std::fs::read_to_string(&tsv_path).expect("read commands.tsv");
    let rows: Vec<Vec<&str>> = tsv
        .lines()
        .skip(1)
        .filter(|l| !l.trim().is_empty())
        .map(|l| l.split('\t').collect())
        .collect();
    assert_eq!(rows.len(), commands::COMMANDS.len());
    for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
        let sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
        let cname = unsafe { CStr::from_ptr(cmd.info.name).to_str().unwrap() };
        assert!(sym.starts_with("redis_fn"), "symbol {sym} must start with redis_fn");
        assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
        assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
        assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
    }

    // Verify Tokio singleton & Rustls provider idempotency
    let rt1 = runtime::tokio_rt();
    let rt2 = runtime::tokio_rt();
    assert!(core::ptr::eq(rt1, rt2));
    runtime::ensure_rustls_provider();
    runtime::ensure_rustls_provider();
}

// ========================================================================
// Test 2: URL Parser, RESP2/RESP3 Codec, and Glob Pattern Matching
// ========================================================================

#[test]
fn url_parser_and_resp3_codec_and_glob_match() {
    let c1 = url::parse_redis_url("127.0.0.1:6380", None, None).unwrap();
    assert!(!c1.tls);
    assert_eq!(c1.host, "127.0.0.1");
    assert_eq!(c1.port, 6380);
    assert_eq!(c1.db, 0);

    let c2 = url::parse_redis_url("redis://:p%40ss@10.0.0.5:6379/3?pool=16&timeout=2500", None, None).unwrap();
    assert!(!c2.tls);
    assert_eq!(c2.username, None);
    assert_eq!(c2.password.as_deref(), Some("p@ss"));
    assert_eq!(c2.host, "10.0.0.5");
    assert_eq!(c2.db, 3);
    assert_eq!(c2.pool_size, 16);
    assert_eq!(c2.timeout_ms, 2500);

    let c3 = url::parse_redis_url(
        "rediss://alice:s3cr3t@[::1]:6381/1?insecure=1",
        Some(4),
        Some(9000),
    )
    .unwrap();
    assert!(c3.tls);
    assert!(c3.tls_insecure);
    assert_eq!(c3.username.as_deref(), Some("alice"));
    assert_eq!(c3.password.as_deref(), Some("s3cr3t"));
    assert_eq!(c3.host, "::1");
    assert_eq!(c3.port, 6381);
    assert_eq!(c3.db, 1);
    assert_eq!(c3.pool_size, 4);
    assert_eq!(c3.timeout_ms, 9000);

    // RESP2 & RESP3 decoding including binary CRLF/NUL + attribute skip + map + set + bool + double
    let wire: &[u8] = concat!(
        "+OK\r\n",
        ":42\r\n",
        "$7\r\na\r\n\0b\r\n\r\n",
        "$-1\r\n",
        "_\r\n",
        "#t\r\n",
        ",3.5\r\n",
        "|1\r\n+meta\r\n:1\r\n",
        "%2\r\n+k1\r\n$2\r\nv1\r\n+k2\r\n:9\r\n",
        "~2\r\n+x\r\n+y\r\n",
        ">3\r\n$7\r\nmessage\r\n$2\r\nch\r\n$2\r\nhi\r\n"
    )
    .as_bytes();

    runtime::block_on(async {
        let mut r = BufReader::new(wire);
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::SimpleString("OK".into()));
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Integer(42));
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::BulkString(b"a\r\n\0b\r\n".to_vec()));
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Null);
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Null);
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Boolean(true));
        assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Double(3.5));
        let map_val = resp::read_resp_value(&mut r).await.unwrap();
        assert_eq!(map_val.to_json(), serde_json::json!({"k1": "v1", "k2": 9}));
        let set_val = resp::read_resp_value(&mut r).await.unwrap();
        assert_eq!(set_val.to_string_array_json(), "[\"x\",\"y\"]");
        let push_val = resp::read_resp_value(&mut r).await.unwrap();
        assert!(matches!(push_val, resp::RespValue::Push(ref items) if items.len() == 3));
    });

    // Glob matcher
    assert!(resp::glob_match("order.*", "order.created"));
    assert!(resp::glob_match("metrics:?:*", "metrics:1:cpu"));
    assert!(!resp::glob_match("metrics:?:*", "metrics:12:cpu"));
    assert!(resp::glob_match("ev:[a-c]1", "ev:b1"));
    assert!(!resp::glob_match("ev:[^a-c]1", "ev:b1"));
}

// ========================================================================
// Test 3: Pool Reuse, AUTH + SELECT, Auto-Reconnect, All Data Structures
// ========================================================================

#[test]
fn pool_auth_select_reconnect_and_all_data_structures() {
    let srv = MockRedisServer::start(None, Some("s3cr3t"));
    let cli = client::RedisClientInner::new();

    // Wrong password fails cleanly with descriptive last_error
    assert!(!cli.connect_sync(&format!("redis://:wrong@127.0.0.1:{}/1", srv.port), Some(4), Some(3000)));
    assert!(!cli.is_connected());
    assert!(cli.last_error().contains("WRONGPASS"));

    // Correct password + DB 2 succeeds
    assert!(cli.connect_sync(&format!("redis://:s3cr3t@127.0.0.1:{}/2", srv.port), Some(4), Some(3000)));
    assert!(cli.is_connected());
    assert!(cli.ping());

    // String operations + binary safety + NX + INCR/DECR + EXPIRE/TTL/DEL
    assert!(cli.set_text("hello", "世界", Some(120)));
    assert_eq!(cli.get_text("hello", "fallback"), "世界");
    assert_eq!(cli.get_text("missing_key", "fallback"), "fallback");
    assert!(cli.exists("hello"));
    assert!(cli.ttl("hello") > 0);
    assert!(cli.expire("hello", 60));
    assert!(!cli.set_text_nx("hello", "other", None));
    assert!(cli.set_text_nx("only_once", "v1", Some(30)));
    assert_eq!(cli.get_text("only_once", ""), "v1");

    let bin_payload = vec![0u8, 1, 2, b'\r', b'\n', 0xFF, 0xFE, 0];
    assert!(cli.set_bin("bin:key", &bin_payload, None));
    assert_eq!(cli.get_bin("bin:key"), bin_payload);

    assert_eq!(cli.incr_by("cnt", 1), 1);
    assert_eq!(cli.incr_by("cnt", 9), 10);
    assert_eq!(cli.decr_by("cnt", 3), 7);
    assert_eq!(cli.del("hello"), 1);
    assert!(!cli.exists("hello"));

    // Sequential commands reuse 1 pooled connection
    assert_eq!(srv.connections_accepted(), 2, "1 failed auth + 1 pooled connection reused");

    // SELECT switches to DB 5 (isolated from DB 2)
    assert!(cli.select_db(5));
    assert!(!cli.exists("cnt"));
    assert!(cli.set_text("db5_only", "yes", None));
    assert_eq!(cli.get_text("db5_only", ""), "yes");

    // Hash operations
    assert!(cli.hset("user:h1", "name", "Alice"));
    assert!(cli.hset("user:h1", "name", "Alice2")); // update returns true even when HSET replies 0!
    assert!(cli.hset("user:h1", "role", "admin"));
    assert_eq!(cli.hget("user:h1", "name", ""), "Alice2");
    assert_eq!(cli.hget("user:h1", "none", "def"), "def");
    let hjson: serde_json::Value = serde_json::from_str(&cli.hgetall_json("user:h1")).unwrap();
    assert_eq!(hjson["name"], "Alice2");
    assert_eq!(hjson["role"], "admin");
    assert_eq!(cli.hdel("user:h1", "role"), 1);

    // List operations
    assert_eq!(cli.rpush("q:1", "b"), 1);
    assert_eq!(cli.lpush("q:1", "a"), 2);
    assert_eq!(cli.rpush("q:1", "c"), 3);
    assert_eq!(cli.llen("q:1"), 3);
    assert_eq!(cli.lrange_json("q:1", 0, -1), "[\"a\",\"b\",\"c\"]");
    assert_eq!(cli.lpop("q:1"), "a");
    assert_eq!(cli.rpop("q:1"), "c");
    assert_eq!(cli.llen("q:1"), 1);

    // Set operations
    assert_eq!(cli.sadd("tags", "rust"), 1);
    assert_eq!(cli.sadd("tags", "redis"), 1);
    assert_eq!(cli.sadd("tags", "rust"), 0);
    assert!(cli.sismember("tags", "rust"));
    let sm: Vec<String> = serde_json::from_str(&cli.smembers_json("tags")).unwrap();
    assert_eq!(sm, vec!["redis".to_string(), "rust".to_string()]);
    assert_eq!(cli.srem("tags", "redis"), 1);
    assert!(!cli.sismember("tags", "redis"));

    // ZSet operations
    assert_eq!(cli.zadd("rank", 10.5, "p1"), 1);
    assert_eq!(cli.zadd("rank", 99.0, "p2"), 1);
    assert_eq!(cli.zadd("rank", 42.25, "p3"), 1);
    assert!((cli.zscore("rank", "p3") - 42.25).abs() < 1e-9);
    assert_eq!(cli.zrange_json("rank", 0, -1, false), "[\"p1\",\"p3\",\"p2\"]");
    assert_eq!(cli.zrange_json("rank", 0, -1, true), "[\"p2\",\"p3\",\"p1\"]");
    assert_eq!(cli.zrem("rank", "p1"), 1);
    assert_eq!(cli.zrange_json("rank", 0, -1, false), "[\"p3\",\"p2\"]");

    // Auto-reconnect when pooled connection is dropped mid-air
    let _ = cli.exec_json("[\"DEBUG_DROP\"]");
    assert!(cli.ping(), "pool should transparently reconnect after drop");
    assert_eq!(cli.get_text("db5_only", ""), "yes");

    cli.close();
    assert!(!cli.is_connected());
}

// ========================================================================
// Test 4: Distributed Lock (Acquire / Conflict / Renew / Atomic Release)
// ========================================================================

#[test]
fn distributed_lock_lifecycle_and_token_isolation() {
    let srv = MockRedisServer::start(None, None);
    let cli = client::RedisClientInner::new();
    assert!(cli.connect_sync(&srv.url(), Some(4), Some(3000)));

    // Owner A acquires lock
    assert!(cli.acquire_lock("lock:order:1", "tok-A", 5_000));
    // Owner B conflicts
    assert!(!cli.acquire_lock("lock:order:1", "tok-B", 5_000));

    // Owner B cannot renew or release Owner A's lock
    assert!(!cli.renew_lock("lock:order:1", "tok-B", 30_000));
    assert!(!cli.release_lock("lock:order:1", "tok-B"));
    assert!(cli.exists("lock:order:1"));

    // Owner A renews and then atomically releases
    assert!(cli.renew_lock("lock:order:1", "tok-A", 30_000));
    assert!(cli.ttl("lock:order:1") >= 25);
    assert!(cli.release_lock("lock:order:1", "tok-A"));
    assert!(!cli.exists("lock:order:1"));
    assert!(!cli.release_lock("lock:order:1", "tok-A"));

    // Now Owner B succeeds
    assert!(cli.acquire_lock("lock:order:1", "tok-B", 5_000));
    assert!(cli.release_lock("lock:order:1", "tok-B"));
}

// ========================================================================
// Test 5: Generic ExecJSON + Single-RTT Pipeline Execution
// ========================================================================

#[test]
fn exec_json_and_single_rtt_pipeline() {
    let srv = MockRedisServer::start(None, None);
    let cli = client::RedisClientInner::new();
    assert!(cli.connect_sync(&srv.url(), Some(4), Some(3000)));

    assert_eq!(cli.exec_json(r#"["SET","k_json","val_1"]"#), "\"OK\"");
    assert_eq!(cli.exec_json(r#"["INCRBY","k_num",15]"#), "15");
    assert_eq!(cli.exec_json(r#"["GET","k_json"]"#), "\"val_1\"");

    let pipe_out = cli.pipeline_json(
        r#"[
            ["SET","p1","alpha"],
            ["SET","p2","beta"],
            ["INCRBY","pcnt",7],
            ["GET","p1"],
            ["GET","p2"],
            ["GET","pcnt"]
        ]"#,
    );
    let arr: serde_json::Value = serde_json::from_str(&pipe_out).unwrap();
    assert_eq!(
        arr,
        serde_json::json!(["OK", "OK", 7, "alpha", "beta", "7"])
    );
    assert_eq!(srv.connections_accepted(), 1, "entire pipeline ran on 1 pooled connection");
}

