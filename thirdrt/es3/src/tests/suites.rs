//! 元数据一致性、AWS SigV4 标准向量、XML 编解码、端到端服务端交互与 EDK ABI 测试用例。

use core::ffi::{c_void, CStr};
use core::ptr;
use std::ffi::CString;
use std::sync::atomic::Ordering;

use chrono::{TimeZone, Utc};
use edk::abi::*;
use http::StatusCode;
use serde_json::Value;

use super::mock_host::*;
use super::mock_s3::MockS3Server;
use crate::{
    client, commands, edk_lib_info, sigv4, xml, EXPORTED_COMMANDS, EXPORTED_TYPES,
};

// ========================================================================
// Test 1: Metadata, Android Promotion, commands.tsv 1-to-1 Parity & Runtime
// ========================================================================

#[test]
fn verify_metadata_and_commands_tsv_parity() {
    let info = unsafe { &*edk_lib_info() };
    let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
    let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
    assert_eq!(guid, "a8e1f4536b2c4d978c4a1d5e9f3b2c05");
    assert_eq!(name, "对象存储支持库");
    assert_eq!(
        (info.major_version, info.minor_version, info.build_number),
        (1, 0, 0)
    );
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
    assert_eq!(
        (
            info.rq_sys_krnl_lib_major_ver,
            info.rq_sys_krnl_lib_minor_ver
        ),
        (1, 0)
    );
    assert_ne!(info.state.raw() & LibState::OS_WIN.raw(), 0);
    assert_ne!(info.state.raw() & LibState::OS_LINUX.raw(), 0);
    assert_ne!(info.state.raw() & LibState::OS_ANDROID.raw(), 0);
    assert_eq!(info.data_type_count, 1);
    assert_eq!(info.cmd_count, 27);
    assert_eq!(commands::COMMANDS.len(), 27);

    // Verify 对象存储客户端 type metadata & Android promotion
    let ty = &EXPORTED_TYPES[0];
    assert_eq!(unsafe { CStr::from_ptr(ty.name).to_str().unwrap() }, "对象存储客户端");
    assert_eq!(ty.cmd_count, 27);
    assert_eq!(ty.element_count, 1);
    assert_ne!(ty.state.raw() & DataTypeState::OS_ANDROID.raw(), 0);
    unsafe {
        assert_eq!((*ty.element_begin).data_type, SDT_INT_PTR);
        let slots = core::slice::from_raw_parts(ty.cmds_index, ty.cmd_count as usize);
        for (i, &slot) in slots.iter().enumerate() {
            assert_eq!(slot, i as i32);
        }
    }
    assert!(EXPORTED_COMMANDS[0].info.state.contains(CommandState::OBJECT_CONSTRUCT));
    assert!(EXPORTED_COMMANDS[1].info.state.contains(CommandState::OBJECT_FREE));
    assert!(EXPORTED_COMMANDS[2].info.state.contains(CommandState::OBJECT_COPY));
    for cmd in &EXPORTED_COMMANDS {
        assert_ne!(cmd.info.state.raw() & CommandState::OS_ANDROID.raw(), 0);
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
        let eg = unsafe { CStr::from_ptr(cmd.info.eg_name).to_str().unwrap() };
        assert!(sym.starts_with("es3_fn"), "symbol {sym} must start with es3_fn");
        assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
        assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
        assert_eq!(rows[idx][2], eg, "eg_name mismatch at {idx}");
        assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
        assert_eq!(rows[idx][4], "src/commands.rs", "source mismatch at {idx}");
        assert_eq!(rows[idx][5], "0", "owner type mismatch at {idx}");
    }

    // Verify Tokio singleton & Rustls provider idempotency
    let rt1 = client::tokio_rt();
    let rt2 = client::tokio_rt();
    assert!(core::ptr::eq(rt1, rt2));
    client::ensure_rustls_provider();
    client::ensure_rustls_provider();
}

// ========================================================================
// Test 2: Official AWS S3 SigV4 Golden Vectors + Presigned URL + Addressing
// ========================================================================

