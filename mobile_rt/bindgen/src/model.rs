//! Unified cross-platform binding model (`BindingPackage`) and self-contained JSON serializer.
//!
//! Represents extracted API metadata from both Android `.aar` (JVM bytecode) and
//! HarmonyOS NEXT `.har`/`.ets` (ArkTS declarations), mapped to OpenEasy Chinese types.

use std::fmt;

/// Target mobile platform for a generated binding package.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Platform {
    Android,
    Harmony,
}

impl Platform {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Android => "android",
            Self::Harmony => "harmony",
        }
    }

    pub fn display_cn(self) -> &'static str {
        match self {
            Self::Android => "安卓",
            Self::Harmony => "鸿蒙",
        }
    }
}

/// Kind of exported declaration unit.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ClassKind {
    Class,
    Interface,
    Struct,
    Enum,
    Module,
}

impl ClassKind {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Class => "class",
            Self::Interface => "interface",
            Self::Struct => "struct",
            Self::Enum => "enum",
            Self::Module => "module",
        }
    }

    pub fn display_cn(self) -> &'static str {
        match self {
            Self::Class => "类",
            Self::Interface => "接口",
            Self::Struct => "组件结构",
            Self::Enum => "枚举",
            Self::Module => "模块",
        }
    }
}

/// Cross-platform canonical type mapped to OpenEasy Chinese types, Kotlin, and strict ArkTS.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum BoundType {
    /// OpenEasy `整数型`
    Int,
    /// OpenEasy `长整数型`
    Long,
    /// OpenEasy `小数型`
    Float,
    /// OpenEasy `双精度小数型`
    Double,
    /// OpenEasy `文本型`
    String,
    /// OpenEasy `逻辑型`
    Bool,
    /// OpenEasy `字节集`
    Bytes,
    /// OpenEasy `无`
    Void,
    /// OpenEasy `<elem>[]`
    Array(Box<BoundType>),
    /// OpenEasy `对象`
    Object {
        native_name: std::string::String,
        nullable: bool,
    },
}

impl BoundType {
    /// Returns the OpenEasy Chinese type name.
    pub fn to_openeasy(&self) -> std::string::String {
        match self {
            Self::Int => "整数型".to_owned(),
            Self::Long => "长整数型".to_owned(),
            Self::Float => "小数型".to_owned(),
            Self::Double => "双精度小数型".to_owned(),
            Self::String => "文本型".to_owned(),
            Self::Bool => "逻辑型".to_owned(),
            Self::Bytes => "字节集".to_owned(),
            Self::Void => "无".to_owned(),
            Self::Array(inner) => format!("{}[]", inner.to_openeasy()),
            Self::Object { .. } => "对象".to_owned(),
        }
    }

    /// Returns a machine-readable canonical type tag for `.ebind.json`.
    pub fn canonical_tag(&self) -> std::string::String {
        match self {
            Self::Int => "int".to_owned(),
            Self::Long => "long".to_owned(),
            Self::Float => "float".to_owned(),
            Self::Double => "double".to_owned(),
            Self::String => "string".to_owned(),
            Self::Bool => "bool".to_owned(),
            Self::Bytes => "bytes".to_owned(),
            Self::Void => "void".to_owned(),
            Self::Array(inner) => format!("{}[]", inner.canonical_tag()),
            Self::Object {
                native_name,
                nullable,
            } => {
                if *nullable {
                    format!("object<{native_name}>?")
                } else {
                    format!("object<{native_name}>")
                }
            }
        }
    }

    /// Returns the idiomatic Kotlin type expression.
    pub fn to_kotlin(&self) -> std::string::String {
        match self {
            Self::Int => "Int".to_owned(),
            Self::Long => "Long".to_owned(),
            Self::Float => "Float".to_owned(),
            Self::Double => "Double".to_owned(),
            Self::String => "String".to_owned(),
            Self::Bool => "Boolean".to_owned(),
            Self::Bytes => "ByteArray".to_owned(),
            Self::Void => "Unit".to_owned(),
            Self::Array(inner) => match inner.as_ref() {
                Self::Int => "IntArray".to_owned(),
                Self::Long => "LongArray".to_owned(),
                Self::Float => "FloatArray".to_owned(),
                Self::Double => "DoubleArray".to_owned(),
                Self::Bool => "BooleanArray".to_owned(),
                other => format!("Array<{}>", other.to_kotlin()),
            },
            Self::Object {
                native_name,
                nullable,
            } => {
                let kt_name = jvm_to_kotlin_type_name(native_name);
                if *nullable {
                    format!("{kt_name}?")
                } else {
                    kt_name
                }
            }
        }
    }

