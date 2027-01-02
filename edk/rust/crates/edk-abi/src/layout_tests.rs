//! Compile-time C ABI layout verification (`size_of` / `offset_of!`) and unit tests.

use core::ffi::c_void;
use core::mem::{offset_of, size_of};

use crate::*;

// ============================================================================
// 1. Core ABI Compile-Time Layout Verification (mirrors abi.hpp static_asserts)
// ============================================================================

const _: () = {
    assert!(size_of::<Handle>() == size_of::<*const c_void>());
    assert!(size_of::<HUnit>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyRet>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyParam>() == size_of::<*const c_void>());
    assert!(size_of::<Lang>() == 4);
    assert!(size_of::<OsFlag>() == 4);
    assert!(size_of::<CommandLevel>() == 2);
    assert!(size_of::<ArgState>() == 4);
    assert!(size_of::<CommandState>() == 2);
    assert!(size_of::<DataTypeState>() == 4);
    assert!(size_of::<ElementState>() == 4);
    assert!(size_of::<ConstType>() == 2);
    assert!(size_of::<LibState>() == 4);
    assert!(size_of::<InterfaceId>() == 4);
    assert!(size_of::<PropertyKind>() == 2);
    assert!(size_of::<PropertyState>() == 2);
    assert!(size_of::<EventState>() == 4);
    assert!(size_of::<EventArgState>() == 4);
    assert!(size_of::<LangCnvFlag>() == 4);
    assert!(size_of::<DataTypeKind>() == 4);
    assert!(size_of::<NotifyLib>() == 4);
    assert!(size_of::<ProgramType>() == 4);
    assert!(size_of::<NotifySys>() == 4);
    assert!(size_of::<NotifyUnit>() == 4);
    assert!(size_of::<NasPathKind>() == size_of::<NotifyParam>());
    assert!(size_of::<AddNewElementType>() == 4);
    assert!(size_of::<NewVarExtentType>() == 4);
    assert!(size_of::<EventArgValueFlag>() == 4);
    assert!(size_of::<JsonKind>() == 4);
    assert!(size_of::<DateTime>() == 8);
    assert!(JSON_DATA_TYPE == 0x0001_0034);
    assert!(K_JSON_DATA_TYPE == 0x0001_0034);
    assert!(JSON_ABI_VERSION == 1);
    assert!(K_JSON_ABI_VERSION == 1);
    assert!(size_of::<JsonHandle>() == size_of::<*const c_void>());
    assert!(size_of::<JsonBox>() == size_of::<*mut JsonHandle>());
    assert!(offset_of!(JsonBox, handle) == 0);
    assert!(offset_of!(JsonVTable, abi_version) == 0);
    assert!(offset_of!(JsonVTable, struct_size) == 4);
    assert!(offset_of!(JsonVTable, create_null) == 8);
    assert!(size_of::<JsonVTable>() == 8 + 40 * size_of::<*const c_void>());
    assert!(offset_of!(JsonVTable, path_remove) == 8 + 39 * size_of::<*const c_void>());
};

