//! Declarative metadata descriptor macros (`cstr!`, `opt_cstr!`, `edk_const_*!`,
//! `edk_enum_item!`, `edk_struct_field!`, `edk_host_public_props!`, `edk_unit_prop!`,
//! `edk_event2!`, `edk_event_arg2!`, `edk_arg!`).

// ============================================================================
// 1. String Literal Helpers
// ============================================================================

/// Creates a NUL-terminated `*const c_char` pointer from a string literal at compile time.
#[macro_export]
macro_rules! cstr {
    ($s:expr) => {
        ::core::concat!($s, "\0").as_ptr() as *const ::core::ffi::c_char
    };
}

/// Creates a NUL-terminated `*const c_char` pointer from a non-empty string literal,
/// or `core::ptr::null()` when given `""` (empty literal) or `None`.
///
/// Works both directly (`opt_cstr!("")`) and when forwarded through outer macro `:expr`
/// parameters (preserving exact NULL-vs-empty metadata parity).
#[macro_export]
macro_rules! opt_cstr {
    ("") => {
        ::core::ptr::null::<::core::ffi::c_char>()
    };
    (None) => {
        ::core::ptr::null::<::core::ffi::c_char>()
    };
    ($s:expr) => {{
        const __EDK_OPT_S: &str = $s;
        if __EDK_OPT_S.is_empty() {
            ::core::ptr::null::<::core::ffi::c_char>()
        } else {
            ::core::concat!($s, "\0").as_ptr() as *const ::core::ffi::c_char
        }
    }};
}

// ============================================================================
// 2. Constants (`LibConstInfo`)
// ============================================================================

/// Builds a numeric (`f64`) `LibConstInfo` (`eg`/`explain` `""` -> `null()`, optional 5th `layout`).
#[macro_export]
macro_rules! edk_const_num {
    ($name:expr, $eg:expr, $val:expr, $explain:expr) => {
        $crate::edk_const_num!($name, $eg, $val, $explain, 1)
    };
    ($name:expr, $eg:expr, $val:expr, $explain:expr, $layout:expr) => {
        $crate::abi::LibConstInfo {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            layout: ($layout) as i16,
            const_type: $crate::abi::ConstType::NUM,
            text: ::core::ptr::null(),
            value: ($val) as f64,
        }
    };
}

/// Builds a boolean `LibConstInfo` (`eg`/`explain` `""` -> `null()`, optional 5th `layout`).
#[macro_export]
macro_rules! edk_const_bool {
    ($name:expr, $eg:expr, $val:expr, $explain:expr) => {
        $crate::edk_const_bool!($name, $eg, $val, $explain, 1)
    };
    ($name:expr, $eg:expr, $val:expr, $explain:expr, $layout:expr) => {
        $crate::abi::LibConstInfo {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            layout: ($layout) as i16,
            const_type: $crate::abi::ConstType::BOOL,
            text: ::core::ptr::null(),
            value: if $val { 1.0 } else { 0.0 },
        }
    };
}

/// Builds a UTF-8 text `LibConstInfo` (`eg`/`explain` `""` -> `null()`, `val` `""` stays non-null `""`, optional 5th `layout`).
#[macro_export]
macro_rules! edk_const_text {
    ($name:expr, $eg:expr, $val:expr, $explain:expr) => {
        $crate::edk_const_text!($name, $eg, $val, $explain, 1)
    };
    ($name:expr, $eg:expr, $val:expr, $explain:expr, $layout:expr) => {
        $crate::abi::LibConstInfo {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            layout: ($layout) as i16,
            const_type: $crate::abi::ConstType::TEXT,
            text: $crate::cstr!($val),
            value: 0.0,
        }
    };
}

/// Builds a `ConstType::NULL` placeholder `LibConstInfo` (optional 4th `layout`).
#[macro_export]
macro_rules! edk_const_null {
    ($name:expr, $eg:expr, $explain:expr) => {
        $crate::edk_const_null!($name, $eg, $explain, 1)
    };
    ($name:expr, $eg:expr, $explain:expr, $layout:expr) => {
        $crate::abi::LibConstInfo {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            layout: ($layout) as i16,
            const_type: $crate::abi::ConstType::NULL,
            text: ::core::ptr::null(),
            value: 0.0,
        }
    };
}

