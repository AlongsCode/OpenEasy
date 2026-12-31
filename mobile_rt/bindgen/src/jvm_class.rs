//! Pure-Rust JVM `.class` bytecode metadata parser (`0xCAFEBABE`, JVMS Chapter 4)
//! and full JVM method descriptor parser. Zero external dependencies.

use crate::model::{BindgenError, BoundType};

const CLASS_MAGIC: u32 = 0xCAFE_BABE;
const MAX_ARRAY_DESCRIPTOR_DEPTH: usize = 64;
const MAX_PROTO_FIELDS: usize = 65_536;
const MAX_KOTLIN_META_BYTES: usize = 4 * 1024 * 1024;
const MAX_KOTLIN_STRINGS: usize = 16_384;

// Class access flags (JVMS §4.1)
pub const ACC_PUBLIC: u16 = 0x0001;
pub const ACC_STATIC: u16 = 0x0008;
pub const ACC_FINAL: u16 = 0x0010;
pub const ACC_SUPER: u16 = 0x0020;
pub const ACC_INTERFACE: u16 = 0x0200;
pub const ACC_ABSTRACT: u16 = 0x0400;
pub const ACC_SYNTHETIC: u16 = 0x1000;
pub const ACC_ANNOTATION: u16 = 0x2000;
pub const ACC_ENUM: u16 = 0x4000;
pub const ACC_MODULE: u16 = 0x8000;

// Method access flags (JVMS §4.6)
pub const METHOD_ACC_PUBLIC: u16 = 0x0001;
pub const METHOD_ACC_STATIC: u16 = 0x0008;
pub const METHOD_ACC_BRIDGE: u16 = 0x0040;
pub const METHOD_ACC_VARARGS: u16 = 0x0080;
pub const METHOD_ACC_SYNTHETIC: u16 = 0x1000;

#[derive(Debug, Clone)]
enum CpEntry {
    Empty,
    Utf8(String),
    Integer(i32),
    Class(u16),
    Other,
}

/// Decoded Kotlin constructor metadata from `@kotlin.Metadata` (`ProtoBuf.Constructor`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct KotlinCtorMeta {
    pub is_public: bool,
    pub param_count: usize,
}

/// Decoded Kotlin function metadata from `@kotlin.Metadata` (`ProtoBuf.Function`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct KotlinFuncMeta {
    pub kotlin_name: String,
    pub jvm_name: Option<String>,
    pub jvm_desc: Option<String>,
    pub is_public: bool,
    pub is_extension: bool,
    pub has_type_params: bool,
}

/// Decoded Kotlin property metadata from `@kotlin.Metadata` (`ProtoBuf.Property`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct KotlinPropMeta {
    pub kotlin_name: String,
    pub getter_jvm_name: Option<String>,
    pub setter_jvm_name: Option<String>,
    pub getter_public: bool,
    pub setter_public: bool,
    pub is_extension: bool,
}

/// Decoded `@kotlin.Metadata` summary for a JVM `.class` compiled from Kotlin.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct KotlinClassMeta {
    /// Metadata kind: 1=Class, 2=FileFacade, 3=SyntheticClass, 4=MultiFileFacade, 5=MultiFilePart.
    pub kind: i32,
    pub is_public: bool,
    pub is_object: bool,
    pub is_companion: bool,
    pub is_annotation_class: bool,
    pub has_type_params: bool,
    pub constructors: Vec<KotlinCtorMeta>,
    pub functions: Vec<KotlinFuncMeta>,
    pub properties: Vec<KotlinPropMeta>,
}

/// Parsed JVM method header from a `.class` file.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct JvmMethod {
    pub access_flags: u16,
    pub name: String,
    pub descriptor: String,
    pub signature: Option<String>,
    pub param_names: Vec<Option<String>>,
    pub param_nullable: Vec<bool>,
    pub return_nullable: bool,
    pub is_synthetic_attr: bool,
    pub is_restricted: bool,
    pub is_jvm_synthetic: bool,
    pub is_hidden_deprecated: bool,
}

impl JvmMethod {
    pub fn is_public(&self) -> bool {
        (self.access_flags & METHOD_ACC_PUBLIC) != 0
    }

    pub fn is_static(&self) -> bool {
        (self.access_flags & METHOD_ACC_STATIC) != 0
    }

    pub fn is_bridge(&self) -> bool {
        (self.access_flags & METHOD_ACC_BRIDGE) != 0
    }

    pub fn is_synthetic(&self) -> bool {
        (self.access_flags & METHOD_ACC_SYNTHETIC) != 0
            || self.is_synthetic_attr
            || self.is_jvm_synthetic
    }

    pub fn is_varargs(&self) -> bool {
        (self.access_flags & METHOD_ACC_VARARGS) != 0
    }

    pub fn has_generic_signature(&self) -> bool {
        self.signature
            .as_deref()
            .is_some_and(signature_has_generics)
    }
}

/// Parsed JVM class metadata from a `.class` file.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct JvmClass {
    pub minor_version: u16,
    pub major_version: u16,
    pub access_flags: u16,
    /// JVM internal name with `/` separators (e.g. `androidx/activity/ComponentActivity`).
    pub this_class: String,
    pub super_class: Option<String>,
    pub interfaces: Vec<String>,
    pub signature: Option<String>,
    pub inner_access_flags: Option<u16>,
    pub is_local_or_anonymous_inner: bool,
    pub non_public_inner_classes: Vec<String>,
    pub methods: Vec<JvmMethod>,
    pub is_synthetic_attr: bool,
    pub is_restricted: bool,
    pub is_hidden_deprecated: bool,
    pub kotlin_meta: Option<KotlinClassMeta>,
}

impl JvmClass {
    pub fn is_public(&self) -> bool {
        (self.access_flags & ACC_PUBLIC) != 0
    }

    pub fn is_interface(&self) -> bool {
        (self.access_flags & ACC_INTERFACE) != 0
    }

    pub fn is_abstract(&self) -> bool {
        (self.access_flags & ACC_ABSTRACT) != 0
    }

    pub fn is_enum(&self) -> bool {
        (self.access_flags & ACC_ENUM) != 0
    }

    pub fn is_annotation(&self) -> bool {
        (self.access_flags & ACC_ANNOTATION) != 0
    }

    pub fn is_synthetic(&self) -> bool {
        (self.access_flags & ACC_SYNTHETIC) != 0 || self.is_synthetic_attr
    }

    pub fn is_module(&self) -> bool {
        (self.access_flags & ACC_MODULE) != 0
    }

    pub fn has_type_parameters(&self) -> bool {
        self.signature
            .as_deref()
            .is_some_and(|s| s.starts_with('<'))
            || self
                .kotlin_meta
                .as_ref()
                .is_some_and(|m| m.has_type_params)
    }

    /// True if this class is an inner class declared non-public (private / protected / package-private)
    /// or anonymous/local in its JVM `InnerClasses` attribute.
    pub fn is_inaccessible_inner(&self) -> bool {
        if self.is_local_or_anonymous_inner {
            return true;
        }
        if let Some(flags) = self.inner_access_flags {
            if (flags & ACC_PUBLIC) == 0 {
                return true;
            }
        }
        false
    }

