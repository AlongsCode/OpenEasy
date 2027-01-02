//! Naming and identifier escaping helpers shared with .ebind.json wrapper generation.

use std::collections::HashSet;

// ============================================================================
// Naming Helpers Mirrored 1:1 from `mobile_rt/bindgen/src/{model,emit}.rs`
// ============================================================================

/// Converts a raw library name into `PascalCase` (identical to `openeasy-bindgen`).
pub fn to_pascal_case(raw: &str) -> String {
    let mut out = String::new();
    let mut capitalize_next = true;
    for ch in raw.chars() {
        if ch.is_ascii_alphanumeric() {
            if capitalize_next {
                out.push(ch.to_ascii_uppercase());
                capitalize_next = false;
            } else {
                out.push(ch);
            }
        } else {
            capitalize_next = true;
        }
    }
    if out.is_empty() {
        "Library".to_string()
    } else if out.chars().next().is_some_and(|c| c.is_ascii_digit()) {
        format!("Lib{out}")
    } else {
        out
    }
}

/// Converts a raw library name into lowercase `snake_id` (identical to `openeasy-bindgen`).
pub fn to_snake_id(raw: &str) -> String {
    let mut out = String::new();
    let mut prev_underscore = false;
    for ch in raw.chars() {
        if ch.is_ascii_alphanumeric() {
            out.push(ch.to_ascii_lowercase());
            prev_underscore = false;
        } else if !prev_underscore && !out.is_empty() {
            out.push('_');
            prev_underscore = true;
        }
    }
    while out.ends_with('_') {
        out.pop();
    }
    if out.is_empty() {
        "library".to_string()
    } else if out.chars().next().is_some_and(|c| c.is_ascii_digit()) {
        format!("lib_{out}")
    } else {
        out
    }
}

pub(super) fn unique_kotlin_object_name(
    simple_name: &str,
    qualified_name: &str,
    used: &mut HashSet<String>,
) -> String {
    let base = sanitize_kotlin_type_ident(simple_name);
    if used.insert(base.clone()) {
        return base;
    }
    let qualified_sanitized = sanitize_kotlin_type_ident(qualified_name);
    if used.insert(qualified_sanitized.clone()) {
        return qualified_sanitized;
    }
    let mut counter = 2usize;
    loop {
        let cand = format!("{base}_{counter}");
        if used.insert(cand.clone()) {
            return cand;
        }
        counter += 1;
    }
}

fn sanitize_kotlin_type_ident(raw: &str) -> String {
    let mut out = String::new();
    for ch in raw.chars() {
        if ch.is_alphanumeric() || ch == '_' {
            out.push(ch);
        } else {
            out.push('_');
        }
    }
    if out.is_empty() {
        "BoundType".to_string()
    } else if out.chars().next().is_some_and(|c| c.is_ascii_digit()) {
        format!("T_{out}")
    } else {
        escape_kotlin_ident(&out)
    }
}

pub(super) fn escape_kotlin_ident(name: &str) -> String {
    let is_kw = matches!(
        name,
        "as" | "break"
            | "class"
            | "continue"
            | "do"
            | "else"
            | "false"
            | "for"
            | "fun"
            | "if"
            | "in"
            | "interface"
            | "is"
            | "null"
            | "object"
            | "package"
            | "return"
            | "super"
            | "this"
            | "throw"
            | "true"
            | "try"
            | "typealias"
            | "typeof"
            | "val"
            | "var"
            | "when"
            | "while"
    );
    if is_kw {
        format!("`{name}`")
    } else {
        name.to_string()
    }
}

pub(super) fn unique_arkts_wrapper_name(base: &str, used: &mut HashSet<String>) -> String {
    let clean: String = base
        .chars()
        .map(|c| {
            if c.is_alphanumeric() || c == '_' {
                c
            } else {
                '_'
            }
        })
        .collect();
    let cand = format!("{clean}Binding");
    if used.insert(cand.clone()) {
        return cand;
    }
    let mut n = 2usize;
    loop {
        let next = format!("{clean}Binding{n}");
        if used.insert(next.clone()) {
            return next;
        }
        n += 1;
    }
}