/// Unified constant builder macro:
/// - `edk_const!(text: "名称", "EG", "值", "说明" [, layout])`
/// - `edk_const!(num:  "名称", "EG", 3.14, "说明" [, layout])`
/// - `edk_const!(bool: "名称", "EG", true, "说明" [, layout])`
/// - `edk_const!(null: "名称", "EG", "说明" [, layout])`
#[macro_export]
macro_rules! edk_const {
    (text: $name:expr, $eg:expr, $val:expr, $explain:expr $(, $layout:expr)?) => {
        $crate::edk_const_text!($name, $eg, $val, $explain $(, $layout)?)
    };
    (num: $name:expr, $eg:expr, $val:expr, $explain:expr $(, $layout:expr)?) => {
        $crate::edk_const_num!($name, $eg, $val, $explain $(, $layout)?)
    };
    (bool: $name:expr, $eg:expr, $val:expr, $explain:expr $(, $layout:expr)?) => {
        $crate::edk_const_bool!($name, $eg, $val, $explain $(, $layout)?)
    };
    (null: $name:expr, $eg:expr, $explain:expr $(, $layout:expr)?) => {
        $crate::edk_const_null!($name, $eg, $explain $(, $layout)?)
    };
}

// ============================================================================
// 3. Data Type Elements (`LibDataTypeElement`), Properties & Events
// ============================================================================

/// Builds an enum element (`LibDataTypeElement`).
///
/// Forms:
/// - `edk_enum_item!(name, eg, val, explain)` -> `SDT_INT`, `ElementState::HAS_DEFAULT_VALUE`
/// - `edk_enum_item!(name, eg, val, explain, state)` -> `SDT_INT`, custom `state`
/// - `edk_enum_item!(name, eg, dt, val, explain, state)` -> custom `data_type` & `state`
#[macro_export]
macro_rules! edk_enum_item {
    ($name:expr, $eg:expr, $val:expr, $explain:expr) => {
        $crate::edk_enum_item!(
            $name,
            $eg,
            $crate::abi::SDT_INT,
            $val,
            $explain,
            $crate::abi::ElementState::HAS_DEFAULT_VALUE
        )
    };
    ($name:expr, $eg:expr, $val:expr, $explain:expr, $state:expr) => {
        $crate::edk_enum_item!($name, $eg, $crate::abi::SDT_INT, $val, $explain, $state)
    };
    ($name:expr, $eg:expr, $dt:expr, $val:expr, $explain:expr, $state:expr) => {
        $crate::abi::LibDataTypeElement {
            data_type: $dt,
            ary_spec: ::core::ptr::null(),
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            state: $state,
            default_value: ($val) as isize,
        }
    };
}

/// Builds a struct/class field (`LibDataTypeElement`).
///
/// Forms:
/// - `edk_struct_field!(name, eg, dt, explain)` -> `ElementState::NONE`, default `0`, no `ary_spec`
/// - `edk_struct_field!(name, eg, dt, explain, state, default)` -> custom `state` & `default`
/// - `edk_struct_field!(name, eg, dt, explain, state, default, ary_spec_ptr)` -> full form with `ary_spec`
#[macro_export]
macro_rules! edk_struct_field {
    ($name:expr, $eg:expr, $dt:expr, $explain:expr) => {
        $crate::edk_struct_field!(
            $name,
            $eg,
            $dt,
            $explain,
            $crate::abi::ElementState::NONE,
            0,
            ::core::ptr::null()
        )
    };
    ($name:expr, $eg:expr, $dt:expr, $explain:expr, $state:expr, $default:expr) => {
        $crate::edk_struct_field!(
            $name,
            $eg,
            $dt,
            $explain,
            $state,
            $default,
            ::core::ptr::null()
        )
    };
    ($name:expr, $eg:expr, $dt:expr, $explain:expr, $state:expr, $default:expr, $ary_spec:expr) => {
        $crate::abi::LibDataTypeElement {
            data_type: $dt,
            ary_spec: $ary_spec,
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            state: $state,
            default_value: ($default) as isize,
        }
    };
}