#[test]
fn official_aws_sigv4_vectors_and_presign() {
    let ak = "AKIAIOSFODNN7EXAMPLE";
    let sk = "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY";
    let now = Utc.with_ymd_and_hms(2013, 5, 24, 0, 0, 0).unwrap();

    // Official AWS S3 SigV4 Vector 1: GET Object with Range header
    let v1 = sigv4::sign_request_headers(
        "GET",
        "https",
        "examplebucket.s3.amazonaws.com",
        "/test.txt",
        &[],
        &[("range", "bytes=0-9")],
        sigv4::EMPTY_PAYLOAD_SHA256,
        ak,
        sk,
        "us-east-1",
        now,
    );
    assert_eq!(
        v1.signature,
        "f0e8bdb87c964420e857bd35b5d6ed310bd44f0170aba48dd91039c6036bdb41"
    );
    assert_eq!(v1.signed_headers, "host;range;x-amz-content-sha256;x-amz-date");

    // Official AWS S3 SigV4 Vector 2: PUT Object with special '$' in key & payload
    let payload = b"Welcome to Amazon S3.";
    let payload_hash = sigv4::sha256_hex(payload);
    assert_eq!(
        payload_hash,
        "44ce7dd67c959e0d3524ffac1771dfbba87d2b6b4b4e99e42034a8b803f8b072"
    );
    let v2 = sigv4::sign_request_headers(
        "PUT",
        "https",
        "examplebucket.s3.amazonaws.com",
        &sigv4::uri_encode_path("/test$file.text"),
        &[],
        &[
            ("date", "Fri, 24 May 2013 00:00:00 GMT"),
            ("x-amz-storage-class", "REDUCED_REDUNDANCY"),
        ],
        &payload_hash,
        ak,
        sk,
        "us-east-1",
        now,
    );
    assert_eq!(
        v2.signature,
        "98ad721746da40c64f1a55b78f14c238d841ea1380cd77a1b5971af0ece108bd"
    );

    // Official AWS S3 SigV4 Vector 3: GET Bucket (ListObjects with query params)
    let v3 = sigv4::sign_request_headers(
        "GET",
        "https",
        "examplebucket.s3.amazonaws.com",
        "/",
        &[("prefix", "J"), ("max-keys", "2")],
        &[],
        sigv4::EMPTY_PAYLOAD_SHA256,
        ak,
        sk,
        "us-east-1",
        now,
    );
    assert_eq!(
        v3.signature,
        "34b48302e7b5fa45bde8084f4b7868a86f0a534bc59db6670ed5711ef69dc6f7"
    );
    assert_eq!(v3.signed_headers, "host;x-amz-content-sha256;x-amz-date");

    // Official AWS S3 SigV4 Vector 4: Query-String Presigned GET URL
    let v4 = sigv4::presign_url(
        "GET",
        "https",
        "examplebucket.s3.amazonaws.com",
        "/test.txt",
        &[],
        &[],
        86400,
        ak,
        sk,
        "us-east-1",
        now,
    );
    assert_eq!(
        v4.signature,
        "aeeed9bbccd4d02ee5c0109b86d86835f995330da4c265957d157751f604d404"
    );
    assert!(v4.url.starts_with("https://examplebucket.s3.amazonaws.com/test.txt?"));
    assert!(v4.url.contains("X-Amz-Algorithm=AWS4-HMAC-SHA256"));
    assert!(v4.url.contains("X-Amz-SignedHeaders=host"));
    assert!(v4.url.ends_with(
        "&X-Amz-Signature=aeeed9bbccd4d02ee5c0109b86d86835f995330da4c265957d157751f604d404"
    ));

    // Path-Style vs Virtual-Hosted-Style endpoint addressing
    let ep_oss = sigv4::ParsedEndpoint::parse("oss-cn-hangzhou.aliyuncs.com:443/").unwrap();
    assert_eq!(ep_oss.scheme, "https");
    assert_eq!(ep_oss.port, None);
    assert_eq!(
        ep_oss.host_header(Some("demo-bkt"), false),
        "demo-bkt.oss-cn-hangzhou.aliyuncs.com"
    );
    assert_eq!(
        ep_oss.canonical_uri(Some("demo-bkt"), Some("报告/2026 年+100%.pdf"), false),
        "/%E6%8A%A5%E5%91%8A/2026%20%E5%B9%B4%2B100%25.pdf"
    );

    let ep_minio = sigv4::ParsedEndpoint::parse("http://127.0.0.1:9000").unwrap();
    assert_eq!(ep_minio.host_header(Some("bkt"), true), "127.0.0.1:9000");
    assert_eq!(
        ep_minio.canonical_uri(Some("bkt"), Some("/a/b c.txt"), true),
        "/bkt/a/b%20c.txt"
    );

    // Presigned PUT with Content-Type includes content-type;host in signed headers
    let put_presign = sigv4::presign_url(
        "PUT",
        "https",
        "demo-bkt.oss-cn-hangzhou.aliyuncs.com",
        "/img/logo.png",
        &[],
        &[("content-type", "image/png")],
        1800,
        ak,
        sk,
        "cn-hangzhou",
        now,
    );
    assert!(put_presign
        .url
        .contains("X-Amz-SignedHeaders=content-type%3Bhost"));

    // S3ClientInner virtual-hosted-style (path_style = false) end-to-end presign URL format
    let vh_cli = client::S3ClientInner::new();
    assert!(vh_cli.configure(
        "https://oss-cn-hangzhou.aliyuncs.com",
        ak,
        sk,
        "demo-bkt",
        Some("cn-hangzhou"),
        Some(false),
        Some(15_000),
    ));
    let vh_get = vh_cli.presign_get_url("folder/测试.txt", Some(900));
    assert!(vh_get.starts_with(
        "https://demo-bkt.oss-cn-hangzhou.aliyuncs.com/folder/%E6%B5%8B%E8%AF%95.txt?"
    ));
    assert!(vh_get.contains("X-Amz-Expires=900"));
    assert!(vh_get.contains("X-Amz-SignedHeaders=host"));
    assert!(vh_get.contains("cn-hangzhou%2Fs3%2Faws4_request"));

    let vh_put = vh_cli.presign_put_url("folder/pic.png", None, Some("image/png"));
    assert!(vh_put.starts_with("https://demo-bkt.oss-cn-hangzhou.aliyuncs.com/folder/pic.png?"));
    assert!(vh_put.contains("X-Amz-Expires=3600"));
    assert!(vh_put.contains("X-Amz-SignedHeaders=content-type%3Bhost"));
}

