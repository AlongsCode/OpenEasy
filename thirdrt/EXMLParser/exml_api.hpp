#pragma once

#include <cstdint>
#include <edk/abi.hpp>

namespace edk_lib::exml_lib {

// 指针槽位宽度：x86 保持 sdt_int 对齐原版 e.exe，x64 扩展为 sdt_ptr 避免指针/句柄截断。
inline constexpr edk::abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? edk::abi::sdt_ptr : edk::abi::sdt_int;

// 支持库卸载 (NL_FREE_LIB_DATA) 时释放全部尚未显式释放的 XML 树对象。
void shutdown_all_trees() noexcept;

// XML树 成员命令（编号 0..22）
void cmd_CreateNewTree(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_OpenTreeFrom(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_WriteTreeToFile(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_Release(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetRootNodeCaption(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetChildNodeNumber(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetChildNodeCaption(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetChildNodeValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetBinaryValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetNodeAttrName(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetNodeAttrValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_InsertNode(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_InsertAttr(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_DelNode(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_DelAttr(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_ModifyNodeCaption(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_ModifyNodeValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_ModifyNodeBinaryValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_ModifyNodeAttrCaption(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_ModifyNodeAttrValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BatchDeleteNode(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BatchGetNodeValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BatchModifyNodeValue(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;

// 全局命令（编号 23）
void cmd_BlurMatch(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;

// XML树 成员命令（编号 30..39，直接返回型与扩展命令）
void cmd_GetRootNodeCaption_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetChildNodeNumber_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetChildNodeCaption_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetChildNodeValue_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetBinaryValue_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetNodeAttrCount(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetNodeAttrName_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetNodeAttrValue_2(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_WriteTreeToBin(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_GetNodeCaption(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;

} // namespace edk_lib::exml_lib
