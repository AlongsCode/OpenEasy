use super::*;
use crate::jvm_class::test_helpers::SyntheticClassBuilder;
use crate::jvm_class::{ACC_PUBLIC, ACC_SUPER, METHOD_ACC_PUBLIC, METHOD_ACC_STATIC};
use crate::zip_reader::test_helpers::{build_zip, deflate_fixed_literals};

#[test]
fn parse_synthetic_aar_filters_r_and_anonymous_classes() {
    let mut api_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    api_cls.set_this_class("com/acme/pay/PayClient");
    api_cls.set_super_class("java/lang/Object");
    api_cls.add_method(
        METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
        "signOrder",
        "(Ljava/lang/String;[B)Ljava/lang/String;",
        &["orderId", "secret"],
    );
    let api_bytes = api_cls.build();

    let mut r_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    r_cls.set_this_class("com/acme/pay/R$id");
    r_cls.set_super_class("java/lang/Object");
    let r_bytes = r_cls.build();

    let mut anon_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    anon_cls.set_this_class("com/acme/pay/PayClient$1");
    anon_cls.set_super_class("java/lang/Object");
    let anon_bytes = anon_cls.build();

    let classes_jar = build_zip(&[
        (
            "com/acme/pay/PayClient.class",
            8,
            deflate_fixed_literals(&api_bytes),
            &api_bytes,
        ),
        ("com/acme/pay/R$id.class", 0, r_bytes.clone(), &r_bytes),
        (
            "com/acme/pay/PayClient$1.class",
            0,
            anon_bytes.clone(),
            &anon_bytes,
        ),
    ]);

    let manifest = br#"<?xml version="1.0" encoding="utf-8"?>
<!-- comment with package="wrong" -->
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="com.acme.pay"
    android:versionName="2.4.1">
</manifest>"#;

    let aar = build_zip(&[
        ("AndroidManifest.xml", 0, manifest.to_vec(), manifest),
        (
            "classes.jar",
            8,
            deflate_fixed_literals(&classes_jar),
            &classes_jar,
        ),
    ]);

    let pkg = parse_aar_bytes(&aar, "acme-pay-2.4.1.aar", &AarOptions::default())
        .expect("parse synthetic aar");
    assert_eq!(pkg.name, "acme_pay");
    assert_eq!(pkg.package_name, "com.acme.pay");
    assert_eq!(pkg.binding_package, DEFAULT_ANDROID_BINDING_PACKAGE);
    assert_eq!(pkg.binding_object_name, "AcmePayThinBinding");
    assert_eq!(pkg.version.as_deref(), Some("2.4.1"));
    assert_eq!(pkg.classes.len(), 1);
    assert_eq!(pkg.classes[0].name, "PayClient");
    assert_eq!(pkg.classes[0].methods.len(), 1);
    assert_eq!(pkg.classes[0].methods[0].name, "signOrder");
    assert_eq!(
        pkg.classes[0].methods[0].openeasy_name.as_deref(),
        Some("PayClient_signOrder")
    );
    assert_eq!(pkg.classes[0].methods[0].params[1].param_type, BoundType::Bytes);

    // Verify custom `--package` override and filtering of methods referencing non-public types.
    let mut hidden_cls = SyntheticClassBuilder::new(ACC_SUPER); // package-private!
    hidden_cls.set_this_class("com/acme/pay/InternalToken");
    hidden_cls.set_super_class("java/lang/Object");
    let hidden_bytes = hidden_cls.build();

    let mut leaky_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    leaky_cls.set_this_class("com/acme/pay/TokenGate");
    leaky_cls.set_super_class("java/lang/Object");
    leaky_cls.add_method(
        METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
        "okMethod",
        "(III)I",
        &["v", "min", "max"],
    );
    leaky_cls.add_method(
        METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
        "leakyInternal",
        "(Lcom/acme/pay/InternalToken;)V",
        &["tok"],
    );
    leaky_cls.add_method(
        METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
        "rawGeneric",
        "(Ljava/util/List;)I",
        &["items"],
    );
    let leaky_bytes = leaky_cls.build();

    let jar2 = build_zip(&[
        ("com/acme/pay/InternalToken.class", 0, hidden_bytes.clone(), &hidden_bytes),
        ("com/acme/pay/TokenGate.class", 0, leaky_bytes.clone(), &leaky_bytes),
    ]);
    let aar2 = build_zip(&[
        ("AndroidManifest.xml", 0, manifest.to_vec(), manifest),
        ("classes.jar", 0, jar2.clone(), &jar2),
    ]);
    let opts2 = AarOptions {
        name_override: Some("gate_sdk".to_owned()),
        package_filter: Some("com.acme.pay".to_owned()),
        binding_package: Some("com.custom.mobile.bindings".to_owned()),
        max_classes: None,
    };
    let pkg2 = parse_aar_bytes(&aar2, "gate.aar", &opts2).expect("parse filtered aar");
    assert_eq!(pkg2.binding_package, "com.custom.mobile.bindings");
    assert_eq!(pkg2.binding_object_name, "GateSdkThinBinding");
    assert_eq!(pkg2.classes.len(), 1);
    assert_eq!(pkg2.classes[0].name, "TokenGate");
    assert_eq!(pkg2.classes[0].methods.len(), 1);
    assert_eq!(pkg2.classes[0].methods[0].name, "okMethod");
    assert_eq!(
        pkg2.classes[0].methods[0].openeasy_name.as_deref(),
        Some("TokenGate_okMethod")
    );
}