    /// Returns a Kotlin type expression honoring exact JVM native descriptors
    /// (such as `[C` -> `CharArray`, `[S` -> `ShortArray`, boxed `@Nullable Long` -> `Long?`).
    pub fn to_kotlin_with_native(
        &self,
        native_desc: &str,
        nullable: bool,
    ) -> std::string::String {
        let base = kotlin_type_from_jvm_desc(native_desc).unwrap_or_else(|| self.to_kotlin());
        let is_primitive_desc = matches!(
            native_desc,
            "B" | "C" | "D" | "F" | "I" | "J" | "S" | "Z" | "V"
        );
        if nullable && !is_primitive_desc && base != "Unit" && !base.ends_with('?') {
            format!("{base}?")
        } else {
            base
        }
    }

    /// Returns a strict ArkTS type expression (zero `any`, zero `unknown`).
    ///
    /// If `allowed_types` contains the unqualified symbol name (e.g. a type exported
    /// by the same HAR or a type parameter in scope), that symbol is emitted directly;
    /// otherwise external object types fall back cleanly to `Object`.
    pub fn to_strict_arkts(&self, allowed_types: &[std::string::String]) -> std::string::String {
        match self {
            Self::Int | Self::Long | Self::Float | Self::Double => "number".to_owned(),
            Self::String => "string".to_owned(),
            Self::Bool => "boolean".to_owned(),
            Self::Bytes => "Uint8Array".to_owned(),
            Self::Void => "void".to_owned(),
            Self::Array(inner) => {
                let inner_ts = inner.to_strict_arkts(allowed_types);
                if inner_ts.contains(" | ") {
                    format!("({inner_ts})[]")
                } else {
                    format!("{inner_ts}[]")
                }
            }
            Self::Object {
                native_name,
                nullable,
            } => {
                let resolved = resolve_strict_arkts_object_name(native_name, allowed_types, 0);
                if *nullable {
                    format!("{resolved} | undefined")
                } else {
                    resolved
                }
            }
        }
    }
}

/// Maps exact JVM array/primitive descriptors that collapse in OpenEasy types (e.g. `[C`, `[S`).
fn kotlin_type_from_jvm_desc(desc: &str) -> Option<std::string::String> {
    kotlin_type_from_jvm_desc_depth(desc, 0)
}

fn kotlin_type_from_jvm_desc_depth(desc: &str, depth: usize) -> Option<std::string::String> {
    if depth > 64 {
        return None;
    }
    if let Some(rest) = desc.strip_prefix('[') {
        match rest {
            "B" => Some("ByteArray".to_owned()),
            "C" => Some("CharArray".to_owned()),
            "S" => Some("ShortArray".to_owned()),
            "I" => Some("IntArray".to_owned()),
            "J" => Some("LongArray".to_owned()),
            "F" => Some("FloatArray".to_owned()),
            "D" => Some("DoubleArray".to_owned()),
            "Z" => Some("BooleanArray".to_owned()),
            _ => {
                let inner = kotlin_type_from_jvm_desc_depth(rest, depth + 1)?;
                Some(format!("Array<{inner}>"))
            }
        }
    } else if let Some(inner) = desc.strip_prefix('L').and_then(|s| s.strip_suffix(';')) {
        Some(jvm_to_kotlin_type_name(&inner.replace('/', ".")))
    } else {
        None
    }
}

/// Backtick-escapes a Kotlin hard keyword identifier (e.g. `object` -> `` `object` ``).
pub fn escape_kotlin_ident(name: &str) -> std::string::String {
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
        name.to_owned()
    }
}

/// Escapes any Kotlin hard keyword segments inside a dot-separated qualified name or package path.
pub fn escape_kotlin_qualified_name(name: &str) -> std::string::String {
    name.split('.')
        .map(escape_kotlin_ident)
        .collect::<Vec<_>>()
        .join(".")
}

/// Converts a JVM/dotted class name (possibly with `$` inner class separator) into Kotlin syntax.
pub fn jvm_to_kotlin_type_name(name: &str) -> std::string::String {
    match name {
        "java.lang.Object" => "Any".to_owned(),
        "java.lang.String" => "String".to_owned(),
        "java.lang.CharSequence" => "CharSequence".to_owned(),
        "java.lang.Throwable" => "Throwable".to_owned(),
        "java.lang.Exception" => "Exception".to_owned(),
        "java.lang.Number" => "Number".to_owned(),
        "java.lang.Integer" => "Int".to_owned(),
        "java.lang.Long" => "Long".to_owned(),
        "java.lang.Float" => "Float".to_owned(),
        "java.lang.Double" => "Double".to_owned(),
        "java.lang.Boolean" => "Boolean".to_owned(),
        "java.lang.Byte" => "Byte".to_owned(),
        "java.lang.Short" => "Short".to_owned(),
        "java.lang.Character" => "Char".to_owned(),
        "java.lang.Void" => "java.lang.Void".to_owned(),
        "kotlin.Unit" => "Unit".to_owned(),
        other => escape_kotlin_qualified_name(&other.replace('/', ".").replace('$', ".")),
    }
}

