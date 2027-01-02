use super::*;
use crate::model::{BoundType, ClassKind};

#[test]
fn parse_oh_package_json5_with_comments() {
    let json5 = r#"
    {
      // HarmonyOS library package metadata
      name: '@openeasy/mobile-rt',
      "version": "0.1.0",
      /* block comment */
      "main": "Index.ets",
    }
    "#;
    let (name, version) = parse_oh_package_json5(json5);
    assert_eq!(name.as_deref(), Some("@openeasy/mobile-rt"));
    assert_eq!(version.as_deref(), Some("0.1.0"));
}

#[test]
fn parse_ets_classes_structs_interfaces_and_functions() {
    let sample = r#"
    export interface E主题色板 {
      readonly BgCanvas: string;
      取主色(): string;
    }

    @Component
    export struct E毛玻璃卡片 {
      @Prop 圆角: number = 24;
      private 内部辅助(): void {}
      build(): void {}
    }

    export class EBytes {
      private static 隐藏方法(): void {}
      constructor(初始: Uint8Array) {}
      static 到字节集(文本: string): Uint8Array {
        const x: string = 文本.replace(/\\/g, '/');
        return new Uint8Array(0);
      }
      async 计算摘要(数据: Uint8Array, 大写: boolean = false): Promise<string> {
        return '';
      }
    }

    export function 夹紧(数值: number, 最小: number, 最大: number): number {
      return 数值;
    }
    "#;

    let classes = parse_ets_source(sample, "src/main/ets/core/EBytes.ets", "@openeasy/demo");
    assert_eq!(classes.len(), 4);

    let iface = classes.iter().find(|c| c.name == "E主题色板").expect("iface");
    assert_eq!(iface.kind, ClassKind::Interface);
    assert_eq!(iface.methods.len(), 1);
    assert_eq!(iface.methods[0].name, "取主色");
    assert_eq!(iface.methods[0].return_type, BoundType::String);

    let st = classes
        .iter()
        .find(|c| c.name == "E毛玻璃卡片")
        .expect("struct");
    assert_eq!(st.kind, ClassKind::Struct);
    assert_eq!(st.methods.len(), 1);
    assert_eq!(st.methods[0].name, "build");

    let cls = classes.iter().find(|c| c.name == "EBytes").expect("class");
    assert_eq!(cls.kind, ClassKind::Class);
    // private 隐藏方法 must be excluded; constructor + 到字节集 + 计算摘要 included
    assert_eq!(cls.methods.len(), 3);
    let to_bytes = cls.methods.iter().find(|m| m.name == "到字节集").unwrap();
    assert!(to_bytes.is_static);
    assert_eq!(to_bytes.return_type, BoundType::Bytes);
    let digest = cls.methods.iter().find(|m| m.name == "计算摘要").unwrap();
    assert!(digest.is_async);
    assert_eq!(digest.return_type, BoundType::String);
    assert!(digest.params[1].optional);

    let module = classes
        .iter()
        .find(|c| c.kind == ClassKind::Module)
        .expect("module");
    assert_eq!(module.methods.len(), 1);
    assert_eq!(module.methods[0].name, "夹紧");
}

#[test]
fn parse_malformed_oh_package_json5_never_panics() {
    // Empty / garbage / unclosed block comment
    assert_eq!(parse_oh_package_json5(""), (None, None));
    assert_eq!(parse_oh_package_json5("not json5 at all {{{"), (None, None));
    assert_eq!(parse_oh_package_json5("/* unclosed comment { name: 'x'"), (None, None));

    // Unclosed string values must be rejected cleanly (not returned as garbage).
    assert_eq!(parse_oh_package_json5("{ \"name\": \"unclosed"), (None, None));
    assert_eq!(parse_oh_package_json5("{ name: 'trailing_slash\\"), (None, None));

    // Non-string values for name/version return None.
    assert_eq!(parse_oh_package_json5("{ name: 123, version: true }"), (None, None));

    // Stray closing braces before valid object must not underflow depth.
    let recovered = parse_oh_package_json5("}}} { name: '@demo/recovered', version: '1.2.3' }");
    assert_eq!(recovered.0.as_deref(), Some("@demo/recovered"));
    assert_eq!(recovered.1.as_deref(), Some("1.2.3"));

    // Nested objects with "name" should not shadow top-level "name".
    let nested = r#"{
        "dependencies": { "name": "wrong-inner", "version": "9.9.9" },
        "name": "@demo/top",
        "version": "0.2.0"
    }"#;
    let (n, v) = parse_oh_package_json5(nested);
    assert_eq!(n.as_deref(), Some("@demo/top"));
    assert_eq!(v.as_deref(), Some("0.2.0"));
}

