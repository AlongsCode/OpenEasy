// ABI 布局回归：从公开头文件迁出的结构体尺寸与关键字段偏移核对，防止 C++ / Rust / Easy / MiniERT / 旧 .fne 跑偏。
#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/gui.hpp>
#include <edk/platform.hpp>
#include <edk/reflect.hpp>
#include <edk/service_registry.hpp>

#include <cstddef>
#include <cstdint>
#include <type_traits>

using namespace edk::abi;
using namespace edk::services;

// Core NotifyLib / NotifySys / SDT_* numeric ABI invariants (aligned with Rust edk-abi, Easy, MiniERT)
static_assert(Raw(NotifyLib::SysNotifyFunction) == 1);
static_assert(Raw(NotifyLib::FreeLibData) == 6);
static_assert(Raw(NotifyLib::GetCmdFuncNames) == 14);
static_assert(Raw(NotifyLib::GetNotifyLibFuncName) == 15);
static_assert(Raw(NotifyLib::GetDependentLibs) == 16);
static_assert(Raw(NotifySys::NasGetLangId) == 1004);
static_assert(Raw(NotifySys::NasGetVer) == 1005);
static_assert(Raw(NotifySys::NasGetPath) == 1006);
static_assert(Raw(NotifySys::NasGetJsonVTable) == 1035);
static_assert(Raw(NotifySys::NasGetAttrSchema) == 1040);
static_assert(Raw(NotifySys::NasGetAsyncVTable) == 1045);
static_assert(Raw(NotifySys::NasGetGuiVTable) == 1050);
static_assert(Raw(NotifySys::NasGetPlatformTable) == 1055);
static_assert(Raw(NotifySys::NasRegisterService) == 1056);
static_assert(Raw(NotifySys::NasUnregisterService) == 1057);
static_assert(Raw(NotifySys::NasQueryService) == 1058);
static_assert(Raw(NotifySys::NrsFreeAry) == 2023);
static_assert(Raw(NotifySys::NrsMalloc) == 2024);
static_assert(Raw(NotifySys::NrsMfree) == 2025);
static_assert(Raw(NotifySys::NrsMrealloc) == 2026);
static_assert(Raw(NotifySys::NrsRuntimeErr) == 2027);
static_assert(Raw(NotifySys::NrsExitProgram) == 2028);
static_assert(Raw(NotifySys::NrsGetDataTypeKind) == 2029);
static_assert(Raw(NotifySys::NrsGetPrgType) == 2030);
static_assert(Raw(NotifySys::NrsChkTabVisible) == 2039);
static_assert(Raw(NotifySys::NrsRefreshMenu) == 2040);

static_assert(sdt_null == 0u && sdt_all == 0x80000000u);
static_assert(sdt_byte == 0x80000101u && sdt_short == 0x80000201u && sdt_int == 0x80000301u);
static_assert(sdt_int64 == 0x80000401u && sdt_float == 0x80000501u && sdt_double == 0x80000601u);
static_assert(sdt_uint32 == 0x80000701u && sdt_uint64 == 0x80000801u && sdt_uint16 == 0x80000901u);
static_assert(sdt_int_ptr == 0x80000A01u && sdt_ptr == 0x80000B01u);
static_assert(sdt_bool == 0x80000002u && sdt_date_time == 0x80000003u && sdt_text == 0x80000004u);
static_assert(sdt_bin == 0x80000005u && sdt_sub_ptr == 0x80000006u && sdt_statement == 0x80000008u);
static_assert(dt_is_ary == 0x20000000u && dt_is_var == 0x20000000u);

static_assert(std::is_standard_layout_v<edk::platform::platform_override> && sizeof(edk::platform::platform_override) == 24);
static_assert(offsetof(edk::platform::platform_override, os_mask) == 16);
static_assert(std::is_standard_layout_v<edk::platform::platform_support_table>);
static_assert(offsetof(edk::platform::platform_support_table, lib_os) == 8);
static_assert(offsetof(edk::platform::platform_support_table, default_cmd_os) == 16);
static_assert(offsetof(edk::platform::platform_support_table, default_type_os) == 24);
static_assert(offsetof(edk::platform::platform_support_table, override_count) == 32);
static_assert(offsetof(edk::platform::platform_support_table, table_flags) == 36);
static_assert(offsetof(edk::platform::platform_support_table, overrides) == 40);
static_assert(std::is_standard_layout_v<edk::gui::Table> && sizeof(edk::gui::Table) == 16u + 10u * sizeof(void*));
static_assert(alignof(mdata_inf) == 1u);

