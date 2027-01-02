use super::*;
use crate::model::{
    BindingPackage, BoundClass, BoundMethod, BoundParam, BoundType, ClassKind, KotlinCallKind,
    Platform,
};

/// Strict RFC 8259 recursive-descent JSON validator used in tests.
pub(crate) fn validate_rfc8259_json(input: &str) -> Result<(), String> {
    let bytes = input.as_bytes();
    let mut pos = 0usize;

    fn skip_ws(b: &[u8], p: &mut usize) {
        while *p < b.len() && matches!(b[*p], b' ' | b'\n' | b'\r' | b'\t') {
            *p += 1;
        }
    }

    fn parse_string(b: &[u8], p: &mut usize) -> Result<(), String> {
        if b.get(*p) != Some(&b'"') {
            return Err(format!("expected '\"' at {p}"));
        }
        *p += 1;
        while *p < b.len() {
            let c = b[*p];
            *p += 1;
            if c == b'"' {
                return Ok(());
            }
            if c == b'\\' {
                let esc = *b.get(*p).ok_or("unterminated escape")?;
                *p += 1;
                match esc {
                    b'"' | b'\\' | b'/' | b'b' | b'f' | b'n' | b'r' | b't' => {}
                    b'u' => {
                        if *p + 4 > b.len() {
                            return Err("truncated unicode escape".into());
                        }
                        for &h in &b[*p..*p + 4] {
                            if !h.is_ascii_hexdigit() {
                                return Err("invalid hex in unicode escape".into());
                            }
                        }
                        *p += 4;
                    }
                    _ => return Err(format!("invalid escape '\\{}'", esc as char)),
                }
            } else if c < 0x20 {
                return Err(format!("unescaped control char 0x{c:02x}"));
            }
        }
        Err("unterminated string".into())
    }

    fn parse_value(b: &[u8], p: &mut usize) -> Result<(), String> {
        skip_ws(b, p);
        let ch = *b.get(*p).ok_or("unexpected EOF")?;
        match ch {
            b'{' => {
                *p += 1;
                skip_ws(b, p);
                if b.get(*p) == Some(&b'}') {
                    *p += 1;
                    return Ok(());
                }
                loop {
                    skip_ws(b, p);
                    parse_string(b, p)?;
                    skip_ws(b, p);
                    if b.get(*p) != Some(&b':') {
                        return Err(format!("expected ':' at {p}"));
                    }
                    *p += 1;
                    parse_value(b, p)?;
                    skip_ws(b, p);
                    match b.get(*p) {
                        Some(&b',') => *p += 1,
                        Some(&b'}') => {
                            *p += 1;
                            return Ok(());
                        }
                        _ => return Err(format!("expected ',' or '}}' at {p}")),
                    }
                }
            }
            b'[' => {
                *p += 1;
                skip_ws(b, p);
                if b.get(*p) == Some(&b']') {
                    *p += 1;
                    return Ok(());
                }
                loop {
                    parse_value(b, p)?;
                    skip_ws(b, p);
                    match b.get(*p) {
                        Some(&b',') => *p += 1,
                        Some(&b']') => {
                            *p += 1;
                            return Ok(());
                        }
                        _ => return Err(format!("expected ',' or ']' at {p}")),
                    }
                }
            }
            b'"' => parse_string(b, p),
            b't' => {
                if b.get(*p..*p + 4) == Some(b"true") {
                    *p += 4;
                    Ok(())
                } else {
                    Err("invalid literal".into())
                }
            }
            b'f' => {
                if b.get(*p..*p + 5) == Some(b"false") {
                    *p += 5;
                    Ok(())
                } else {
                    Err("invalid literal".into())
                }
            }
            b'n' => {
                if b.get(*p..*p + 4) == Some(b"null") {
                    *p += 4;
                    Ok(())
                } else {
                    Err("invalid literal".into())
                }
            }
            b'-' | b'0'..=b'9' => {
                if b[*p] == b'-' {
                    *p += 1;
                }
                let start = *p;
                while *p < b.len() && b[*p].is_ascii_digit() {
                    *p += 1;
                }
                if *p == start {
                    return Err("invalid number".into());
                }
                Ok(())
            }
            _ => Err(format!("unexpected token '{}' at {p}", ch as char)),
        }
    }

    parse_value(bytes, &mut pos)?;
    skip_ws(bytes, &mut pos);
    if pos != bytes.len() {
        return Err(format!("trailing bytes at {pos}"));
    }
    Ok(())
}