#[cfg(target_pointer_width = "32")]
const _: () = {
    assert!(size_of::<UnitRef>() == 8);
    assert!(size_of::<StatementCallData>() == 8);
    assert!(size_of::<MDataInf>() == 12);
    assert!(offset_of!(MDataInf, dt_data_type) == 8);
    assert!(size_of::<LibInfo>() == 144);
    assert!(size_of::<LibInfo2>() == 160);
    assert!(offset_of!(LibInfo, guid) == 0x04);
    assert!(offset_of!(LibInfo, name) == 0x24);
    assert!(offset_of!(LibInfo, language) == 0x28);
    assert!(offset_of!(LibInfo, state) == 0x30);
    assert!(offset_of!(LibInfo, data_type_count) == 0x54);
    assert!(offset_of!(LibInfo, data_type) == 0x58);
    assert!(offset_of!(LibInfo, cmd_count) == 0x64);
    assert!(offset_of!(LibInfo, cmds_func) == 0x6C);
    assert!(offset_of!(LibInfo, notify) == 0x78);
    assert!(size_of::<LibDataTypeInfo>() == 56);
    assert!(offset_of!(LibDataTypeInfo, state) == 0x14);
    assert!(offset_of!(LibDataTypeInfo, get_interface) == 0x2C);
    assert!(size_of::<LibDataTypeElement>() == 28);
    assert!(offset_of!(LibDataTypeElement, state) == 0x14);
    assert!(size_of::<UnitProperty>() == 20);
    assert!(offset_of!(UnitProperty, state) == 0x0E);
    assert!(size_of::<UnitPropertyValue>() == 8);
    assert!(size_of::<CmdInfo>() == 36);
    assert!(offset_of!(CmdInfo, state) == 0x0E);
    assert!(size_of::<ArgInfo>() == 24);
    assert!(offset_of!(ArgInfo, state) == 0x14);
    assert!(size_of::<EventArgInfo>() == 12);
    assert!(offset_of!(EventArgInfo, state) == 0x08);
    assert!(size_of::<EventInfo>() == 20);
    assert!(offset_of!(EventInfo, state) == 0x08);
    assert!(size_of::<EventArgInfo2>() == 16);
    assert!(offset_of!(EventArgInfo2, state) == 0x08);
    assert!(size_of::<EventInfo2>() == 24);
    assert!(offset_of!(EventInfo2, state) == 0x08);
    // MSVC x86 aligns f64 to 8 bytes (32B); System V i386 aligns f64 to 4 bytes (28B).
    #[cfg(target_env = "msvc")]
    assert!(size_of::<LibConstInfo>() == 32);
    assert!(size_of::<MData>() == 8);
    assert!(size_of::<EventNotify>() == 44);
    assert!(size_of::<EventArgValue>() == 16);
    assert!(offset_of!(EventArgValue, state) == 0x0C);
    assert!(size_of::<EventNotify2>() == 224);
    assert!(size_of::<ImageDecodeRequest>() == 12);
    assert!(size_of::<DecodedImageRgba>() == 24);
    assert!(size_of::<JsonHandle>() == 4);
    assert!(size_of::<JsonBox>() == 4);
    assert!(size_of::<JsonVTable>() == 168);
    assert!(offset_of!(JsonVTable, path_remove) == 164);
};

#[cfg(target_pointer_width = "64")]
const _: () = {
    assert!(size_of::<UnitRef>() == 8);
    assert!(size_of::<StatementCallData>() == 16);
    assert!(size_of::<MDataInf>() == 20);
    assert!(offset_of!(MDataInf, dt_data_type) == 16);
    assert!(size_of::<LibInfo>() == 264);
    assert!(size_of::<LibInfo2>() == 296);
    assert!(offset_of!(LibInfo, guid) == 0x08);
    assert!(offset_of!(LibInfo, name) == 0x30);
    assert!(offset_of!(LibInfo, language) == 0x38);
    assert!(offset_of!(LibInfo, state) == 0x48);
    assert!(offset_of!(LibInfo, data_type_count) == 0x90);
    assert!(offset_of!(LibInfo, data_type) == 0x98);
    assert!(offset_of!(LibInfo, cmd_count) == 0xB0);
    assert!(offset_of!(LibInfo, cmds_func) == 0xC0);
    assert!(offset_of!(LibInfo, notify) == 0xD8);
    assert!(size_of::<LibDataTypeInfo>() == 104);
    assert!(offset_of!(LibDataTypeInfo, state) == 0x28);
    assert!(offset_of!(LibDataTypeInfo, get_interface) == 0x50);
    assert!(size_of::<LibDataTypeElement>() == 56);
    assert!(offset_of!(LibDataTypeElement, state) == 0x28);
    assert!(size_of::<UnitProperty>() == 40);
    assert!(offset_of!(UnitProperty, state) == 0x1A);
    assert!(size_of::<UnitPropertyValue>() == 16);
    assert!(size_of::<CmdInfo>() == 56);
    assert!(offset_of!(CmdInfo, state) == 0x1A);
    assert!(size_of::<ArgInfo>() == 40);
    assert!(offset_of!(ArgInfo, state) == 0x20);
    assert!(size_of::<EventArgInfo>() == 24);
    assert!(offset_of!(EventArgInfo, state) == 0x10);
    assert!(size_of::<EventInfo>() == 32);
    assert!(offset_of!(EventInfo, state) == 0x10);
    assert!(size_of::<EventArgInfo2>() == 24);
    assert!(offset_of!(EventArgInfo2, state) == 0x10);
    assert!(size_of::<EventInfo2>() == 40);
    assert!(offset_of!(EventInfo2, state) == 0x10);
    assert!(size_of::<LibConstInfo>() == 48);
    assert!(size_of::<MData>() == 16);
    assert!(size_of::<EventNotify>() == 44);
    assert!(size_of::<EventArgValue>() == 24);
    assert!(offset_of!(EventArgValue, state) == 0x14);
    assert!(size_of::<EventNotify2>() == 328);
    assert!(size_of::<ImageDecodeRequest>() == 16);
    assert!(size_of::<DecodedImageRgba>() == 32);
    assert!(size_of::<JsonHandle>() == 8);
    assert!(size_of::<JsonBox>() == 8);
    assert!(size_of::<JsonVTable>() == 328);
    assert!(offset_of!(JsonVTable, path_remove) == 320);
};