static_assert(std::is_standard_layout_v<edk::reflect::attr_kv> && std::is_trivially_copyable_v<edk::reflect::attr_kv>);
static_assert(std::is_standard_layout_v<edk::reflect::field_desc> && std::is_trivially_copyable_v<edk::reflect::field_desc>);
static_assert(std::is_standard_layout_v<edk::reflect::struct_desc> && std::is_trivially_copyable_v<edk::reflect::struct_desc>);
static_assert(std::is_standard_layout_v<edk::reflect::struct_arg> && std::is_trivially_copyable_v<edk::reflect::struct_arg>);
static_assert(std::is_standard_layout_v<edk::attrs::attr_schema_item> && std::is_trivially_copyable_v<edk::attrs::attr_schema_item>);
static_assert(std::is_standard_layout_v<edk::attrs::attr_schema_table> && std::is_trivially_copyable_v<edk::attrs::attr_schema_table>);
static_assert(std::is_standard_layout_v<edk::attrs::attr_hook_param_desc> && std::is_trivially_copyable_v<edk::attrs::attr_hook_param_desc>);
static_assert(std::is_standard_layout_v<edk::attrs::attr_hook_registration> && std::is_trivially_copyable_v<edk::attrs::attr_hook_registration>);
static_assert(offsetof(edk::reflect::field_desc, attrs) == edk::reflect::kFieldDescV1Size);
static_assert(offsetof(edk::reflect::struct_desc, attrs) == edk::reflect::kStructDescV1Size);
static_assert(offsetof(edk::attrs::attr_schema_item, hook_cmd_slot) == edk::attrs::kAttrSchemaItemV1Size);
static_assert(offsetof(edk::attrs::attr_schema_table, item_size) == edk::attrs::kAttrSchemaTableV1Size);

static_assert(std::is_standard_layout_v<image_decode_request> && std::is_trivially_copyable_v<image_decode_request>);
static_assert(std::is_standard_layout_v<decoded_image_rgba> && std::is_trivially_copyable_v<decoded_image_rgba>);
static_assert(std::is_standard_layout_v<json_handle> && sizeof(json_handle) == sizeof(void*));
static_assert(std::is_standard_layout_v<json_box> && sizeof(json_box) == sizeof(void*));
static_assert(std::is_standard_layout_v<json_vtable> && std::is_trivially_copyable_v<json_vtable>);
static_assert(std::is_standard_layout_v<error_info_data> && sizeof(error_info_data) == 4u + 3u * sizeof(void*));
static_assert(std::is_standard_layout_v<async_vtable> && sizeof(async_vtable) == 8u + 22u * sizeof(void*));
static_assert(std::is_standard_layout_v<ui_timer_host_vtable> && sizeof(ui_timer_host_vtable) == 8u + 2u * sizeof(void*));

static_assert(std::is_standard_layout_v<ServiceDesc> && std::is_trivially_copyable_v<ServiceDesc>);
static_assert(sizeof(ServiceDesc) == 16u + 4u * sizeof(void*));
static_assert(offsetof(ServiceDesc, name) == 16u && offsetof(ServiceDesc, user_data) == 16u + 3u * sizeof(void*));

static_assert(std::is_standard_layout_v<ServiceQuery> && std::is_trivially_copyable_v<ServiceQuery>);
static_assert(sizeof(ServiceQuery) == 16u + 2u * sizeof(void*));
static_assert(offsetof(ServiceQuery, name) == 8u && offsetof(ServiceQuery, out_vtable) == 16u + sizeof(void*));