/// Verifies that strict ArkTS output contains ZERO standalone `any`, `unknown`, or `var` tokens.
pub(crate) fn assert_strict_arkts_hygiene(code: &str) {
    for token in code.split(|c: char| !(c.is_alphanumeric() || c == '_')) {
        assert!(
            token != "any" && token != "unknown" && token != "var",
            "strict ArkTS hygiene violation: forbidden token `{token}` found in:\n{code}"
        );
    }
}

#[test]
fn emit_android_artifacts_valid_json_kotlin_and_chinese_stub() {
    let pkg = BindingPackage {
        schema_version: "1.0".to_owned(),
        name: "demo_sdk".to_owned(),
        package_name: "com.example.sdk".to_owned(),
        binding_package: "com.openeasy.mobile.bindings".to_owned(),
        binding_object_name: "DemoSdkThinBinding".to_owned(),
        version: Some("1.2.0".to_owned()),
        platform: Platform::Android,
        source_path: "demo-sdk-1.2.0.aar".to_owned(),
        classes: vec![BoundClass {
            name: "CryptoBox".to_owned(),
            qualified_name: "com.example.sdk.CryptoBox".to_owned(),
            module_path: None,
            kind: ClassKind::Class,
            super_class: None,
            interfaces: vec![],
            is_abstract: false,
            type_params: vec![],
            methods: vec![
                BoundMethod {
                    name: "<init>".to_owned(),
                    openeasy_name: Some("CryptoBox_create".to_owned()),
                    is_static: false,
                    is_constructor: true,
                    is_async: false,
                    type_params: vec![],
                    params: vec![BoundParam {
                        name: "in".to_owned(), // Kotlin keyword!
                        param_type: BoundType::String,
                        native_type: "Ljava/lang/String;".to_owned(),
                        optional: false,
                        nullable: false,
                        variadic: false,
                    }],
                    return_type: BoundType::Object {
                        native_name: "com.example.sdk.CryptoBox".to_owned(),
                        nullable: false,
                    },
                    return_nullable: false,
                    native_return_type: "Lcom/example/sdk/CryptoBox;".to_owned(),
                    native_signature: "(Ljava/lang/String;)V".to_owned(),
                    direct_call_path: "com.example.sdk.CryptoBox.<init>".to_owned(),
                    call_kind: KotlinCallKind::Normal,
                },
                BoundMethod {
                    name: "hash".to_owned(),
                    openeasy_name: Some("CryptoBox_hash".to_owned()),
                    is_static: true,
                    is_constructor: false,
                    is_async: false,
                    type_params: vec![],
                    params: vec![
                        BoundParam {
                            name: "data".to_owned(),
                            param_type: BoundType::Bytes,
                            native_type: "[B".to_owned(),
                            optional: false,
                            nullable: false,
                            variadic: false,
                        },
                        BoundParam {
                            name: "tag".to_owned(),
                            param_type: BoundType::Int,
                            native_type: "B".to_owned(),
                            optional: false,
                            nullable: false,
                            variadic: false,
                        },
                    ],
                    return_type: BoundType::String,
                    return_nullable: false,
                    native_return_type: "Ljava/lang/String;".to_owned(),
                    native_signature: "([BB)Ljava/lang/String;".to_owned(),
                    direct_call_path: "com.example.sdk.CryptoBox.hash".to_owned(),
                    call_kind: KotlinCallKind::Normal,
                },
            ],
        }],
    };

    let json = pkg.to_json();
    validate_rfc8259_json(&json).expect("valid RFC 8259 JSON");
    assert!(json.contains("\"packageName\": \"com.example.sdk\""));
    assert!(json.contains("\"bindingPackage\": \"com.openeasy.mobile.bindings\""));
    assert!(json.contains("\"bindingObjectName\": \"DemoSdkThinBinding\""));
    assert!(json.contains("\"openEasyName\": \"CryptoBox_hash\""));
    assert!(json.contains("\"type\": \"字节集\""));

    let kt = emit_kotlin_thin_wrapper(&pkg);
    assert!(kt.contains("package com.openeasy.mobile.bindings"));
    assert!(kt.contains("object DemoSdkThinBinding"));
    assert!(kt.contains("@JvmStatic"));
    assert!(kt.contains("fun CryptoBox_create(`in`: String)"));
    assert!(kt.contains("fun CryptoBox_hash(data: ByteArray, tag: Int): String"));
    assert!(kt.contains("object CryptoBox"));
    assert!(kt.contains("fun create(`in`: String)"));
    assert!(kt.contains("tag.toByte()"));
    assert!(!kt.contains("Class.forName"));
    assert!(!kt.contains("getDeclaredMethod"));

    let stub = emit_openeasy_declaration(&pkg);
    assert!(stub.contains(".支持库声明 demo_sdk, \"com.example.sdk\", \"安卓\", \"1.2.0\""));
    assert!(stub.contains(".类 CryptoBox, \"com.example.sdk.CryptoBox\", 类"));
    assert!(stub.contains(".方法 hash, 文本型, 静态, \"com.example.sdk.CryptoBox.hash\""));
    assert!(stub.contains(".参数 data, 字节集"));
}

