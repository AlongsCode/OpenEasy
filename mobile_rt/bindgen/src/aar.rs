//! Android `.aar` binding extractor.
//!
//! Reads `AndroidManifest.xml` and nested `classes.jar` purely in memory using `zip_reader`
//! and `jvm_class`, filtering out synthetic/resource classes to produce a clean `BindingPackage`.

use std::collections::HashSet;
use std::fs;
use std::path::Path;

use crate::jvm_class::{parse_class, parse_method_descriptor, JvmClass, KotlinClassMeta};
use crate::model::{
    to_pascal_case, to_snake_id, BindgenError, BindingPackage, BoundClass, BoundMethod, BoundParam,
    BoundType, ClassKind, KotlinCallKind, Platform,
};
use crate::zip_reader::ZipArchive;

/// Default Kotlin package for generated Android thin-binding wrappers.
pub const DEFAULT_ANDROID_BINDING_PACKAGE: &str = "com.openeasy.mobile.bindings";

/// Options controlling AAR class extraction and filtering.
#[derive(Debug, Clone, Default)]
pub struct AarOptions {
    pub name_override: Option<String>,
    pub package_filter: Option<String>,
    pub binding_package: Option<String>,
    pub max_classes: Option<usize>,
}

/// Parses an `.aar` file on disk into a `BindingPackage`.
pub fn parse_aar_file(path: &Path, options: &AarOptions) -> Result<BindingPackage, BindgenError> {
    let bytes = fs::read(path).map_err(|e| {
        BindgenError::new(format!("failed to read AAR '{}': {e}", path.display()))
    })?;
    let source_label = path.to_string_lossy().replace('\\', "/");
    parse_aar_bytes(&bytes, &source_label, options)
}

/// Parses an `.aar` archive from an in-memory byte slice.
pub fn parse_aar_bytes(
    bytes: &[u8],
    source_label: &str,
    options: &AarOptions,
) -> Result<BindingPackage, BindgenError> {
    let aar_zip = ZipArchive::from_bytes(bytes)?;

    let (mut package_name, version) = match aar_zip.read_entry_by_name("AndroidManifest.xml")? {
        Some(manifest_bytes) => parse_android_manifest(&manifest_bytes),
        None => (None, None),
    };

    let classes_jar_bytes = aar_zip
        .read_entry_by_name("classes.jar")?
        .ok_or_else(|| BindgenError::new("AAR archive does not contain 'classes.jar'"))?;
    let jar_zip = ZipArchive::from_bytes(&classes_jar_bytes)?;

    let mut class_entries: Vec<_> = jar_zip
        .entries()
        .iter()
        .filter(|e| e.name.ends_with(".class"))
        .collect();
    class_entries.sort_by(|a, b| a.name.cmp(&b.name));

    // Pass 1: parse `.class` metadata and collect all non-public / internal / synthetic /
    // restricted / generic classes inside the archive so no wrapper signature ever references them.
    let mut parsed_classes: Vec<(String, JvmClass)> = Vec::new();
    let mut inaccessible_internal: HashSet<String> = HashSet::new();

    for entry in class_entries {
        if entry.name.starts_with("META-INF/") {
            continue;
        }
        let stem = entry.name.trim_end_matches(".class");
        let simple = stem.rsplit('/').next().unwrap_or(stem);
        if simple == "module-info" || simple == "package-info" {
            continue;
        }
        let class_bytes = jar_zip.read_entry(entry)?;
        let Ok(jvm_cls) = parse_class(&class_bytes) else {
            continue;
        };
        for inner in &jvm_cls.non_public_inner_classes {
            inaccessible_internal.insert(inner.clone());
        }
        if is_class_inaccessible(&jvm_cls) || !should_inspect_class_entry(&entry.name) {
            inaccessible_internal.insert(jvm_cls.this_class.clone());
        }
        parsed_classes.push((entry.name.clone(), jvm_cls));
    }

    // Propagate inaccessibility to nested classes whose enclosing outer class is inaccessible.
    for (_, jvm_cls) in &parsed_classes {
        if has_inaccessible_enclosing(&jvm_cls.this_class, &inaccessible_internal) {
            inaccessible_internal.insert(jvm_cls.this_class.clone());
        }
    }

    // Pass 2: convert clean public classes and safe directly-callable methods.
    let mut classes = Vec::new();
    for (entry_name, jvm_cls) in &parsed_classes {
        if !should_inspect_class_entry(entry_name) {
            continue;
        }
        if inaccessible_internal.contains(&jvm_cls.this_class) {
            continue;
        }
        if let Some(bound) = convert_jvm_class(
            jvm_cls,
            options.package_filter.as_deref(),
            &inaccessible_internal,
        ) {
            classes.push(bound);
        }
    }

    classes.sort_by(|a, b| a.qualified_name.cmp(&b.qualified_name));
    if let Some(limit) = options.max_classes {
        classes.truncate(limit);
    }

    // Populate consistent flat `openEasyName` aliases (`<ClassObj>_<method>`) matching `emit.rs`.
    assign_android_openeasy_names(&mut classes);

    if package_name.is_none() {
        package_name = infer_package_from_classes(&classes);
    }
    let resolved_pkg = package_name.unwrap_or_else(|| "unknown.android.library".to_owned());

    let alias = options
        .name_override
        .as_deref()
        .map(to_snake_id)
        .unwrap_or_else(|| derive_aar_alias(source_label, &resolved_pkg));

    let binding_package = options
        .binding_package
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or(DEFAULT_ANDROID_BINDING_PACKAGE)
        .to_owned();
    let binding_object_name = format!("{}ThinBinding", to_pascal_case(&alias));

    Ok(BindingPackage {
        schema_version: "1.0".to_owned(),
        name: alias,
        package_name: resolved_pkg,
        binding_package,
        binding_object_name,
        version,
        platform: Platform::Android,
        source_path: source_label.to_owned(),
        classes,
    })
}