    /// True if this is a non-static Java inner class (requires an outer instance for construction).
    pub fn is_non_static_inner_class(&self) -> bool {
        if self.is_interface() || self.is_enum() {
            return false;
        }
        if let Some(flags) = self.inner_access_flags {
            return (flags & ACC_STATIC) == 0;
        }
        false
    }
}

/// Parsed JVM method descriptor with both canonical OpenEasy types and exact JVM field descriptors.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedDescriptor {
    pub params: Vec<(BoundType, String)>,
    pub return_type: BoundType,
    pub native_return: String,
}

struct ByteCursor<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> ByteCursor<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    fn remaining(&self) -> usize {
        self.data.len().saturating_sub(self.pos)
    }

    fn read_u8(&mut self) -> Result<u8, BindgenError> {
        if self.pos >= self.data.len() {
            return Err(BindgenError::new("unexpected EOF reading u8 in .class"));
        }
        let v = self.data[self.pos];
        self.pos += 1;
        Ok(v)
    }

    fn read_u16(&mut self) -> Result<u16, BindgenError> {
        let end = self
            .pos
            .checked_add(2)
            .ok_or_else(|| BindgenError::new("offset overflow reading u16 in .class"))?;
        if end > self.data.len() {
            return Err(BindgenError::new("unexpected EOF reading u16 in .class"));
        }
        let v = u16::from_be_bytes([self.data[self.pos], self.data[self.pos + 1]]);
        self.pos = end;
        Ok(v)
    }

    fn read_u32(&mut self) -> Result<u32, BindgenError> {
        let end = self
            .pos
            .checked_add(4)
            .ok_or_else(|| BindgenError::new("offset overflow reading u32 in .class"))?;
        if end > self.data.len() {
            return Err(BindgenError::new("unexpected EOF reading u32 in .class"));
        }
        let v = u32::from_be_bytes([
            self.data[self.pos],
            self.data[self.pos + 1],
            self.data[self.pos + 2],
            self.data[self.pos + 3],
        ]);
        self.pos = end;
        Ok(v)
    }

    fn read_bytes(&mut self, len: usize) -> Result<&'a [u8], BindgenError> {
        let end = self
            .pos
            .checked_add(len)
            .ok_or_else(|| BindgenError::new("offset overflow reading byte slice in .class"))?;
        if end > self.data.len() {
            return Err(BindgenError::new(
                "unexpected EOF reading byte slice in .class",
            ));
        }
        let slice = &self.data[self.pos..end];
        self.pos = end;
        Ok(slice)
    }

    fn skip(&mut self, len: usize) -> Result<(), BindgenError> {
        let _ = self.read_bytes(len)?;
        Ok(())
    }
}