/// Expands to a `[UnitProperty; 8 + N]` array expression starting with the 8 standard
/// Easy Language host public properties (`左边/顶边/宽度/高度/标记/可视/禁止/鼠标指针`,
/// indices `0..8`), followed by zero or more component-specific `UnitProperty` entries.
///
/// # Examples
/// ```ignore
/// // Component with only the 8 standard host properties:
/// static PROPERTIES: [edk::abi::UnitProperty; 8] = edk::edk_host_public_props![];
///
/// // Component with 8 standard host properties + 2 custom properties:
/// static PROPERTIES: [edk::abi::UnitProperty; 10] = edk::edk_host_public_props![
///     edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "按钮标题"),
///     edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
/// ];
/// ```
#[macro_export]
macro_rules! edk_host_public_props {
    ($($prop:expr),* $(,)?) => {
        [
            $crate::ui::HOST_PUBLIC_PROPS[0],
            $crate::ui::HOST_PUBLIC_PROPS[1],
            $crate::ui::HOST_PUBLIC_PROPS[2],
            $crate::ui::HOST_PUBLIC_PROPS[3],
            $crate::ui::HOST_PUBLIC_PROPS[4],
            $crate::ui::HOST_PUBLIC_PROPS[5],
            $crate::ui::HOST_PUBLIC_PROPS[6],
            $crate::ui::HOST_PUBLIC_PROPS[7],
            $($prop),*
        ]
    };
}

/// Builds a component property descriptor (`UnitProperty`). Empty strings become `core::ptr::null()`.
///
/// Forms:
/// - 4-arg (legacy ergonomic shorthand): `edk_unit_prop!(name, eg, explain, kind)`
/// - 5-arg (explicit state, no pick list): `edk_unit_prop!(name, eg, kind, state, explain)`
/// - 6-arg (with `pick_str` string literal): `edk_unit_prop!(name, eg, kind, state, explain, pick_str)`
#[macro_export]
macro_rules! edk_unit_prop {
    ($name:expr, $eg:expr, $explain:expr, $kind:expr) => {
        $crate::abi::UnitProperty {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            kind: $kind,
            state: $crate::abi::PropertyState::OS_WINDOWS,
            pick_str: ::core::ptr::null(),
        }
    };
    ($name:expr, $eg:expr, $kind:expr, $state:expr, $explain:expr) => {
        $crate::abi::UnitProperty {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            kind: $kind,
            state: $state,
            pick_str: ::core::ptr::null(),
        }
    };
    ($name:expr, $eg:expr, $kind:expr, $state:expr, $explain:expr, $pick:expr) => {
        $crate::abi::UnitProperty {
            name: $crate::opt_cstr!($name),
            eg_name: $crate::opt_cstr!($eg),
            explain: $crate::opt_cstr!($explain),
            kind: $kind,
            state: $state,
            pick_str: $crate::opt_cstr!($pick),
        }
    };
}

/// Builds a v2 component event argument descriptor (`EventArgInfo2`).
///
/// Forms:
/// - `edk_event_arg2!(name, dt)` -> `explain = null()`, `state = NONE`
/// - `edk_event_arg2!(name, dt, state)` -> `explain = null()`
/// - `edk_event_arg2!(name, explain, state, dt)` -> full form
#[macro_export]
macro_rules! edk_event_arg2 {
    ($name:expr, $dt:expr) => {
        $crate::edk_event_arg2!($name, "", $crate::abi::EventArgState::NONE, $dt)
    };
    ($name:expr, $dt:expr, $state:expr) => {
        $crate::edk_event_arg2!($name, "", $state, $dt)
    };
    ($name:expr, $explain:expr, $state:expr, $dt:expr) => {
        $crate::abi::EventArgInfo2 {
            name: $crate::opt_cstr!($name),
            explain: $crate::opt_cstr!($explain),
            state: $state,
            data_type: $dt,
        }
    };
}