/// Parses `package="..."` and optional `android:versionName="..."` from text `AndroidManifest.xml`.
pub fn parse_android_manifest(bytes: &[u8]) -> (Option<String>, Option<String>) {
    let raw = String::from_utf8_lossy(bytes);
    let text = raw.strip_prefix('\u{feff}').unwrap_or(&raw);
    let cleaned = strip_xml_comments(text);

    // Find `<manifest ...>` start tag.
    let Some(start) = cleaned.find("<manifest") else {
        return (None, None);
    };
    let rest = &cleaned[start + "<manifest".len()..];
    let Some(end) = rest.find('>') else {
        return (None, None);
    };
    let attrs = &rest[..end];

    let package = extract_xml_attr(attrs, "package");
    let version = extract_xml_attr(attrs, "android:versionName");
    (package, version)
}

fn strip_xml_comments(input: &str) -> String {
    let mut out = String::with_capacity(input.len());
    let mut rest = input;
    while let Some(start) = rest.find("<!--") {
        out.push_str(&rest[..start]);
        if let Some(end) = rest[start + 4..].find("-->") {
            rest = &rest[start + 4 + end + 3..];
        } else {
            return out;
        }
    }
    out.push_str(rest);
    out
}

fn extract_xml_attr(tag_attrs: &str, attr_name: &str) -> Option<String> {
    let bytes = tag_attrs.as_bytes();
    let name_bytes = attr_name.as_bytes();
    let mut i = 0;
    while i + name_bytes.len() < bytes.len() {
        if &bytes[i..i + name_bytes.len()] == name_bytes {
            // Ensure attribute name starts on a boundary (whitespace or start of attrs).
            let valid_start = i == 0 || bytes[i - 1].is_ascii_whitespace();
            if valid_start {
                let mut j = i + name_bytes.len();
                while j < bytes.len() && bytes[j].is_ascii_whitespace() {
                    j += 1;
                }
                if bytes.get(j) == Some(&b'=') {
                    j += 1;
                    while j < bytes.len() && bytes[j].is_ascii_whitespace() {
                        j += 1;
                    }
                    if let Some(&quote) = bytes.get(j) {
                        if quote == b'"' || quote == b'\'' {
                            j += 1;
                            let val_start = j;
                            while j < bytes.len() && bytes[j] != quote {
                                j += 1;
                            }
                            if j < bytes.len() {
                                return Some(tag_attrs[val_start..j].trim().to_owned());
                            }
                        }
                    }
                }
            }
        }
        i += 1;
    }
    None
}

/// Fast path filter on `.class` entry names inside `classes.jar`.
fn should_inspect_class_entry(entry_name: &str) -> bool {
    if entry_name.starts_with("META-INF/") {
        return false;
    }
    let stem = entry_name.trim_end_matches(".class");
    let simple = stem.rsplit('/').next().unwrap_or(stem);
    if simple == "module-info"
        || simple == "package-info"
        || simple == "BuildConfig"
        || simple == "R"
        || simple.starts_with("R$")
    {
        return false;
    }

    if let Some((outer, inner_chain)) = simple.split_once('$') {
        // Filter Kotlin top-level file facade synthetic/lambda nested classes (`*Kt$...`).
        if outer.ends_with("Kt") {
            return false;
        }
        for seg in inner_chain.split('$') {
            if seg.is_empty()
                || seg.as_bytes()[0].is_ascii_digit()
                || seg == "DefaultImpls"
                || seg == "WhenMappings"
                || seg == "EntriesMappings"
                || seg == "inlined"
                || seg.starts_with("sam")
                || seg.starts_with("ExternalSynthetic")
                || seg.starts_with("Lambda")
            {
                return false;
            }
        }
    }
    true
}

fn is_class_inaccessible(cls: &JvmClass) -> bool {
    if !cls.is_public()
        || cls.is_synthetic()
        || cls.is_annotation()
        || cls.is_module()
        || cls.is_inaccessible_inner()
        || cls.is_non_static_inner_class()
        || cls.is_restricted
        || cls.is_hidden_deprecated
        || cls.has_type_parameters()
    {
        return true;
    }
    if let Some(ref meta) = cls.kotlin_meta {
        if !meta.is_public || meta.is_annotation_class {
            return true;
        }
    }
    false
}

