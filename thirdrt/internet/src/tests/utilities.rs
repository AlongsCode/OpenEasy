//! 内存缓存、Cron 调度、现代密码学与 HTML5 解析器集成测试。

use core::ffi::c_char;
use std::sync::atomic::{AtomicI32, Ordering};
use std::sync::Arc;

use crate::{cache, cron_sched, crypto, html_parser};

#[test]
fn cache_cron_crypto_html_end_to_end() {
    // 1. MemoryCache
    let cache = cache::MemoryCacheInner::new();
    cache.set_text("k1", "v1", 60);
    assert_eq!(cache.get_text("k1").as_deref(), Some("v1"));
    assert_eq!(cache.incr("counter", 5, 60), 5);
    assert_eq!(cache.incr("counter", 3, 60), 8);
    assert!(cache.ttl("counter") > 0);
    cache.set_json("j1", "{\"a\":1}", 60);
    assert_eq!(cache.get_json("j1").as_deref(), Some("{\"a\":1}"));

    // 2. CronScheduler (5-field + interval)
    static CRON_HITS: AtomicI32 = AtomicI32::new(0);
    extern "system" fn on_tick(_name_ptr: *const c_char) {
        CRON_HITS.fetch_add(1, Ordering::SeqCst);
    }
    let sched = Arc::new(cron_sched::CronSchedulerInner::new());
    assert!(sched.add_cron_job("daily", "0 3 * * *", on_tick));
    assert!(sched.add_interval_job("fast", 25, on_tick, true));
    assert_eq!(sched.job_count(), 2);
    assert!(sched.start());
    for _ in 0..50 {
        if CRON_HITS.load(Ordering::SeqCst) >= 2 {
            break;
        }
        std::thread::sleep(std::time::Duration::from_millis(10));
    }
    sched.stop();
    assert!(CRON_HITS.load(Ordering::SeqCst) >= 2);

    // 3. NetCrypto (Hash + HMAC + AES-GCM + AES-CBC + RSA + JWT HS256/RS256 + Base64/URL/UUID)
    let cr = crypto::NetCryptoInner::new();
    assert_eq!(cr.md5(b"hello"), "5d41402abc4b2a76b9719d911017c592");
    assert_eq!(
        cr.sha256(b"hello"),
        "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"
    );
    assert_eq!(cr.hmac_sha256(b"msg", b"key").len(), 64);

    let gcm = cr.aes_gcm_encrypt(b"secret-payload", b"my-key", b"aad1");
    assert_eq!(
        cr.aes_gcm_decrypt(&gcm, b"my-key", b"aad1").unwrap(),
        b"secret-payload"
    );
    assert!(cr.aes_gcm_decrypt(&gcm, b"wrong-key", b"aad1").is_none());

    let cbc = cr.aes_cbc_encrypt(b"cbc-payload", b"my-key", b"");
    assert_eq!(
        cr.aes_cbc_decrypt(&cbc, b"my-key", b"").unwrap(),
        b"cbc-payload"
    );

    let (pub_pem, priv_pem) = cr.generate_rsa_keypair(1024).unwrap();
    let rsa_ct = cr.rsa_encrypt(b"rsa-msg", &pub_pem);
    assert_eq!(cr.rsa_decrypt(&rsa_ct, &priv_pem).unwrap(), b"rsa-msg");
    let sig = cr.rsa_sign(b"sign-me", &priv_pem);
    assert!(cr.rsa_verify(b"sign-me", &sig, &pub_pem));
    assert!(!cr.rsa_verify(b"tampered", &sig, &pub_pem));

    let jwt_hs = cr.jwt_sign("{\"uid\":42,\"role\":\"admin\"}", "super-secret", 300, "HS256");
    let claims_hs = cr.jwt_verify(&jwt_hs, "super-secret", "HS256").unwrap();
    assert!(claims_hs.contains("\"uid\":42"));
    assert!(cr.jwt_verify(&jwt_hs, "bad-secret", "HS256").is_none());

    let jwt_rs = cr.jwt_sign("{\"uid\":99}", &priv_pem, 300, "RS256");
    let claims_rs = cr.jwt_verify(&jwt_rs, &pub_pem, "RS256").unwrap();
    assert!(claims_rs.contains("\"uid\":99"));

    assert_eq!(
        cr.url_decode(&cr.url_encode("易语言/enet v2")),
        "易语言/enet v2"
    );
    assert_eq!(cr.uuid_v4().len(), 36);

    // 4. HtmlParser (HTML5 + CSS3 + Regex)
    let hp = html_parser::HtmlParserInner::new();
    hp.parse("<html><body><h1 class='title'>你好世界</h1><ul><li><a href='/a'>A</a></li><li><a href='/b'>B</a></li></ul></body></html>");
    assert_eq!(hp.select_text("h1.title"), "你好世界");
    assert_eq!(hp.select_count("ul > li"), 2);
    assert_eq!(hp.select_all_text_json("ul > li > a"), "[\"A\",\"B\"]");
    assert_eq!(hp.select_all_attr_json("a", "href"), "[\"/a\",\"/b\"]");
    assert_eq!(
        hp.regex_extract_json("href='([^']+)'", None),
        "[\"/a\",\"/b\"]"
    );
}