/// Builds a v2 component event descriptor (`EventInfo2`). Empty strings become `core::ptr::null()`.
///
/// Forms:
/// - 2-arg: `edk_event2!(name, explain)` -> `OS_WINDOWS | VERSION2`, 0 args, `SDT_NULL`
/// - 3-arg: `edk_event2!(name, explain, state)` -> 0 args, `SDT_NULL`
/// - 4-arg: `edk_event2!(name, explain, state, ret_dt)` -> 0 args, custom return type
/// - 5-arg inline args: `edk_event2!(name, explain, state, [edk_event_arg2!(...), ...], ret_dt)`
/// - 5-arg static slice: `edk_event2!(name, explain, state, &EVENT_0_ARGS, ret_dt)`
#[macro_export]
macro_rules! edk_event2 {
    ($name:expr, $explain:expr) => {
        $crate::edk_event2!(
            $name,
            $explain,
            $crate::abi::EventState(
                $crate::abi::EventState::OS_WINDOWS.raw()
                    | $crate::abi::EventState::VERSION2.raw(),
            )
        )
    };
    ($name:expr, $explain:expr, $state:expr) => {
        $crate::edk_event2!($name, $explain, $state, $crate::abi::SDT_NULL)
    };
    ($name:expr, $explain:expr, $state:expr, $ret_dt:expr) => {
        $crate::abi::EventInfo2 {
            name: $crate::opt_cstr!($name),
            explain: $crate::opt_cstr!($explain),
            state: $state,
            arg_count: 0,
            event_arg_info: ::core::ptr::null(),
            ret_data_type: $ret_dt,
        }
    };
    ($name:expr, $explain:expr, $state:expr, [], $ret_dt:expr) => {
        $crate::edk_event2!($name, $explain, $state, $ret_dt)
    };
    ($name:expr, $explain:expr, $state:expr, [$($arg:expr),+ $(,)?], $ret_dt:expr) => {{
        static __EDK_EV_ARGS: [$crate::abi::EventArgInfo2; $crate::__edk_count!($($arg),+)] =
            [$($arg),+];
        $crate::abi::EventInfo2 {
            name: $crate::opt_cstr!($name),
            explain: $crate::opt_cstr!($explain),
            state: $state,
            arg_count: __EDK_EV_ARGS.len() as i32,
            event_arg_info: __EDK_EV_ARGS.as_ptr(),
            ret_data_type: $ret_dt,
        }
    }};
    ($name:expr, $explain:expr, $state:expr, $args:expr, $ret_dt:expr) => {{
        let __edk_ev_args: &'static [$crate::abi::EventArgInfo2] = $args;
        $crate::abi::EventInfo2 {
            name: $crate::opt_cstr!($name),
            explain: $crate::opt_cstr!($explain),
            state: $state,
            arg_count: __edk_ev_args.len() as i32,
            event_arg_info: if __edk_ev_args.is_empty() {
                ::core::ptr::null()
            } else {
                __edk_ev_args.as_ptr()
            },
            ret_data_type: $ret_dt,
        }
    }};
}

// ============================================================================
// 4. Command Argument Descriptor (`edk_arg!`) & Internal Macro Utilities
// ============================================================================

/// Builds a command parameter descriptor (`ArgInfo`). Empty strings become `core::ptr::null()`.
///
/// Forms:
/// - `edk_arg!(name, dt)`
/// - `edk_arg!(name, dt, state)`
/// - `edk_arg!(name, dt, state, explain)`
/// - `edk_arg!(name, dt, state, explain, default)`
/// - `edk_arg!(name, dt, state, explain, default, (bmp_idx, bmp_cnt))`
#[macro_export]
macro_rules! edk_arg {
    ($name:expr, $dt:expr) => {
        $crate::edk_arg!($name, $dt, $crate::abi::ArgState::NONE, "", 0, (0, 0))
    };
    ($name:expr, $dt:expr, $state:expr) => {
        $crate::edk_arg!($name, $dt, $state, "", 0, (0, 0))
    };
    ($name:expr, $dt:expr, $state:expr, $explain:expr) => {
        $crate::edk_arg!($name, $dt, $state, $explain, 0, (0, 0))
    };
    ($name:expr, $dt:expr, $state:expr, $explain:expr, $default:expr) => {
        $crate::edk_arg!($name, $dt, $state, $explain, $default, (0, 0))
    };
    ($name:expr, $dt:expr, $state:expr, $explain:expr, $default:expr, ($bmp_idx:expr, $bmp_cnt:expr)) => {
        $crate::abi::ArgInfo {
            name: $crate::opt_cstr!($name),
            explain: $crate::opt_cstr!($explain),
            bitmap_index: ($bmp_idx) as i16,
            bitmap_count: ($bmp_cnt) as i16,
            data_type: $dt,
            default_value: ($default) as isize,
            state: $state,
        }
    };
}

/// Helper macro turning any expression into `()` for O(1) macro length counting.
#[doc(hidden)]
#[macro_export]
macro_rules! __edk_unit {
    ($e:expr) => { () };
}

/// Helper macro counting comma-separated expressions at compile time (O(1) recursion depth).
#[doc(hidden)]
#[macro_export]
macro_rules! __edk_count {
    ($($e:expr),* $(,)?) => {
        <[()]>::len(&[$($crate::__edk_unit!($e)),*])
    };
}

/// Helper macro building the double-NUL-terminated `"0000Cat1\00000Cat2\0\0"` category string.
#[doc(hidden)]
#[macro_export]
macro_rules! __edk_categories_szz {
    ($($cat:expr),* $(,)?) => {
        ::core::concat!($("0000", $cat, "\0",)* "\0").as_ptr() as *const ::core::ffi::c_char
    };
}