#if INTPTR_MAX == INT32_MAX
static_assert(sizeof(munit) == 8 && sizeof(statement_call_data) == 8);
static_assert(sizeof(mdata_inf) == 12 && offsetof(mdata_inf, m_dtDataType) == 8);
static_assert(sizeof(lib_info) == 144 && sizeof(lib_info2) == 160);
static_assert(offsetof(lib_info, m_szGuid) == 0x04 && offsetof(lib_info, m_szName) == 0x24);
static_assert(offsetof(lib_info, m_nLanguage) == 0x28 && offsetof(lib_info, m_dwState) == 0x30);
static_assert(offsetof(lib_info, m_nDataTypeCount) == 0x54 && offsetof(lib_info, m_pDataType) == 0x58);
static_assert(offsetof(lib_info, m_nCmdCount) == 0x64 && offsetof(lib_info, m_pCmdsFunc) == 0x6C && offsetof(lib_info, m_pfnNotify) == 0x78);
static_assert(sizeof(lib_data_type_info) == 56 && offsetof(lib_data_type_info, m_dwState) == 0x14 && offsetof(lib_data_type_info, m_pfnGetInterface) == 0x2C);
static_assert(sizeof(lib_data_type_element) == 28 && offsetof(lib_data_type_element, m_dwState) == 0x14);
static_assert(sizeof(unit_property) == 20 && offsetof(unit_property, m_wState) == 0x0E && sizeof(unit_property_value) == 8);
static_assert(sizeof(cmd_info) == 36 && offsetof(cmd_info, m_wState) == 0x0E);
static_assert(sizeof(arg_info) == 24 && offsetof(arg_info, m_dwState) == 0x14);
static_assert(sizeof(event_arg_info) == 12 && offsetof(event_arg_info, m_dwState) == 0x08);
static_assert(sizeof(event_info) == 20 && offsetof(event_info, m_dwState) == 0x08);
static_assert(sizeof(event_arg_info2) == 16 && offsetof(event_arg_info2, m_dwState) == 0x08);
static_assert(sizeof(event_info2) == 24 && offsetof(event_info2, m_dwState) == 0x08);
static_assert(sizeof(lib_const_info) == 32 && sizeof(mdata) == 8 && sizeof(event_notify) == 44);
static_assert(sizeof(event_arg_value) == 16 && offsetof(event_arg_value, m_dwState) == 0x0C && sizeof(event_notify2) == 224);
static_assert(sizeof(image_decode_request) == 12 && sizeof(decoded_image_rgba) == 24);
static_assert(sizeof(ServiceDesc) == 32 && sizeof(ServiceQuery) == 24);
#elif INTPTR_MAX == INT64_MAX
static_assert(sizeof(munit) == 8 && sizeof(statement_call_data) == 16);
static_assert(sizeof(mdata_inf) == 20 && offsetof(mdata_inf, m_dtDataType) == 16);
static_assert(sizeof(lib_info) == 264 && sizeof(lib_info2) == 296);
static_assert(offsetof(lib_info, m_szGuid) == 0x08 && offsetof(lib_info, m_szName) == 0x30);
static_assert(offsetof(lib_info, m_nLanguage) == 0x38 && offsetof(lib_info, m_dwState) == 0x48);
static_assert(offsetof(lib_info, m_nDataTypeCount) == 0x90 && offsetof(lib_info, m_pDataType) == 0x98);
static_assert(offsetof(lib_info, m_nCmdCount) == 0xB0 && offsetof(lib_info, m_pCmdsFunc) == 0xC0 && offsetof(lib_info, m_pfnNotify) == 0xD8);
static_assert(sizeof(lib_data_type_info) == 104 && offsetof(lib_data_type_info, m_dwState) == 0x28 && offsetof(lib_data_type_info, m_pfnGetInterface) == 0x50);
static_assert(sizeof(lib_data_type_element) == 56 && offsetof(lib_data_type_element, m_dwState) == 0x28);
static_assert(sizeof(unit_property) == 40 && offsetof(unit_property, m_wState) == 0x1A && sizeof(unit_property_value) == 16);
static_assert(sizeof(cmd_info) == 56 && offsetof(cmd_info, m_wState) == 0x1A);
static_assert(sizeof(arg_info) == 40 && offsetof(arg_info, m_dwState) == 0x20);
static_assert(sizeof(event_arg_info) == 24 && offsetof(event_arg_info, m_dwState) == 0x10);
static_assert(sizeof(event_info) == 32 && offsetof(event_info, m_dwState) == 0x10);
static_assert(sizeof(event_arg_info2) == 24 && offsetof(event_arg_info2, m_dwState) == 0x10);
static_assert(sizeof(event_info2) == 40 && offsetof(event_info2, m_dwState) == 0x10);
static_assert(sizeof(lib_const_info) == 48 && sizeof(mdata) == 16 && sizeof(event_notify) == 44);
static_assert(sizeof(event_arg_value) == 24 && offsetof(event_arg_value, m_dwState) == 0x14 && sizeof(event_notify2) == 328);
static_assert(sizeof(image_decode_request) == 16 && sizeof(decoded_image_rgba) == 32);
static_assert(sizeof(ServiceDesc) == 48 && sizeof(ServiceQuery) == 32);
#endif

int main() { return 0; }