fn has_inaccessible_enclosing(internal_name: &str, inaccessible: &HashSet<String>) -> bool {
    let mut cur = internal_name;
    while let Some((outer, _)) = cur.rsplit_once('$') {
        if inaccessible.contains(outer) {
            return true;
        }
        cur = outer;
    }
    false
}

fn convert_jvm_class(
    cls: &JvmClass,
    package_filter: Option<&str>,
    inaccessible_internal: &HashSet<String>,
) -> Option<BoundClass> {
    if is_class_inaccessible(cls) {
        return None;
    }

    let qualified_name = cls.this_class.replace('/', ".").replace('$', ".");
    if let Some(prefix) = package_filter {
        if !qualified_name.starts_with(prefix) {
            return None;
        }
    }

    let simple_name = cls
        .this_class
        .rsplit('/')
        .next()
        .unwrap_or(&cls.this_class)
        .replace('$', ".");

    let pkg_prefix = cls
        .this_class
        .rsplit_once('/')
        .map(|(p, _)| p.replace('/', "."))
        .unwrap_or_default();

    let kind = if cls.is_interface() {
        ClassKind::Interface
    } else if cls.is_enum() {
        ClassKind::Enum
    } else {
        ClassKind::Class
    };

    let kotlin_meta = cls.kotlin_meta.as_ref();
    let is_kotlin_file_facade = kotlin_meta.is_some_and(|m| m.kind == 2);
    let is_kotlin_object = kotlin_meta.is_some_and(|m| m.kind == 1 && m.is_object);

    let can_construct = !cls.is_abstract()
        && !cls.is_interface()
        && !cls.is_enum()
        && !is_kotlin_file_facade
        && !is_kotlin_object;

    let is_char_sequence_family = cls.interfaces.iter().any(|i| {
        matches!(
            i.as_str(),
            "java/lang/CharSequence"
                | "android/text/Spanned"
                | "android/text/Spannable"
                | "android/text/Editable"
        )
    });
    let is_collection_family = cls.interfaces.iter().any(|i| {
        matches!(
            i.as_str(),
            "java/util/Collection" | "java/util/List" | "java/util/Set" | "java/util/Map"
        )
    });

    let mut methods = Vec::new();
    for m in &cls.methods {
        if !m.is_public()
            || m.is_synthetic()
            || m.is_bridge()
            || m.is_restricted
            || m.is_hidden_deprecated
        {
            continue;
        }
        if m.name == "<clinit>" {
            continue;
        }
        let is_constructor = m.name == "<init>";
        if is_constructor && !can_construct {
            continue;
        }
        // Filter Kotlin internal/mangled methods (`foo$module`, `copy$default`, `-deprecated_...`).
        if !is_constructor && (m.name.contains('$') || m.name.starts_with('-')) {
            continue;
        }
        // Filter methods with generic signatures (parameterized types `<...>` or type variables)
        // because erased raw types do not compile in Kotlin.
        if m.has_generic_signature() {
            continue;
        }

        let Ok(parsed_desc) = parse_method_descriptor(&m.descriptor) else {
            continue;
        };

        // Ensure every parameter & return type is publicly accessible and non-generic in Kotlin.
        if !descriptor_types_kotlin_safe(&parsed_desc, inaccessible_internal) {
            continue;
        }

        let param_count = parsed_desc.params.len();

        // Resolve Kotlin visibility, property accessors, object methods, and file-facade calls.
        let mut is_static = m.is_static();
        let mut call_kind = KotlinCallKind::Normal;

        if let Some(meta) = kotlin_meta {
            match resolve_kotlin_method_call(
                meta,
                &m.name,
                is_constructor,
                param_count,
                &parsed_desc.return_type,
                &pkg_prefix,
            ) {
                KotlinMethodResolution::Skip => continue,
                KotlinMethodResolution::Emit {
                    kind: resolved_kind,
                    force_static,
                } => {
                    call_kind = resolved_kind;
                    if force_static {
                        is_static = true;
                    }
                }
            }
        } else if !is_constructor && !is_static {
            if is_char_sequence_family && m.name == "charAt" && m.descriptor == "(I)C" {
                call_kind = KotlinCallKind::CharSequenceCharAt;
            } else if is_char_sequence_family && m.name == "length" && m.descriptor == "()I" {
                call_kind = KotlinCallKind::CharSequenceLength;
            } else if is_collection_family && m.name == "size" && m.descriptor == "()I" {
                call_kind = KotlinCallKind::CollectionSize;
            }
        }

        let is_object_equals = !is_static
            && !is_constructor
            && m.name == "equals"
            && m.descriptor == "(Ljava/lang/Object;)Z";

        let params: Vec<BoundParam> = parsed_desc
            .params
            .into_iter()
            .enumerate()
            .map(|(idx, (ty, raw_desc))| {
                let param_name = m
                    .param_names
                    .get(idx)
                    .and_then(|opt| opt.as_deref())
                    .filter(|n| is_clean_jvm_ident(n))
                    .map(str::to_owned)
                    .unwrap_or_else(|| format!("arg{idx}"));
                let variadic = m.is_varargs() && idx + 1 == param_count;
                let nullable = is_object_equals
                    || m.param_nullable.get(idx).copied().unwrap_or(false);
                BoundParam {
                    name: param_name,
                    param_type: ty,
                    native_type: raw_desc,
                    optional: false,
                    nullable,
                    variadic,
                }
            })
            .collect();

        let (return_type, native_return_type, return_nullable) = if is_constructor {
            (
                BoundType::Object {
                    native_name: qualified_name.clone(),
                    nullable: false,
                },
                format!("L{};", cls.this_class),
                false,
            )
        } else {
            (
                parsed_desc.return_type,
                parsed_desc.native_return,
                m.return_nullable,
            )
        };

        let direct_call_path = match &call_kind {
            KotlinCallKind::TopLevelFunction {
                package,
                kotlin_name,
            }
            | KotlinCallKind::TopLevelExtension {
                package,
                kotlin_name,
            }
            | KotlinCallKind::TopLevelPropertyGetter {
                package,
                kotlin_name,
            } => {
                if package.is_empty() {
                    kotlin_name.clone()
                } else {
                    format!("{package}.{kotlin_name}")
                }
            }
            _ => {
                if is_constructor {
                    format!("{qualified_name}.<init>")
                } else {
                    format!("{qualified_name}.{}", m.name)
                }
            }
        };

        methods.push(BoundMethod {
            name: m.name.clone(),
            openeasy_name: None,
            is_static,
            is_constructor,
            is_async: false,
            type_params: Vec::new(),
            params,
            return_type,
            return_nullable,
            native_return_type,
            native_signature: m.descriptor.clone(),
            direct_call_path,
            call_kind,
        });
    }

    // Omit empty Kotlin file facades and empty Companion objects to keep output clean.
    if methods.is_empty()
        && kotlin_meta.is_some_and(|m| m.kind == 2 || m.is_companion)
    {
        return None;
    }

    methods.sort_by(|a, b| {
        a.is_constructor
            .cmp(&b.is_constructor)
            .reverse()
            .then_with(|| a.name.cmp(&b.name))
            .then_with(|| a.native_signature.cmp(&b.native_signature))
    });

    let super_class = cls
        .super_class
        .as_deref()
        .filter(|s| *s != "java/lang/Object")
        .map(|s| s.replace('/', ".").replace('$', "."));

    let interfaces = cls
        .interfaces
        .iter()
        .map(|i| i.replace('/', ".").replace('$', "."))
        .collect();

    Some(BoundClass {
        name: simple_name,
        qualified_name,
        module_path: None,
        kind,
        super_class,
        interfaces,
        is_abstract: cls.is_abstract(),
        type_params: Vec::new(),
        methods,
    })
}