/// Parses a JVM `.class` file byte slice into structured class & method metadata.
pub fn parse_class(bytes: &[u8]) -> Result<JvmClass, BindgenError> {
    let mut cur = ByteCursor::new(bytes);
    let magic = cur.read_u32()?;
    if magic != CLASS_MAGIC {
        return Err(BindgenError::new(format!(
            "invalid JVM class magic: expected 0xCAFEBABE, got 0x{magic:08X}"
        )));
    }

    let minor_version = cur.read_u16()?;
    let major_version = cur.read_u16()?;
    let cp_count = cur.read_u16()? as usize;
    if cp_count == 0 {
        return Err(BindgenError::new("JVM constant pool count cannot be 0"));
    }

    // Build constant pool incrementally so truncated headers claiming huge cp_count do not OOM.
    let mut pool = Vec::with_capacity(cp_count.min(cur.remaining().saturating_add(1)).min(4096));
    pool.push(CpEntry::Empty);
    let mut idx = 1usize;
    while idx < cp_count {
        let tag = cur.read_u8()?;
        let entry = match tag {
            1 => {
                let len = cur.read_u16()? as usize;
                let raw = cur.read_bytes(len)?;
                CpEntry::Utf8(decode_modified_utf8(raw))
            }
            3 => {
                // CONSTANT_Integer (4 bytes)
                CpEntry::Integer(cur.read_u32()? as i32)
            }
            4 => {
                // CONSTANT_Float (4 bytes)
                cur.skip(4)?;
                CpEntry::Other
            }
            5 | 6 => {
                // CONSTANT_Long / CONSTANT_Double (8 bytes, occupies 2 slots per JVMS §4.4.5)
                if idx + 1 >= cp_count {
                    return Err(BindgenError::new(format!(
                        "2-slot JVM constant pool entry at slot {idx} exceeds cp_count {cp_count}"
                    )));
                }
                cur.skip(8)?;
                pool.push(CpEntry::Other);
                pool.push(CpEntry::Empty);
                idx += 2;
                continue;
            }
            7 => CpEntry::Class(cur.read_u16()?),
            8 | 16 | 19 | 20 => {
                // CONSTANT_String / MethodType / Module / Package (2 bytes)
                cur.skip(2)?;
                CpEntry::Other
            }
            9 | 10 | 11 | 12 | 17 | 18 => {
                // Fieldref / Methodref / InterfaceMethodref / NameAndType / Dynamic / InvokeDynamic (4 bytes)
                cur.skip(4)?;
                CpEntry::Other
            }
            15 => {
                // CONSTANT_MethodHandle (1-byte reference_kind + 2-byte reference_index)
                cur.skip(3)?;
                CpEntry::Other
            }
            other => {
                return Err(BindgenError::new(format!(
                    "unknown JVM constant pool tag {other} at slot {idx}"
                )));
            }
        };
        pool.push(entry);
        idx += 1;
    }

    let access_flags = cur.read_u16()?;
    let this_class_idx = cur.read_u16()?;
    let super_class_idx = cur.read_u16()?;

    let this_class = resolve_class_name(&pool, this_class_idx)?;
    let super_class = if super_class_idx == 0 {
        None
    } else {
        Some(resolve_class_name(&pool, super_class_idx)?)
    };

    let interfaces_count = cur.read_u16()? as usize;
    let mut interfaces = Vec::with_capacity(interfaces_count.min(cur.remaining() / 2).min(1024));
    for _ in 0..interfaces_count {
        let iface_idx = cur.read_u16()?;
        interfaces.push(resolve_class_name(&pool, iface_idx)?);
    }

    // Skip fields (each field: 6 bytes header + attributes)
    let fields_count = cur.read_u16()? as usize;
    for _ in 0..fields_count {
        cur.skip(6)?;
        let attr_count = cur.read_u16()? as usize;
        skip_attributes(&mut cur, attr_count)?;
    }

    // Parse methods
    let methods_count = cur.read_u16()? as usize;
    let mut methods = Vec::with_capacity(methods_count.min(cur.remaining() / 8).min(1024));
    for _ in 0..methods_count {
        let m_flags = cur.read_u16()?;
        let name_idx = cur.read_u16()?;
        let desc_idx = cur.read_u16()?;
        let attr_count = cur.read_u16()? as usize;

        let name = resolve_utf8(&pool, name_idx)?.to_owned();
        let descriptor = resolve_utf8(&pool, desc_idx)?.to_owned();
        let mut signature = None;
        let mut param_names = Vec::new();
        let mut param_nullable = Vec::new();
        let mut return_nullable = false;
        let mut is_synthetic_attr = false;
        let mut is_restricted = false;
        let mut is_jvm_synthetic = false;
        let mut is_hidden_deprecated = false;

        for _ in 0..attr_count {
            let attr_name_idx = cur.read_u16()?;
            let attr_len = usize::try_from(cur.read_u32()?)
                .map_err(|_| BindgenError::new("JVM method attribute length overflow"))?;
            let attr_bytes = cur.read_bytes(attr_len)?;
            let attr_name = resolve_utf8(&pool, attr_name_idx).unwrap_or("");
            match attr_name {
                "MethodParameters" => {
                    param_names = parse_method_parameters(&pool, attr_bytes);
                }
                "Signature" => {
                    if attr_bytes.len() >= 2 {
                        let sig_idx = u16::from_be_bytes([attr_bytes[0], attr_bytes[1]]);
                        if let Ok(sig) = resolve_utf8(&pool, sig_idx) {
                            signature = Some(sig.to_owned());
                        }
                    }
                }
                "Synthetic" => {
                    is_synthetic_attr = true;
                }
                "RuntimeVisibleAnnotations" | "RuntimeInvisibleAnnotations" => {
                    let info = parse_method_annotations(&pool, attr_bytes);
                    return_nullable |= info.is_nullable;
                    is_restricted |= info.is_restricted;
                    is_jvm_synthetic |= info.is_jvm_synthetic;
                    is_hidden_deprecated |= info.is_hidden_deprecated;
                }
                "RuntimeVisibleParameterAnnotations" | "RuntimeInvisibleParameterAnnotations" => {
                    let flags = parse_parameter_nullability(&pool, attr_bytes);
                    if param_nullable.len() < flags.len() {
                        param_nullable.resize(flags.len(), false);
                    }
                    for (idx, flag) in flags.into_iter().enumerate() {
                        param_nullable[idx] |= flag;
                    }
                }
                _ => {}
            }
        }

        methods.push(JvmMethod {
            access_flags: m_flags,
            name,
            descriptor,
            signature,
            param_names,
            param_nullable,
            return_nullable,
            is_synthetic_attr,
            is_restricted,
            is_jvm_synthetic,
            is_hidden_deprecated,
        });
    }

    // Class attributes
    let mut signature = None;
    let mut inner_access_flags = None;
    let mut is_local_or_anonymous_inner = false;
    let mut non_public_inner_classes = Vec::new();
    let mut is_synthetic_attr = false;
    let mut is_restricted = false;
    let mut is_hidden_deprecated = false;
    let mut kotlin_meta = None;

    if cur.remaining() >= 2 {
        let class_attr_count = cur.read_u16()? as usize;
        for _ in 0..class_attr_count {
            let attr_name_idx = cur.read_u16()?;
            let attr_len = usize::try_from(cur.read_u32()?)
                .map_err(|_| BindgenError::new("JVM class attribute length overflow"))?;
            let attr_bytes = cur.read_bytes(attr_len)?;
            let attr_name = resolve_utf8(&pool, attr_name_idx).unwrap_or("");
            match attr_name {
                "Synthetic" => {
                    is_synthetic_attr = true;
                }
                "Signature" => {
                    if attr_bytes.len() >= 2 {
                        let sig_idx = u16::from_be_bytes([attr_bytes[0], attr_bytes[1]]);
                        if let Ok(sig) = resolve_utf8(&pool, sig_idx) {
                            signature = Some(sig.to_owned());
                        }
                    }
                }
                "InnerClasses" => {
                    parse_inner_classes(
                        &pool,
                        attr_bytes,
                        &this_class,
                        &mut inner_access_flags,
                        &mut is_local_or_anonymous_inner,
                        &mut non_public_inner_classes,
                    );
                }
                "RuntimeVisibleAnnotations" | "RuntimeInvisibleAnnotations" => {
                    let info = parse_class_annotations(&pool, attr_bytes);
                    is_restricted |= info.is_restricted;
                    is_hidden_deprecated |= info.is_hidden_deprecated;
                    if info.kotlin_meta.is_some() {
                        kotlin_meta = info.kotlin_meta;
                    }
                }
                _ => {}
            }
        }
    }

    Ok(JvmClass {
        minor_version,
        major_version,
        access_flags,
        this_class,
        super_class,
        interfaces,
        signature,
        inner_access_flags,
        is_local_or_anonymous_inner,
        non_public_inner_classes,
        methods,
        is_synthetic_attr,
        is_restricted,
        is_hidden_deprecated,
        kotlin_meta,
    })
}

/// Returns true if a JVM method `Signature` attribute uses generic type parameters,
/// parameterized type arguments (`<...>`), or type variables (`T...;`).
pub fn signature_has_generics(sig: &str) -> bool {
    if sig.starts_with('<') {
        return true;
    }
    let bytes = sig.as_bytes();
    let Some(open) = bytes.iter().position(|&b| b == b'(') else {
        return false;
    };
    // Strip trailing throws clauses (`^...`) when inspecting params & return type.
    let end = bytes[open..]
        .iter()
        .position(|&b| b == b'^')
        .map_or(bytes.len(), |rel| open + rel);
    let body = &sig[open..end];
    if body.contains('<') {
        return true;
    }
    // Walk top-level descriptor tokens inside `(...)ret` to check for type variables (`TName;`).
    let mut i = 1usize;
    let b = body.as_bytes();
    while i < b.len() {
        match b[i] {
            b')' | b'[' | b'B' | b'C' | b'D' | b'F' | b'I' | b'J' | b'S' | b'Z' | b'V' => {
                i += 1;
            }
            b'L' => {
                i += 1;
                while i < b.len() && b[i] != b';' {
                    if b[i] == b'<' {
                        return true;
                    }
                    i += 1;
                }
                i = (i + 1).min(b.len());
            }
            b'T' => return true,
            _ => i += 1,
        }
    }
    false
}

fn parse_inner_classes(
    pool: &[CpEntry],
    bytes: &[u8],
    this_class: &str,
    inner_access_flags: &mut Option<u16>,
    is_local_or_anonymous: &mut bool,
    non_public_inners: &mut Vec<String>,
) {
    if bytes.len() < 2 {
        return;
    }
    let count = u16::from_be_bytes([bytes[0], bytes[1]]) as usize;
    let mut pos = 2usize;
    for _ in 0..count {
        if pos.checked_add(8).map_or(true, |end| end > bytes.len()) {
            break;
        }
        let inner_idx = u16::from_be_bytes([bytes[pos], bytes[pos + 1]]);
        let outer_idx = u16::from_be_bytes([bytes[pos + 2], bytes[pos + 3]]);
        let inner_name_idx = u16::from_be_bytes([bytes[pos + 4], bytes[pos + 5]]);
        let flags = u16::from_be_bytes([bytes[pos + 6], bytes[pos + 7]]);
        pos += 8;

        if let Ok(inner_name) = resolve_class_name(pool, inner_idx) {
            if (flags & ACC_PUBLIC) == 0 || inner_name_idx == 0 || outer_idx == 0 {
                non_public_inners.push(inner_name.clone());
            }
            if inner_name == this_class {
                *inner_access_flags = Some(flags);
                if inner_name_idx == 0 || outer_idx == 0 {
                    *is_local_or_anonymous = true;
                }
            }
        }
    }
}

