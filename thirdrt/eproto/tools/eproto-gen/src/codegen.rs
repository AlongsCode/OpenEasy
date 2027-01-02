//! 将解析后的 `ProtoFile` AST 生成规范 OpenEasy Easy 源码：
//! - `<stem>.type.ez`：自定义数据类型（带 `@PB包名`、`@字段号` 与必要的 `@PB类型`）
//! - `<stem>.const.ez`：枚举常量表（若存在 `enum`）
//! - `<stem>_service.ez`：gRPC 声明式服务骨架（若存在 `service`/`rpc`，带 `@gRPC服务`、`@gRPC方法`、`@异步`）

use std::collections::{BTreeSet, HashMap};

use crate::ast::*;

#[derive(Clone, Debug, Default)]
pub struct GeneratedOutput {
    pub type_ez: Option<String>,
    pub const_ez: Option<String>,
    pub service_ez: Option<String>,
}

struct FlattenedEnum {
    ez_name: String,
    proto_full_name: String,
    values: Vec<EnumValueDef>,
}

struct FlattenedMessage {
    ez_name: String,
    proto_scope: Vec<String>,
    proto_full_name: String,
    fields: Vec<FieldDef>,
    map_fields: Vec<MapFieldDef>,
}

fn to_pascal_case(s: &str) -> String {
    let mut out = String::new();
    let mut cap = true;
    for ch in s.chars() {
        if ch == '_' || ch == '-' || ch == '.' {
            cap = true;
        } else if cap {
            for uc in ch.to_uppercase() {
                out.push(uc);
            }
            cap = false;
        } else {
            out.push(ch);
        }
    }
    out
}

fn map_scalar_type(proto_ty: &str) -> Option<(&'static str, Option<&'static str>)> {
    match proto_ty {
        "int32" => Some(("整数型", None)),
        "int64" => Some(("长整数型", None)),
        "uint32" => Some(("无符号整数型", None)),
        "uint64" => Some(("无符号长整数型", None)),
        "sint32" => Some(("整数型", Some("sint32"))),
        "sint64" => Some(("长整数型", Some("sint64"))),
        "fixed32" => Some(("无符号整数型", Some("fixed32"))),
        "fixed64" => Some(("无符号长整数型", Some("fixed64"))),
        "sfixed32" => Some(("整数型", Some("sfixed32"))),
        "sfixed64" => Some(("长整数型", Some("sfixed64"))),
        "float" => Some(("小数型", None)),
        "double" => Some(("双精度小数型", None)),
        "bool" => Some(("逻辑型", None)),
        "string" => Some(("文本型", None)),
        "bytes" => Some(("字节集", None)),
        _ => None,
    }
}

fn collect_enums_and_messages(
    pkg: &str,
    scope: &[String],
    messages: &[MessageDef],
    enums: &[EnumDef],
    out_enums: &mut Vec<FlattenedEnum>,
    out_msgs: &mut Vec<FlattenedMessage>,
) {
    for en in enums {
        let mut path = scope.to_vec();
        path.push(en.name.clone());
        let ez_name = path.join("_");
        let full = if pkg.is_empty() {
            path.join(".")
        } else {
            format!("{pkg}.{}", path.join("."))
        };
        out_enums.push(FlattenedEnum {
            ez_name,
            proto_full_name: full,
            values: en.values.clone(),
        });
    }

    for m in messages {
        let mut path = scope.to_vec();
        path.push(m.name.clone());
        let ez_name = path.join("_");
        let full = if pkg.is_empty() {
            path.join(".")
        } else {
            format!("{pkg}.{}", path.join("."))
        };
        // 先收集嵌套定义，保证被引用子结构体在前或完整可见
        collect_enums_and_messages(
            pkg,
            &path,
            &m.nested_messages,
            &m.nested_enums,
            out_enums,
            out_msgs,
        );
        out_msgs.push(FlattenedMessage {
            ez_name,
            proto_scope: path,
            proto_full_name: full,
            fields: m.fields.clone(),
            map_fields: m.map_fields.clone(),
        });
    }
}

struct TypeResolver {
    package: String,
    enum_names: BTreeSet<String>,
    /// proto dot path (with or without package) -> flattened ez name
    type_map: HashMap<String, String>,
}