// ========================================================================
// Test 3: Zero-Dep XML Parser & Builder Edge Cases
// ========================================================================

#[test]
fn xml_parser_and_builder_edge_cases() {
    // Single-pass XML unescape prevents double-unescaping
    assert_eq!(xml::xml_unescape("&amp;lt;&gt;&quot;&apos;&#65;&#x42;"), "&lt;>\"'AB");
    assert_eq!(xml::strip_etag_quotes("  \"abc123\"  "), "abc123");

    let list_xml = r#"<?xml version="1.0" encoding="UTF-8"?>
    <ListBucketResult xmlns="http://s3.amazonaws.com/doc/2006-03-01/">
        <Name>test-bucket</Name>
        <KeyCount>2</KeyCount>
        <IsTruncated>true</IsTruncated>
        <NextContinuationToken>next&amp;tok==1</NextContinuationToken>
        <Contents>
            <Key>dir/a&amp;b &lt;1&gt;.txt</Key>
            <LastModified>2026-12-30T05:00:00.000Z</LastModified>
            <ETag>&quot;deadbeef&quot;</ETag>
            <Size>4096</Size>
        </Contents>
        <Contents>
            <s3:Key><![CDATA[raw/key&verbatim.bin]]></s3:Key>
            <s3:LastModified>2026-12-30T06:00:00.000Z</s3:LastModified>
            <s3:ETag>"cafe0001"</s3:ETag>
            <s3:Size>12</s3:Size>
        </Contents>
    </ListBucketResult>"#;

    let parsed = xml::parse_list_objects_v2(list_xml);
    assert!(parsed.is_truncated);
    assert_eq!(parsed.next_token, "next&tok==1");
    assert_eq!(parsed.items.len(), 2);
    assert_eq!(parsed.items[0].key, "dir/a&b <1>.txt");
    assert_eq!(parsed.items[0].size, 4096);
    assert_eq!(parsed.items[0].etag, "deadbeef");
    assert_eq!(parsed.items[1].key, "raw/key&verbatim.bin");
    assert_eq!(parsed.items[1].etag, "cafe0001");
    assert_eq!(parsed.items[1].size, 12);

    let init_xml = "<InitiateMultipartUploadResult><UploadId>up-999</UploadId></InitiateMultipartUploadResult>";
    assert_eq!(xml::parse_initiate_multipart_upload(init_xml).unwrap(), "up-999");

    let comp = xml::build_complete_multipart_upload(&[
        (1, "\"e1\"".to_string()),
        (2, "\"e2\"".to_string()),
    ]);
    assert!(comp.contains("<PartNumber>1</PartNumber><ETag>&quot;e1&quot;</ETag>"));
    assert!(comp.contains("<PartNumber>2</PartNumber><ETag>&quot;e2&quot;</ETag>"));

    let err_xml = "<Error><Code>AccessDenied</Code><Message>Access Denied</Message></Error>";
    assert_eq!(
        xml::parse_s3_error(err_xml),
        Some(("AccessDenied".to_string(), "Access Denied".to_string()))
    );
}

