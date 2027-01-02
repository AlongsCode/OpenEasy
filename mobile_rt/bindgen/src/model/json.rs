//! Self-contained RFC 8259 JSON serializer for `BindingPackage`.

use super::{BindingPackage, BoundClass, BoundMethod};

impl BindingPackage {
    /// Serializes this binding package to clean, RFC 8259 compliant pretty JSON.
    pub fn to_json(&self) -> std::string::String {
        let mut out = std::string::String::with_capacity(4096);
        out.push_str("{\n");
        push_kv_str(&mut out, 2, "schemaVersion", &self.schema_version, true);
        push_kv_str(&mut out, 2, "name", &self.name, true);
        push_kv_str(&mut out, 2, "packageName", &self.package_name, true);
        push_kv_str(&mut out, 2, "bindingPackage", &self.binding_package, true);
        push_kv_str(
            &mut out,
            2,
            "bindingObjectName",
            &self.binding_object_name,
            true,
        );
        push_kv_opt_str(&mut out, 2, "version", self.version.as_deref(), true);
        push_kv_str(&mut out, 2, "platform", self.platform.as_str(), true);
        push_kv_str(&mut out, 2, "source", &self.source_path, true);
        out.push_str("  \"summary\": {\n");
        push_kv_num(&mut out, 4, "classCount", self.classes.len(), true);
        push_kv_num(&mut out, 4, "methodCount", self.total_methods(), false);
        out.push_str("  },\n");
        out.push_str("  \"classes\": [");
        if self.classes.is_empty() {
            out.push_str("]\n");
        } else {
            out.push('\n');
            for (ci, cls) in self.classes.iter().enumerate() {
                write_class_json(&mut out, cls);
                if ci + 1 < self.classes.len() {
                    out.push(',');
                }
                out.push('\n');
            }
            out.push_str("  ]\n");
        }
        out.push_str("}\n");
        out
    }
}

fn write_class_json(out: &mut std::string::String, cls: &BoundClass) {
    out.push_str("    {\n");
    push_kv_str(out, 6, "name", &cls.name, true);
    push_kv_str(out, 6, "qualifiedName", &cls.qualified_name, true);
    push_kv_opt_str(out, 6, "modulePath", cls.module_path.as_deref(), true);
    push_kv_str(out, 6, "kind", cls.kind.as_str(), true);
    push_kv_opt_str(out, 6, "superClass", cls.super_class.as_deref(), true);
    push_kv_str_array(out, 6, "interfaces", &cls.interfaces, true);
    push_kv_bool(out, 6, "isAbstract", cls.is_abstract, true);
    push_kv_str_array(out, 6, "typeParams", &cls.type_params, true);
    out.push_str("      \"methods\": [");
    if cls.methods.is_empty() {
        out.push_str("]\n");
    } else {
        out.push('\n');
        for (mi, method) in cls.methods.iter().enumerate() {
            write_method_json(out, method);
            if mi + 1 < cls.methods.len() {
                out.push(',');
            }
            out.push('\n');
        }
        out.push_str("      ]\n");
    }
    out.push_str("    }");
}

fn write_method_json(out: &mut std::string::String, method: &BoundMethod) {
    out.push_str("        {\n");
    push_kv_str(out, 10, "name", &method.name, true);
    if let Some(ref oe_name) = method.openeasy_name {
        push_kv_str(out, 10, "openEasyName", oe_name, true);
    }
    push_kv_bool(out, 10, "isStatic", method.is_static, true);
    push_kv_bool(out, 10, "isConstructor", method.is_constructor, true);
    push_kv_bool(out, 10, "isAsync", method.is_async, true);
    push_kv_str_array(out, 10, "typeParams", &method.type_params, true);
    out.push_str("          \"params\": [");
    if method.params.is_empty() {
        out.push_str("],\n");
    } else {
        out.push('\n');
        for (pi, param) in method.params.iter().enumerate() {
            out.push_str("            {\n");
            push_kv_str(out, 14, "name", &param.name, true);
            push_kv_str(out, 14, "type", &param.param_type.to_openeasy(), true);
            push_kv_str(
                out,
                14,
                "canonicalType",
                &param.param_type.canonical_tag(),
                true,
            );
            push_kv_str(out, 14, "nativeType", &param.native_type, true);
            push_kv_bool(out, 14, "optional", param.optional, true);
            push_kv_bool(out, 14, "nullable", param.nullable, true);
            push_kv_bool(out, 14, "variadic", param.variadic, false);
            out.push_str("            }");
            if pi + 1 < method.params.len() {
                out.push(',');
            }
            out.push('\n');
        }
        out.push_str("          ],\n");
    }
    push_kv_str(
        out,
        10,
        "returnType",
        &method.return_type.to_openeasy(),
        true,
    );
    push_kv_str(
        out,
        10,
        "canonicalReturnType",
        &method.return_type.canonical_tag(),
        true,
    );
    push_kv_bool(out, 10, "returnNullable", method.return_nullable, true);
    push_kv_str(out, 10, "nativeReturnType", &method.native_return_type, true);
    push_kv_str(out, 10, "nativeSignature", &method.native_signature, true);
    push_kv_str(out, 10, "directCallPath", &method.direct_call_path, false);
    out.push_str("        }");
}