#[derive(Default)]
struct MethodAnnotInfo {
    is_nullable: bool,
    is_restricted: bool,
    is_jvm_synthetic: bool,
    is_hidden_deprecated: bool,
}

#[derive(Default)]
struct ClassAnnotInfo {
    is_restricted: bool,
    is_hidden_deprecated: bool,
    kotlin_meta: Option<KotlinClassMeta>,
}

#[derive(Debug, Clone)]
enum AnnotValue {
    Int(i32),
    Str(String),
    Enum(String, String),
    Array(Vec<AnnotValue>),
    Other,
}

fn is_nullable_annotation_desc(desc: &str) -> bool {
    matches!(
        desc,
        "Landroidx/annotation/Nullable;"
            | "Landroid/annotation/Nullable;"
            | "Lorg/jetbrains/annotations/Nullable;"
            | "Ljavax/annotation/Nullable;"
            | "Lorg/jspecify/annotations/Nullable;"
            | "Landroid/support/annotation/Nullable;"
            | "Lorg/checkerframework/checker/nullness/qual/Nullable;"
            | "Ledu/umd/cs/findbugs/annotations/Nullable;"
    )
}

fn is_restricted_annotation_desc(desc: &str) -> bool {
    desc == "Landroidx/annotation/RestrictTo;"
}

fn is_hidden_kotlin_deprecated(pairs: &[(String, AnnotValue)]) -> bool {
    for (key, val) in pairs {
        if key == "level" {
            if let AnnotValue::Enum(type_desc, const_name) = val {
                if (type_desc.is_empty() || type_desc == "Lkotlin/DeprecationLevel;")
                    && (const_name == "HIDDEN" || const_name == "ERROR")
                {
                    return true;
                }
            }
        }
    }
    false
}

fn parse_method_annotations(pool: &[CpEntry], bytes: &[u8]) -> MethodAnnotInfo {
    let mut info = MethodAnnotInfo::default();
    let mut cur = ByteCursor::new(bytes);
    let Ok(count) = cur.read_u16() else {
        return info;
    };
    for _ in 0..count {
        let Ok((desc, pairs)) = read_annotation(pool, &mut cur) else {
            break;
        };
        if is_nullable_annotation_desc(&desc) {
            info.is_nullable = true;
        } else if is_restricted_annotation_desc(&desc) {
            info.is_restricted = true;
        } else if desc == "Lkotlin/jvm/JvmSynthetic;" {
            info.is_jvm_synthetic = true;
        } else if desc == "Lkotlin/Deprecated;" && is_hidden_kotlin_deprecated(&pairs) {
            info.is_hidden_deprecated = true;
        }
    }
    info
}

fn parse_class_annotations(pool: &[CpEntry], bytes: &[u8]) -> ClassAnnotInfo {
    let mut info = ClassAnnotInfo::default();
    let mut cur = ByteCursor::new(bytes);
    let Ok(count) = cur.read_u16() else {
        return info;
    };
    for _ in 0..count {
        let Ok((desc, pairs)) = read_annotation(pool, &mut cur) else {
            break;
        };
        if is_restricted_annotation_desc(&desc) {
            info.is_restricted = true;
        } else if desc == "Lkotlin/Deprecated;" && is_hidden_kotlin_deprecated(&pairs) {
            info.is_hidden_deprecated = true;
        } else if desc == "Lkotlin/Metadata;" {
            info.kotlin_meta = decode_kotlin_metadata(&pairs);
        }
    }
    info
}

fn parse_parameter_nullability(pool: &[CpEntry], bytes: &[u8]) -> Vec<bool> {
    let mut cur = ByteCursor::new(bytes);
    let Ok(param_count) = cur.read_u8() else {
        return Vec::new();
    };
    let mut out = vec![false; param_count as usize];
    for slot in &mut out {
        let Ok(annot_count) = cur.read_u16() else {
            break;
        };
        for _ in 0..annot_count {
            let Ok((desc, _)) = read_annotation(pool, &mut cur) else {
                return out;
            };
            if is_nullable_annotation_desc(&desc) {
                *slot = true;
            }
        }
    }
    out
}

fn read_annotation(
    pool: &[CpEntry],
    cur: &mut ByteCursor<'_>,
) -> Result<(String, Vec<(String, AnnotValue)>), BindgenError> {
    read_annotation_depth(pool, cur, 0)
}

fn read_annotation_depth(
    pool: &[CpEntry],
    cur: &mut ByteCursor<'_>,
    depth: usize,
) -> Result<(String, Vec<(String, AnnotValue)>), BindgenError> {
    if depth > 16 {
        return Err(BindgenError::new("annotation nesting limit exceeded"));
    }
    let type_idx = cur.read_u16()?;
    let pair_count = cur.read_u16()? as usize;
    let desc = resolve_utf8(pool, type_idx)?.to_owned();
    let mut pairs = Vec::with_capacity(pair_count.min(cur.remaining() / 3).min(256));
    for _ in 0..pair_count {
        let name_idx = cur.read_u16()?;
        let key = resolve_utf8(pool, name_idx).unwrap_or("").to_owned();
        let val = read_element_value(pool, cur, depth + 1)?;
        pairs.push((key, val));
    }
    Ok((desc, pairs))
}

fn read_element_value(
    pool: &[CpEntry],
    cur: &mut ByteCursor<'_>,
    depth: usize,
) -> Result<AnnotValue, BindgenError> {
    if depth > 16 {
        return Err(BindgenError::new("annotation nesting limit exceeded"));
    }
    let tag = cur.read_u8()?;
    match tag {
        b'B' | b'C' | b'I' | b'S' | b'Z' => {
            let idx = cur.read_u16()?;
            match pool.get(idx as usize) {
                Some(CpEntry::Integer(v)) => Ok(AnnotValue::Int(*v)),
                _ => Ok(AnnotValue::Other),
            }
        }
        b'D' | b'F' | b'J' => {
            let _ = cur.read_u16()?;
            Ok(AnnotValue::Other)
        }
        b's' => {
            let idx = cur.read_u16()?;
            Ok(resolve_utf8(pool, idx)
                .map(|s| AnnotValue::Str(s.to_owned()))
                .unwrap_or(AnnotValue::Other))
        }
        b'e' => {
            let type_idx = cur.read_u16()?;
            let const_idx = cur.read_u16()?;
            let tn = resolve_utf8(pool, type_idx).unwrap_or("").to_owned();
            let cn = resolve_utf8(pool, const_idx).unwrap_or("").to_owned();
            Ok(AnnotValue::Enum(tn, cn))
        }
        b'c' => {
            let _ = cur.read_u16()?;
            Ok(AnnotValue::Other)
        }
        b'@' => {
            let _ = read_annotation_depth(pool, cur, depth + 1)?;
            Ok(AnnotValue::Other)
        }
        b'[' => {
            let count = cur.read_u16()? as usize;
            let mut items = Vec::with_capacity(count.min(cur.remaining()).min(256));
            for _ in 0..count {
                items.push(read_element_value(pool, cur, depth + 1)?);
            }
            Ok(AnnotValue::Array(items))
        }
        other => Err(BindgenError::new(format!(
            "unknown annotation element_value tag 0x{other:02X}"
        ))),
    }
}

