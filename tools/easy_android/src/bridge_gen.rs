use crate::util::{ToolError, ToolResult};
use regex::Regex;
use serde_json::Value;
use std::collections::HashMap;

const STRING_DESC: &str = "Ljava/lang/String;";

fn type_map(desc: &str) -> Option<(&'static str, &'static str)> {
    match desc {
        "V" => Some(("void", "null")),
        "Z" => Some(("boolean", "bool")),
        "I" => Some(("int", "int")),
        "J" => Some(("long", "int64")),
        "F" => Some(("float", "float")),
        "D" => Some(("double", "double")),
        STRING_DESC => Some(("byte[]", "text")),
        "[B" => Some(("byte[]", "bin")),
        _ => None,
    }
}

fn inject_map(desc: &str) -> Option<(&'static str, &'static str)> {
    match desc {
        "Landroid/content/Context;" => Some(("context", "EasyAndroid.getContext()")),
        "Landroid/app/Activity;" => Some(("activity", "EasyAndroid.getActivity()")),
        _ => None,
    }
}

fn event_jni_type(desc: &str, objects: &ObjectTypes) -> Option<&'static str> {
    match desc {
        "I" => Some("jint"),
        "Z" => Some("jboolean"),
        "D" => Some("jdouble"),
        STRING_DESC => Some("jbyteArray"),
        _ if objects.ordinals.contains_key(desc) => Some("jobject"),
        _ => None,
    }
}

fn is_valid_ident(s: &str) -> bool {
    let mut chars = s.chars();
    let Some(first) = chars.next() else {
        return false;
    };
    let first_ok = first == '$' || first == '_' || (first.is_alphabetic());
    if !first_ok {
        return false;
    }
    chars.all(|c| c == '$' || c == '_' || c.is_alphanumeric())
}

fn class_name(owner: &str) -> ToolResult<String> {
    let parts: Vec<&str> = owner.split('/').collect();
    if parts.len() < 2 || !parts.iter().all(|p| is_valid_ident(p)) {
        return Err(ToolError::msg(format!("Invalid Java EDK class name: {owner:?}")));
    }
    Ok(parts.join(".").replace('$', "."))
}

fn parse_params_list(raw: &str) -> Option<Vec<String>> {
    let mut rest = raw.strip_prefix('(')?;
    let mut out = Vec::new();
    while !rest.is_empty() {
        let matched = if rest.starts_with('L') || rest.starts_with("[L") {
            &rest[..=rest.find(';')?]
        } else {
            ["Z", "I", "J", "F", "D", "[B"].into_iter().find(|p| rest.starts_with(p))?
        };
        out.push(matched.to_string());
        rest = &rest[matched.len()..];
    }
    Some(out)
}

#[derive(Default)]
struct ObjectTypes {
    names: Vec<String>,
    ordinals: HashMap<String, usize>,
}

impl ObjectTypes {
    fn ordinal(&self, desc: &str) -> Option<usize> {
        self.ordinals.get(desc.strip_prefix('[').unwrap_or(desc)).copied()
    }

    fn cpp_type(&self, desc: &str) -> String {
        match self.ordinal(desc) {
            Some(n) if desc.starts_with('[') => format!("abi::dt_is_ary | {n}"),
            Some(n) => n.to_string(),
            None => format!("abi::sdt_{}", type_map(desc).unwrap().1),
        }
    }
}

// Descriptors are checked against this library's @易类型 declarations before emission.
fn java_type(desc: &str) -> &'static str {
    type_map(desc).map(|t| t.0).unwrap_or(if desc.starts_with('[') { "Object[]" } else { "Object" })
}

fn bridge_desc(desc: &str) -> &str {
    match desc {
        STRING_DESC => "[B",
        _ if desc.starts_with("[L") => "[Ljava/lang/Object;",
        _ if desc.starts_with('L') => "Ljava/lang/Object;",
        _ => desc,
    }
}

fn collect_objects(manifest: &Value) -> ToolResult<ObjectTypes> {
    let mut out = ObjectTypes::default();
    if let Some(arr) = manifest.get("types").and_then(Value::as_array) {
        for (slot, item) in arr.iter().enumerate() {
            let item_slot = item.get("slot").and_then(Value::as_u64);
            if item_slot != Some(slot as u64) {
                return Err(ToolError::msg(format!(
                    "Invalid Java EDK type index at slot {slot}"
                )));
            }
            let owner = item
                .get("owner")
                .and_then(Value::as_str)
                .ok_or_else(|| ToolError::msg(format!("Missing owner at type slot {slot}")))?;
            let desc = format!("L{owner};");
            if type_map(&desc).is_some() || inject_map(&desc).is_some()
                || out.ordinals.insert(desc, slot + 1).is_some()
            {
                return Err(ToolError::msg(format!("Invalid Java EDK type owner at slot {slot}")));
            }
            out.names.push(class_name(owner)?);
        }
    }
    Ok(out)
}

