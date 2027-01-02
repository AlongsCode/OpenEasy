//! UI component interface export (`edk_unit_interface!`) and stub generator (`edk_unit_stubs!`).

/// Defines a UI component's `PFN_GET_INTERFACE` function and exports it under
/// Easy Language's static-link symbol convention ONLY when `feature = "static-lib"`
/// is enabled:
/// - Win32 x86 COFF: `_<stem>_GetInterface_<EgName>@4`
/// - Win64 x64 COFF: `<stem>_GetInterface_<EgName>`
///
/// In dynamic `.fne` builds (`not(feature = "static-lib")`), the function is not
/// exported so undecorated `GetNewInf` remains the sole `.fne` export.
#[macro_export]
macro_rules! edk_unit_interface {
    ($vis:vis fn $fn_name:ident, stem = $stem:ident, eg = $eg:ident, |$id:ident| $body:block) => {
        $crate::edk_unit_interface!(
            $vis fn $fn_name,
            stem = $stem,
            eg = $eg,
            |$id: $crate::abi::InterfaceId| $body
        );
    };
    ($vis:vis fn $fn_name:ident, stem = $stem:ident, eg = $eg:ident, |$id:ident : $id_ty:ty| $body:block) => {
        #[allow(unexpected_cfgs)]
        #[cfg_attr(
            feature = "static-lib",
            export_name = ::core::concat!(
                ::core::stringify!($stem),
                "_GetInterface_",
                ::core::stringify!($eg)
            )
        )]
        $vis unsafe extern "system" fn $fn_name(
            $id: $id_ty,
        ) -> ::core::option::Option<$crate::abi::PfnInterface> $body
    };
}

/// Generates placeholder Win32 UI component callbacks (`CreateUnit`, `PropertyUpdateUi`,
/// `NotifyPropertyChanged`, `GetPropertyData`, `GetAllPropertyData`, `LangCnv`) plus the
/// `PFN_GET_INTERFACE` dispatcher in **one line** (replaces ~100 lines of scaffold stub).
///
/// Forms:
/// - `edk::edk_unit_stubs!(krnln, Button);` -> defines `pub unsafe extern "system" fn get_interface`
/// - `edk::edk_unit_stubs!(krnln, Button, get_interface);` -> custom fn name
#[macro_export]
macro_rules! edk_unit_stubs {
    ($stem:ident, $eg:ident) => {
        $crate::edk_unit_stubs!($stem, $eg, get_interface);
    };
    ($stem:ident, $eg:ident, $fn_name:ident) => {
        $crate::edk_unit_interface! {
            pub fn $fn_name,
            stem = $stem,
            eg = $eg,
            |id| {
                #[allow(unused_variables)]
                unsafe extern "system" fn create_unit(
                    all_data: *mut $crate::abi::Byte,
                    all_data_size: i32,
                    style: $crate::abi::Dword,
                    parent_wnd: $crate::abi::Handle,
                    id: u32,
                    menu: $crate::abi::Handle,
                    x: i32,
                    y: i32,
                    cx: i32,
                    cy: i32,
                    win_form_id: $crate::abi::Dword,
                    unit_id: $crate::abi::Dword,
                    design_wnd: $crate::abi::Handle,
                    in_design_mode: $crate::abi::Bool,
                ) -> $crate::abi::HUnit {
                    0
                }
                #[allow(unused_variables)]
                unsafe extern "system" fn property_update_ui(
                    h_unit: $crate::abi::HUnit,
                    property_index: i32,
                ) -> $crate::abi::Bool {
                    1
                }
                #[allow(unused_variables)]
                unsafe extern "system" fn notify_property_changed(
                    h_unit: $crate::abi::HUnit,
                    property_index: i32,
                    property_value: *mut $crate::abi::UnitPropertyValue,
                    tip_text: *mut *mut ::core::ffi::c_char,
                ) -> $crate::abi::Bool {
                    0
                }
                #[allow(unused_variables)]
                unsafe extern "system" fn get_property_data(
                    h_unit: $crate::abi::HUnit,
                    property_index: i32,
                    property_value: *mut $crate::abi::UnitPropertyValue,
                ) -> $crate::abi::Bool {
                    0
                }
                #[allow(unused_variables)]
                unsafe extern "system" fn get_all_property_data(
                    h_unit: $crate::abi::HUnit,
                ) -> $crate::abi::Handle {
                    ::core::ptr::null_mut()
                }
                #[allow(unused_variables)]
                unsafe extern "system" fn lang_cnv(
                    all_data: *mut $crate::abi::Byte,
                    all_data_size: *mut i32,
                    fn_cnv: ::core::option::Option<$crate::abi::PfnCnv>,
                    param: isize,
                ) -> $crate::abi::Handle {
                    ::core::ptr::null_mut()
                }

                match id {
                    $crate::abi::InterfaceId::CREATE_UNIT => {
                        ::core::option::Option::Some(::core::mem::transmute::<
                            $crate::abi::PfnCreateUnit,
                            $crate::abi::PfnInterface,
                        >(create_unit))
                    }
                    $crate::abi::InterfaceId::PROPERTY_UPDATE_UI => {
                        ::core::option::Option::Some(::core::mem::transmute::<
                            $crate::abi::PfnPropertyUpdateUi,
                            $crate::abi::PfnInterface,
                        >(property_update_ui))
                    }
                    $crate::abi::InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                        ::core::option::Option::Some(::core::mem::transmute::<
                            $crate::abi::PfnNotifyPropertyChanged,
                            $crate::abi::PfnInterface,
                        >(notify_property_changed))
                    }
                    $crate::abi::InterfaceId::GET_PROPERTY_DATA => {
                        ::core::option::Option::Some(::core::mem::transmute::<
                            $crate::abi::PfnGetPropertyData,
                            $crate::abi::PfnInterface,
                        >(get_property_data))
                    }
                    $crate::abi::InterfaceId::GET_ALL_PROPERTY_DATA => {
                        ::core::option::Option::Some(::core::mem::transmute::<
                            $crate::abi::PfnGetAllPropertyData,
                            $crate::abi::PfnInterface,
                        >(get_all_property_data))
                    }
                    $crate::abi::InterfaceId::LANG_CNV => {
                        ::core::option::Option::Some(::core::mem::transmute::<
                            $crate::abi::PfnLangCnv,
                            $crate::abi::PfnInterface,
                        >(lang_cnv))
                    }
                    _ => ::core::option::Option::None,
                }
            }
        }
    };
}