enum KotlinMethodResolution {
    Skip,
    Emit {
        kind: KotlinCallKind,
        force_static: bool,
    },
}

fn resolve_kotlin_method_call(
    meta: &KotlinClassMeta,
    jvm_name: &str,
    is_constructor: bool,
    param_count: usize,
    return_type: &BoundType,
    pkg_prefix: &str,
) -> KotlinMethodResolution {
    if meta.kind == 2 {
        // Kotlin File Facade (e.g. `androidx.activity.EdgeToEdge`, `*Kt`)
        if is_constructor {
            return KotlinMethodResolution::Skip;
        }
        // Match against Kotlin top-level functions (including `@JvmName` & `@JvmOverloads`).
        let matched_funcs: Vec<_> = meta
            .functions
            .iter()
            .filter(|f| f.jvm_name.as_deref() == Some(jvm_name) || f.kotlin_name == jvm_name)
            .collect();
        if !matched_funcs.is_empty() {
            let public_func = matched_funcs
                .into_iter()
                .find(|f| f.is_public && !f.has_type_params);
            let Some(f) = public_func else {
                return KotlinMethodResolution::Skip;
            };
            if f.is_extension {
                if param_count == 0 {
                    return KotlinMethodResolution::Skip;
                }
                return KotlinMethodResolution::Emit {
                    kind: KotlinCallKind::TopLevelExtension {
                        package: pkg_prefix.to_owned(),
                        kotlin_name: f.kotlin_name.clone(),
                    },
                    force_static: true,
                };
            }
            return KotlinMethodResolution::Emit {
                kind: KotlinCallKind::TopLevelFunction {
                    package: pkg_prefix.to_owned(),
                    kotlin_name: f.kotlin_name.clone(),
                },
                force_static: true,
            };
        }

        // Match against Kotlin top-level properties.
        for p in &meta.properties {
            let getter_match = p.getter_jvm_name.as_deref() == Some(jvm_name)
                || kotlin_default_getter_name(&p.kotlin_name) == jvm_name;
            if getter_match && param_count == 0 {
                if p.getter_public && !p.is_extension {
                    return KotlinMethodResolution::Emit {
                        kind: KotlinCallKind::TopLevelPropertyGetter {
                            package: pkg_prefix.to_owned(),
                            kotlin_name: p.kotlin_name.clone(),
                        },
                        force_static: true,
                    };
                }
                return KotlinMethodResolution::Skip;
            }
        }
        return KotlinMethodResolution::Skip;
    }

    // Kotlin class / object / companion / interface (`k == 1`)
    if is_constructor {
        if meta.is_object {
            return KotlinMethodResolution::Skip;
        }
        if !meta.constructors.is_empty() {
            if !meta.constructors.iter().any(|c| c.is_public) {
                return KotlinMethodResolution::Skip;
            }
            let exact: Vec<_> = meta
                .constructors
                .iter()
                .filter(|c| c.param_count == param_count)
                .collect();
            if !exact.is_empty() && !exact.iter().any(|c| c.is_public) {
                return KotlinMethodResolution::Skip;
            }
        }
        return KotlinMethodResolution::Emit {
            kind: KotlinCallKind::Normal,
            force_static: false,
        };
    }

    // Check Kotlin properties first so `getFoo()` / `isFoo()` / `setFoo(x)` emit property syntax.
    for p in &meta.properties {
        let getter_match = p.getter_jvm_name.as_deref() == Some(jvm_name)
            || kotlin_default_getter_name(&p.kotlin_name) == jvm_name;
        if getter_match && param_count == 0 {
            if !p.getter_public || p.is_extension {
                return KotlinMethodResolution::Skip;
            }
            return KotlinMethodResolution::Emit {
                kind: KotlinCallKind::KotlinPropertyGetter(p.kotlin_name.clone()),
                force_static: meta.is_object,
            };
        }
        let setter_match = p.setter_jvm_name.as_deref() == Some(jvm_name)
            || kotlin_default_setter_name(&p.kotlin_name) == jvm_name;
        if setter_match && param_count == 1 && matches!(return_type, BoundType::Void) {
            if !p.setter_public || p.is_extension {
                return KotlinMethodResolution::Skip;
            }
            return KotlinMethodResolution::Emit {
                kind: KotlinCallKind::KotlinPropertySetter(p.kotlin_name.clone()),
                force_static: meta.is_object,
            };
        }
    }

    // Check Kotlin functions for visibility / generics / extension checks.
    let matched_funcs: Vec<_> = meta
        .functions
        .iter()
        .filter(|f| f.jvm_name.as_deref() == Some(jvm_name) || f.kotlin_name == jvm_name)
        .collect();
    if !matched_funcs.is_empty() {
        let usable = matched_funcs
            .iter()
            .any(|f| f.is_public && !f.has_type_params && !f.is_extension);
        if !usable {
            return KotlinMethodResolution::Skip;
        }
    }

    if meta.is_object {
        if matches!(jvm_name, "equals" | "hashCode" | "toString") {
            return KotlinMethodResolution::Skip;
        }
        return KotlinMethodResolution::Emit {
            kind: KotlinCallKind::ObjectMethod,
            force_static: true,
        };
    }

    KotlinMethodResolution::Emit {
        kind: KotlinCallKind::Normal,
        force_static: false,
    }
}