// ============================================================================
// Pure-Std `@kotlin.Metadata` Decoder (BitEncoding + Minimal ProtoBuf Reader)
// ============================================================================

fn decode_kotlin_metadata(pairs: &[(String, AnnotValue)]) -> Option<KotlinClassMeta> {
    let mut kind: i32 = 1;
    let mut d1: Vec<String> = Vec::new();
    let mut d2: Vec<String> = Vec::new();

    for (key, val) in pairs {
        match (key.as_str(), val) {
            ("k", AnnotValue::Int(v)) => kind = *v,
            ("d1", AnnotValue::Array(items)) => {
                for item in items {
                    if let AnnotValue::Str(s) = item {
                        d1.push(s.clone());
                    }
                }
            }
            ("d2", AnnotValue::Array(items)) => {
                for item in items {
                    if let AnnotValue::Str(s) = item {
                        d2.push(s.clone());
                    }
                }
            }
            _ => {}
        }
    }

    // Synthetic classes (k=3) and multi-file class parts (k=5) are non-public implementation details.
    if kind == 3 || kind == 5 {
        return Some(KotlinClassMeta {
            kind,
            is_public: false,
            is_object: false,
            is_companion: false,
            is_annotation_class: false,
            has_type_params: false,
            constructors: Vec::new(),
            functions: Vec::new(),
            properties: Vec::new(),
        });
    }

    let raw = kotlin_bit_decode(&d1);
    if raw.is_empty() {
        return Some(KotlinClassMeta {
            kind,
            is_public: kind == 1 || kind == 2 || kind == 4,
            is_object: false,
            is_companion: false,
            is_annotation_class: false,
            has_type_params: false,
            constructors: Vec::new(),
            functions: Vec::new(),
            properties: Vec::new(),
        });
    }

    let (st_len, st_start) = read_proto_varint(&raw, 0)?;
    let st_len_usize = usize::try_from(st_len).ok()?;
    let st_end = st_start.checked_add(st_len_usize)?;
    if st_end > raw.len() {
        return None;
    }
    let strings = decode_kotlin_string_table(&raw[st_start..st_end], &d2);
    let msg = &raw[st_end..];

    match kind {
        1 => Some(parse_kotlin_class_proto(msg, &strings)),
        2 => Some(parse_kotlin_package_proto(msg, &strings)),
        _ => Some(KotlinClassMeta {
            kind,
            is_public: kind == 4,
            is_object: false,
            is_companion: false,
            is_annotation_class: false,
            has_type_params: false,
            constructors: Vec::new(),
            functions: Vec::new(),
            properties: Vec::new(),
        }),
    }
}

/// Decodes Kotlin `BitEncoding.decodeBytes` (7-bit packed into UTF-16 code units).
fn kotlin_bit_decode(strings: &[String]) -> Vec<u8> {
    if strings.is_empty() {
        return Vec::new();
    }
    // Rare 8-bit encoding mode starts with U+0000 marker.
    if let Some(rest0) = strings[0].strip_prefix('\0') {
        let mut out = Vec::new();
        for ch in rest0.chars() {
            if out.len() >= MAX_KOTLIN_META_BYTES {
                return out;
            }
            out.push((ch as u32 & 0xFF) as u8);
        }
        for s in &strings[1..] {
            for ch in s.chars() {
                if out.len() >= MAX_KOTLIN_META_BYTES {
                    return out;
                }
                out.push((ch as u32 & 0xFF) as u8);
            }
        }
        return out;
    }

    let mut data: Vec<u8> = Vec::new();
    let max_units = MAX_KOTLIN_META_BYTES.saturating_mul(8) / 7 + 8;
    for s in strings {
        for unit in s.encode_utf16() {
            if data.len() >= max_units {
                break;
            }
            data.push((unit.wrapping_sub(1) & 0x7F) as u8);
        }
        if data.len() >= max_units {
            break;
        }
    }
    let res_len = (data.len().saturating_mul(7) / 8).min(MAX_KOTLIN_META_BYTES);
    let mut out = Vec::with_capacity(res_len);
    let mut bit: u32 = 0;
    let mut byte_idx: usize = 0;
    for _ in 0..res_len {
        if byte_idx + 1 >= data.len() {
            break;
        }
        let low = data[byte_idx] >> bit;
        byte_idx += 1;
        let mask = ((1u16 << (bit + 1)) - 1) as u8;
        let high = (data[byte_idx] & mask) << (7 - bit);
        out.push(low | high);
        if bit == 6 {
            byte_idx += 1;
            bit = 0;
        } else {
            bit += 1;
        }
    }
    out
}

enum ProtoField<'a> {
    Varint(u64),
    Bytes(&'a [u8]),
}

fn read_proto_varint(buf: &[u8], mut pos: usize) -> Option<(u64, usize)> {
    let mut val: u64 = 0;
    let mut shift: u32 = 0;
    while pos < buf.len() && shift < 64 {
        let b = buf[pos];
        pos += 1;
        val |= ((b & 0x7F) as u64) << shift;
        if (b & 0x80) == 0 {
            return Some((val, pos));
        }
        shift += 7;
    }
    None
}

fn parse_proto_fields(buf: &[u8]) -> Vec<(u32, ProtoField<'_>)> {
    let mut out = Vec::new();
    let mut pos = 0usize;
    while pos < buf.len() && out.len() < MAX_PROTO_FIELDS {
        let Some((tag, next_pos)) = read_proto_varint(buf, pos) else {
            break;
        };
        pos = next_pos;
        let field_num = (tag >> 3) as u32;
        let wire = (tag & 0x7) as u8;
        match wire {
            0 => {
                let Some((v, np)) = read_proto_varint(buf, pos) else {
                    break;
                };
                pos = np;
                out.push((field_num, ProtoField::Varint(v)));
            }
            2 => {
                let Some((len, np)) = read_proto_varint(buf, pos) else {
                    break;
                };
                let Ok(len_usize) = usize::try_from(len) else {
                    break;
                };
                let end = match np.checked_add(len_usize) {
                    Some(e) if e <= buf.len() => e,
                    _ => break,
                };
                out.push((field_num, ProtoField::Bytes(&buf[np..end])));
                pos = end;
            }
            1 => {
                let Some(end) = pos.checked_add(8).filter(|&e| e <= buf.len()) else {
                    break;
                };
                pos = end;
            }
            5 => {
                let Some(end) = pos.checked_add(4).filter(|&e| e <= buf.len()) else {
                    break;
                };
                pos = end;
            }
            _ => break,
        }
    }
    out
}