fn push_indent(out: &mut std::string::String, spaces: usize) {
    for _ in 0..spaces {
        out.push(' ');
    }
}

fn push_kv_str(
    out: &mut std::string::String,
    indent: usize,
    key: &str,
    val: &str,
    comma: bool,
) {
    push_indent(out, indent);
    out.push('"');
    escape_json_into(out, key);
    out.push_str("\": \"");
    escape_json_into(out, val);
    out.push('"');
    if comma {
        out.push(',');
    }
    out.push('\n');
}

fn push_kv_opt_str(
    out: &mut std::string::String,
    indent: usize,
    key: &str,
    val: Option<&str>,
    comma: bool,
) {
    push_indent(out, indent);
    out.push('"');
    escape_json_into(out, key);
    out.push_str("\": ");
    match val {
        Some(v) => {
            out.push('"');
            escape_json_into(out, v);
            out.push('"');
        }
        None => out.push_str("null"),
    }
    if comma {
        out.push(',');
    }
    out.push('\n');
}

fn push_kv_bool(
    out: &mut std::string::String,
    indent: usize,
    key: &str,
    val: bool,
    comma: bool,
) {
    push_indent(out, indent);
    out.push('"');
    escape_json_into(out, key);
    out.push_str("\": ");
    out.push_str(if val { "true" } else { "false" });
    if comma {
        out.push(',');
    }
    out.push('\n');
}

fn push_kv_num(
    out: &mut std::string::String,
    indent: usize,
    key: &str,
    val: usize,
    comma: bool,
) {
    push_indent(out, indent);
    out.push('"');
    escape_json_into(out, key);
    out.push_str("\": ");
    out.push_str(&val.to_string());
    if comma {
        out.push(',');
    }
    out.push('\n');
}

fn push_kv_str_array(
    out: &mut std::string::String,
    indent: usize,
    key: &str,
    items: &[std::string::String],
    comma: bool,
) {
    push_indent(out, indent);
    out.push('"');
    escape_json_into(out, key);
    out.push_str("\": [");
    for (i, item) in items.iter().enumerate() {
        if i > 0 {
            out.push_str(", ");
        }
        out.push('"');
        escape_json_into(out, item);
        out.push('"');
    }
    out.push(']');
    if comma {
        out.push(',');
    }
    out.push('\n');
}

/// Escapes string contents per RFC 8259.
pub fn escape_json_into(out: &mut std::string::String, s: &str) {
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\u{08}' => out.push_str("\\b"),
            '\u{0C}' => out.push_str("\\f"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => {
                use std::fmt::Write as _;
                let _ = write!(out, "\\u{:04x}", c as u32);
            }
            c => out.push(c),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::super::*;

    #[test]
    fn model_identifiers_json_escaping_and_deep_types() {
        assert_eq!(to_pascal_case(""), "Library");
        assert_eq!(to_pascal_case("123-demo_lib"), "Lib123DemoLib");
        assert_eq!(to_snake_id(""), "library");
        assert_eq!(to_snake_id("99-hello/world!"), "lib_99_hello_world");

        assert_eq!(
            escape_kotlin_qualified_name("com.example.object.when.in.is.fun.val.class"),
            "com.example.`object`.`when`.`in`.`is`.`fun`.`val`.`class`"
        );

        let parts = split_top_level_commas(
            "a: Map<string, Array<Promise<number>>>, cb: (x: number) => void, s: \"a,b\"",
        );
        assert_eq!(parts.len(), 3);
        assert_eq!(parts[0], "a: Map<string, Array<Promise<number>>>");
        assert_eq!(parts[1], "cb: (x: number) => void");
        assert_eq!(parts[2], "s: \"a,b\"");

        let mut escaped = std::string::String::new();
        escape_json_into(&mut escaped, "a\"b\\c\n\r\t\u{0001}\u{001F}");
        assert_eq!(escaped, "a\\\"b\\\\c\\n\\r\\t\\u0001\\u001f");

        // Excessively deep JVM array descriptor falls back cleanly without stack overflow.
        let deep_desc = format!("{}I", "[".repeat(128));
        assert_eq!(
            BoundType::Int.to_kotlin_with_native(&deep_desc, false),
            "Int"
        );
    }
}
