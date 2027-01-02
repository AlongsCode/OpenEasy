use super::annotations::read_annotation;
use super::kotlin_meta::{
    decode_kotlin_string_table, parse_proto_fields, read_proto_varint, MAX_KOTLIN_STRINGS,
};
use super::test_helpers::SyntheticClassBuilder;
use super::*;

#[test]
fn parse_synthetic_class_with_2slot_cp_and_methods() {
    let mut b = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    // Exercise 2-slot Long and Double entries + Integer + InvokeDynamic before class metadata!
    let _ = b.add_long(9_000_000_000_000);
    let _ = b.add_double(3.1415926);
    let _ = b.add_integer(42);
    let nat = b.add_name_and_type("run", "()V");
    let _ = b.add_invoke_dynamic(0, nat);

    b.set_this_class("com/example/sdk/CryptoHelper");
    b.set_super_class("java/lang/Object");
    b.add_interface("java/io/Closeable");

    b.add_method(
        METHOD_ACC_PUBLIC,
        "<init>",
        "(Ljava/lang/String;)V",
        &["apiKey"],
    );
    b.add_method(
        METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
        "encrypt",
        "(Ljava/lang/String;[BI)[B",
        &["key", "payload", "rounds"],
    );
    b.add_method(
        METHOD_ACC_PUBLIC,
        "verify",
        "([B[Ljava/lang/String;JFDZ)Z",
        &["sig", "tags", "ts", "ratio", "threshold", "strict"],
    );
    b.add_method(
        METHOD_ACC_PUBLIC | METHOD_ACC_BRIDGE | METHOD_ACC_SYNTHETIC,
        "syntheticBridge",
        "()V",
        &[],
    );

    let bytes = b.build();
    let parsed = parse_class(&bytes).expect("parse synthetic class");
    assert!(parsed.is_public());
    assert!(!parsed.is_interface());
    assert_eq!(parsed.this_class, "com/example/sdk/CryptoHelper");
    assert_eq!(parsed.super_class.as_deref(), Some("java/lang/Object"));
    assert_eq!(parsed.interfaces, vec!["java/io/Closeable"]);
    assert_eq!(parsed.methods.len(), 4);

    let encrypt = &parsed.methods[1];
    assert!(encrypt.is_public() && encrypt.is_static());
    assert_eq!(encrypt.name, "encrypt");
    assert_eq!(
        encrypt.param_names,
        vec![
            Some("key".to_owned()),
            Some("payload".to_owned()),
            Some("rounds".to_owned())
        ]
    );

    let bridge = &parsed.methods[3];
    assert!(bridge.is_bridge() && bridge.is_synthetic());
}

#[test]
fn parse_complex_jvm_descriptors() {
    let d = parse_method_descriptor("(Ljava/lang/String;[BI)Z").expect("descriptor 1");
    assert_eq!(d.params.len(), 3);
    assert_eq!(d.params[0].0, BoundType::String);
    assert_eq!(d.params[1].0, BoundType::Bytes);
    assert_eq!(d.params[2].0, BoundType::Int);
    assert_eq!(d.return_type, BoundType::Bool);

    let d2 = parse_method_descriptor("([[I[Ljava/lang/String;JFD)Ljava/util/List;")
        .expect("descriptor 2");
    assert_eq!(
        d2.params[0].0,
        BoundType::Array(Box::new(BoundType::Array(Box::new(BoundType::Int))))
    );
    assert_eq!(
        d2.params[1].0,
        BoundType::Array(Box::new(BoundType::String))
    );
    assert_eq!(d2.params[2].0, BoundType::Long);
    assert_eq!(d2.params[3].0, BoundType::Float);
    assert_eq!(d2.params[4].0, BoundType::Double);
    assert_eq!(
        d2.return_type,
        BoundType::Object {
            native_name: "java.util.List".to_owned(),
            nullable: false
        }
    );
}

#[test]
fn decode_modified_utf8_null_and_surrogate_pair() {
    // Modified UTF-8 null: 0xC0 0x80
    let with_null = [b'a', 0xC0, 0x80, b'b'];
    assert_eq!(decode_modified_utf8(&with_null), "a\0b");

    // CESU-8 surrogate pair for U+1F600 (😀): high 0xD83D (ED A0 BD), low 0xDE00 (ED B8 80)
    let emoji = [0xED, 0xA0, 0xBD, 0xED, 0xB8, 0x80];
    assert_eq!(decode_modified_utf8(&emoji), "😀");
}