#[test]
fn parse_ets_handles_unclosed_comments_strings_regexes_and_delimiters() {
    let hostile_inputs = [
        "/* unclosed block comment",
        "export class A { foo(): void { const s = \"unclosed string",
        "export class B { bar(): void { const s = 'unclosed with backslash\\",
        "export class C { baz(): void { const t = `unclosed template ${x}",
        "export class D { re(): void { const r = /unclosed_regex\n const y = 1; } }",
        "export class E { re2(): void { const r = /unclosed[charclass\\",
        "export class F { re3(): void { const r = /trailing_escape\\",
        "export class G<T extends Map<string, number { m(x: string",
        "export class H { @Watch('unclosed(\n foo<T(a: number): void {",
        "export function broken(a: string, b: Map<string,",
        "export class any { foo(): void {} }\nexport function var(): void {}",
        "// line comment at EOF without newline",
    ];
    for (idx, src) in hostile_inputs.iter().enumerate() {
        let classes = parse_ets_source(src, &format!("hostile_{idx}.ets"), "@test/fuzz");
        // Forbidden names `any`/`var` must never be emitted.
        for cls in &classes {
            assert_ne!(cls.name, "any");
            assert_ne!(cls.name, "var");
            assert_ne!(cls.name, "unknown");
        }
    }

    // Valid class before an unclosed comment at tail is still extracted cleanly.
    let partial = r#"
    export class GoodBeforeTail {
      static ping(x: number): string {
        const re = /unclosed_single_line
        return "ok";
      }
    }
    /* unclosed trailing comment
    "#;
    let parsed = parse_ets_source(partial, "GoodBeforeTail.ets", "@test/ok");
    assert_eq!(parsed.len(), 1);
    assert_eq!(parsed[0].name, "GoodBeforeTail");
    assert_eq!(parsed[0].methods.len(), 1);
    assert_eq!(parsed[0].methods[0].name, "ping");
}

#[test]
fn parse_ets_handles_deep_generic_types_and_unions() {
    let src = r#"
    export class DeepGenericService {
      static fetchTable(
        matrix: Map<string, Array<Promise<number>>>,
        items: Array<Promise<number>>,
        opt?: Promise<string> | Promise<number>
      ): Promise<Map<string, Array<Promise<number>>>> {
        return Promise.resolve(matrix);
      }
    }
    "#;
    let classes = parse_ets_source(src, "DeepGenericService.ets", "@openeasy/deep");
    assert_eq!(classes.len(), 1);
    assert_eq!(classes[0].methods.len(), 1);
    let m = &classes[0].methods[0];
    assert_eq!(m.name, "fetchTable");
    assert!(m.is_async);
    assert_eq!(m.params.len(), 3);

    // Param 0: Map<string, Array<Promise<number>>>
    assert_eq!(
        m.params[0].param_type,
        BoundType::Object {
            native_name: "Map<string, Array<Promise<number>>>".to_owned(),
            nullable: false,
        }
    );
    // Param 1: Array<Promise<number>> -> Array(Double)
    assert_eq!(
        m.params[1].param_type,
        BoundType::Array(Box::new(BoundType::Double))
    );
    // Param 2: Promise<string> | Promise<number> -> union Object (NOT mis-unwrapped!)
    assert!(m.params[2].optional);
    assert_eq!(
        m.params[2].param_type,
        BoundType::Object {
            native_name: "Object".to_owned(),
            nullable: false,
        }
    );
    // Return: unwrapped Promise -> Map<string, Array<Promise<number>>>
    assert_eq!(
        m.return_type,
        BoundType::Object {
            native_name: "Map<string, Array<Promise<number>>>".to_owned(),
            nullable: false,
        }
    );

    // Deeply nested generics (60 layers) must cap cleanly without stack overflow.
    let deep_type = format!("{}number{}", "Array<".repeat(60), ">".repeat(60));
    let (ty, is_p) = parse_arkts_type(&deep_type);
    assert!(!is_p);
    assert!(matches!(ty, BoundType::Array(_)));
}

#[test]
fn parse_har_path_errors_cleanly_on_missing_path() {
    let missing = Path::new("nonexistent_har_dir_123456789");
    assert!(parse_har_path(missing, &HarOptions::default()).is_err());
}