fn kotlin_default_getter_name(prop: &str) -> String {
    if prop.starts_with("is") && prop.as_bytes().get(2).is_some_and(u8::is_ascii_uppercase) {
        prop.to_owned()
    } else {
        let mut chars = prop.chars();
        match chars.next() {
            Some(first) => format!("get{}{}", first.to_ascii_uppercase(), chars.as_str()),
            None => "get".to_owned(),
        }
    }
}

fn kotlin_default_setter_name(prop: &str) -> String {
    if prop.starts_with("is") && prop.as_bytes().get(2).is_some_and(u8::is_ascii_uppercase) {
        format!("set{}", &prop[2..])
    } else {
        let mut chars = prop.chars();
        match chars.next() {
            Some(first) => format!("set{}{}", first.to_ascii_uppercase(), chars.as_str()),
            None => "set".to_owned(),
        }
    }
}

fn descriptor_types_kotlin_safe(
    parsed: &crate::jvm_class::ParsedDescriptor,
    inaccessible_internal: &HashSet<String>,
) -> bool {
    for (_, raw_desc) in &parsed.params {
        if !jvm_field_desc_kotlin_safe(raw_desc, inaccessible_internal) {
            return false;
        }
    }
    jvm_field_desc_kotlin_safe(&parsed.native_return, inaccessible_internal)
}