#[test]
fn signature_generic_detection_handles_type_params_and_throws() {
    assert!(signature_has_generics("<T:Ljava/lang/Object;>(TT;)TT;"));
    assert!(signature_has_generics("(Ljava/util/List<Ljava/lang/String;>;)V"));
    assert!(signature_has_generics("(Ljava/lang/Class<*>;)I"));
    assert!(signature_has_generics("(TT;)Ljava/lang/String;"));
    assert!(!signature_has_generics("(Ljava/lang/String;I)V^Ljava/io/IOException;"));
    assert!(!signature_has_generics("(III)I"));
    // Malformed signature with '^' before '(' must not panic.
    assert!(!signature_has_generics("^bogus(I)V"));
    assert!(!signature_has_generics("^^^"));
}

#[test]
fn parse_class_rejects_bad_magic_and_truncated_headers() {
    // Empty and short buffers
    assert!(parse_class(&[]).is_err());
    assert!(parse_class(&[0xCA, 0xFE, 0xBA]).is_err());

    // Bad magic 0xDEADBEEF
    let bad_magic = [0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, 0x00, 0x3D, 0x00, 0x01];
    let err = parse_class(&bad_magic).expect_err("must reject 0xDEADBEEF");
    assert!(err.message.contains("0xDEADBEEF"));

    // Zero constant pool count
    let zero_cp = [0xCA, 0xFE, 0xBA, 0xBE, 0x00, 0x00, 0x00, 0x3D, 0x00, 0x00];
    assert!(parse_class(&zero_cp).is_err());

    // Claimed cp_count = 65535 on 12-byte truncated buffer must fail cleanly without OOM.
    let huge_cp = [
        0xCA, 0xFE, 0xBA, 0xBE, 0x00, 0x00, 0x00, 0x3D, 0xFF, 0xFF, 0x01, 0x00,
    ];
    assert!(parse_class(&huge_cp).is_err());

    // Every prefix truncation of a valid synthetic class must return Err (never panic).
    let mut b = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
    b.set_this_class("com/example/Trunc");
    b.set_super_class("java/lang/Object");
    b.add_method(METHOD_ACC_PUBLIC, "ping", "(I)V", &["x"]);
    let full = b.build();
    assert!(parse_class(&full).is_ok());
    for cut in 0..full.len() {
        // Note: truncating after methods (before optional class attributes) might fail or succeed
        // cleanly; either way it must NEVER panic.
        let _ = parse_class(&full[..cut]);
    }
}

#[test]
fn parse_class_rejects_out_of_range_cp_indices_and_bad_two_slot_entries() {
    // 1. Out-of-range this_class index (cp_count = 2, only slot 1 is Utf8, this_class = 99)
    let mut buf = Vec::new();
    buf.extend_from_slice(&CLASS_MAGIC.to_be_bytes());
    buf.extend_from_slice(&0u16.to_be_bytes()); // minor
    buf.extend_from_slice(&61u16.to_be_bytes()); // major
    buf.extend_from_slice(&2u16.to_be_bytes()); // cp_count = 2
    buf.push(1); // Utf8
    buf.extend_from_slice(&1u16.to_be_bytes());
    buf.push(b'A');
    buf.extend_from_slice(&ACC_PUBLIC.to_be_bytes());
    buf.extend_from_slice(&99u16.to_be_bytes()); // out-of-range this_class
    buf.extend_from_slice(&0u16.to_be_bytes()); // super_class
    buf.extend_from_slice(&[0u8; 8]);
    assert!(parse_class(&buf).is_err());

    // 2. 2-slot CONSTANT_Long at the very last CP slot (idx = 1, cp_count = 2 -> invalid!)
    let mut bad_long = Vec::new();
    bad_long.extend_from_slice(&CLASS_MAGIC.to_be_bytes());
    bad_long.extend_from_slice(&0u16.to_be_bytes());
    bad_long.extend_from_slice(&61u16.to_be_bytes());
    bad_long.extend_from_slice(&2u16.to_be_bytes()); // cp_count = 2, only 1 slot available
    bad_long.push(5); // CONSTANT_Long requires 2 slots!
    bad_long.extend_from_slice(&0u64.to_be_bytes());
    assert!(parse_class(&bad_long).is_err());

    // 3. Unknown CP tag 99
    let mut bad_tag = Vec::new();
    bad_tag.extend_from_slice(&CLASS_MAGIC.to_be_bytes());
    bad_tag.extend_from_slice(&0u16.to_be_bytes());
    bad_tag.extend_from_slice(&61u16.to_be_bytes());
    bad_tag.extend_from_slice(&2u16.to_be_bytes());
    bad_tag.push(99);
    assert!(parse_class(&bad_tag).is_err());
}

