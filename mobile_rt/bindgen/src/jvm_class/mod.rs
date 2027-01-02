//! Pure-Rust JVM `.class` bytecode metadata parser (`0xCAFEBABE`, JVMS Chapter 4)
//! and full JVM method descriptor parser. Zero external dependencies.

mod annotations;
mod descriptor;
mod kotlin_meta;

#[cfg(test)]
pub(crate) mod test_helpers;
#[cfg(test)]
mod tests;

pub use descriptor::{decode_modified_utf8, parse_method_descriptor};

use annotations::{
    parse_class_annotations, parse_method_annotations, parse_parameter_nullability,
};
use crate::model::{BindgenError, BoundType};

pub(crate) const CLASS_MAGIC: u32 = 0xCAFE_BABE;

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
pub(super) enum CpEntry {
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

pub(super) struct ByteCursor<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> ByteCursor<'a> {
    pub(super) fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    pub(super) fn remaining(&self) -> usize {
        self.data.len().saturating_sub(self.pos)
    }

    pub(super) fn read_u8(&mut self) -> Result<u8, BindgenError> {
        if self.pos >= self.data.len() {
            return Err(BindgenError::new("unexpected EOF reading u8 in .class"));
        }
        let v = self.data[self.pos];
        self.pos += 1;
        Ok(v)
    }

    pub(super) fn read_u16(&mut self) -> Result<u16, BindgenError> {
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

    pub(super) fn read_u32(&mut self) -> Result<u32, BindgenError> {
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

    pub(super) fn read_bytes(&mut self, len: usize) -> Result<&'a [u8], BindgenError> {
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

    pub(super) fn skip(&mut self, len: usize) -> Result<(), BindgenError> {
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

pub(super) fn resolve_utf8(pool: &[CpEntry], index: u16) -> Result<&str, BindgenError> {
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