// ============================================================================
// 2. Extended ABI Structs Compile-Time Layout Verification
// ============================================================================

const _: () = {
    assert!(size_of::<ReflectAttrKv>() == 2 * size_of::<*const c_void>());
    assert!(size_of::<ReflectFieldDesc>() == 4 * size_of::<*const c_void>() + 24);
    assert!(size_of::<ReflectStructDesc>() == 5 * size_of::<*const c_void>() + 32);
    assert!(size_of::<ReflectStructArg>() == 2 * size_of::<*const c_void>() + 16);
    assert!(offset_of!(ReflectFieldDesc, attrs) == REFLECT_FIELD_DESC_V1_SIZE);
    assert!(offset_of!(ReflectStructDesc, attrs) == REFLECT_STRUCT_DESC_V1_SIZE);

    assert!(size_of::<AttrSchemaItem>() == 6 * size_of::<*const c_void>() + 16);
    assert!(offset_of!(AttrSchemaItem, hook_cmd_slot) == 6 * size_of::<*const c_void>() + 8);
    assert!(size_of::<AttrSchemaTable>() == offset_of!(AttrSchemaTable, item_size) + 8);
    assert!(size_of::<AttrHookParamDesc>() == 3 * size_of::<*const c_void>() + 8);
    assert!(size_of::<AttrHookRegistration>() == 10 * size_of::<*const c_void>() + 40);

    assert!(ERROR_INFO_DATA_TYPE == 0x0001_0035);
    assert!(size_of::<ErrorInfoData>() == 4 + 3 * size_of::<*const c_void>());
    assert!(size_of::<AsyncVTable>() == 8 + 22 * size_of::<*const c_void>());

    assert!(TIMER_DATA_TYPE == 0x0001_0036);
    assert!(size_of::<UiTimerHostVTable>() == 8 + 2 * size_of::<*const c_void>());

    assert!(size_of::<PlatformOverride>() == 24);
    assert!(offset_of!(PlatformOverride, os_mask) == 16);
    assert!(offset_of!(PlatformSupportTable, lib_os) == 8);
    assert!(offset_of!(PlatformSupportTable, default_cmd_os) == 16);
    assert!(offset_of!(PlatformSupportTable, default_type_os) == 24);
    assert!(offset_of!(PlatformSupportTable, override_count) == 32);
    assert!(offset_of!(PlatformSupportTable, table_flags) == 36);
    assert!(offset_of!(PlatformSupportTable, overrides) == 40);

    let p = size_of::<*const c_void>();
    assert!(size_of::<ServiceDesc>() == 16 + 4 * p);
    assert!(offset_of!(ServiceDesc, struct_size) == 0);
    assert!(offset_of!(ServiceDesc, version) == 4);
    assert!(offset_of!(ServiceDesc, flags) == 8);
    assert!(offset_of!(ServiceDesc, reserved) == 12);
    assert!(offset_of!(ServiceDesc, name) == 16);
    assert!(offset_of!(ServiceDesc, vtable) == 16 + p);
    assert!(offset_of!(ServiceDesc, shutdown) == 16 + 2 * p);
    assert!(offset_of!(ServiceDesc, user_data) == 16 + 3 * p);

    assert!(size_of::<ServiceQuery>() == 16 + 2 * p);
    assert!(offset_of!(ServiceQuery, struct_size) == 0);
    assert!(offset_of!(ServiceQuery, min_version) == 4);
    assert!(offset_of!(ServiceQuery, name) == 8);
    assert!(offset_of!(ServiceQuery, out_version) == 8 + p);
    assert!(offset_of!(ServiceQuery, out_flags) == 12 + p);
    assert!(offset_of!(ServiceQuery, out_vtable) == 16 + p);

    #[cfg(target_pointer_width = "32")]
    {
        assert!(size_of::<ServiceDesc>() == 32);
        assert!(size_of::<ServiceQuery>() == 24);
    }
    #[cfg(target_pointer_width = "64")]
    {
        assert!(size_of::<ServiceDesc>() == 48);
        assert!(size_of::<ServiceQuery>() == 32);
    }
};