fn resolve_strict_arkts_object_name(
    native_name: &str,
    allowed_types: &[std::string::String],
    depth: usize,
) -> std::string::String {
    if depth > 16 {
        return "Object".to_owned();
    }
    let trimmed = native_name.trim();
    if trimmed.is_empty()
        || trimmed == "any"
        || trimmed == "unknown"
        || trimmed == "object"
        || trimmed == "Object"
    {
        return "Object".to_owned();
    }
    if matches!(trimmed, "Error" | "Date" | "RegExp" | "Uint8Array") {
        return trimmed.to_owned();
    }
    // Check base identifier (before generic arguments like `E列表<T>`)
    let base = trimmed.split('<').next().unwrap_or(trimmed).trim();
    if allowed_types.iter().any(|t| t == base) {
        if let (Some(idx), Some(end)) = (trimmed.find('<'), trimmed.rfind('>')) {
            if end > idx {
                let inner_raw = &trimmed[idx + 1..end];
                let args: Vec<std::string::String> = split_top_level_commas(inner_raw)
                    .into_iter()
                    .map(|arg| map_arkts_generic_arg(arg.trim(), allowed_types, depth + 1))
                    .collect();
                if !args.is_empty() {
                    return format!("{base}<{}>", args.join(", "));
                }
            }
        }
        return base.to_owned();
    }
    "Object".to_owned()
}

fn map_arkts_generic_arg(
    arg: &str,
    allowed_types: &[std::string::String],
    depth: usize,
) -> std::string::String {
    match arg {
        "string" | "number" | "boolean" | "void" | "Uint8Array" | "Object" | "Error" => {
            arg.to_owned()
        }
        _ => resolve_strict_arkts_object_name(arg, allowed_types, depth),
    }
}

/// Splits a comma-separated list while respecting nested `<...>`, `(...)`, `[...]`, `{...}`.
pub fn split_top_level_commas(input: &str) -> Vec<std::string::String> {
    let mut parts = Vec::new();
    let mut current = std::string::String::new();
    let mut angle: i32 = 0;
    let mut paren: i32 = 0;
    let mut bracket: i32 = 0;
    let mut brace: i32 = 0;
    let mut quote: Option<char> = None;
    let mut escaped = false;
    let mut prev_char = '\0';

    for ch in input.chars() {
        if let Some(q) = quote {
            current.push(ch);
            if escaped {
                escaped = false;
            } else if ch == '\\' {
                escaped = true;
            } else if ch == q {
                quote = None;
            }
            prev_char = ch;
            continue;
        }
        match ch {
            '\'' | '"' | '`' => {
                quote = Some(ch);
                current.push(ch);
            }
            '<' => {
                angle += 1;
                current.push(ch);
            }
            '>' => {
                // Ignore `=>` arrow token when tracking generic angle brackets.
                if prev_char != '=' && angle > 0 {
                    angle -= 1;
                }
                current.push(ch);
            }
            '(' => {
                paren += 1;
                current.push(ch);
            }
            ')' => {
                if paren > 0 {
                    paren -= 1;
                }
                current.push(ch);
            }
            '[' => {
                bracket += 1;
                current.push(ch);
            }
            ']' => {
                if bracket > 0 {
                    bracket -= 1;
                }
                current.push(ch);
            }
            '{' => {
                brace += 1;
                current.push(ch);
            }
            '}' => {
                if brace > 0 {
                    brace -= 1;
                }
                current.push(ch);
            }
            ',' if angle == 0 && paren == 0 && bracket == 0 && brace == 0 => {
                parts.push(current.trim().to_owned());
                current.clear();
            }
            _ => current.push(ch),
        }
        prev_char = ch;
    }

    let tail = current.trim();
    if !tail.is_empty() {
        parts.push(tail.to_owned());
    }
    parts
}