#[test]
fn parse_aar_handles_missing_jar_corrupt_class_and_malformed_manifest() {
    // 1. AAR without classes.jar must return Err cleanly.
    let manifest = b"<manifest package=\"com.acme.empty\"/>";
    let no_jar_aar = build_zip(&[("AndroidManifest.xml", 0, manifest.to_vec(), manifest)]);
    assert!(parse_aar_bytes(&no_jar_aar, "empty.aar", &AarOptions::default()).is_err());

    // 2. AAR with corrupt classes.jar bytes must return Err cleanly.
    let bad_jar = b"not a zip archive at all";
    let corrupt_jar_aar = build_zip(&[("classes.jar", 0, bad_jar.to_vec(), bad_jar)]);
    assert!(parse_aar_bytes(&corrupt_jar_aar, "corrupt.aar", &AarOptions::default()).is_err());

    // 3. AAR with malformed manifest (unclosed comment) + corrupt .class + valid .class:
    //    must skip the corrupt .class and infer package from valid class without panicking.
    let mut ok_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    ok_cls.set_this_class("com/acme/resilient/GoodApi");
    ok_cls.set_super_class("java/lang/Object");
    ok_cls.add_method(METHOD_ACC_PUBLIC | METHOD_ACC_STATIC, "ok", "()I", &[]);
    let ok_bytes = ok_cls.build();
    let junk_class = b"\xDE\xAD\xBE\xEFnot_a_class";

    let mixed_jar = build_zip(&[
        ("com/acme/resilient/Bad.class", 0, junk_class.to_vec(), junk_class),
        ("com/acme/resilient/GoodApi.class", 0, ok_bytes.clone(), &ok_bytes),
    ]);
    let bad_manifest = b"<!-- unclosed comment <manifest package=\"ignored\">";
    let resilient_aar = build_zip(&[
        ("AndroidManifest.xml", 0, bad_manifest.to_vec(), bad_manifest),
        ("classes.jar", 0, mixed_jar.clone(), &mixed_jar),
    ]);

    let pkg = parse_aar_bytes(&resilient_aar, "resilient-1.0.aar", &AarOptions::default())
        .expect("resilient aar parses");
    assert_eq!(pkg.package_name, "com.acme.resilient");
    assert_eq!(pkg.classes.len(), 1);
    assert_eq!(pkg.classes[0].name, "GoodApi");
}

#[test]
fn stress_parse_cached_androidx_aars_if_present() {
    use std::path::PathBuf;

    fn collect_androidx_aars(dir: &Path, depth: usize, out: &mut Vec<PathBuf>, limit: usize) {
        if depth > 6 || out.len() >= limit {
            return;
        }
        let Ok(entries) = fs::read_dir(dir) else {
            return;
        };
        let mut paths: Vec<PathBuf> = entries.filter_map(|e| e.ok().map(|x| x.path())).collect();
        paths.sort();
        for p in paths {
            if out.len() >= limit {
                return;
            }
            if p.is_dir() {
                if depth == 0 {
                    let is_androidx = p
                        .file_name()
                        .and_then(|n| n.to_str())
                        .is_some_and(|n| n.starts_with("androidx."));
                    if !is_androidx {
                        continue;
                    }
                }
                collect_androidx_aars(&p, depth + 1, out, limit);
            } else if p.extension().and_then(|e| e.to_str()) == Some("aar") {
                out.push(p);
            }
        }
    }

    let home = std::env::var_os("USERPROFILE").or_else(|| std::env::var_os("HOME"));
    let Some(home_dir) = home else {
        return;
    };
    let gradle_files = PathBuf::from(home_dir)
        .join(".gradle")
        .join("caches")
        .join("modules-2")
        .join("files-2.1");
    if !gradle_files.is_dir() {
        return;
    }

    let mut aars = Vec::new();
    collect_androidx_aars(&gradle_files, 0, &mut aars, 12);
    if aars.is_empty() {
        return;
    }

    let mut parsed_count = 0usize;
    for aar_path in &aars {
        let Ok(pkg) = parse_aar_file(aar_path, &AarOptions::default()) else {
            // Some resource-only AARs may omit classes.jar; skipping cleanly is valid.
            continue;
        };
        let json = pkg.to_json();
        crate::emit::tests::validate_rfc8259_json(&json).unwrap_or_else(|err| {
            panic!("invalid JSON emitted for {}: {err}", aar_path.display())
        });
        let kt = crate::emit::emit_kotlin_thin_wrapper(&pkg);
        assert!(
            !kt.contains("Class.forName") && !kt.contains("getDeclaredMethod"),
            "reflection leaked in wrapper for {}",
            aar_path.display()
        );
        assert!(
            !kt.contains("`_"),
            "malformed backtick identifier in wrapper for {}",
            aar_path.display()
        );
        let stub = crate::emit::emit_openeasy_declaration(&pkg);
        assert!(stub.starts_with(".版本 2\n.支持库声明 "));
        parsed_count += 1;
    }
    assert!(
        parsed_count > 0,
        "found {} cached AndroidX AARs but parsed 0",
        aars.len()
    );
}