struct ParsedMethod {
    slot: usize,
    result: String,
    visible: Vec<String>,
    call: String,
    ui: bool,
    fallible: bool,
    ordinal: usize,
    event: Option<Vec<String>>,
}

fn parse_listener(cmd: &Value, slot: usize, objects: &ObjectTypes) -> ToolResult<(Vec<String>, String)> {
    let desc_str = cmd.get("descriptor").and_then(Value::as_str).unwrap_or("");
    let desc_re = Regex::new(r"^\(L([^;]+);\)V$").unwrap();
    let cap = desc_re
        .captures(desc_str)
        .ok_or_else(|| ToolError::msg(format!("Invalid Java listener at slot {slot}")))?;
    let event_desc = cmd
        .get("eventDescriptor")
        .and_then(Value::as_str)
        .unwrap_or("");
    let (raw, result) = event_desc
        .split_once(')')
        .ok_or_else(|| ToolError::msg(format!("Invalid Java listener at slot {slot}")))?;
    let params = parse_params_list(raw)
        .ok_or_else(|| ToolError::msg(format!("Invalid Java listener at slot {slot}")))?;
    let event_params_len = cmd
        .get("eventParams")
        .and_then(Value::as_array)
        .map(Vec::len)
        .unwrap_or(usize::MAX);
    let params_len = cmd
        .get("params")
        .and_then(Value::as_array)
        .map(Vec::len)
        .unwrap_or(0);
    if result != "V"
        || params.len() > 12
        || params.len() != event_params_len
        || params_len != 1
        || params.iter().any(|t| event_jni_type(t, objects).is_none())
    {
        return Err(ToolError::msg(format!("Invalid Java listener at slot {slot}")));
    }
    let listener = class_name(&cap[1])?;
    let names: Vec<String> = (0..params.len()).map(|i| format!("a{i}")).collect();
    let mut values = vec!["p0".to_string()];
    for (t, v) in params.iter().zip(names.iter()) {
        if t == STRING_DESC {
            values.push(format!("EasyAndroid.eventText({v})"));
        } else {
            values.push(v.clone());
        }
    }
    let callback = format!("({}) -> emit{slot}({})", names.join(", "), values.join(", "));
    let expr = format!("p0 == 0L ? null : ({listener}) ({callback})");
    Ok((params, expr))
}