impl TypeResolver {
    fn new(package: &str, enums: &[FlattenedEnum], msgs: &[FlattenedMessage]) -> Self {
        let mut enum_names = BTreeSet::new();
        let mut type_map = HashMap::new();
        for e in enums {
            enum_names.insert(e.ez_name.clone());
            type_map.insert(e.proto_full_name.clone(), e.ez_name.clone());
            if !package.is_empty() {
                if let Some(rel) = e.proto_full_name.strip_prefix(&format!("{package}.")) {
                    type_map.insert(rel.to_string(), e.ez_name.clone());
                }
            }
            type_map.insert(e.ez_name.clone(), e.ez_name.clone());
        }
        for m in msgs {
            type_map.insert(m.proto_full_name.clone(), m.ez_name.clone());
            if !package.is_empty() {
                if let Some(rel) = m.proto_full_name.strip_prefix(&format!("{package}.")) {
                    type_map.insert(rel.to_string(), m.ez_name.clone());
                }
            }
            type_map.insert(m.ez_name.clone(), m.ez_name.clone());
        }
        Self {
            package: package.to_string(),
            enum_names,
            type_map,
        }
    }

    /// 返回 `(易语言类型名, 可选 @PB类型 覆盖, 附加备注标签)`
    fn resolve(&self, raw_type: &str, current_scope: &[String]) -> (String, Option<&'static str>, Option<String>) {
        if let Some((ez, pb_ov)) = map_scalar_type(raw_type) {
            return (ez.to_string(), pb_ov, None);
        }

        let clean = raw_type.trim_start_matches('.');
        // 1. 尝试从当前作用域逐层向上查找嵌套类型
        for depth in (0..=current_scope.len()).rev() {
            let candidate = if depth == 0 {
                clean.to_string()
            } else {
                format!("{}.{clean}", current_scope[..depth].join("."))
            };
            if let Some(ez) = self.type_map.get(&candidate) {
                if self.enum_names.contains(ez) {
                    return ("整数型".to_string(), None, Some(format!("enum {ez}")));
                }
                return (ez.clone(), None, None);
            }
            if !self.package.is_empty() {
                let with_pkg = format!("{}.{candidate}", self.package);
                if let Some(ez) = self.type_map.get(&with_pkg) {
                    if self.enum_names.contains(ez) {
                        return ("整数型".to_string(), None, Some(format!("enum {ez}")));
                    }
                    return (ez.clone(), None, None);
                }
            }
        }

        // 2. 外部导入或未解析类型：剥离包前缀或将 '.' 替换为 '_'
        let fallback = clean.rsplit('.').next().unwrap_or(clean).to_string();
        (fallback, None, None)
    }
}