// ========================================================================
// Test 4: End-to-End Mock S3 Server (PUT/HEAD/GET/LIST/MULTIPART/PRESIGN/DELETE)
// ========================================================================

#[test]
fn e2e_mock_s3_server_full_lifecycle() {
    let srv = MockS3Server::start();
    let cli = client::S3ClientInner::new();

    // Validation failures produce descriptive errors
    assert!(!cli.configure("", "ak", "sk", "bkt", None, None, None));
    assert!(!cli.last_error().is_empty());

    // Configure client (path-style, custom region to exercise CreateBucketConfiguration XML)
    assert!(cli.configure(
        &srv.endpoint(),
        MockS3Server::ACCESS_KEY,
        MockS3Server::SECRET_KEY,
        "my-bucket",
        Some("ap-east-1"),
        Some(true),
        Some(10_000),
    ));
    assert!(cli.last_error().is_empty());

    // 1. CreateBucket (default bucket + explicit bucket)
    assert!(cli.create_bucket_sync(None));
    assert!(cli.create_bucket_sync(Some("extra-bucket")));
    {
        let st = srv.store.lock().unwrap();
        assert!(st.buckets.contains("my-bucket"));
        assert!(st.buckets.contains("extra-bucket"));
        assert_eq!(
            st.bucket_regions.get("my-bucket").map(String::as_str),
            Some("ap-east-1")
        );
    }

    // 2. PutBytes with binary payload + Chinese/space/special characters in key
    let special_key = "文档/测试 文件+100%.bin";
    let bin_data = vec![0u8, 1, 2, b'\r', b'\n', 0xFF, 0xFE, 42, 0];
    assert!(cli.put_bytes_sync(special_key, &bin_data, Some("application/x-custom")));
    assert!(cli.object_exists_sync(special_key));
    assert!(!cli.object_exists_sync("does/not/exist.bin"));
    assert!(cli.last_error().is_empty(), "404 on ObjectExists should not set error");

    // 3. HeadObject (existing + missing)
    let meta = cli.head_object_sync(special_key);
    assert_eq!(meta["exists"], true);
    assert_eq!(meta["size"], bin_data.len() as u64);
    assert_eq!(meta["content_type"], "application/x-custom");
    assert!(!meta["etag"].as_str().unwrap().is_empty());
    assert!(!meta["last_modified"].as_str().unwrap().is_empty());

    let meta_missing = cli.head_object_sync("no-such-key");
    assert_eq!(meta_missing["exists"], false);
    assert_eq!(meta_missing["size"], 0);

    // 4. GetBytes round-trip
    assert_eq!(cli.get_bytes_sync(special_key), bin_data);

    // 5. PutFile & GetFile round-trip (including auto Content-Type detection)
    let tmp_dir = std::env::temp_dir().join(format!(
        "es3_test_{}_{}",
        std::process::id(),
        Utc::now().timestamp_nanos_opt().unwrap_or(0)
    ));
    std::fs::create_dir_all(&tmp_dir).unwrap();
    let src_file = tmp_dir.join("hello.json");
    let dst_file = tmp_dir.join("nested").join("downloaded.json");
    let json_payload = r#"{"msg":"你好对象存储","n":12345}"#.as_bytes();
    std::fs::write(&src_file, json_payload).unwrap();

    assert!(cli.put_file_sync("data/hello.json", src_file.to_str().unwrap(), None));
    let fmeta = cli.head_object_sync("data/hello.json");
    assert_eq!(fmeta["content_type"], "application/json");
    assert!(cli.get_file_sync("data/hello.json", dst_file.to_str().unwrap()));
    assert_eq!(std::fs::read(&dst_file).unwrap(), json_payload);

    // 6. ListObjectsV2 with prefix & real pagination
    for i in 1..=5 {
        let k = format!("logs/item-{i:02}.txt");
        assert!(cli.put_bytes_sync(&k, format!("line-{i}").as_bytes(), Some("text/plain")));
    }
    let page1 = cli.list_objects_sync(Some("logs/"), Some(2), None);
    assert_eq!(page1["items"].as_array().unwrap().len(), 2);
    assert_eq!(page1["items"][0]["key"], "logs/item-01.txt");
    assert_eq!(page1["items"][1]["key"], "logs/item-02.txt");
    assert_eq!(page1["is_truncated"], true);
    let tok1 = page1["next_token"].as_str().unwrap().to_string();
    assert!(!tok1.is_empty());

    let page2 = cli.list_objects_sync(Some("logs/"), Some(2), Some(&tok1));
    assert_eq!(page2["items"].as_array().unwrap().len(), 2);
    assert_eq!(page2["items"][0]["key"], "logs/item-03.txt");
    assert_eq!(page2["is_truncated"], true);
    let tok2 = page2["next_token"].as_str().unwrap().to_string();

    let page3 = cli.list_objects_sync(Some("logs/"), Some(2), Some(&tok2));
    assert_eq!(page3["items"].as_array().unwrap().len(), 1);
    assert_eq!(page3["items"][0]["key"], "logs/item-05.txt");
    assert_eq!(page3["is_truncated"], false);
    assert_eq!(page3["next_token"], "");

    // 7. Multipart Upload success (3 parts of 4 KiB + trailing 1234 bytes)
    let big_file = tmp_dir.join("multipart.bin");
    let big_data: Vec<u8> = (0..(4096 * 2 + 1234))
        .map(|i| ((i * 31 + 7) & 0xFF) as u8)
        .collect();
    std::fs::write(&big_file, &big_data).unwrap();

    let mp_ok = client::block_on(cli.multipart_upload_file_with_part_bytes(
        "big/archive.bin",
        big_file.to_str().unwrap(),
        4096,
        Some("application/octet-stream"),
    ))
    .unwrap();
    assert!(mp_ok);
    assert_eq!(cli.get_bytes_sync("big/archive.bin"), big_data);

    // 8. Multipart Upload failure on Part 2 -> automatically sends AbortMultipartUpload!
    srv.fail_part_number.store(2, Ordering::SeqCst);
    let mp_err = client::block_on(cli.multipart_upload_file_with_part_bytes(
        "big/aborted.bin",
        big_file.to_str().unwrap(),
        4096,
        None,
    ));
    srv.fail_part_number.store(0, Ordering::SeqCst);
    assert!(mp_err.is_err());
    assert!(!cli.object_exists_sync("big/aborted.bin"));
    {
        let st = srv.store.lock().unwrap();
        assert_eq!(
            st.aborted_uploads.len(),
            1,
            "failed multipart upload must trigger DELETE ?uploadId=... abort"
        );
        assert!(st.uploads.is_empty(), "aborted upload state must be cleaned up");
    }

    // 9. Presigned GET URL works with a plain unauthenticated HTTP client!
    let get_url = cli.presign_get_url(special_key, Some(600));
    assert!(get_url.contains("X-Amz-Signature="));
    let raw_http = reqwest::Client::new();
    let fetched = client::block_on(async {
        let r = raw_http.get(&get_url).send().await.unwrap();
        assert_eq!(r.status(), StatusCode::OK);
        r.bytes().await.unwrap().to_vec()
    });
    assert_eq!(fetched, bin_data);

    // 10. Presigned PUT URL (without content-type AND with signed content-type)
    let put_url_any = cli.presign_put_url("presigned/direct.txt", Some(300), None);
    client::block_on(async {
        let r = raw_http
            .put(&put_url_any)
            .body("uploaded via presign")
            .send()
            .await
            .unwrap();
        assert_eq!(r.status(), StatusCode::OK);
    });
    assert_eq!(
        cli.get_bytes_sync("presigned/direct.txt"),
        b"uploaded via presign"
    );

    let put_url_png =
        cli.presign_put_url("presigned/img.png", Some(300), Some("image/png"));
    assert!(put_url_png.contains("X-Amz-SignedHeaders=content-type%3Bhost"));
    client::block_on(async {
        // Matching Content-Type succeeds
        let ok_r = raw_http
            .put(&put_url_png)
            .header("content-type", "image/png")
            .body(vec![0x89, b'P', b'N', b'G'])
            .send()
            .await
            .unwrap();
        assert_eq!(ok_r.status(), StatusCode::OK);

        // Mismatched Content-Type fails SigV4 verification (403)
        let bad_r = raw_http
            .put(&put_url_png)
            .header("content-type", "text/plain")
            .body(vec![1, 2, 3])
            .send()
            .await
            .unwrap();
        assert_eq!(bad_r.status(), StatusCode::FORBIDDEN);
    });
    assert_eq!(
        cli.get_bytes_sync("presigned/img.png"),
        vec![0x89, b'P', b'N', b'G']
    );

    // 11. DeleteObject
    assert!(cli.delete_object_sync(special_key));
    assert!(!cli.object_exists_sync(special_key));

    let _ = std::fs::remove_dir_all(&tmp_dir);
}