fn collect_methods(manifest: &Value) -> ToolResult<(String, ObjectTypes, Vec<ParsedMethod>)> {
    let id = manifest
        .get("id")
        .and_then(Value::as_str)
        .unwrap_or("");
    let id_re = Regex::new(r"^[A-Za-z_][A-Za-z_0-9]*$").unwrap();
    if manifest.get("format").and_then(Value::as_i64) != Some(1) || !id_re.is_match(id) {
        return Err(ToolError::msg("Invalid Java EDK manifest format or library id"));
    }
    let objects = collect_objects(manifest)?;
    let cmds = manifest
        .get("commands")
        .and_then(Value::as_array)
        .ok_or_else(|| ToolError::msg("Missing commands in Java EDK manifest"))?;

    let mut parsed = Vec::with_capacity(cmds.len());
    for (slot, cmd) in cmds.iter().enumerate() {
        let owner_raw = cmd.get("owner").and_then(Value::as_str).unwrap_or("");
        let owner = class_name(owner_raw)?;
        let method_name = cmd.get("method").and_then(Value::as_str).unwrap_or("");
        if cmd.get("slot").and_then(Value::as_u64) != Some(slot as u64) || !is_valid_ident(method_name) {
            return Err(ToolError::msg(format!(
                "Invalid Java command name or index at slot {slot}"
            )));
        }
        let mut ordinal = 0usize;
        let kind = cmd.get("kind").and_then(Value::as_str).unwrap_or("");
        if let Some(type_val) = cmd.get("type") {
            let idx = type_val
                .as_u64()
                .ok_or_else(|| ToolError::msg(format!("Invalid Java EDK member at slot {slot}")))?
                as usize;
            if idx >= objects.names.len()
                || owner != objects.names[idx]
                || !matches!(kind, "method" | "get" | "set" | "event")
            {
                return Err(ToolError::msg(format!("Invalid Java EDK member at slot {slot}")));
            }
            ordinal = idx + 1;
        }
        let target = if ordinal != 0 {
            format!("(({owner})self).{method_name}")
        } else {
            format!("{owner}.{method_name}")
        };
        let ui = cmd.get("uiThread").and_then(Value::as_bool).unwrap_or(false);
        let fallible = cmd.get("fallible").and_then(Value::as_bool).unwrap_or(false);
        if fallible && matches!(kind, "event" | "get" | "set") {
            return Err(ToolError::msg(format!("Invalid fallible Java command at slot {slot}")));
        }
        if ordinal != 0 && kind == "event" {
            let (event, listener) = parse_listener(cmd, slot, &objects)?;
            parsed.push(ParsedMethod {
                slot,
                result: "V".to_string(),
                visible: vec!["J".to_string()],
                call: format!("{target}({listener})"),
                ui,
                fallible,
                ordinal,
                event: Some(event),
            });
            continue;
        }
        let desc = cmd.get("descriptor").and_then(Value::as_str).unwrap_or("");
        let (raw, result) = desc
            .split_once(')')
            .ok_or_else(|| ToolError::msg(format!("Unsupported Java signature at slot {slot}")))?;
        let params = parse_params_list(raw)
            .ok_or_else(|| ToolError::msg(format!("Unsupported Java signature at slot {slot}")))?;
        let cmd_params = cmd
            .get("params")
            .and_then(Value::as_array)
            .ok_or_else(|| ToolError::msg(format!("Unsupported Java signature at slot {slot}")))?;
        if (type_map(result).is_none() && (fallible || objects.ordinal(result).is_none()))
            || params.len() != cmd_params.len()
        {
            return Err(ToolError::msg(format!(
                "Unsupported Java signature at slot {slot}"
            )));
        }
        let mut visible = Vec::new();
        let mut arguments = Vec::new();
        for (pkind, info) in params.iter().zip(cmd_params.iter()) {
            let injected = inject_map(pkind);
            let declared_inject = info.get("inject").and_then(Value::as_str).unwrap_or("");
            let expected_inject = injected.map(|(k, _)| k).unwrap_or("");
            if declared_inject != expected_inject {
                return Err(ToolError::msg(format!(
                    "Invalid injected parameter at slot {slot}"
                )));
            }
            if let Some((_, expr)) = injected {
                arguments.push(expr.to_string());
            } else {
                let var = format!("p{}", visible.len());
                if pkind == STRING_DESC {
                    arguments.push(format!("EasyAndroid.text({var})"));
                } else if let Some(n) = objects.ordinal(pkind) {
                    let class = &objects.names[n - 1];
                    if pkind.starts_with('[') {
                        arguments.push(format!("{var} == null ? null : java.util.Arrays.copyOf({var}, {var}.length, {class}[].class)"));
                    } else {
                        arguments.push(format!("({class}){var}"));
                    }
                } else if type_map(pkind).is_some() {
                    arguments.push(var);
                } else {
                    return Err(ToolError::msg(format!("Unknown Java parameter type at slot {slot}")));
                }
                visible.push(pkind.clone());
            }
        }
        let call = format!("{target}({})", arguments.join(", "));
        parsed.push(ParsedMethod {
            slot,
            result: result.to_string(),
            visible,
            call,
            ui,
            fallible,
            ordinal,
            event: None,
        });
    }
    Ok((id.to_string(), objects, parsed))
}