#[test]
fn emit_harmony_strict_arkts_has_zero_any_unknown_var() {
    let pkg = BindingPackage {
        schema_version: "1.0".to_owned(),
        name: "mobile_rt".to_owned(),
        package_name: "@openeasy/mobile-rt".to_owned(),
        binding_package: "./MobileRtThinBinding".to_owned(),
        binding_object_name: "MobileRtThinBinding".to_owned(),
        version: Some("0.1.0".to_owned()),
        platform: Platform::Harmony,
        source_path: "mobile_rt/harmony".to_owned(),
        classes: vec![BoundClass {
            name: "EBytes".to_owned(),
            qualified_name: "@openeasy/mobile-rt#EBytes".to_owned(),
            module_path: Some("src/main/ets/core/EBytes".to_owned()),
            kind: ClassKind::Class,
            super_class: None,
            interfaces: vec![],
            is_abstract: false,
            type_params: vec![],
            methods: vec![BoundMethod {
                name: "取SHA256".to_owned(),
                openeasy_name: None,
                is_static: true,
                is_constructor: false,
                is_async: true,
                type_params: vec![],
                params: vec![
                    BoundParam {
                        name: "var".to_owned(), // Must be sanitized away from `var`!
                        param_type: BoundType::Bytes,
                        native_type: "Uint8Array".to_owned(),
                        optional: false,
                        nullable: false,
                        variadic: false,
                    },
                    BoundParam {
                        name: "extra".to_owned(),
                        param_type: BoundType::Object {
                            native_name: "unknown".to_owned(), // Must map to Object!
                            nullable: true,
                        },
                        native_type: "unknown".to_owned(),
                        optional: true,
                        nullable: true,
                        variadic: false,
                    },
                ],
                return_type: BoundType::String,
                return_nullable: false,
                native_return_type: "Promise<string>".to_owned(),
                native_signature: "(var: Uint8Array, extra?: unknown): Promise<string>"
                    .to_owned(),
                direct_call_path: "@openeasy/mobile-rt#EBytes.取SHA256".to_owned(),
                call_kind: KotlinCallKind::Normal,
            }],
        }],
    };

    let json = pkg.to_json();
    validate_rfc8259_json(&json).expect("valid Harmony JSON");

    let ets = emit_arkts_thin_wrapper(&pkg);
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("export class EBytesBinding"));
    assert!(ets.contains("static async 取SHA256(var_: Uint8Array, extra?: Object | undefined): Promise<string>"));

    let stub = emit_openeasy_declaration(&pkg);
    assert!(stub.contains(".支持库声明 mobile_rt, \"@openeasy/mobile-rt\", \"鸿蒙\", \"0.1.0\""));
    assert!(stub.contains(".方法 取SHA256, 文本型, 静态|异步"));
}