fn decode_kotlin_string_table(st_bytes: &[u8], d2: &[String]) -> Vec<String> {
    let mut strings = Vec::new();
    let mut d2_idx = 0usize;
    for (field, val) in parse_proto_fields(st_bytes) {
        if strings.len() >= MAX_KOTLIN_STRINGS {
            break;
        }
        if field == 1 {
            if let ProtoField::Bytes(rec) = val {
                let mut range = 1usize;
                let mut explicit_str: Option<String> = None;
                for (rf, rv) in parse_proto_fields(rec) {
                    match (rf, rv) {
                        (1, ProtoField::Varint(v)) => {
                            range = usize::try_from(v).unwrap_or(usize::MAX).min(4096);
                        }
                        (6, ProtoField::Bytes(b)) => {
                            explicit_str = Some(String::from_utf8_lossy(b).into_owned());
                        }
                        _ => {}
                    }
                }
                let allowed = MAX_KOTLIN_STRINGS.saturating_sub(strings.len());
                for _ in 0..range.min(allowed) {
                    if let Some(ref s) = explicit_str {
                        strings.push(s.clone());
                    } else if let Some(s) = d2.get(d2_idx) {
                        strings.push(s.clone());
                    } else {
                        strings.push(String::new());
                    }
                    d2_idx += 1;
                }
            }
        }
    }
    if strings.is_empty() {
        d2.to_vec()
    } else {
        strings
    }
}

fn parse_kotlin_class_proto(msg: &[u8], strings: &[String]) -> KotlinClassMeta {
    // ProtoBuf.Class.flags default = 6 (vis=3 PUBLIC, mod=0 FINAL, kind=0 CLASS)
    let mut flags: u64 = 6;
    let mut has_type_params = false;
    let mut constructors = Vec::new();
    let mut functions = Vec::new();
    let mut properties = Vec::new();

    for (field, val) in parse_proto_fields(msg) {
        match (field, val) {
            (1, ProtoField::Varint(v)) => flags = v,
            (5, ProtoField::Bytes(_)) => has_type_params = true,
            (8, ProtoField::Bytes(b)) => constructors.push(parse_kotlin_ctor_proto(b)),
            (9, ProtoField::Bytes(b)) => {
                if let Some(f) = parse_kotlin_func_proto(b, strings) {
                    functions.push(f);
                }
            }
            (10, ProtoField::Bytes(b)) => {
                if let Some(p) = parse_kotlin_prop_proto(b, strings) {
                    properties.push(p);
                }
            }
            _ => {}
        }
    }

    let vis = (flags >> 1) & 0x7;
    let class_kind = (flags >> 6) & 0x7;
    KotlinClassMeta {
        kind: 1,
        is_public: vis == 3,
        is_object: class_kind == 5 || class_kind == 6,
        is_companion: class_kind == 6,
        is_annotation_class: class_kind == 4,
        has_type_params,
        constructors,
        functions,
        properties,
    }
}

fn parse_kotlin_package_proto(msg: &[u8], strings: &[String]) -> KotlinClassMeta {
    let mut functions = Vec::new();
    let mut properties = Vec::new();

    for (field, val) in parse_proto_fields(msg) {
        match (field, val) {
            (3, ProtoField::Bytes(b)) => {
                if let Some(f) = parse_kotlin_func_proto(b, strings) {
                    functions.push(f);
                }
            }
            (4, ProtoField::Bytes(b)) => {
                if let Some(p) = parse_kotlin_prop_proto(b, strings) {
                    properties.push(p);
                }
            }
            _ => {}
        }
    }

    KotlinClassMeta {
        kind: 2,
        is_public: true,
        is_object: false,
        is_companion: false,
        is_annotation_class: false,
        has_type_params: false,
        constructors: Vec::new(),
        functions,
        properties,
    }
}

fn parse_kotlin_ctor_proto(buf: &[u8]) -> KotlinCtorMeta {
    // ProtoBuf.Constructor.flags default = 6 (vis=3 PUBLIC)
    let mut flags: u64 = 6;
    let mut param_count = 0usize;
    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (1, ProtoField::Varint(v)) => flags = v,
            (2, ProtoField::Bytes(_)) => param_count += 1,
            _ => {}
        }
    }
    KotlinCtorMeta {
        is_public: ((flags >> 1) & 0x7) == 3,
        param_count,
    }
}

fn parse_kotlin_func_proto(buf: &[u8], strings: &[String]) -> Option<KotlinFuncMeta> {
    // ProtoBuf.Function: f2=name, f4=type_parameter, f5/f11=receiver, f9=flags(default 6), f100=JvmMethodSignature
    let mut flags: u64 = 6;
    let mut name_idx: Option<usize> = None;
    let mut is_extension = false;
    let mut has_type_params = false;
    let mut jvm_name = None;
    let mut jvm_desc = None;

    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (2, ProtoField::Varint(v)) => name_idx = usize::try_from(v).ok(),
            (4, ProtoField::Bytes(_)) => has_type_params = true,
            (5, ProtoField::Bytes(_)) | (11, ProtoField::Varint(_)) => is_extension = true,
            (9, ProtoField::Varint(v)) => flags = v,
            (100, ProtoField::Bytes(sig_bytes)) => {
                let (jn, jd) = parse_jvm_method_sig(sig_bytes, strings);
                jvm_name = jn;
                jvm_desc = jd;
            }
            _ => {}
        }
    }

    let kotlin_name = strings.get(name_idx?)?.clone();
    Some(KotlinFuncMeta {
        kotlin_name,
        jvm_name,
        jvm_desc,
        is_public: ((flags >> 1) & 0x7) == 3,
        is_extension,
        has_type_params,
    })
}

fn parse_kotlin_prop_proto(buf: &[u8], strings: &[String]) -> Option<KotlinPropMeta> {
    // ProtoBuf.Property: f2=name, f5/f12=receiver, f7=getter_flags, f8=setter_flags, f11=flags(default 518), f100=JvmPropertySignature
    let mut flags: u64 = 518;
    let mut getter_flags: Option<u64> = None;
    let mut setter_flags: Option<u64> = None;
    let mut name_idx: Option<usize> = None;
    let mut is_extension = false;
    let mut getter_jvm_name = None;
    let mut setter_jvm_name = None;

    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (2, ProtoField::Varint(v)) => name_idx = usize::try_from(v).ok(),
            (5, ProtoField::Bytes(_)) | (12, ProtoField::Varint(_)) => is_extension = true,
            (7, ProtoField::Varint(v)) => getter_flags = Some(v),
            (8, ProtoField::Varint(v)) => setter_flags = Some(v),
            (11, ProtoField::Varint(v)) => flags = v,
            (100, ProtoField::Bytes(prop_sig)) => {
                for (pf, pv) in parse_proto_fields(prop_sig) {
                    match (pf, pv) {
                        (3, ProtoField::Bytes(g)) => {
                            let (gn, _) = parse_jvm_method_sig(g, strings);
                            getter_jvm_name = gn;
                        }
                        (4, ProtoField::Bytes(s)) => {
                            let (sn, _) = parse_jvm_method_sig(s, strings);
                            setter_jvm_name = sn;
                        }
                        _ => {}
                    }
                }
            }
            _ => {}
        }
    }

    let kotlin_name = strings.get(name_idx?)?.clone();
    let prop_public = ((flags >> 1) & 0x7) == 3;
    let is_var = ((flags >> 10) & 1) != 0;
    let getter_public = prop_public
        && getter_flags.map_or(true, |gf| ((gf >> 1) & 0x7) == 3);
    let setter_public = is_var
        && prop_public
        && setter_flags.map_or(true, |sf| ((sf >> 1) & 0x7) == 3);

    Some(KotlinPropMeta {
        kotlin_name,
        getter_jvm_name,
        setter_jvm_name,
        getter_public,
        setter_public,
        is_extension,
    })
}

