//! Raw C-ABI command registration macro (`edk_raw_cmd!`).

/// Compact declarative macro for legacy/raw ABI commands (`SDT_ALL`, `AS_HAS_DEFAULT_VALUE`,
/// custom struct/unit types, `CT_IS_OBJ_*`, etc.).
///
/// Generates:
/// - `pub const CMD: edk::CmdEntry` (customizable via `const_name: IDENT`)
/// - `pub unsafe extern "C" fn entry(...)` with `std::panic::catch_unwind` and
///   `#[cfg_attr(feature = "static-lib", export_name = symbol)]`, forwarding to
///   `fn implement(ret: *mut MDataInf, args: &[MDataInf])` (or inline `body: |ret, args| { ... }`)
/// - Optional `pub fn init_text_defaults(info: &mut CmdInfo)` when `text_defaults: [(idx, "val"), ...]` is set.
#[macro_export]
macro_rules! edk_raw_cmd {
    ($($body:tt)*) => {
        $crate::__edk_raw_cmd_parse! {
            {
                name: "",
                eg: "",
                explain: "",
                category: [auto],
                state: $crate::abi::CommandState::OS_WIN,
                ret: $crate::abi::SDT_NULL,
                reserved: 0u16,
                level: $crate::abi::CommandLevel::SIMPLE,
                bmp_idx: 0i16,
                bmp_cnt: 0i16,
                symbol: "",
                owner_type: [none],
                const_name: CMD,
                entry_name: entry,
                args: [],
                text_defaults: [],
                handler: [fn: implement],
            };
            $($body)*
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_parse {
    // End of input -> emit
    (
        {
            name: $name:expr,
            eg: $eg:expr,
            explain: $explain:expr,
            category: [$($cat:tt)*],
            state: $state:expr,
            ret: $ret:expr,
            reserved: $reserved:expr,
            level: $level:expr,
            bmp_idx: $bmp_idx:expr,
            bmp_cnt: $bmp_cnt:expr,
            symbol: $symbol:expr,
            owner_type: [$($owner:tt)*],
            const_name: $const_name:ident,
            entry_name: $entry_name:ident,
            args: [$($args:tt)*],
            text_defaults: [$($tds:tt)*],
            handler: [$($handler:tt)*],
        };
    ) => {
        $crate::__edk_raw_cmd_emit! {
            name: $name,
            eg: $eg,
            explain: $explain,
            category: [$($cat)*],
            state: $state,
            ret: $ret,
            reserved: $reserved,
            level: $level,
            bmp_idx: $bmp_idx,
            bmp_cnt: $bmp_cnt,
            symbol: $symbol,
            owner_type: [$($owner)*],
            const_name: $const_name,
            entry_name: $entry_name,
            args: [$($args)*],
            text_defaults: [$($tds)*],
            handler: [$($handler)*],
        }
    };

    // name
    ({ name: $_old:expr, $($acc:tt)* }; name: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $v, $($acc)* }; $($($rest)*)? }
    };
    // eg
    ({ name: $name:expr, eg: $_old:expr, $($acc:tt)* }; eg: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $v, $($acc)* }; $($($rest)*)? }
    };
    // explain
    ({ name: $name:expr, eg: $eg:expr, explain: $_old:expr, $($acc:tt)* }; explain: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $v, $($acc)* }; $($($rest)*)? }
    };
    // category
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($_old:tt)*], $($acc:tt)* }; category: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [set: $v], $($acc)* }; $($($rest)*)? }
    };
    // state
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $_old:expr, $($acc:tt)* }; state: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $v, $($acc)* }; $($($rest)*)? }
    };
    // ret
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $_old:expr, $($acc:tt)* }; ret: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $v, $($acc)* }; $($($rest)*)? }
    };
    // reserved
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $_old:expr, $($acc:tt)* }; reserved: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $v, $($acc)* }; $($($rest)*)? }
    };
    // level
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $_old:expr, $($acc:tt)* }; level: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $v, $($acc)* }; $($($rest)*)? }
    };
    // bitmap: (idx, cnt)
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $_bi:expr, bmp_cnt: $_bc:expr, $($acc:tt)* }; bitmap: ($bi:expr, $bc:expr) $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, $($acc)* }; $($($rest)*)? }
    };
    // symbol
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $_old:expr, $($acc:tt)* }; symbol: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $v, $($acc)* }; $($($rest)*)? }
    };
    // owner_type
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($_old:tt)*], $($acc:tt)* }; owner_type: $v:expr $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [some: $v], $($acc)* }; $($($rest)*)? }
    };
    // const_name
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $_old:ident, $($acc:tt)* }; const_name: $v:ident $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $v, $($acc)* }; $($($rest)*)? }
    };
    // entry_name
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $const_name:ident, entry_name: $_old:ident, $($acc:tt)* }; entry_name: $v:ident $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $const_name, entry_name: $v, $($acc)* }; $($($rest)*)? }
    };
    // args: [...]
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $const_name:ident, entry_name: $entry_name:ident, args: [$($_old:tt)*], $($acc:tt)* }; args: [$($a:expr),* $(,)?] $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $const_name, entry_name: $entry_name, args: [$($a),*], $($acc)* }; $($($rest)*)? }
    };
    // text_defaults: [(idx, "str"), ...]
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $const_name:ident, entry_name: $entry_name:ident, args: [$($args:tt)*], text_defaults: [$($_old:tt)*], $($acc:tt)* }; text_defaults: [$(($ti:expr, $tv:expr)),* $(,)?] $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $const_name, entry_name: $entry_name, args: [$($args)*], text_defaults: [$(($ti, $tv)),*], $($acc)* }; $($($rest)*)? }
    };
    // fn: implement
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $const_name:ident, entry_name: $entry_name:ident, args: [$($args:tt)*], text_defaults: [$($tds:tt)*], handler: [$($_old:tt)*], }; fn: $h:path $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $const_name, entry_name: $entry_name, args: [$($args)*], text_defaults: [$($tds)*], handler: [fn: $h], }; $($($rest)*)? }
    };
    // body: |ret, args| { ... }
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $const_name:ident, entry_name: $entry_name:ident, args: [$($args:tt)*], text_defaults: [$($tds:tt)*], handler: [$($_old:tt)*], }; body: |$r:ident, $a:ident| $b:block $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $const_name, entry_name: $entry_name, args: [$($args)*], text_defaults: [$($tds)*], handler: [body: |$r, $a| $b], }; $($($rest)*)? }
    };
    // noop (compiler-intrinsic or deprecated metadata-only command; shares `edk::cmd_noop`)
    ({ name: $name:expr, eg: $eg:expr, explain: $explain:expr, category: [$($cat:tt)*], state: $state:expr, ret: $ret:expr, reserved: $reserved:expr, level: $level:expr, bmp_idx: $bi:expr, bmp_cnt: $bc:expr, symbol: $symbol:expr, owner_type: [$($owner:tt)*], const_name: $const_name:ident, entry_name: $entry_name:ident, args: [$($args:tt)*], text_defaults: [$($tds:tt)*], handler: [$($_old:tt)*], }; noop $(, $($rest:tt)*)?) => {
        $crate::__edk_raw_cmd_parse! { { name: $name, eg: $eg, explain: $explain, category: [$($cat)*], state: $state, ret: $ret, reserved: $reserved, level: $level, bmp_idx: $bi, bmp_cnt: $bc, symbol: $symbol, owner_type: [$($owner)*], const_name: $const_name, entry_name: $entry_name, args: [$($args)*], text_defaults: [$($tds)*], handler: [noop], }; $($($rest)*)? }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_category {
    ([set: $c:expr], [$($owner:tt)*]) => { ($c) as i16 };
    ([auto], [some: $ot:expr]) => { -1i16 };
    ([auto], [none]) => { 1i16 };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_owner {
    ([some: $ot:expr]) => { ::core::option::Option::Some(($ot) as i32) };
    ([none]) => { ::core::option::Option::None };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_func_ptr {
    ([noop], $entry_name:ident) => {
        $crate::cmd_noop
    };
    ([$($other:tt)*], $entry_name:ident) => {
        $entry_name
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_emit_fn {
    ([noop], $entry_name:ident, $symbol:expr) => {
        #[allow(unexpected_cfgs, unused_variables, clippy::not_unsafe_ptr_arg_deref)]
        #[cfg(feature = "static-lib")]
        #[export_name = $symbol]
        pub unsafe extern "C" fn $entry_name(
            ret: *mut $crate::abi::MDataInf,
            argc: i32,
            args: *mut $crate::abi::MDataInf,
        ) {
            unsafe { $crate::cmd_noop(ret, argc, args) };
        }
    };
    ([$($handler:tt)*], $entry_name:ident, $symbol:expr) => {
        #[allow(unexpected_cfgs, unused_variables, clippy::not_unsafe_ptr_arg_deref)]
        #[cfg_attr(feature = "static-lib", export_name = $symbol)]
        pub unsafe extern "C" fn $entry_name(
            ret: *mut $crate::abi::MDataInf,
            argc: i32,
            args: *mut $crate::abi::MDataInf,
        ) {
            let __edk_res = ::std::panic::catch_unwind(::std::panic::AssertUnwindSafe(|| {
                let __edk_args: &[$crate::abi::MDataInf] = if args.is_null() || argc <= 0 {
                    &[]
                } else {
                    unsafe {
                        ::core::slice::from_raw_parts(
                            args as *const $crate::abi::MDataInf,
                            argc as usize,
                        )
                    }
                };
                $crate::__edk_raw_cmd_invoke!([$($handler)*], ret, __edk_args);
            }));
            if let ::core::result::Result::Err(__edk_payload) = __edk_res {
                $crate::host::report_panic(__edk_payload);
            }
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_invoke {
    ([fn: $h:path], $ret:ident, $args:ident) => {
        $h($ret, $args);
    };
    ([body: |$r:ident, $a:ident| $b:block], $ret:ident, $args:ident) => {{
        let $r: *mut $crate::abi::MDataInf = $ret;
        let $a: &[$crate::abi::MDataInf] = $args;
        $b
    }};
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_raw_cmd_emit {
    // Case 1: has non-empty text_defaults (emits SyncTable + pub fn init_text_defaults)
    (
        name: $name:expr,
        eg: $eg:expr,
        explain: $explain:expr,
        category: [$($cat:tt)*],
        state: $state:expr,
        ret: $ret:expr,
        reserved: $reserved:expr,
        level: $level:expr,
        bmp_idx: $bmp_idx:expr,
        bmp_cnt: $bmp_cnt:expr,
        symbol: $symbol:expr,
        owner_type: [$($owner:tt)*],
        const_name: $const_name:ident,
        entry_name: $entry_name:ident,
        args: [$($arg:expr),+],
        text_defaults: [$(($ti:expr, $tv:expr)),+],
        handler: [$($handler:tt)*],
    ) => {
        static __EDK_RAW_ARGS: $crate::SyncTable<
            [$crate::abi::ArgInfo; $crate::__edk_count!($($arg),+)]
        > = $crate::SyncTable::new([$($arg),+]);

        pub fn init_text_defaults(info: &mut $crate::abi::CmdInfo) {
            unsafe {
                let args = &mut *__EDK_RAW_ARGS.get();
                $(
                    args[$ti].default_value = $crate::cstr!($tv) as isize;
                )+
                info.begin_arg_info = args.as_ptr();
            }
        }

        #[allow(non_upper_case_globals)]
        pub const $const_name: $crate::CmdEntry = $crate::CmdEntry {
            info: $crate::abi::CmdInfo {
                name: $crate::opt_cstr!($name),
                eg_name: $crate::opt_cstr!($eg),
                explain: $crate::opt_cstr!($explain),
                category: $crate::__edk_raw_cmd_category!([$($cat)*], [$($owner)*]),
                state: $state,
                ret_val_type: $ret,
                reserved: ($reserved) as u16,
                user_level: $level,
                bitmap_index: ($bmp_idx) as i16,
                bitmap_count: ($bmp_cnt) as i16,
                arg_count: $crate::__edk_count!($($arg),+) as i32,
                begin_arg_info: ::core::ptr::null(),
            },
            func: $crate::__edk_raw_cmd_func_ptr!([$($handler)*], $entry_name),
            symbol: $crate::cstr!($symbol),
            owner_type: $crate::__edk_raw_cmd_owner!([$($owner)*]),
        };

        $crate::__edk_raw_cmd_emit_fn!([$($handler)*], $entry_name, $symbol);
    };

    // Case 2: non-empty args, no text_defaults (uses local static inside const -> zero name clash)
    (
        name: $name:expr,
        eg: $eg:expr,
        explain: $explain:expr,
        category: [$($cat:tt)*],
        state: $state:expr,
        ret: $ret:expr,
        reserved: $reserved:expr,
        level: $level:expr,
        bmp_idx: $bmp_idx:expr,
        bmp_cnt: $bmp_cnt:expr,
        symbol: $symbol:expr,
        owner_type: [$($owner:tt)*],
        const_name: $const_name:ident,
        entry_name: $entry_name:ident,
        args: [$($arg:expr),+],
        text_defaults: [],
        handler: [$($handler:tt)*],
    ) => {
        #[allow(non_upper_case_globals)]
        pub const $const_name: $crate::CmdEntry = $crate::CmdEntry {
            info: $crate::abi::CmdInfo {
                name: $crate::opt_cstr!($name),
                eg_name: $crate::opt_cstr!($eg),
                explain: $crate::opt_cstr!($explain),
                category: $crate::__edk_raw_cmd_category!([$($cat)*], [$($owner)*]),
                state: $state,
                ret_val_type: $ret,
                reserved: ($reserved) as u16,
                user_level: $level,
                bitmap_index: ($bmp_idx) as i16,
                bitmap_count: ($bmp_cnt) as i16,
                arg_count: $crate::__edk_count!($($arg),+) as i32,
                begin_arg_info: {
                    static __EDK_ARGS: [$crate::abi::ArgInfo; $crate::__edk_count!($($arg),+)] =
                        [$($arg),+];
                    __EDK_ARGS.as_ptr()
                },
            },
            func: $crate::__edk_raw_cmd_func_ptr!([$($handler)*], $entry_name),
            symbol: $crate::cstr!($symbol),
            owner_type: $crate::__edk_raw_cmd_owner!([$($owner)*]),
        };

        $crate::__edk_raw_cmd_emit_fn!([$($handler)*], $entry_name, $symbol);
    };

    // Case 3: zero args
    (
        name: $name:expr,
        eg: $eg:expr,
        explain: $explain:expr,
        category: [$($cat:tt)*],
        state: $state:expr,
        ret: $ret:expr,
        reserved: $reserved:expr,
        level: $level:expr,
        bmp_idx: $bmp_idx:expr,
        bmp_cnt: $bmp_cnt:expr,
        symbol: $symbol:expr,
        owner_type: [$($owner:tt)*],
        const_name: $const_name:ident,
        entry_name: $entry_name:ident,
        args: [],
        text_defaults: [],
        handler: [$($handler:tt)*],
    ) => {
        #[allow(non_upper_case_globals)]
        pub const $const_name: $crate::CmdEntry = $crate::CmdEntry {
            info: $crate::abi::CmdInfo {
                name: $crate::opt_cstr!($name),
                eg_name: $crate::opt_cstr!($eg),
                explain: $crate::opt_cstr!($explain),
                category: $crate::__edk_raw_cmd_category!([$($cat)*], [$($owner)*]),
                state: $state,
                ret_val_type: $ret,
                reserved: ($reserved) as u16,
                user_level: $level,
                bitmap_index: ($bmp_idx) as i16,
                bitmap_count: ($bmp_cnt) as i16,
                arg_count: 0,
                begin_arg_info: ::core::ptr::null(),
            },
            func: $crate::__edk_raw_cmd_func_ptr!([$($handler)*], $entry_name),
            symbol: $crate::cstr!($symbol),
            owner_type: $crate::__edk_raw_cmd_owner!([$($owner)*]),
        };

        $crate::__edk_raw_cmd_emit_fn!([$($handler)*], $entry_name, $symbol);
    };
}