pub(super) fn sanitize_arkts_method_name(name: &str) -> String {
    let clean: String = name
        .chars()
        .map(|c| {
            if c.is_alphanumeric() || c == '_' || c == '$' {
                c
            } else {
                '_'
            }
        })
        .collect();
    if matches!(
        clean.as_str(),
        "any" | "unknown" | "var" | "delete" | "default" | "new" | "in" | "export" | "import"
    ) {
        format!("{clean}_")
    } else {
        clean
    }
}

#[cfg(test)]
mod tests {
    use std::path::PathBuf;
    use crate::ast::TypeName;
    use crate::ebind::ExternalBinding;
    use crate::span::Target;

    #[test]
    fn parses_openeasy_bindgen_manifest_and_matches_wrapper_names() {
        let json = r#"{
          "schemaVersion": "1.0",
          "name": "pose_kit",
          "packageName": "com.vendor.posekit",
          "platform": "android",
          "source": "libs/pose_kit.aar",
          "classes": [
            {
              "name": "PoseAnalyzer",
              "qualifiedName": "com.vendor.posekit.PoseAnalyzer",
              "kind": "class",
              "methods": [
                {
                  "name": "computeScore",
                  "isStatic": true,
                  "isConstructor": false,
                  "isAsync": false,
                  "params": [
                    { "name": "pitch", "type": "双精度小数型", "canonicalType": "double", "nativeType": "D" }
                  ],
                  "returnType": "整数型",
                  "canonicalReturnType": "int",
                  "nativeReturnType": "I"
                }
              ]
            }
          ]
        }"#;

        let binding = ExternalBinding::parse_json(
            "体态算法库",
            json,
            PathBuf::from("bindings/pose_kit.ebind.json"),
        )
        .expect("parse ebind");

        assert_eq!(binding.platform, Target::Android);
        assert_eq!(binding.kotlin_binding_package(), "com.openeasy.binding.pose_kit");
        assert_eq!(binding.kotlin_binding_class(), "PoseKitThinBinding");

        let resolved = binding
            .resolve_method(Some("PoseAnalyzer"), "computeScore")
            .expect("resolve qualified");
        assert_eq!(
            resolved.kotlin_callee(),
            "PoseKitThinBinding.PoseAnalyzer.computeScore"
        );
        assert_eq!(resolved.inferred_return_type(1), Some(TypeName::Int));

        let shorthand = binding
            .resolve_method(None, "computeScore")
            .expect("resolve shorthand");
        assert_eq!(
            shorthand.kotlin_callee(),
            "PoseKitThinBinding.PoseAnalyzer.computeScore"
        );
    }

    #[test]
    fn honors_custom_binding_package_and_class_and_simple_name() {
        let json = r#"{
          "platform": "harmony",
          "libraryName": "ble_kit",
          "packageName": "@vendor/ble-kit",
          "bindingPackage": "@vendor/ble-thin-binding",
          "classes": [
            {
              "name": "com.vendor.BleScanner",
              "simpleName": "BleScanner",
              "methods": [
                {
                  "name": "scanOnce",
                  "isStatic": true,
                  "params": [],
                  "returnType": "文本型"
                }
              ]
            }
          ]
        }"#;

        let binding =
            ExternalBinding::parse_json("蓝牙扩展", json, PathBuf::from("ble_kit.ebind.json"))
                .expect("parse harmony ebind");

        assert_eq!(binding.platform, Target::Harmony);
        assert_eq!(binding.arkts_module_specifier(), "@vendor/ble-thin-binding");
        let resolved = binding
            .resolve_method(Some("BleScanner"), "scanOnce")
            .expect("resolve");
        assert_eq!(resolved.arkts_callee(), "BleScannerBinding.scanOnce");
    }
}