// ============================================================================
// 3. Unit Tests
// ============================================================================

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn data_type_kind_and_local_type() {
        assert_eq!(local_type(0), 1);
        assert_eq!(local_type(2), 3);
        assert_eq!(get_data_type_kind(SDT_NULL), DataTypeKind::NULL);
        assert_eq!(get_data_type_kind(SDT_INT), DataTypeKind::SYSTEM);
        assert_eq!(get_data_type_kind(0x4000_0001), DataTypeKind::USER);
        assert_eq!(get_data_type_kind(local_type(0)), DataTypeKind::LIBRARY);
    }

    #[test]
    fn property_kind_mapping() {
        assert_eq!(unit_property_data_type(PropertyKind::INT), SDT_INT);
        assert_eq!(unit_property_data_type(PropertyKind::COLOR_BACK), SDT_INT);
        assert_eq!(unit_property_data_type(PropertyKind::DOUBLE), SDT_DOUBLE);
        assert_eq!(unit_property_data_type(PropertyKind::BOOL), SDT_BOOL);
        assert_eq!(unit_property_data_type(PropertyKind::DATE_TIME), SDT_DATE_TIME);
        assert_eq!(unit_property_data_type(PropertyKind::TEXT), SDT_TEXT);
        assert_eq!(unit_property_data_type(PropertyKind::FONT), FONT_DATA_TYPE);
        assert_eq!(unit_property_data_type(PropertyKind::PIC), SDT_BIN);
        assert!(is_unit_text_property(PropertyKind::TEXT));
        assert!(is_unit_binary_property(PropertyKind::PIC));
        assert!(is_unit_binary_property(PropertyKind::FONT));
        assert!(!is_unit_binary_property(PropertyKind::CURSOR));
    }

    #[test]
    fn os_flag_shifts_and_legacy_conversion() {
        assert_eq!(cmd_os(OsFlag::WINDOWS), CommandState::OS_WIN);
        assert_eq!(prop_os(OsFlag::WINDOWS), PropertyState::OS_WINDOWS);
        assert_eq!(event_os(OsFlag::WINDOWS), EventState::OS_WINDOWS);
        assert_eq!(dt_os(OsFlag::WINDOWS), DataTypeState::OS_WIN);
        assert_eq!(lib_os(OsFlag::WINDOWS), LibState::OS_WIN);
        assert_eq!(cmd_os(OsFlag::ANDROID), CommandState::OS_ANDROID);
        assert_eq!(dt_os(OsFlag::ANDROID), DataTypeState::OS_ANDROID);
        assert_eq!(lib_os(OsFlag::ANDROID), LibState::OS_ANDROID);
        assert_eq!(cmd_os(OsFlag::ALL), CommandState::OS_ALL);
        assert_eq!(from_legacy_os_bits(OsFlag::ALL.raw()), ExtOs::LEGACY_ALL.raw());
        assert_eq!(
            to_legacy_os_bits(
                ExtOs::WINDOWS.raw() | ExtOs::ANDROID.raw() | ExtOs::HARMONY_OS.raw()
            ),
            OsFlag::WINDOWS.raw() | OsFlag::ANDROID.raw()
        );
    }

    #[test]
    fn core_abi_struct_layout_runtime_check() {
        let ptr_sz = size_of::<*const c_void>();
        assert_eq!(size_of::<UnitRef>(), 8);
        assert_eq!(size_of::<MDataInf>(), 2 * ptr_sz + 4);
        assert_eq!(offset_of!(MDataInf, dt_data_type), 2 * ptr_sz);
        assert_eq!(size_of::<JsonVTable>(), 8 + 40 * ptr_sz);
        assert_eq!(size_of::<AsyncVTable>(), 8 + 22 * ptr_sz);
        assert_eq!(size_of::<ServiceDesc>(), 16 + 4 * ptr_sz);
        assert_eq!(size_of::<ServiceQuery>(), 16 + 2 * ptr_sz);
    }
}