fn parse_jvm_method_sig(buf: &[u8], strings: &[String]) -> (Option<String>, Option<String>) {
    let mut name = None;
    let mut desc = None;
    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (1, ProtoField::Varint(v)) => {
                name = usize::try_from(v).ok().and_then(|i| strings.get(i).cloned());
            }
            (2, ProtoField::Varint(v)) => {
                desc = usize::try_from(v).ok().and_then(|i| strings.get(i).cloned());
            }
            _ => {}
        }
    }
    (name, desc)
}

fn skip_attributes(cur: &mut ByteCursor<'_>, count: usize) -> Result<(), BindgenError> {
    for _ in 0..count {
        let _name_idx = cur.read_u16()?;
        let len = usize::try_from(cur.read_u32()?)
            .map_err(|_| BindgenError::new("JVM attribute length overflow"))?;
        cur.skip(len)?;
    }
    Ok(())
}

fn parse_method_parameters(pool: &[CpEntry], bytes: &[u8]) -> Vec<Option<String>> {
    if bytes.is_empty() {
        return Vec::new();
    }
    let count = bytes[0] as usize;
    let mut out = Vec::with_capacity(count);
    let mut pos = 1usize;
    for _ in 0..count {
        if pos + 4 > bytes.len() {
            break;
        }
        let name_idx = u16::from_be_bytes([bytes[pos], bytes[pos + 1]]);
        let _access = u16::from_be_bytes([bytes[pos + 2], bytes[pos + 3]]);
        pos += 4;
        if name_idx == 0 {
            out.push(None);
        } else {
            out.push(resolve_utf8(pool, name_idx).ok().map(str::to_owned));
        }
    }
    out
}

fn resolve_utf8(pool: &[CpEntry], index: u16) -> Result<&str, BindgenError> {
    match pool.get(index as usize) {
        Some(CpEntry::Utf8(s)) => Ok(s.as_str()),
        _ => Err(BindgenError::new(format!(
            "constant pool index {index} is not CONSTANT_Utf8"
        ))),
    }
}

fn resolve_class_name(pool: &[CpEntry], index: u16) -> Result<String, BindgenError> {
    match pool.get(index as usize) {
        Some(CpEntry::Class(name_idx)) => Ok(resolve_utf8(pool, *name_idx)?.to_owned()),
        _ => Err(BindgenError::new(format!(
            "constant pool index {index} is not CONSTANT_Class"
        ))),
    }
}

/// Decodes JVM Modified UTF-8 (JVMS §4.4.7) into a Rust `String`.
///
/// Properly handles two-byte null (`0xC0 0x80` -> `U+0000`) and CESU-8 6-byte
/// surrogate pairs (`0xED 0xA0..0xAF ... 0xED 0xB0..0xBF ...`).
pub fn decode_modified_utf8(bytes: &[u8]) -> String {
    // Fast path: valid standard UTF-8 with no overlong null or surrogate sequences.
    if let Ok(s) = std::str::from_utf8(bytes) {
        return s.to_owned();
    }

    let mut units: Vec<u16> = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        let b0 = bytes[i];
        if b0 < 0x80 {
            units.push(b0 as u16);
            i += 1;
        } else if (b0 & 0xE0) == 0xC0 && i + 1 < bytes.len() && (bytes[i + 1] & 0xC0) == 0x80 {
            let b1 = bytes[i + 1];
            let code = (((b0 & 0x1F) as u16) << 6) | ((b1 & 0x3F) as u16);
            units.push(code);
            i += 2;
        } else if (b0 & 0xF0) == 0xE0
            && i + 2 < bytes.len()
            && (bytes[i + 1] & 0xC0) == 0x80
            && (bytes[i + 2] & 0xC0) == 0x80
        {
            let b1 = bytes[i + 1];
            let b2 = bytes[i + 2];
            let code = (((b0 & 0x0F) as u16) << 12)
                | (((b1 & 0x3F) as u16) << 6)
                | ((b2 & 0x3F) as u16);
            units.push(code);
            i += 3;
        } else {
            units.push(0xFFFD);
            i += 1;
        }
    }
    String::from_utf16_lossy(&units)
}

/// Parses a full JVM method descriptor such as `(Ljava/lang/String;[BI)Z`.
pub fn parse_method_descriptor(desc: &str) -> Result<ParsedDescriptor, BindgenError> {
    let bytes = desc.as_bytes();
    if bytes.first() != Some(&b'(') {
        return Err(BindgenError::new(format!(
            "JVM method descriptor must start with '(': '{desc}'"
        )));
    }
    let mut pos = 1usize;
    let mut params = Vec::new();
    while pos < bytes.len() && bytes[pos] != b')' {
        let start = pos;
        let ty = parse_field_type(desc, &mut pos, 0)?;
        let raw = desc[start..pos].to_owned();
        params.push((ty, raw));
    }
    if pos >= bytes.len() || bytes[pos] != b')' {
        return Err(BindgenError::new(format!(
            "JVM method descriptor missing ')': '{desc}'"
        )));
    }
    pos += 1;
    let ret_start = pos;
    let return_type = if bytes.get(pos) == Some(&b'V') {
        pos += 1;
        BoundType::Void
    } else {
        parse_field_type(desc, &mut pos, 0)?
    };
    if pos != bytes.len() {
        return Err(BindgenError::new(format!(
            "trailing characters in JVM method descriptor: '{desc}'"
        )));
    }
    let native_return = desc[ret_start..pos].to_owned();
    Ok(ParsedDescriptor {
        params,
        return_type,
        native_return,
    })
}

fn parse_field_type(desc: &str, pos: &mut usize, depth: usize) -> Result<BoundType, BindgenError> {
    if depth > MAX_ARRAY_DESCRIPTOR_DEPTH {
        return Err(BindgenError::new(format!(
            "JVM array descriptor nesting exceeds limit ({MAX_ARRAY_DESCRIPTOR_DEPTH}): '{desc}'"
        )));
    }
    let bytes = desc.as_bytes();
    let ch = *bytes.get(*pos).ok_or_else(|| {
        BindgenError::new(format!("unexpected end of JVM field descriptor: '{desc}'"))
    })?;
    *pos += 1;
    match ch {
        b'B' | b'C' | b'I' | b'S' => Ok(BoundType::Int),
        b'J' => Ok(BoundType::Long),
        b'F' => Ok(BoundType::Float),
        b'D' => Ok(BoundType::Double),
        b'Z' => Ok(BoundType::Bool),
        b'[' => {
            if bytes.get(*pos) == Some(&b'B') {
                *pos += 1;
                Ok(BoundType::Bytes)
            } else {
                let elem = parse_field_type(desc, pos, depth + 1)?;
                Ok(BoundType::Array(Box::new(elem)))
            }
        }
        b'L' => {
            let start = *pos;
            while *pos < bytes.len() && bytes[*pos] != b';' {
                *pos += 1;
            }
            if *pos >= bytes.len() {
                return Err(BindgenError::new(format!(
                    "unterminated object descriptor in '{desc}'"
                )));
            }
            let internal = &desc[start..*pos];
            if internal.is_empty()
                || internal
                    .bytes()
                    .any(|b| matches!(b, b'(' | b')' | b'[' | b' ' | b'\t' | b'\r' | b'\n'))
            {
                return Err(BindgenError::new(format!(
                    "invalid class name '{internal}' in JVM descriptor '{desc}'"
                )));
            }
            *pos += 1; // consume ';'
            if internal == "java/lang/String" {
                Ok(BoundType::String)
            } else {
                Ok(BoundType::Object {
                    native_name: internal.replace('/', "."),
                    nullable: false,
                })
            }
        }
        other => Err(BindgenError::new(format!(
            "invalid JVM descriptor character '{}' in '{desc}'",
            other as char
        ))),
    }
}