pub fn generate_java(manifest: &Value) -> ToolResult<String> {
    let (id, objects, methods) = collect_methods(manifest)?;
    let name = format!("EasyBridge_{id}");
    let mut lines = vec![
        "package org.alongscode.openeasy;".to_string(),
        String::new(),
        format!("final class {name} {{"),
    ];
    for (index, owner) in objects.names.iter().enumerate() {
        lines.push(format!(
            "    static Object new{index}() throws Throwable {{ return new {owner}(); }}"
        ));
    }
    for m in &methods {
        if let Some(event) = &m.event {
            let mut cb = vec!["long token".to_string()];
            for (i, t) in event.iter().enumerate() {
                cb.push(format!("{} p{i}", java_type(t)));
            }
            lines.push(format!(
                "    private static native void emit{}({});",
                m.slot,
                cb.join(", ")
            ));
        }
        let mut params = Vec::new();
        if m.ordinal != 0 {
            params.push("Object self".to_string());
        }
        for (i, t) in m.visible.iter().enumerate() {
            params.push(format!("{} p{i}", java_type(t)));
        }
        lines.push(format!(
            "    static {} m{}({}) throws Throwable {{",
            java_type(&m.result),
            m.slot,
            params.join(", ")
        ));
        let mut call = m.call.clone();
        if m.ui {
            let body = if m.result == "V" {
                format!("{{ {call}; return null; }}")
            } else {
                call
            };
            let dispatch = if m.event.is_some() { "onUiBinding" } else { "onUi" };
            call = format!("EasyAndroid.{dispatch}(() -> {body})");
        }
        if m.result == STRING_DESC {
            call = format!("EasyAndroid.utf8({call})");
        }
        let ret_prefix = if m.result == "V" { "" } else { "return " };
        lines.push(format!("        {ret_prefix}{call};"));
        lines.push("    }".to_string());
    }
    lines.push("}".to_string());
    lines.push(String::new());
    Ok(lines.join("\n"))
}