#[test]
fn emit_kotlin_handles_nullable_returns_char_arrays_and_top_level_extensions() {
    let pkg = BindingPackage {
        schema_version: "1.0".to_owned(),
        name: "compat_kit".to_owned(),
        package_name: "androidx.compat".to_owned(),
        binding_package: "com.custom.bindings".to_owned(),
        binding_object_name: "CompatKitThinBinding".to_owned(),
        version: None,
        platform: Platform::Android,
        source_path: "compat-kit.aar".to_owned(),
        classes: vec![
            BoundClass {
                name: "ExifDemo".to_owned(),
                qualified_name: "androidx.compat.ExifDemo".to_owned(),
                module_path: None,
                kind: ClassKind::Class,
                super_class: None,
                interfaces: vec![],
                is_abstract: false,
                type_params: vec![],
                methods: vec![
                    BoundMethod {
                        name: "getAttr".to_owned(),
                        openeasy_name: Some("ExifDemo_getAttr".to_owned()),
                        is_static: false,
                        is_constructor: false,
                        is_async: false,
                        type_params: vec![],
                        params: vec![BoundParam {
                            name: "tag".to_owned(),
                            param_type: BoundType::String,
                            native_type: "Ljava/lang/String;".to_owned(),
                            optional: false,
                            nullable: false,
                            variadic: false,
                        }],
                        return_type: BoundType::String,
                        return_nullable: true,
                        native_return_type: "Ljava/lang/String;".to_owned(),
                        native_signature: "(Ljava/lang/String;)Ljava/lang/String;".to_owned(),
                        direct_call_path: "androidx.compat.ExifDemo.getAttr".to_owned(),
                        call_kind: KotlinCallKind::Normal,
                    },
                    BoundMethod {
                        name: "isRtlChars".to_owned(),
                        openeasy_name: Some("ExifDemo_isRtlChars".to_owned()),
                        is_static: false,
                        is_constructor: false,
                        is_async: false,
                        type_params: vec![],
                        params: vec![BoundParam {
                            name: "buf".to_owned(),
                            param_type: BoundType::Array(Box::new(BoundType::Int)),
                            native_type: "[C".to_owned(),
                            optional: false,
                            nullable: false,
                            variadic: false,
                        }],
                        return_type: BoundType::Bool,
                        return_nullable: false,
                        native_return_type: "Z".to_owned(),
                        native_signature: "([C)Z".to_owned(),
                        direct_call_path: "androidx.compat.ExifDemo.isRtlChars".to_owned(),
                        call_kind: KotlinCallKind::Normal,
                    },
                ],
            },
            BoundClass {
                name: "EdgeToEdge".to_owned(),
                qualified_name: "androidx.activity.EdgeToEdge".to_owned(),
                module_path: None,
                kind: ClassKind::Class,
                super_class: None,
                interfaces: vec![],
                is_abstract: false,
                type_params: vec![],
                methods: vec![BoundMethod {
                    name: "enable".to_owned(),
                    openeasy_name: Some("EdgeToEdge_enable".to_owned()),
                    is_static: true,
                    is_constructor: false,
                    is_async: false,
                    type_params: vec![],
                    params: vec![BoundParam {
                        name: "activity".to_owned(),
                        param_type: BoundType::Object {
                            native_name: "androidx.activity.ComponentActivity".to_owned(),
                            nullable: false,
                        },
                        native_type: "Landroidx/activity/ComponentActivity;".to_owned(),
                        optional: false,
                        nullable: false,
                        variadic: false,
                    }],
                    return_type: BoundType::Void,
                    return_nullable: false,
                    native_return_type: "V".to_owned(),
                    native_signature: "(Landroidx/activity/ComponentActivity;)V".to_owned(),
                    direct_call_path: "androidx.activity.enableEdgeToEdge".to_owned(),
                    call_kind: KotlinCallKind::TopLevelExtension {
                        package: "androidx.activity".to_owned(),
                        kotlin_name: "enableEdgeToEdge".to_owned(),
                    },
                }],
            },
        ],
    };

    let kt = emit_kotlin_thin_wrapper(&pkg);
    assert!(kt.contains("package com.custom.bindings"));
    assert!(kt.contains("import androidx.activity.enableEdgeToEdge as _oe_ext_0"));
    assert!(kt.contains("fun ExifDemo_getAttr(target: androidx.compat.ExifDemo, tag: String): String?"));
    assert!(kt.contains("fun ExifDemo_isRtlChars(target: androidx.compat.ExifDemo, buf: CharArray): Boolean"));
    assert!(kt.contains("fun EdgeToEdge_enable(activity: androidx.activity.ComponentActivity): Unit =\n        activity._oe_ext_0()"));
}