fn jvm_field_desc_kotlin_safe(desc: &str, inaccessible_internal: &HashSet<String>) -> bool {
    let trimmed = desc.trim_start_matches('[');
    let Some(internal) = trimmed.strip_prefix('L').and_then(|s| s.strip_suffix(';')) else {
        return true; // Primitive or void
    };

    if inaccessible_internal.contains(internal)
        || has_inaccessible_enclosing(internal, inaccessible_internal)
    {
        return false;
    }

    // Reject anonymous/synthetic inner types (`$1`, `$Lambda`, `$ExternalSynthetic`, etc.).
    let simple = internal.rsplit('/').next().unwrap_or(internal);
    if let Some((_, inner_chain)) = simple.split_once('$') {
        for seg in inner_chain.split('$') {
            if seg.is_empty()
                || seg.as_bytes()[0].is_ascii_digit()
                || seg == "DefaultImpls"
                || seg == "WhenMappings"
                || seg == "EntriesMappings"
                || seg == "inlined"
                || seg.starts_with("sam")
                || seg.starts_with("ExternalSynthetic")
                || seg.starts_with("Lambda")
            {
                return false;
            }
        }
    }

    // Reject Kotlin `suspend` continuations, Kotlin function types, and well-known generic
    // JDK / Android / AndroidX types that cannot be written as raw unparameterized Kotlin types.
    if internal == "kotlin/coroutines/Continuation"
        || internal.starts_with("kotlin/jvm/functions/Function")
        || internal.starts_with("kotlin/reflect/")
        || internal.starts_with("kotlin/ranges/")
        || internal.starts_with("kotlin/collections/")
        || internal.starts_with("java/util/function/")
        || internal.starts_with("java/util/stream/")
        || matches!(
            internal,
            "java/lang/Class"
                | "java/lang/Iterable"
                | "java/lang/Comparable"
                | "java/lang/Enum"
                | "java/lang/ThreadLocal"
                | "java/lang/ref/Reference"
                | "java/lang/ref/WeakReference"
                | "java/lang/ref/SoftReference"
                | "java/util/Collection"
                | "java/util/List"
                | "java/util/ArrayList"
                | "java/util/LinkedList"
                | "java/util/Set"
                | "java/util/HashSet"
                | "java/util/Map"
                | "java/util/HashMap"
                | "java/util/Map$Entry"
                | "java/util/Iterator"
                | "java/util/ListIterator"
                | "java/util/Enumeration"
                | "java/util/Comparator"
                | "java/util/Optional"
                | "java/util/Queue"
                | "java/util/Deque"
                | "java/util/concurrent/Future"
                | "java/util/concurrent/Callable"
                | "java/util/concurrent/CompletableFuture"
                | "android/util/SparseArray"
                | "android/util/LongSparseArray"
                | "android/util/Pair"
                | "android/util/Property"
                | "android/os/Parcelable$Creator"
                | "android/os/Parcelable$ClassLoaderCreator"
                | "androidx/core/util/Consumer"
                | "androidx/core/util/Supplier"
                | "androidx/core/util/Predicate"
                | "androidx/core/util/Pair"
                | "androidx/core/util/Pools$Pool"
                | "androidx/activity/result/contract/ActivityResultContract"
                | "androidx/activity/result/ActivityResultCallback"
                | "androidx/activity/result/ActivityResultLauncher"
        )
    {
        return false;
    }

    true
}

fn assign_android_openeasy_names(classes: &mut [BoundClass]) {
    let mut used_obj_names: HashSet<String> = HashSet::new();
    for cls in classes.iter_mut() {
        let obj_name = crate::emit::unique_kotlin_object_name(cls, &mut used_obj_names);
        let obj_prefix = obj_name.trim_matches('`');
        for m in &mut cls.methods {
            let fn_part = if m.is_constructor {
                "create"
            } else {
                m.name.as_str()
            };
            m.openeasy_name = Some(format!("{obj_prefix}_{fn_part}"));
        }
    }
}

fn is_clean_jvm_ident(s: &str) -> bool {
    !s.is_empty()
        && !s.contains('$')
        && !s.contains('-')
        && s.chars()
            .next()
            .is_some_and(|c| c.is_alphabetic() || c == '_')
}

fn infer_package_from_classes(classes: &[BoundClass]) -> Option<String> {
    let first = classes.first()?;
    let (pkg, _) = first.qualified_name.rsplit_once('.')?;
    Some(pkg.to_owned())
}

fn derive_aar_alias(source_label: &str, package_name: &str) -> String {
    let file_name = source_label.rsplit('/').next().unwrap_or(source_label);
    let stem = file_name.strip_suffix(".aar").unwrap_or(file_name);
    // Strip trailing Maven version suffix like `-1.9.3` or `-2.0.0-alpha01`.
    let base = strip_maven_version(stem);
    if !base.is_empty() {
        to_snake_id(base)
    } else {
        to_snake_id(package_name.rsplit('.').next().unwrap_or("android_lib"))
    }
}

