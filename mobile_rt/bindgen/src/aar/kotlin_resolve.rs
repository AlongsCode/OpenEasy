//! Kotlin metadata call-shape resolution and descriptor safety filters for AAR bindings.

use std::collections::HashSet;

use super::has_inaccessible_enclosing;
use crate::jvm_class::{KotlinClassMeta, ParsedDescriptor};
use crate::model::{BoundType, KotlinCallKind};

pub(super) enum KotlinMethodResolution {
    Skip,
    Emit {
        kind: KotlinCallKind,
        force_static: bool,
    },
}

pub(super) fn resolve_kotlin_method_call(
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

pub(super) fn descriptor_types_kotlin_safe(
    parsed: &ParsedDescriptor,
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