// ========================================================================
// Test 5: Raw EDK ABI Sync + `@异步/@可错误` + Native JSON_DATA_TYPE
// ========================================================================

#[test]
fn edk_abi_sync_and_async_fallible_commands() {
    init_mock_host();
    let srv = MockS3Server::start();

    let mut cli_obj_slot: *mut c_void = ptr::null_mut();
    let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
    let mut self_arg = MDataInf::zeroed();
    self_arg.dt_data_type = DT_IS_VAR | local_type(0);
    self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    let tmp_dir = std::env::temp_dir().join(format!(
        "es3_abi_test_{}_{}",
        std::process::id(),
        Utc::now().timestamp_nanos_opt().unwrap_or(0)
    ));
    std::fs::create_dir_all(&tmp_dir).unwrap();
    let upload_src = tmp_dir.join("abi_upload.txt");
    let download_dst = tmp_dir.join("abi_download.txt");
    std::fs::write(&upload_src, b"ABI file body 1234567890").unwrap();

    unsafe {
        // Slot 0: Ctor
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
        assert!(!cli_obj_slot.is_null());

        // Slot 2: Copy into second handle (shares Arc)
        let mut copy_obj_slot: *mut c_void = cli_obj_slot; // simulate bitwise memcpy
        let mut copy_slot_ptr: *mut c_void =
            (&mut copy_obj_slot as *mut *mut c_void) as *mut c_void;
        let mut copy_arg = MDataInf::zeroed();
        copy_arg.dt_data_type = DT_IS_VAR | local_type(0);
        copy_arg.value.pp_compound_data = &mut copy_slot_ptr as *mut *mut c_void;
        let mut copy_args = [copy_arg, self_arg];
        (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
        assert_eq!(copy_obj_slot, cli_obj_slot);

        // Slot 3: 配置
        let ep_cs = CString::new(srv.endpoint()).unwrap();
        let ak_cs = CString::new(MockS3Server::ACCESS_KEY).unwrap();
        let sk_cs = CString::new(MockS3Server::SECRET_KEY).unwrap();
        let bkt_cs = CString::new("abi-bucket").unwrap();
        let reg_cs = CString::new("us-east-1").unwrap();
        let mut cfg_args = [
            self_arg,
            make_text_arg(&ep_cs),
            make_text_arg(&ak_cs),
            make_text_arg(&sk_cs),
            make_text_arg(&bkt_cs),
            make_text_arg(&reg_cs),
            make_bool_arg(true),
            make_i32_arg(10_000),
        ];
        (commands::COMMANDS[3].func)(&mut ret, cfg_args.len() as i32, cfg_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Slot 5: 异步创建桶 (via copied handle!)
        let mut ab_args = [copy_arg];
        (commands::COMMANDS[5].func)(&mut ret, 1, ab_args.as_mut_ptr());
        let tid_bkt = ret.value.int64_val;
        assert!(tid_bkt > 0);
        let snap = wait_task(tid_bkt);
        assert_eq!(snap.bool_val, Some(true));
        assert_eq!(snap.err_code, 0);

        // Slot 7: 异步上传字节集
        let key_cs = CString::new("abi/hello.bin").unwrap();
        let ct_cs = CString::new("application/octet-stream").unwrap();
        let bin_buf = make_bin_buf(&[10, 20, 30, 40, 50]);
        let mut aput_args = [
            self_arg,
            make_text_arg(&key_cs),
            make_bin_arg(&bin_buf),
            make_text_arg(&ct_cs),
        ];
        (commands::COMMANDS[7].func)(&mut ret, aput_args.len() as i32, aput_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bool_val, Some(true));
        assert_eq!(snap.err_code, 0);

        // Slot 13: 异步下载字节集
        let mut aget_args = [self_arg, make_text_arg(&key_cs)];
        (commands::COMMANDS[13].func)(&mut ret, aget_args.len() as i32, aget_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bin_val.as_deref(), Some(&[10u8, 20, 30, 40, 50][..]));
        assert_eq!(snap.err_code, 0);

        // Slot 12: 同步下载字节集
        (commands::COMMANDS[12].func)(&mut ret, aget_args.len() as i32, aget_args.as_mut_ptr());
        assert_eq!(take_ret_bin(&ret), vec![10u8, 20, 30, 40, 50]);

        // Slot 11: 异步分片上传文件
        let mp_key_cs = CString::new("abi/mp_file.txt").unwrap();
        let src_cs = CString::new(upload_src.to_str().unwrap()).unwrap();
        let mut amp_args = [
            self_arg,
            make_text_arg(&mp_key_cs),
            make_text_arg(&src_cs),
            make_i32_arg(1),
            make_null_arg(),
        ];
        (commands::COMMANDS[11].func)(&mut ret, amp_args.len() as i32, amp_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bool_val, Some(true));
        assert_eq!(snap.err_code, 0);

        // Slot 15: 异步下载文件
        let dst_cs = CString::new(download_dst.to_str().unwrap()).unwrap();
        let mut agf_args = [self_arg, make_text_arg(&mp_key_cs), make_text_arg(&dst_cs)];
        (commands::COMMANDS[15].func)(&mut ret, agf_args.len() as i32, agf_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bool_val, Some(true));
        assert_eq!(
            std::fs::read(&download_dst).unwrap(),
            b"ABI file body 1234567890"
        );

        // Slot 20: 同步取对象元信息 -> JSON_DATA_TYPE
        let mut head_args = [self_arg, make_text_arg(&mp_key_cs)];
        (commands::COMMANDS[20].func)(&mut ret, 2, head_args.as_mut_ptr());
        let head_json = take_ret_json(&ret);
        assert_eq!(head_json["exists"], true);
        assert_eq!(head_json["size"], 24);
        assert_eq!(head_json["content_type"], "text/plain; charset=utf-8");

        // Slot 21: 异步取对象元信息 -> JSON_DATA_TYPE
        (commands::COMMANDS[21].func)(&mut ret, 2, head_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        let ahead_json: Value = serde_json::from_str(snap.json_val.as_deref().unwrap()).unwrap();
        assert_eq!(ahead_json["exists"], true);
        assert_eq!(ahead_json["size"], 24);

        // Slot 22 & 23: 列举对象 & 异步列举对象 -> JSON_DATA_TYPE
        let pfx_cs = CString::new("abi/").unwrap();
        let mut list_args = [self_arg, make_text_arg(&pfx_cs), make_i32_arg(10), make_null_arg()];
        (commands::COMMANDS[22].func)(&mut ret, list_args.len() as i32, list_args.as_mut_ptr());
        let list_json = take_ret_json(&ret);
        assert_eq!(list_json["items"].as_array().unwrap().len(), 2);

        (commands::COMMANDS[23].func)(&mut ret, list_args.len() as i32, list_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        let alist_json: Value = serde_json::from_str(snap.json_val.as_deref().unwrap()).unwrap();
        assert_eq!(alist_json["items"].as_array().unwrap().len(), 2);

        // Slot 24 & 25: 生成预签名下载URL & 生成预签名上传URL
        let mut pg_args = [self_arg, make_text_arg(&key_cs), make_i32_arg(120)];
        (commands::COMMANDS[24].func)(&mut ret, pg_args.len() as i32, pg_args.as_mut_ptr());
        let pg_url = take_ret_text(&ret);
        assert!(pg_url.contains("X-Amz-Expires=120"));
        assert!(pg_url.contains("X-Amz-Signature="));

        let mut pp_args = [self_arg, make_text_arg(&key_cs), make_i32_arg(180), make_text_arg(&ct_cs)];
        (commands::COMMANDS[25].func)(&mut ret, pp_args.len() as i32, pp_args.as_mut_ptr());
        let pp_url = take_ret_text(&ret);
        assert!(pp_url.contains("X-Amz-Expires=180"));
        assert!(pp_url.contains("X-Amz-SignedHeaders=content-type%3Bhost"));

        // Slot 13 error path: 异步下载不存在的对象触发 @可错误 (HTTP 404) & 更新 取最后错误
        let missing_cs = CString::new("abi/nonexistent.bin").unwrap();
        let mut miss_args = [self_arg, make_text_arg(&missing_cs)];
        (commands::COMMANDS[13].func)(&mut ret, 2, miss_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.err_code, 404);
        assert!(snap.err_msg.as_deref().unwrap_or("").contains("NoSuchKey"));

        // Slot 26: 取最后错误
        (commands::COMMANDS[26].func)(&mut ret, 1, &mut self_arg);
        let err_txt = take_ret_text(&ret);
        assert!(err_txt.contains("NoSuchKey"));

        // Slot 17 & 19: 异步删除对象 & 异步对象是否存在
        let mut adel_args = [self_arg, make_text_arg(&key_cs)];
        (commands::COMMANDS[17].func)(&mut ret, 2, adel_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bool_val, Some(true));

        (commands::COMMANDS[19].func)(&mut ret, 2, adel_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bool_val, Some(false));
        assert_eq!(snap.err_code, 0);

        // Slot 1: Dtor on both original and copied handles
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut copy_arg);
        assert!(copy_obj_slot.is_null());
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
        assert!(cli_obj_slot.is_null());
    }

    let _ = std::fs::remove_dir_all(&tmp_dir);
}