pub fn generate_ez(proto: &ProtoFile) -> GeneratedOutput {
    let mut flat_enums = Vec::new();
    let mut flat_msgs = Vec::new();
    collect_enums_and_messages(
        &proto.package,
        &[],
        &proto.messages,
        &proto.enums,
        &mut flat_enums,
        &mut flat_msgs,
    );

    let resolver = TypeResolver::new(&proto.package, &flat_enums, &flat_msgs);
    let mut out = GeneratedOutput::default();

    // 1. 生成 .type.ez
    if !flat_msgs.is_empty() {
        let mut s = String::new();
        s.push_str(".版本 2\n\n");
        s.push_str("' 由 eproto-gen 自动生成，请勿手工修改核心字段号标注\n");
        if !proto.package.is_empty() {
            s.push_str(&format!("' Protobuf 包名: {}\n", proto.package));
        }
        s.push('\n');

        for msg in &flat_msgs {
            // 先生成该消息包含的 map<K,V> 辅助条目类型（Protobuf wire 等价于 repeated Entry { K key = 1; V value = 2; }）
            for mf in &msg.map_fields {
                let entry_name = format!("{}_{}Entry", msg.ez_name, to_pascal_case(&mf.name));
                let (k_ez, k_ov, k_note) = resolver.resolve(&mf.key_type, &msg.proto_scope);
                let (v_ez, v_ov, v_note) = resolver.resolve(&mf.value_type, &msg.proto_scope);
                s.push_str(&format!(
                    ".数据类型 {entry_name}, 公开, Protobuf map<{},{}> 条目\n",
                    mf.key_type, mf.value_type
                ));
                if !proto.package.is_empty() {
                    s.push_str(&format!("    .属性 PB包名, {}\n", proto.package));
                }
                let k_remark = k_note
                    .map(|n| format!("map key ({n})"))
                    .unwrap_or_else(|| format!("map key: {}", mf.key_type));
                s.push_str(&format!("    .成员 键, {k_ez}, , , {k_remark}\n"));
                s.push_str("        .属性 字段号, 1\n");
                if let Some(ov) = k_ov {
                    s.push_str(&format!("        .属性 PB类型, {ov}\n"));
                }
                let v_remark = v_note
                    .map(|n| format!("map value ({n})"))
                    .unwrap_or_else(|| format!("map value: {}", mf.value_type));
                s.push_str(&format!("    .成员 值, {v_ez}, , , {v_remark}\n"));
                s.push_str("        .属性 字段号, 2\n");
                if let Some(ov) = v_ov {
                    s.push_str(&format!("        .属性 PB类型, {ov}\n"));
                }
                s.push('\n');
            }

            s.push_str(&format!(
                ".数据类型 {}, 公开, Protobuf 消息: {}\n",
                msg.ez_name, msg.proto_full_name
            ));
            if !proto.package.is_empty() {
                s.push_str(&format!("    .属性 PB包名, {}\n", proto.package));
            }

            for f in &msg.fields {
                let (ez_ty, pb_ov, extra_note) = resolver.resolve(&f.field_type, &msg.proto_scope);
                let arr_col = if f.label == FieldLabel::Repeated {
                    "\"0\""
                } else {
                    ""
                };
                let mut remark_parts = Vec::new();
                if f.label == FieldLabel::Repeated {
                    remark_parts.push(format!("repeated {} {} = {}", f.field_type, f.name, f.number));
                } else {
                    remark_parts.push(format!("{} {} = {}", f.field_type, f.name, f.number));
                }
                if let Some(grp) = &f.oneof_group {
                    remark_parts.push(format!("oneof {grp}"));
                }
                if let Some(note) = extra_note {
                    remark_parts.push(note);
                }
                let remark = remark_parts.join("; ");
                if arr_col.is_empty() {
                    s.push_str(&format!("    .成员 {}, {}, , , {}\n", f.name, ez_ty, remark));
                } else {
                    s.push_str(&format!(
                        "    .成员 {}, {}, , {}, {}\n",
                        f.name, ez_ty, arr_col, remark
                    ));
                }
                s.push_str(&format!("        .属性 字段号, {}\n", f.number));
                if let Some(ov) = pb_ov {
                    s.push_str(&format!("        .属性 PB类型, {ov}\n"));
                }
            }

            for mf in &msg.map_fields {
                let entry_name = format!("{}_{}Entry", msg.ez_name, to_pascal_case(&mf.name));
                s.push_str(&format!(
                    "    .成员 {}, {}, , \"0\", map<{}, {}> {} = {}\n",
                    mf.name, entry_name, mf.key_type, mf.value_type, mf.name, mf.number
                ));
                s.push_str(&format!("        .属性 字段号, {}\n", mf.number));
            }

            s.push('\n');
        }
        out.type_ez = Some(s);
    }

    // 2. 生成 .const.ez（枚举常量）
    if !flat_enums.is_empty() {
        let mut s = String::new();
        s.push_str(".版本 2\n\n");
        s.push_str("' 由 eproto-gen 自动生成的 Protobuf 枚举常量\n\n");
        for en in &flat_enums {
            s.push_str(&format!("' enum {}\n", en.proto_full_name));
            for val in &en.values {
                s.push_str(&format!(
                    ".常量 {}_{}, {}, 公开, {}::{}\n",
                    en.ez_name, val.name, val.number, en.proto_full_name, val.name
                ));
            }
            s.push('\n');
        }
        out.const_ez = Some(s);
    }

    // 3. 生成 _service.ez（gRPC 声明式服务骨架）
    if !proto.services.is_empty() {
        let mut s = String::new();
        s.push_str(".版本 2\n\n");
        s.push_str("' 由 eproto-gen 自动生成的声明式 gRPC 服务骨架\n\n");
        for svc in &proto.services {
            let full_svc = if proto.package.is_empty() {
                svc.name.clone()
            } else {
                format!("{}.{}", proto.package, svc.name)
            };
            s.push_str(&format!(
                ".程序集 {}, , 公开, gRPC 服务: {full_svc}\n",
                svc.name
            ));
            s.push_str(&format!("    .属性 gRPC服务, {full_svc}\n\n"));

            for rpc in &svc.rpcs {
                let (req_ez, _, _) = resolver.resolve(&rpc.req_type, &[]);
                let (resp_ez, _, _) = resolver.resolve(&rpc.resp_type, &[]);
                let stream_note = match (rpc.req_stream, rpc.resp_stream) {
                    (false, false) => "Unary RPC",
                    (true, false) => "Client-Streaming RPC",
                    (false, true) => "Server-Streaming RPC",
                    (true, true) => "Bidi-Streaming RPC",
                };
                s.push_str(&format!(
                    ".子程序 {}, {}, 公开, {} ({} -> {})\n",
                    rpc.name, resp_ez, stream_note, rpc.req_type, rpc.resp_type
                ));
                s.push_str(&format!("    .属性 gRPC方法, {}\n", rpc.name));
                s.push_str("    .属性 异步, 真\n");
                s.push_str(&format!(".参数 请求, {req_ez}\n"));
                s.push_str(&format!(".局部变量 响应, {resp_ez}\n\n"));
                s.push_str(&format!("' TODO: 在此实现 {full_svc}/{} 业务逻辑\n", rpc.name));
                s.push_str("返回 (响应)\n\n");
            }
        }
        out.service_ez = Some(s);
    }

    out
}
