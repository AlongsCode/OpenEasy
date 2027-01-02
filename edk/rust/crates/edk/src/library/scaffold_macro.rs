//! Modular / scaffolded support library registration macro (`edk_scaffold_library!`).

/// Concise support library registration macro designed for modular / scaffolded
/// support libraries whose tables live in `commands::COMMANDS`, `constants::CONSTANTS`,
/// and `types::TYPES`.
///
/// Supports:
/// - Both plain `static TYPES: [LibDataTypeInfo; N]` and `SyncTable<[LibDataTypeInfo; N]>`
///   via the exact same `data_types: types::TYPES` syntax (plus `data_types: []` / omitted)
/// - `commands: commands::COMMANDS` (works for `N == 0` and `N > 0`) or `commands: []` / omitted
/// - `constants: constants::CONSTANTS` or `constants: []` / omitted
/// - Optional `init_commands: commands::init_text_defaults` and `init_types: types::init_text_defaults`
///   invoked once via `std::sync::Once` on first `edk_lib_info()` / `GetNewInf()` call
/// - Raw category strings preserving legacy bitmap prefixes: `categories: (count, "0001流程控制\0...")`,
///   or plain list `categories: ["数学", "文本"]`
/// - Exact `LibInfo` metadata fields (`rq_sys_ver`, `rq_krnl_ver`, `zip_code`..`other`, `depend_files`, `depend_libs`)
/// - Dual-mode `.fne` (`#[no_mangle] GetNewInf`) & `_static.lib` (`#[export_name = notify_name]`).
#[macro_export]
macro_rules! edk_scaffold_library {
    ($($body:tt)*) => {
        $crate::__edk_scaffold_parse! {
            {
                notify_name: "edk_ProcessNotifyLib",
                guid: "",
                name: "",
                major: 1i32,
                minor: 0i32,
                build: 0i32,
                rq_sys_major: $crate::abi::OPENEASY_SYSTEM_MAJOR_VER,
                rq_sys_minor: $crate::abi::OPENEASY_SYSTEM_MINOR_VER,
                rq_krnl_major: $crate::abi::ERT_MAJOR_VER,
                rq_krnl_minor: $crate::abi::ERT_MINOR_VER,
                language: $crate::abi::Lang::UTF8,
                explain: "",
                state: $crate::abi::LibState::OS_WIN,
                author: "",
                zip_code: "",
                address: "",
                photo: "",
                fax: "",
                email: "",
                home_page: "",
                other: "",
                depend_libs: [none],
                depend_files: "",
                categories: [none],
                commands: [none],
                init_commands: [none],
                constants: [none],
                data_types: [none],
                init_types: [none],
                on_notify: [none],
            };
            $($body)*
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_parse {
    // End of input -> emit
    (
        {
            notify_name: $notify_name:expr,
            guid: $guid:expr,
            name: $name:expr,
            major: $major:expr,
            minor: $minor:expr,
            build: $build:expr,
            rq_sys_major: $rq_sys_major:expr,
            rq_sys_minor: $rq_sys_minor:expr,
            rq_krnl_major: $rq_krnl_major:expr,
            rq_krnl_minor: $rq_krnl_minor:expr,
            language: $language:expr,
            explain: $explain:expr,
            state: $state:expr,
            author: $author:expr,
            zip_code: $zip_code:expr,
            address: $address:expr,
            photo: $photo:expr,
            fax: $fax:expr,
            email: $email:expr,
            home_page: $home_page:expr,
            other: $other:expr,
            depend_libs: [$($dep_libs:tt)*],
            depend_files: $depend_files:expr,
            categories: [$($cats:tt)*],
            commands: [$($cmds:tt)*],
            init_commands: [$($init_cmds:tt)*],
            constants: [$($consts:tt)*],
            data_types: [$($types:tt)*],
            init_types: [$($init_types:tt)*],
            on_notify: [$($on_notify:tt)*],
        };
    ) => {
        $crate::__edk_scaffold_emit! {
            notify_name: $notify_name,
            guid: $guid,
            name: $name,
            major: $major,
            minor: $minor,
            build: $build,
            rq_sys_major: $rq_sys_major,
            rq_sys_minor: $rq_sys_minor,
            rq_krnl_major: $rq_krnl_major,
            rq_krnl_minor: $rq_krnl_minor,
            language: $language,
            explain: $explain,
            state: $state,
            author: $author,
            zip_code: $zip_code,
            address: $address,
            photo: $photo,
            fax: $fax,
            email: $email,
            home_page: $home_page,
            other: $other,
            depend_libs: [$($dep_libs)*],
            depend_files: $depend_files,
            categories: [$($cats)*],
            commands: [$($cmds)*],
            init_commands: [$($init_cmds)*],
            constants: [$($consts)*],
            data_types: [$($types)*],
            init_types: [$($init_types)*],
            on_notify: [$($on_notify)*],
        }
    };

    // notify_name
    ({ notify_name: $_o:expr, $($a:tt)* }; notify_name: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $v, $($a)* }; $($($r)*)? }
    };
    // guid
    ({ notify_name: $nn:expr, guid: $_o:expr, $($a:tt)* }; guid: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $v, $($a)* }; $($($r)*)? }
    };
    // name
    ({ notify_name: $nn:expr, guid: $g:expr, name: $_o:expr, $($a:tt)* }; name: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $v, $($a)* }; $($($r)*)? }
    };
    // version: (major, minor, build)
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $_m1:expr, minor: $_m2:expr, build: $_b:expr, $($a:tt)* }; version: ($m1:expr, $m2:expr, $b:expr) $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, $($a)* }; $($($r)*)? }
    };
    // rq_sys_ver: (major, minor)
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $_r1:expr, rq_sys_minor: $_r2:expr, $($a:tt)* }; rq_sys_ver: ($r1:expr, $r2:expr) $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, $($a)* }; $($($r)*)? }
    };
    // rq_krnl_ver: (major, minor)
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $_k1:expr, rq_krnl_minor: $_k2:expr, $($a:tt)* }; rq_krnl_ver: ($k1:expr, $k2:expr) $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, $($a)* }; $($($r)*)? }
    };
    // language
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $_o:expr, $($a:tt)* }; language: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $v, $($a)* }; $($($r)*)? }
    };
    // explain
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $_o:expr, $($a:tt)* }; explain: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $v, $($a)* }; $($($r)*)? }
    };
    // state
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $_o:expr, $($a:tt)* }; state: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $v, $($a)* }; $($($r)*)? }
    };
    // author
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $_o:expr, $($a:tt)* }; author: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $v, $($a)* }; $($($r)*)? }
    };
    // zip_code
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $_o:expr, $($a:tt)* }; zip_code: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $v, $($a)* }; $($($r)*)? }
    };
    // address
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $_o:expr, $($a:tt)* }; address: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $v, $($a)* }; $($($r)*)? }
    };
    // photo
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $_o:expr, $($a:tt)* }; photo: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $v, $($a)* }; $($($r)*)? }
    };
    // fax
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $_o:expr, $($a:tt)* }; fax: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $v, $($a)* }; $($($r)*)? }
    };
    // email
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $_o:expr, $($a:tt)* }; email: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $v, $($a)* }; $($($r)*)? }
    };
    // home_page
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $_o:expr, $($a:tt)* }; home_page: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $v, $($a)* }; $($($r)*)? }
    };
    // other
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $_o:expr, $($a:tt)* }; other: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $v, $($a)* }; $($($r)*)? }
    };
    // depend_libs: []
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($_o:tt)*], $($a:tt)* }; depend_libs: [] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [none], $($a)* }; $($($r)*)? }
    };
    // depend_libs: ["user32.lib", ...]
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($_o:tt)*], $($a:tt)* }; depend_libs: [$($d:expr),+ $(,)?] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [list: $($d),+], $($a)* }; $($($r)*)? }
    };
    // depend_files
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $_o:expr, $($a:tt)* }; depend_files: $v:expr $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $v, $($a)* }; $($($r)*)? }
    };
    // categories: []
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($_o:tt)*], $($a:tt)* }; categories: [] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [none], $($a)* }; $($($r)*)? }
    };
    // categories: ["A", "B"]
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($_o:tt)*], $($a:tt)* }; categories: [$($c:expr),+ $(,)?] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [list: $($c),+], $($a)* }; $($($r)*)? }
    };
    // categories: (count, "0001流程控制\0...")
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($_o:tt)*], $($a:tt)* }; categories: ($cnt:expr, $raw:expr) $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [raw: $cnt, $raw], $($a)* }; $($($r)*)? }
    };
    // commands: []
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($_o:tt)*], $($a:tt)* }; commands: [] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [none], $($a)* }; $($($r)*)? }
    };
    // commands: commands::COMMANDS
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($_o:tt)*], $($a:tt)* }; commands: $p:path $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [path: $p], $($a)* }; $($($r)*)? }
    };
    // init_commands: commands::init_text_defaults
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($_o:tt)*], $($a:tt)* }; init_commands: $p:path $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [fn: $p], $($a)* }; $($($r)*)? }
    };
    // constants: []
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($ic:tt)*], constants: [$($_o:tt)*], $($a:tt)* }; constants: [] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [$($ic)*], constants: [none], $($a)* }; $($($r)*)? }
    };
    // constants: constants::CONSTANTS
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($ic:tt)*], constants: [$($_o:tt)*], $($a:tt)* }; constants: $p:path $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [$($ic)*], constants: [path: $p], $($a)* }; $($($r)*)? }
    };
    // data_types: []
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($ic:tt)*], constants: [$($cs:tt)*], data_types: [$($_o:tt)*], $($a:tt)* }; data_types: [] $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [$($ic)*], constants: [$($cs)*], data_types: [none], $($a)* }; $($($r)*)? }
    };
    // data_types: types::TYPES
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($ic:tt)*], constants: [$($cs:tt)*], data_types: [$($_o:tt)*], $($a:tt)* }; data_types: $p:path $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [$($ic)*], constants: [$($cs)*], data_types: [path: $p], $($a)* }; $($($r)*)? }
    };
    // init_types: types::init_text_defaults
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($ic:tt)*], constants: [$($cs:tt)*], data_types: [$($dt:tt)*], init_types: [$($_o:tt)*], $($a:tt)* }; init_types: $p:path $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [$($ic)*], constants: [$($cs)*], data_types: [$($dt)*], init_types: [fn: $p], $($a)* }; $($($r)*)? }
    };
    // on_notify: hook
    ({ notify_name: $nn:expr, guid: $g:expr, name: $n:expr, major: $m1:expr, minor: $m2:expr, build: $b:expr, rq_sys_major: $r1:expr, rq_sys_minor: $r2:expr, rq_krnl_major: $k1:expr, rq_krnl_minor: $k2:expr, language: $l:expr, explain: $ex:expr, state: $st:expr, author: $au:expr, zip_code: $zc:expr, address: $ad:expr, photo: $ph:expr, fax: $fx:expr, email: $em:expr, home_page: $hp:expr, other: $ot:expr, depend_libs: [$($dl:tt)*], depend_files: $df:expr, categories: [$($ct:tt)*], commands: [$($cm:tt)*], init_commands: [$($ic:tt)*], constants: [$($cs:tt)*], data_types: [$($dt:tt)*], init_types: [$($it:tt)*], on_notify: [$($_o:tt)*], }; on_notify: $p:path $(, $($r:tt)*)?) => {
        $crate::__edk_scaffold_parse! { { notify_name: $nn, guid: $g, name: $n, major: $m1, minor: $m2, build: $b, rq_sys_major: $r1, rq_sys_minor: $r2, rq_krnl_major: $k1, rq_krnl_minor: $k2, language: $l, explain: $ex, state: $st, author: $au, zip_code: $zc, address: $ad, photo: $ph, fax: $fx, email: $em, home_page: $hp, other: $ot, depend_libs: [$($dl)*], depend_files: $df, categories: [$($ct)*], commands: [$($cm)*], init_commands: [$($ic)*], constants: [$($cs)*], data_types: [$($dt)*], init_types: [$($it)*], on_notify: [fn: $p], }; $($($r)*)? }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_dep_libs {
    ([none]) => { ::core::ptr::null() };
    ([list: $($d:expr),+]) => {
        ::core::concat!($($d, "\0",)+ "\0").as_ptr() as *const ::core::ffi::c_char
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_cat_count {
    ([none]) => { 0i32 };
    ([list: $($c:expr),+]) => { $crate::__edk_count!($($c),+) as i32 };
    ([raw: $cnt:expr, $raw:expr]) => { ($cnt) as i32 };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_cat_ptr {
    ([none]) => { ::core::ptr::null() };
    ([list: $($c:expr),+]) => { $crate::__edk_categories_szz!($($c),+) };
    ([raw: $cnt:expr, $raw:expr]) => {
        if ($cnt) == 0 {
            ::core::ptr::null()
        } else {
            $crate::cstr!($raw)
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_slice_count {
    ([none]) => { 0i32 };
    ([path: $p:path]) => { $p.len() as i32 };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_slice_ptr {
    ([none]) => { ::core::ptr::null() };
    ([path: $p:path]) => {
        if $p.is_empty() {
            ::core::ptr::null()
        } else {
            $p.as_ptr()
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_cmds_defs {
    ([none], [$($ic:tt)*]) => {
        const __EDK_CMD_COUNT: usize = 0;

        #[allow(unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        #[inline]
        fn __edk_get_cmd_syms_ptr() -> $crate::abi::NotifyRet {
            $crate::abi::notify_result::ERR
        }

        #[inline]
        fn __edk_run_init_cmds() {
            $crate::__edk_scaffold_init_cmds_empty!([$($ic)*]);
        }
    };
    ([path: $p:path], [none]) => {
        const __EDK_CMD_COUNT: usize = $p.len();
        static __EDK_CMD_INFOS: [$crate::abi::CmdInfo; __EDK_CMD_COUNT] =
            $crate::library::extract_cmd_infos(&$p);
        static __EDK_CMD_FUNCS: [$crate::abi::PfnExecuteCmd; __EDK_CMD_COUNT] =
            $crate::library::extract_cmd_funcs(&$p);
        #[allow(unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        static __EDK_CMD_SYMS: $crate::library::SyncPtrs<__EDK_CMD_COUNT> =
            $crate::library::SyncPtrs($crate::library::extract_cmd_syms(&$p));

        #[allow(unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        #[inline]
        fn __edk_get_cmd_syms_ptr() -> $crate::abi::NotifyRet {
            if __EDK_CMD_COUNT == 0 {
                $crate::abi::notify_result::ERR
            } else {
                __EDK_CMD_SYMS.0.as_ptr() as $crate::abi::NotifyRet
            }
        }

        #[inline]
        fn __edk_run_init_cmds() {}
    };
    ([path: $p:path], [fn: $init:path]) => {
        const __EDK_CMD_COUNT: usize = $p.len();
        static __EDK_CMD_INFOS: $crate::SyncTable<[$crate::abi::CmdInfo; __EDK_CMD_COUNT]> =
            $crate::SyncTable::new($crate::library::extract_cmd_infos(&$p));
        static __EDK_CMD_FUNCS: [$crate::abi::PfnExecuteCmd; __EDK_CMD_COUNT] =
            $crate::library::extract_cmd_funcs(&$p);
        #[allow(unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        static __EDK_CMD_SYMS: $crate::library::SyncPtrs<__EDK_CMD_COUNT> =
            $crate::library::SyncPtrs($crate::library::extract_cmd_syms(&$p));

        #[allow(unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        #[inline]
        fn __edk_get_cmd_syms_ptr() -> $crate::abi::NotifyRet {
            if __EDK_CMD_COUNT == 0 {
                $crate::abi::notify_result::ERR
            } else {
                __EDK_CMD_SYMS.0.as_ptr() as $crate::abi::NotifyRet
            }
        }

        #[inline]
        fn __edk_run_init_cmds() {
            unsafe {
                $init(&mut *__EDK_CMD_INFOS.get());
            }
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_cmd_infos_ptr {
    ([none], [$($ic:tt)*]) => {
        ::core::ptr::null()
    };
    ([path: $p:path], [none]) => {
        if __EDK_CMD_COUNT == 0 {
            ::core::ptr::null()
        } else {
            __EDK_CMD_INFOS.as_ptr()
        }
    };
    ([path: $p:path], [fn: $init:path]) => {
        __EDK_CMD_INFOS.as_ptr()
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_cmd_funcs_ptr {
    ([none]) => {
        ::core::ptr::null()
    };
    ([path: $p:path]) => {
        if __EDK_CMD_COUNT == 0 {
            ::core::ptr::null()
        } else {
            __EDK_CMD_FUNCS.as_ptr()
        }
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_init_cmds_empty {
    ([none]) => {};
    ([fn: $init:path]) => {
        $init(&mut []);
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_init_types {
    ([none]) => {};
    ([fn: $init:path]) => {
        $init();
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_user_notify {
    ([none], $msg:ident, $p1:ident, $p2:ident) => {
        $crate::abi::notify_result::ERR
    };
    ([fn: $hook:path], $msg:ident, $p1:ident, $p2:ident) => {
        $hook($msg, $p1, $p2)
    };
}

#[doc(hidden)]
#[macro_export]
macro_rules! __edk_scaffold_emit {
    (
        notify_name: $notify_name:expr,
        guid: $guid:expr,
        name: $name:expr,
        major: $major:expr,
        minor: $minor:expr,
        build: $build:expr,
        rq_sys_major: $rq_sys_major:expr,
        rq_sys_minor: $rq_sys_minor:expr,
        rq_krnl_major: $rq_krnl_major:expr,
        rq_krnl_minor: $rq_krnl_minor:expr,
        language: $language:expr,
        explain: $explain:expr,
        state: $state:expr,
        author: $author:expr,
        zip_code: $zip_code:expr,
        address: $address:expr,
        photo: $photo:expr,
        fax: $fax:expr,
        email: $email:expr,
        home_page: $home_page:expr,
        other: $other:expr,
        depend_libs: [$($dep_libs:tt)*],
        depend_files: $depend_files:expr,
        categories: [$($cats:tt)*],
        commands: [$($cmds:tt)*],
        init_commands: [$($init_cmds:tt)*],
        constants: [$($consts:tt)*],
        data_types: [$($types:tt)*],
        init_types: [$($init_types:tt)*],
        on_notify: [$($on_notify:tt)*],
    ) => {
        $crate::__edk_scaffold_cmds_defs!([$($cmds)*], [$($init_cmds)*]);

        const __EDK_NOTIFY_NAME: *const ::core::ffi::c_char = $crate::cstr!($notify_name);
        const __EDK_DEPEND_LIBS: *const ::core::ffi::c_char =
            $crate::__edk_scaffold_dep_libs!([$($dep_libs)*]);

        #[allow(non_snake_case, unexpected_cfgs, unused_variables)]
        #[cfg_attr(feature = "static-lib", export_name = $notify_name)]
        pub unsafe extern "system" fn process_notify_lib(
            msg: $crate::abi::NotifyLib,
            p1: $crate::abi::NotifyParam,
            p2: $crate::abi::NotifyParam,
        ) -> $crate::abi::NotifyRet {
            let res = ::std::panic::catch_unwind(::std::panic::AssertUnwindSafe(|| match msg {
                $crate::abi::NotifyLib::SYS_NOTIFY_FUNCTION => {
                    $crate::host::set_notify_sys_raw(p1);
                    let _ = $crate::__edk_scaffold_user_notify!([$($on_notify)*], msg, p1, p2);
                    $crate::abi::notify_result::OK
                }
                $crate::abi::NotifyLib::FREE_LIB_DATA => {
                    let _ = $crate::__edk_scaffold_user_notify!([$($on_notify)*], msg, p1, p2);
                    $crate::ui::clear_all();
                    $crate::abi::notify_result::OK
                }
                #[cfg(not(feature = "static-lib"))]
                $crate::abi::NotifyLib::GET_CMD_FUNC_NAMES => __edk_get_cmd_syms_ptr(),
                #[cfg(feature = "static-lib")]
                $crate::abi::NotifyLib::GET_CMD_FUNC_NAMES => $crate::abi::notify_result::ERR,
                $crate::abi::NotifyLib::GET_NOTIFY_LIB_FUNC_NAME => {
                    __EDK_NOTIFY_NAME as $crate::abi::NotifyRet
                }
                $crate::abi::NotifyLib::GET_DEPENDENT_LIBS => {
                    __EDK_DEPEND_LIBS as $crate::abi::NotifyRet
                }
                _ => $crate::__edk_scaffold_user_notify!([$($on_notify)*], msg, p1, p2),
            }));
            match res {
                ::core::result::Result::Ok(v) => v,
                ::core::result::Result::Err(payload) => {
                    $crate::host::report_panic(payload);
                    $crate::abi::notify_result::ERR
                }
            }
        }

        static __EDK_LIB_INFO: $crate::abi::LibInfo = $crate::abi::LibInfo {
            lib_format_ver: $crate::abi::LIB_FORMAT_VER,
            guid: $crate::opt_cstr!($guid),
            major_version: ($major) as i32,
            minor_version: ($minor) as i32,
            build_number: ($build) as i32,
            rq_sys_major_ver: ($rq_sys_major) as i32,
            rq_sys_minor_ver: ($rq_sys_minor) as i32,
            rq_sys_krnl_lib_major_ver: ($rq_krnl_major) as i32,
            rq_sys_krnl_lib_minor_ver: ($rq_krnl_minor) as i32,
            name: $crate::opt_cstr!($name),
            language: $language,
            explain: $crate::opt_cstr!($explain),
            state: $state,
            author: $crate::opt_cstr!($author),
            zip_code: $crate::opt_cstr!($zip_code),
            address: $crate::opt_cstr!($address),
            photo: $crate::opt_cstr!($photo),
            fax: $crate::opt_cstr!($fax),
            email: $crate::opt_cstr!($email),
            home_page: $crate::opt_cstr!($home_page),
            other: $crate::opt_cstr!($other),
            data_type_count: $crate::__edk_scaffold_slice_count!([$($types)*]),
            data_type: $crate::__edk_scaffold_slice_ptr!([$($types)*]),
            category_count: $crate::__edk_scaffold_cat_count!([$($cats)*]),
            category: $crate::__edk_scaffold_cat_ptr!([$($cats)*]),
            cmd_count: __EDK_CMD_COUNT as i32,
            begin_cmd_info: $crate::__edk_scaffold_cmd_infos_ptr!([$($cmds)*], [$($init_cmds)*]),
            cmds_func: $crate::__edk_scaffold_cmd_funcs_ptr!([$($cmds)*]),
            run_addin_fn: ::core::option::Option::None,
            addin_fn_info: ::core::ptr::null(),
            notify: ::core::option::Option::Some(process_notify_lib),
            super_template: ::core::option::Option::None,
            super_template_info: ::core::ptr::null(),
            lib_const_count: $crate::__edk_scaffold_slice_count!([$($consts)*]),
            lib_const: $crate::__edk_scaffold_slice_ptr!([$($consts)*]),
            depend_files: $crate::opt_cstr!($depend_files),
        };

        static __EDK_INIT_DEFAULTS: ::std::sync::Once = ::std::sync::Once::new();

        /// Returns a pointer to the static `LibInfo` descriptor (initializing any
        /// one-time text default pointers first).
        #[inline]
        pub fn edk_lib_info() -> *const $crate::abi::LibInfo {
            __EDK_INIT_DEFAULTS.call_once(|| {
                $crate::__edk_scaffold_init_types!([$($init_types)*]);
                __edk_run_init_cmds();
            });
            &__EDK_LIB_INFO as *const $crate::abi::LibInfo
        }

        #[allow(non_snake_case, unexpected_cfgs)]
        #[cfg(not(feature = "static-lib"))]
        #[no_mangle]
        pub extern "system" fn GetNewInf() -> *mut $crate::abi::LibInfo {
            edk_lib_info() as *mut $crate::abi::LibInfo
        }
    };
}