#[test]
fn emit_kotlin_escapes_all_hard_keywords_in_packages_classes_methods_and_params() {
    let keywords = ["object", "class", "fun", "val", "when", "in", "is"];
    let mut params: Vec<BoundParam> = keywords
        .iter()
        .map(|kw| BoundParam {
            name: (*kw).to_owned(),
            param_type: BoundType::Int,
            native_type: "I".to_owned(),
            optional: false,
            nullable: false,
            variadic: false,
        })
        .collect();
    // Duplicate keyword parameter name ("object") must become `object_7`, NOT `` `object`_7 ``!
    params.push(BoundParam {
        name: "object".to_owned(),
        param_type: BoundType::String,
        native_type: "Ljava/lang/String;".to_owned(),
        optional: false,
        nullable: false,
        variadic: false,
    });

    let pkg = BindingPackage {
        schema_version: "1.0".to_owned(),
        name: "kw_sdk".to_owned(),
        package_name: "com.example.object.in.fun".to_owned(),
        binding_package: "com.openeasy.val.when".to_owned(),
        binding_object_name: "KwSdkThinBinding".to_owned(),
        version: Some("1.0.0".to_owned()),
        platform: Platform::Android,
        source_path: "kw-sdk.aar".to_owned(),
        classes: vec![BoundClass {
            name: "object".to_owned(),
            qualified_name: "com.example.object.in.fun.class".to_owned(),
            module_path: None,
            kind: ClassKind::Class,
            super_class: None,
            interfaces: vec![],
            is_abstract: false,
            type_params: vec![],
            methods: vec![
                BoundMethod {
                    name: "when".to_owned(),
                    openeasy_name: Some("object_when".to_owned()),
                    is_static: true,
                    is_constructor: false,
                    is_async: false,
                    type_params: vec![],
                    params,
                    return_type: BoundType::Bool,
                    return_nullable: false,
                    native_return_type: "Z".to_owned(),
                    native_signature: "(IIIIIIILjava/lang/String;)Z".to_owned(),
                    direct_call_path: "com.example.object.in.fun.class.when".to_owned(),
                    call_kind: KotlinCallKind::Normal,
                },
                BoundMethod {
                    name: "is".to_owned(),
                    openeasy_name: Some("object_is".to_owned()),
                    is_static: false,
                    is_constructor: false,
                    is_async: false,
                    type_params: vec![],
                    params: vec![],
                    return_type: BoundType::Int,
                    return_nullable: false,
                    native_return_type: "I".to_owned(),
                    native_signature: "()I".to_owned(),
                    direct_call_path: "com.example.object.in.fun.class.is".to_owned(),
                    call_kind: KotlinCallKind::KotlinPropertyGetter("val".to_owned()),
                },
            ],
        }],
    };

    let kt = emit_kotlin_thin_wrapper(&pkg);
    assert!(kt.contains("package com.openeasy.`val`.`when`"));
    assert!(kt.contains("object `object` {"));
    assert!(kt.contains("fun `when`(`object`: Int, `class`: Int, `fun`: Int, `val`: Int, `when`: Int, `in`: Int, `is`: Int, object_7: String): Boolean"));
    assert!(kt.contains("com.example.`object`.`in`.`fun`.`class`.`when`(`object`, `class`, `fun`, `val`, `when`, `in`, `is`, object_7)"));
    assert!(kt.contains("fun `is`(target: com.example.`object`.`in`.`fun`.`class`): Int =\n            target.`val`"));
    assert!(
        !kt.contains("`object`_"),
        "backtick must never appear mid-identifier:\n{kt}"
    );
}