#[test]
fn decode_modified_utf8_handles_malformed_and_truncated_sequences() {
    // Truncated 2-byte sequence at EOF
    assert_eq!(decode_modified_utf8(&[0xC0]), "\u{FFFD}");
    // Truncated 3-byte sequence at EOF
    assert_eq!(decode_modified_utf8(&[0xE0, 0x80]), "\u{FFFD}\u{FFFD}");
    // Invalid continuation byte after 0xC2 (followed by ASCII 'X' which must be preserved!)
    assert_eq!(decode_modified_utf8(&[0xC2, b'X']), "\u{FFFD}X");
    // Invalid 4-byte UTF-8 / raw high bytes
    assert_eq!(decode_modified_utf8(&[0xFF, 0xFE, b'a']), "\u{FFFD}\u{FFFD}a");
    // Unpaired high surrogate (0xED 0xA0 0x80 -> U+D800) must decode via lossy UTF-16
    assert_eq!(decode_modified_utf8(&[0xED, 0xA0, 0x80]), "\u{FFFD}");
}

#[test]
fn parse_method_descriptor_rejects_invalid_and_deep_descriptors() {
    let invalid_cases = [
        "",
        "(",
        "[",
        "Lno_semicolon",
        "(Lno_semicolon)V",
        "()Lno_semicolon",
        "(L;)V",
        "(Lbad name;)V",
        "()",
        "(V)V",
        "()Vextra",
        "(Q)V",
        "([)V",
        "()[",
    ];
    for bad in invalid_cases {
        assert!(
            parse_method_descriptor(bad).is_err(),
            "descriptor '{bad}' should have been rejected"
        );
    }

    // Excessively nested array descriptor (> 64 dimensions) must error cleanly without stack overflow.
    let deep = format!("({}I)V", "[".repeat(128));
    assert!(parse_method_descriptor(&deep).is_err());
}

#[test]
fn malformed_protobuf_varints_and_deep_annotations_never_loop_or_panic() {
    // 1. Overlong varint (>10 continuation bytes) returns None immediately.
    let infinite_varint = [0x80u8; 64];
    assert!(read_proto_varint(&infinite_varint, 0).is_none());
    assert!(parse_proto_fields(&infinite_varint).is_empty());

    // 2. Truncated length-delimited field with huge claimed varint length
    let huge_len_proto = [
        0x0A, // field 1, wire type 2 (bytes)
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, // huge length
    ];
    assert!(parse_proto_fields(&huge_len_proto).is_empty());

    // 3. String table with many records each claiming range = 4096 is capped cleanly.
    let mut st = Vec::new();
    // Record: field 1 varint = 4096 (0x08 0x80 0x20)
    let rec = [0x08u8, 0x80, 0x20];
    for _ in 0..20 {
        st.push(0x0A); // field 1, bytes
        st.push(rec.len() as u8);
        st.extend_from_slice(&rec);
    }
    let decoded_strings = decode_kotlin_string_table(&st, &[]);
    assert!(decoded_strings.len() <= MAX_KOTLIN_STRINGS);

    // 4. Deeply nested `@` annotations (>16 deep) must return Err, never stack overflow.
    let pool = vec![
        CpEntry::Empty,
        CpEntry::Utf8("Ltest/Nest;".to_owned()),
        CpEntry::Utf8("child".to_owned()),
    ];
    let mut annot_bytes = Vec::new();
    for _ in 0..32 {
        annot_bytes.extend_from_slice(&1u16.to_be_bytes()); // type_idx = 1
        annot_bytes.extend_from_slice(&1u16.to_be_bytes()); // pair_count = 1
        annot_bytes.extend_from_slice(&2u16.to_be_bytes()); // key = "child"
        annot_bytes.push(b'@'); // nested annotation value
    }
    let mut cur = ByteCursor::new(&annot_bytes);
    let err = read_annotation(&pool, &mut cur).expect_err("deep annotations must fail");
    assert!(err.message.contains("nesting limit exceeded"));
}

#[test]
fn parse_class_deterministic_fuzz_never_panics() {
    let mut state: u64 = 0xCAFE_BABE_1234_5678;
    let mut next_byte = || -> u8 {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        (state & 0xFF) as u8
    };

    for case in 0..256 {
        let len = (case * 17) % 256;
        let mut buf = Vec::with_capacity(len + 4);
        // Prefix half the cases with valid 0xCAFEBABE magic so fuzzing reaches deeper stages.
        if case % 2 == 0 {
            buf.extend_from_slice(&CLASS_MAGIC.to_be_bytes());
        }
        for _ in 0..len {
            buf.push(next_byte());
        }
        let _ = parse_class(&buf);
    }
}