/// Kotlin invocation shape for an Android thin-wrapper method.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub enum KotlinCallKind {
    /// Standard Java/Kotlin static, constructor, or instance call.
    #[default]
    Normal,
    /// Method declared on a Kotlin `object` or `companion object` (invoked on the object type directly).
    ObjectMethod,
    /// Kotlin property getter (`target.<prop>` or `ClassName.<prop>`).
    KotlinPropertyGetter(std::string::String),
    /// Kotlin property setter (`target.<prop> = arg0`).
    KotlinPropertySetter(std::string::String),
    /// Top-level Kotlin file-facade function (`<package>.<kotlin_name>(...)`).
    TopLevelFunction {
        package: std::string::String,
        kotlin_name: std::string::String,
    },
    /// Top-level Kotlin file-facade extension function (`receiver.<alias>(...)`).
    TopLevelExtension {
        package: std::string::String,
        kotlin_name: std::string::String,
    },
    /// Top-level Kotlin file-facade property getter (`<package>.<kotlin_name>`).
    TopLevelPropertyGetter {
        package: std::string::String,
        kotlin_name: std::string::String,
    },
    /// Java `CharSequence.charAt(Int)` mapped to Kotlin `target[arg0].code`.
    CharSequenceCharAt,
    /// Java `CharSequence.length()` mapped to Kotlin `target.length`.
    CharSequenceLength,
    /// Java `Collection.size()` / `Map.size()` mapped to Kotlin `target.size`.
    CollectionSize,
}

/// Method parameter metadata.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BoundParam {
    pub name: std::string::String,
    pub param_type: BoundType,
    /// Original JVM field descriptor (e.g. `"B"`, `"Ljava/lang/String;"`) or ArkTS type text.
    pub native_type: std::string::String,
    pub optional: bool,
    pub nullable: bool,
    pub variadic: bool,
}

/// Exported method or constructor metadata.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BoundMethod {
    pub name: std::string::String,
    /// Optional flat OpenEasy alias (e.g. `MathUtils_clamp`) for direct `<alias>.<Class>_<method>` calls.
    pub openeasy_name: Option<std::string::String>,
    pub is_static: bool,
    pub is_constructor: bool,
    pub is_async: bool,
    pub type_params: Vec<std::string::String>,
    pub params: Vec<BoundParam>,
    pub return_type: BoundType,
    pub return_nullable: bool,
    pub native_return_type: std::string::String,
    pub native_signature: std::string::String,
    pub direct_call_path: std::string::String,
    pub call_kind: KotlinCallKind,
}

/// Exported class, interface, struct, enum, or function module metadata.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BoundClass {
    pub name: std::string::String,
    pub qualified_name: std::string::String,
    pub module_path: Option<std::string::String>,
    pub kind: ClassKind,
    pub super_class: Option<std::string::String>,
    pub interfaces: Vec<std::string::String>,
    pub is_abstract: bool,
    pub type_params: Vec<std::string::String>,
    pub methods: Vec<BoundMethod>,
}

/// Top-level binding package emitted as `.ebind.json`, thin wrapper, and `.e.d.txt`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BindingPackage {
    pub schema_version: std::string::String,
    pub name: std::string::String,
    pub package_name: std::string::String,
    /// Target Kotlin package (Android, e.g. `com.openeasy.mobile.bindings`) or ArkTS module specifier (HarmonyOS).
    pub binding_package: std::string::String,
    /// Emitted top-level thin-binding Kotlin object / ArkTS wrapper stem (e.g. `AndroidxMathThinBinding`).
    pub binding_object_name: std::string::String,
    pub version: Option<std::string::String>,
    pub platform: Platform,
    pub source_path: std::string::String,
    pub classes: Vec<BoundClass>,
}

impl BindingPackage {
    pub fn total_methods(&self) -> usize {
        self.classes.iter().map(|c| c.methods.len()).sum()
    }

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

/// Converts a raw library name or path stem into a clean `PascalCase` identifier.
pub fn to_pascal_case(raw: &str) -> std::string::String {
    let mut out = std::string::String::new();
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
        "Library".to_owned()
    } else if out.chars().next().is_some_and(|c| c.is_ascii_digit()) {
        format!("Lib{out}")
    } else {
        out
    }
}

/// Converts a raw library name into a clean lowercase snake_case file/package identifier.
pub fn to_snake_id(raw: &str) -> std::string::String {
    let mut out = std::string::String::new();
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
        "library".to_owned()
    } else if out.chars().next().is_some_and(|c| c.is_ascii_digit()) {
        format!("lib_{out}")
    } else {
        out
    }
}

/// Unified error type for `openeasy-bindgen`.
#[derive(Debug)]
pub struct BindgenError {
    pub message: std::string::String,
}

impl BindgenError {
    pub fn new(msg: impl Into<std::string::String>) -> Self {
        Self {
            message: msg.into(),
        }
    }
}

impl fmt::Display for BindgenError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.message)
    }
}

impl std::error::Error for BindgenError {}

impl From<std::io::Error> for BindgenError {
    fn from(err: std::io::Error) -> Self {
        Self::new(err.to_string())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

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