#[test]
fn emit_harmony_strict_arkts_hygiene_stress_with_deep_generics_and_hostile_names() {
    let pkg = BindingPackage {
        schema_version: "1.0".to_owned(),
        name: "stress_har".to_owned(),
        package_name: "@openeasy/stress-har".to_owned(),
        binding_package: "./StressHarThinBinding".to_owned(),
        binding_object_name: "StressHarThinBinding".to_owned(),
        version: Some("1.0.0".to_owned()),
        platform: Platform::Harmony,
        source_path: "stress/har".to_owned(),
        classes: vec![
            BoundClass {
                name: "Box".to_owned(),
                qualified_name: "@openeasy/stress-har#Box".to_owned(),
                module_path: Some("Box".to_owned()),
                kind: ClassKind::Class,
                super_class: None,
                interfaces: vec![],
                is_abstract: false,
                type_params: vec!["T".to_owned(), "any".to_owned()],
                methods: vec![
                    BoundMethod {
                        name: "transform".to_owned(),
                        openeasy_name: None,
                        is_static: true,
                        is_constructor: false,
                        is_async: true,
                        type_params: vec!["unknown".to_owned()],
                        params: vec![
                            BoundParam {
                                name: "any".to_owned(),
                                param_type: BoundType::Object {
                                    native_name: "Map<string, Array<Promise<number>>>".to_owned(),
                                    nullable: false,
                                },
                                native_type: "Map<string, Array<Promise<number>>>".to_owned(),
                                optional: false,
                                nullable: false,
                                variadic: false,
                            },
                            BoundParam {
                                name: "unknown".to_owned(),
                                param_type: BoundType::Array(Box::new(BoundType::Object {
                                    native_name: "any".to_owned(),
                                    nullable: true,
                                })),
                                native_type: "(any | undefined)[]".to_owned(),
                                optional: false,
                                nullable: false,
                                variadic: false,
                            },
                            BoundParam {
                                name: "var".to_owned(),
                                param_type: BoundType::Object {
                                    native_name: "Box><".to_owned(), // malformed reversed angles!
                                    nullable: false,
                                },
                                native_type: "Box><".to_owned(),
                                optional: true,
                                nullable: false,
                                variadic: false,
                            },
                        ],
                        return_type: BoundType::Object {
                            native_name: "Box<unknown, any>".to_owned(),
                            nullable: true,
                        },
                        return_nullable: true,
                        native_return_type: "Promise<Box<unknown, any> | undefined>".to_owned(),
                        native_signature: "(any, unknown, var)".to_owned(),
                        direct_call_path: "@openeasy/stress-har#Box.transform".to_owned(),
                        call_kind: KotlinCallKind::Normal,
                    },
                    BoundMethod {
                        // Forbidden bare method name must be skipped cleanly.
                        name: "var".to_owned(),
                        openeasy_name: None,
                        is_static: true,
                        is_constructor: false,
                        is_async: false,
                        type_params: vec![],
                        params: vec![],
                        return_type: BoundType::Void,
                        return_nullable: false,
                        native_return_type: "void".to_owned(),
                        native_signature: "(): void".to_owned(),
                        direct_call_path: "@openeasy/stress-har#Box.var".to_owned(),
                        call_kind: KotlinCallKind::Normal,
                    },
                ],
            },
            BoundClass {
                name: "123Numeric".to_owned(),
                qualified_name: "@openeasy/stress-har#123Numeric".to_owned(),
                module_path: None,
                kind: ClassKind::Enum,
                super_class: None,
                interfaces: vec![],
                is_abstract: false,
                type_params: vec![],
                methods: vec![],
            },
        ],
    };

    let json = pkg.to_json();
    validate_rfc8259_json(&json).expect("valid stress JSON");

    let ets = emit_arkts_thin_wrapper(&pkg);
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("export class C_123NumericBinding"));
    assert!(ets.contains("any_: Object"));
    assert!(ets.contains("unknown_: (Object | undefined)[]"));
    assert!(ets.contains("var_?: Object"));
    assert!(ets.contains("Promise<Box<Object, Object> | undefined>"));
}