pub fn generate_cpp(manifest: &Value) -> ToolResult<String> {
    let (id, objects, methods) = collect_methods(manifest)?;
    let prefix = format!("easy_java_{id}");
    let mut lines = vec![
        "#include \"bridge.hpp\"".to_string(),
        String::new(),
        "using namespace edk::java;".to_string(),
        format!("static Owner owner{{\"org.alongscode.openeasy.EasyBridge_{id}\"}};"),
        format!("extern \"C\" abi::notify_ret_t {prefix}_notify("),
        "        abi::NotifyLib msg, abi::notify_param_t p1, abi::notify_param_t) {".to_string(),
        "    return notify(owner, msg, p1);".to_string(),
        "}".to_string(),
    ];

    let push_entry = |lines: &mut Vec<String>, slot: usize, body: &[String]| {
        lines.push(format!(
            "extern \"C\" void {prefix}_{slot}(abi::mdata_inf* ret, int count, abi::mdata_inf* args) {{"
        ));
        lines.extend(body.iter().cloned());
        lines.push("}".to_string());
    };

    let cmd_count = methods.len();
    for index in 0..objects.names.len() {
        lines.push(format!(
            "static Method ctor{index}{{owner, \"new{index}\", \"()Ljava/lang/Object;\", {}}};",
            index + 1
        ));
        for (offset, action) in ["construct", "copy", "destroy"].iter().enumerate() {
            push_entry(
                &mut lines,
                cmd_count + index * 3 + offset,
                &[format!("    edk::java::{action}(ctor{index}, count, args);")],
            );
        }
    }

    for m in &methods {
        let receiver = if m.ordinal != 0 {
            "Ljava/lang/Object;"
        } else {
            ""
        };
        let params: String = m.visible.iter().map(|t| bridge_desc(t)).collect();
        let sig = format!("({receiver}{params}){}", bridge_desc(&m.result));
        let method_init = format!("{{owner, \"m{}\", \"{sig}\", {}}}", m.slot, m.ordinal);
        lines.push(String::new());
        if let Some(event) = &m.event {
            let symbol = format!(
                "Java_org_alongscode_openeasy_EasyBridge_1{}",
                id.replace('_', "_1")
            );
            let mut params = vec![
                "JNIEnv* env".to_string(),
                "jclass".to_string(),
                "jlong token".to_string(),
            ];
            let mut values = vec!["token".to_string()];
            for (i, t) in event.iter().enumerate() {
                params.push(format!("{} p{i}", event_jni_type(t, &objects).unwrap()));
                values.push(match objects.ordinal(t) {
                    Some(n) => format!("ObjectArg{{p{i}, {n}}}"),
                    None => format!("p{i}"),
                });
            }
            lines.push(format!("static Method event{}{method_init};", m.slot));
            lines.push(format!(
                "extern \"C\" JNIEXPORT void JNICALL {symbol}_emit{}({}) {{",
                m.slot,
                params.join(", ")
            ));
            lines.push(format!(
                "    emit(env, event{}, {});",
                m.slot,
                values.join(", ")
            ));
            lines.push("}".to_string());
            push_entry(
                &mut lines,
                m.slot,
                &[format!("    edk::java::bind(event{}, count, args);", m.slot)],
            );
            continue;
        }
        let mut type_args = vec![objects.cpp_type(&m.result)];
        for t in &m.visible {
            type_args.push(objects.cpp_type(t));
        }
        let invoke = if m.fallible { "invoke_fallible" } else { "invoke" };
        push_entry(
            &mut lines,
            m.slot,
            &[
                format!("    static Method method{method_init};"),
                format!("    {invoke}<{}>(method, ret, count, args);", type_args.join(", ")),
            ],
        );
    }

    lines.push(String::new());
    Ok(lines.join("\n"))
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn maps_local_objects_and_fallible_commands() {
        let mut manifest = json!({
            "format": 1, "id": "sample",
            "types": [
                { "slot": 0, "owner": "org/example/Camera" },
                { "slot": 1, "owner": "org/example/Camera$Image" }
            ],
            "commands": [
                {
                    "slot": 0, "owner": "org/example/Camera", "method": "read",
                    "descriptor": "(Lorg/example/Camera$Image;)Ljava/lang/String;",
                    "params": [{}], "fallible": true
                },
                {
                    "slot": 1, "owner": "org/example/Camera", "method": "filter",
                    "descriptor": "([Lorg/example/Camera$Image;)[Lorg/example/Camera$Image;",
                    "params": [{}]
                },
                {
                    "slot": 2, "owner": "org/example/Camera", "method": "listen",
                    "type": 0, "kind": "event", "uiThread": true,
                    "descriptor": "(Lorg/example/Camera$Listener;)V", "params": [{}],
                    "eventDescriptor": "(Lorg/example/Camera$Image;)V", "eventParams": [{}]
                }
            ]
        });
        let java = generate_java(&manifest).unwrap();
        assert!(java.contains("read((org.example.Camera.Image)p0)"));
        assert!(java.contains("static Object[] m1(Object[] p0)"));
        assert!(java.contains("org.example.Camera.Image[].class"));
        assert!(java.contains("EasyAndroid.onUiBinding("));
        let cpp = generate_cpp(&manifest).unwrap();
        assert!(cpp.contains("invoke_fallible<abi::sdt_text, 2>"));
        assert!(cpp.contains("([Ljava/lang/Object;)[Ljava/lang/Object;"));
        assert!(cpp.contains("invoke<abi::dt_is_ary | 2, abi::dt_is_ary | 2>"));
        assert!(cpp.contains("emit(env, event2, token, ObjectArg{p0, 2})"));
        manifest["commands"][1]["fallible"] = json!(true);
        assert!(generate_cpp(&manifest).is_err());
        manifest["commands"][1]["fallible"] = json!(false);
        manifest["commands"][0]["descriptor"] = json!("(Lorg/example/Other;)V");
        assert!(generate_java(&manifest).is_err());
    }

    #[test]
    fn generates_proto_equivalent_bridge() {
        let manifest = json!({
            "format": 1,
            "id": "demo_lib",
            "types": [{ "slot": 0, "name": "示例类", "owner": "org/example/Demo" }],
            "commands": [
                {
                    "slot": 0,
                    "name": "取名称",
                    "owner": "org/example/Demo",
                    "method": "getName",
                    "type": 0,
                    "kind": "get",
                    "descriptor": "()Ljava/lang/String;",
                    "params": []
                },
                {
                    "slot": 1,
                    "name": "更新",
                    "owner": "org/example/Demo",
                    "method": "setListener",
                    "type": 0,
                    "kind": "event",
                    "descriptor": "(Lorg/example/Demo$Listener;)V",
                    "params": [{ "name": "回调", "inject": "" }],
                    "eventDescriptor": "(ILjava/lang/String;)V",
                    "eventParams": [{ "name": "代码" }, { "name": "消息" }],
                    "eventIndex": 0
                }
            ]
        });
        let java = generate_java(&manifest).unwrap();
        assert!(java.contains("final class EasyBridge_demo_lib"));
        assert!(java.contains("new org.example.Demo()"));
        assert!(java.contains("EasyAndroid.utf8(((org.example.Demo)self).getName())"));
        assert!(java.contains("private static native void emit1(long token, int p0, byte[] p1);"));
        let cpp = generate_cpp(&manifest).unwrap();
        assert!(cpp.contains("Java_org_alongscode_openeasy_EasyBridge_1demo_1lib_emit1"));
        assert!(cpp.contains("easy_java_demo_lib_2"));
        assert!(cpp.contains("easy_java_demo_lib_4"));
    }
}