#[cfg(test)]
pub(crate) mod test_helpers {
    use super::*;

    /// Builder for constructing synthetic valid JVM `.class` bytecode buffers in unit tests.
    pub struct SyntheticClassBuilder {
        pool: Vec<Vec<u8>>,
        pool_slots: u16,
        access_flags: u16,
        this_class: u16,
        super_class: u16,
        interfaces: Vec<u16>,
        methods: Vec<(u16, u16, u16, Vec<(u16, Vec<u8>)>)>,
    }

    impl SyntheticClassBuilder {
        pub fn new(access_flags: u16) -> Self {
            Self {
                pool: Vec::new(),
                pool_slots: 1,
                access_flags,
                this_class: 0,
                super_class: 0,
                interfaces: Vec::new(),
                methods: Vec::new(),
            }
        }

        pub fn add_utf8(&mut self, s: &str) -> u16 {
            self.add_utf8_raw(s.as_bytes())
        }

        pub fn add_utf8_raw(&mut self, bytes: &[u8]) -> u16 {
            let idx = self.pool_slots;
            let mut entry = Vec::with_capacity(3 + bytes.len());
            entry.push(1u8);
            entry.extend_from_slice(&(bytes.len() as u16).to_be_bytes());
            entry.extend_from_slice(bytes);
            self.pool.push(entry);
            self.pool_slots += 1;
            idx
        }

        pub fn add_class(&mut self, internal_name: &str) -> u16 {
            let name_idx = self.add_utf8(internal_name);
            let idx = self.pool_slots;
            let mut entry = vec![7u8];
            entry.extend_from_slice(&name_idx.to_be_bytes());
            self.pool.push(entry);
            self.pool_slots += 1;
            idx
        }

        pub fn add_long(&mut self, v: i64) -> u16 {
            let idx = self.pool_slots;
            let mut entry = vec![5u8];
            entry.extend_from_slice(&v.to_be_bytes());
            self.pool.push(entry);
            self.pool_slots += 2; // 2-slot entry
            idx
        }

        pub fn add_double(&mut self, v: f64) -> u16 {
            let idx = self.pool_slots;
            let mut entry = vec![6u8];
            entry.extend_from_slice(&v.to_be_bytes());
            self.pool.push(entry);
            self.pool_slots += 2; // 2-slot entry
            idx
        }

        pub fn add_integer(&mut self, v: i32) -> u16 {
            let idx = self.pool_slots;
            let mut entry = vec![3u8];
            entry.extend_from_slice(&v.to_be_bytes());
            self.pool.push(entry);
            self.pool_slots += 1;
            idx
        }

        pub fn add_name_and_type(&mut self, name: &str, desc: &str) -> u16 {
            let n = self.add_utf8(name);
            let d = self.add_utf8(desc);
            let idx = self.pool_slots;
            let mut entry = vec![12u8];
            entry.extend_from_slice(&n.to_be_bytes());
            entry.extend_from_slice(&d.to_be_bytes());
            self.pool.push(entry);
            self.pool_slots += 1;
            idx
        }

        pub fn add_invoke_dynamic(&mut self, bsm: u16, nat: u16) -> u16 {
            let idx = self.pool_slots;
            let mut entry = vec![18u8];
            entry.extend_from_slice(&bsm.to_be_bytes());
            entry.extend_from_slice(&nat.to_be_bytes());
            self.pool.push(entry);
            self.pool_slots += 1;
            idx
        }

        pub fn set_this_class(&mut self, internal_name: &str) {
            self.this_class = self.add_class(internal_name);
        }

        pub fn set_super_class(&mut self, internal_name: &str) {
            self.super_class = self.add_class(internal_name);
        }

        pub fn add_interface(&mut self, internal_name: &str) {
            let idx = self.add_class(internal_name);
            self.interfaces.push(idx);
        }

        pub fn add_method(
            &mut self,
            flags: u16,
            name: &str,
            descriptor: &str,
            param_names: &[&str],
        ) {
            let n_idx = self.add_utf8(name);
            let d_idx = self.add_utf8(descriptor);
            let mut attrs = Vec::new();
            if !param_names.is_empty() {
                let attr_name_idx = self.add_utf8("MethodParameters");
                let mut payload = vec![param_names.len() as u8];
                for p in param_names {
                    let p_idx = self.add_utf8(p);
                    payload.extend_from_slice(&p_idx.to_be_bytes());
                    payload.extend_from_slice(&0u16.to_be_bytes());
                }
                attrs.push((attr_name_idx, payload));
            }
            self.methods.push((flags, n_idx, d_idx, attrs));
        }

        pub fn build(self) -> Vec<u8> {
            let mut out = Vec::new();
            out.extend_from_slice(&CLASS_MAGIC.to_be_bytes());
            out.extend_from_slice(&0u16.to_be_bytes()); // minor
            out.extend_from_slice(&61u16.to_be_bytes()); // major (Java 17)
            out.extend_from_slice(&self.pool_slots.to_be_bytes());
            for entry in &self.pool {
                out.extend_from_slice(entry);
            }
            out.extend_from_slice(&self.access_flags.to_be_bytes());
            out.extend_from_slice(&self.this_class.to_be_bytes());
            out.extend_from_slice(&self.super_class.to_be_bytes());
            out.extend_from_slice(&(self.interfaces.len() as u16).to_be_bytes());
            for iface in &self.interfaces {
                out.extend_from_slice(&iface.to_be_bytes());
            }
            out.extend_from_slice(&0u16.to_be_bytes()); // fields_count = 0
            out.extend_from_slice(&(self.methods.len() as u16).to_be_bytes());
            for (flags, n_idx, d_idx, attrs) in &self.methods {
                out.extend_from_slice(&flags.to_be_bytes());
                out.extend_from_slice(&n_idx.to_be_bytes());
                out.extend_from_slice(&d_idx.to_be_bytes());
                out.extend_from_slice(&(attrs.len() as u16).to_be_bytes());
                for (attr_name_idx, payload) in attrs {
                    out.extend_from_slice(&attr_name_idx.to_be_bytes());
                    out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
                    out.extend_from_slice(payload);
                }
            }
            out.extend_from_slice(&0u16.to_be_bytes()); // class attributes_count = 0
            out
        }
    }
}

#[cfg(test)]
mod tests {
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
}