fn strip_maven_version(stem: &str) -> &str {
    for (idx, _) in stem.match_indices('-') {
        let after = &stem[idx + 1..];
        if after.chars().next().is_some_and(|c| c.is_ascii_digit()) {
            return &stem[..idx];
        }
    }
    stem
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::jvm_class::test_helpers::SyntheticClassBuilder;
    use crate::jvm_class::{ACC_PUBLIC, ACC_SUPER, METHOD_ACC_PUBLIC, METHOD_ACC_STATIC};
    use crate::zip_reader::test_helpers::{build_zip, deflate_fixed_literals};

    #[test]
    fn parse_synthetic_aar_filters_r_and_anonymous_classes() {
        let mut api_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
        api_cls.set_this_class("com/acme/pay/PayClient");
        api_cls.set_super_class("java/lang/Object");
        api_cls.add_method(
            METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
            "signOrder",
            "(Ljava/lang/String;[B)Ljava/lang/String;",
            &["orderId", "secret"],
        );
        let api_bytes = api_cls.build();

        let mut r_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
        r_cls.set_this_class("com/acme/pay/R$id");
        r_cls.set_super_class("java/lang/Object");
        let r_bytes = r_cls.build();

        let mut anon_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
        anon_cls.set_this_class("com/acme/pay/PayClient$1");
        anon_cls.set_super_class("java/lang/Object");
        let anon_bytes = anon_cls.build();

        let classes_jar = build_zip(&[
            (
                "com/acme/pay/PayClient.class",
                8,
                deflate_fixed_literals(&api_bytes),
                &api_bytes,
            ),
            ("com/acme/pay/R$id.class", 0, r_bytes.clone(), &r_bytes),
            (
                "com/acme/pay/PayClient$1.class",
                0,
                anon_bytes.clone(),
                &anon_bytes,
            ),
        ]);

        let manifest = br#"<?xml version="1.0" encoding="utf-8"?>
<!-- comment with package="wrong" -->
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="com.acme.pay"
    android:versionName="2.4.1">
</manifest>"#;

        let aar = build_zip(&[
            ("AndroidManifest.xml", 0, manifest.to_vec(), manifest),
            (
                "classes.jar",
                8,
                deflate_fixed_literals(&classes_jar),
                &classes_jar,
            ),
        ]);

        let pkg = parse_aar_bytes(&aar, "acme-pay-2.4.1.aar", &AarOptions::default())
            .expect("parse synthetic aar");
        assert_eq!(pkg.name, "acme_pay");
        assert_eq!(pkg.package_name, "com.acme.pay");
        assert_eq!(pkg.binding_package, DEFAULT_ANDROID_BINDING_PACKAGE);
        assert_eq!(pkg.binding_object_name, "AcmePayThinBinding");
        assert_eq!(pkg.version.as_deref(), Some("2.4.1"));
        assert_eq!(pkg.classes.len(), 1);
        assert_eq!(pkg.classes[0].name, "PayClient");
        assert_eq!(pkg.classes[0].methods.len(), 1);
        assert_eq!(pkg.classes[0].methods[0].name, "signOrder");
        assert_eq!(
            pkg.classes[0].methods[0].openeasy_name.as_deref(),
            Some("PayClient_signOrder")
        );
        assert_eq!(pkg.classes[0].methods[0].params[1].param_type, BoundType::Bytes);

        // Verify custom `--package` override and filtering of methods referencing non-public types.
        let mut hidden_cls = SyntheticClassBuilder::new(ACC_SUPER); // package-private!
        hidden_cls.set_this_class("com/acme/pay/InternalToken");
        hidden_cls.set_super_class("java/lang/Object");
        let hidden_bytes = hidden_cls.build();

        let mut leaky_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
        leaky_cls.set_this_class("com/acme/pay/TokenGate");
        leaky_cls.set_super_class("java/lang/Object");
        leaky_cls.add_method(
            METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
            "okMethod",
            "(III)I",
            &["v", "min", "max"],
        );
        leaky_cls.add_method(
            METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
            "leakyInternal",
            "(Lcom/acme/pay/InternalToken;)V",
            &["tok"],
        );
        leaky_cls.add_method(
            METHOD_ACC_PUBLIC | METHOD_ACC_STATIC,
            "rawGeneric",
            "(Ljava/util/List;)I",
            &["items"],
        );
        let leaky_bytes = leaky_cls.build();

        let jar2 = build_zip(&[
            ("com/acme/pay/InternalToken.class", 0, hidden_bytes.clone(), &hidden_bytes),
            ("com/acme/pay/TokenGate.class", 0, leaky_bytes.clone(), &leaky_bytes),
        ]);
        let aar2 = build_zip(&[
            ("AndroidManifest.xml", 0, manifest.to_vec(), manifest),
            ("classes.jar", 0, jar2.clone(), &jar2),
        ]);
        let opts2 = AarOptions {
            name_override: Some("gate_sdk".to_owned()),
            package_filter: Some("com.acme.pay".to_owned()),
            binding_package: Some("com.custom.mobile.bindings".to_owned()),
            max_classes: None,
        };
        let pkg2 = parse_aar_bytes(&aar2, "gate.aar", &opts2).expect("parse filtered aar");
        assert_eq!(pkg2.binding_package, "com.custom.mobile.bindings");
        assert_eq!(pkg2.binding_object_name, "GateSdkThinBinding");
        assert_eq!(pkg2.classes.len(), 1);
        assert_eq!(pkg2.classes[0].name, "TokenGate");
        assert_eq!(pkg2.classes[0].methods.len(), 1);
        assert_eq!(pkg2.classes[0].methods[0].name, "okMethod");
        assert_eq!(
            pkg2.classes[0].methods[0].openeasy_name.as_deref(),
            Some("TokenGate_okMethod")
        );
    }

    #[test]
    fn parse_aar_handles_missing_jar_corrupt_class_and_malformed_manifest() {
        // 1. AAR without classes.jar must return Err cleanly.
        let manifest = b"<manifest package=\"com.acme.empty\"/>";
        let no_jar_aar = build_zip(&[("AndroidManifest.xml", 0, manifest.to_vec(), manifest)]);
        assert!(parse_aar_bytes(&no_jar_aar, "empty.aar", &AarOptions::default()).is_err());

        // 2. AAR with corrupt classes.jar bytes must return Err cleanly.
        let bad_jar = b"not a zip archive at all";
        let corrupt_jar_aar = build_zip(&[("classes.jar", 0, bad_jar.to_vec(), bad_jar)]);
        assert!(parse_aar_bytes(&corrupt_jar_aar, "corrupt.aar", &AarOptions::default()).is_err());

        // 3. AAR with malformed manifest (unclosed comment) + corrupt .class + valid .class:
        //    must skip the corrupt .class and infer package from valid class without panicking.
        let mut ok_cls = SyntheticClassBuilder::new(ACC_PUBLIC | ACC_SUPER);
        ok_cls.set_this_class("com/acme/resilient/GoodApi");
        ok_cls.set_super_class("java/lang/Object");
        ok_cls.add_method(METHOD_ACC_PUBLIC | METHOD_ACC_STATIC, "ok", "()I", &[]);
        let ok_bytes = ok_cls.build();
        let junk_class = b"\xDE\xAD\xBE\xEFnot_a_class";

        let mixed_jar = build_zip(&[
            ("com/acme/resilient/Bad.class", 0, junk_class.to_vec(), junk_class),
            ("com/acme/resilient/GoodApi.class", 0, ok_bytes.clone(), &ok_bytes),
        ]);
        let bad_manifest = b"<!-- unclosed comment <manifest package=\"ignored\">";
        let resilient_aar = build_zip(&[
            ("AndroidManifest.xml", 0, bad_manifest.to_vec(), bad_manifest),
            ("classes.jar", 0, mixed_jar.clone(), &mixed_jar),
        ]);

        let pkg = parse_aar_bytes(&resilient_aar, "resilient-1.0.aar", &AarOptions::default())
            .expect("resilient aar parses");
        assert_eq!(pkg.package_name, "com.acme.resilient");
        assert_eq!(pkg.classes.len(), 1);
        assert_eq!(pkg.classes[0].name, "GoodApi");
    }

    #[test]
    fn stress_parse_cached_androidx_aars_if_present() {
        use std::path::PathBuf;

        fn collect_androidx_aars(dir: &Path, depth: usize, out: &mut Vec<PathBuf>, limit: usize) {
            if depth > 6 || out.len() >= limit {
                return;
            }
            let Ok(entries) = fs::read_dir(dir) else {
                return;
            };
            let mut paths: Vec<PathBuf> = entries.filter_map(|e| e.ok().map(|x| x.path())).collect();
            paths.sort();
            for p in paths {
                if out.len() >= limit {
                    return;
                }
                if p.is_dir() {
                    if depth == 0 {
                        let is_androidx = p
                            .file_name()
                            .and_then(|n| n.to_str())
                            .is_some_and(|n| n.starts_with("androidx."));
                        if !is_androidx {
                            continue;
                        }
                    }
                    collect_androidx_aars(&p, depth + 1, out, limit);
                } else if p.extension().and_then(|e| e.to_str()) == Some("aar") {
                    out.push(p);
                }
            }
        }

        let home = std::env::var_os("USERPROFILE").or_else(|| std::env::var_os("HOME"));
        let Some(home_dir) = home else {
            return;
        };
        let gradle_files = PathBuf::from(home_dir)
            .join(".gradle")
            .join("caches")
            .join("modules-2")
            .join("files-2.1");
        if !gradle_files.is_dir() {
            return;
        }

        let mut aars = Vec::new();
        collect_androidx_aars(&gradle_files, 0, &mut aars, 12);
        if aars.is_empty() {
            return;
        }

        let mut parsed_count = 0usize;
        for aar_path in &aars {
            let Ok(pkg) = parse_aar_file(aar_path, &AarOptions::default()) else {
                // Some resource-only AARs may omit classes.jar; skipping cleanly is valid.
                continue;
            };
            let json = pkg.to_json();
            crate::emit::tests::validate_rfc8259_json(&json).unwrap_or_else(|err| {
                panic!("invalid JSON emitted for {}: {err}", aar_path.display())
            });
            let kt = crate::emit::emit_kotlin_thin_wrapper(&pkg);
            assert!(
                !kt.contains("Class.forName") && !kt.contains("getDeclaredMethod"),
                "reflection leaked in wrapper for {}",
                aar_path.display()
            );
            assert!(
                !kt.contains("`_"),
                "malformed backtick identifier in wrapper for {}",
                aar_path.display()
            );
            let stub = crate::emit::emit_openeasy_declaration(&pkg);
            assert!(stub.starts_with(".版本 2\n.支持库声明 "));
            parsed_count += 1;
        }
        assert!(
            parsed_count > 0,
            "found {} cached AndroidX AARs but parsed 0",
            aars.len()
        );
    }
}
