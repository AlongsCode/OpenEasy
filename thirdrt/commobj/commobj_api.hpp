#pragma once

#include <cstdint>
#include <edk/abi.hpp>

namespace edk_lib::commobj_lib {

// 指针槽与缓冲区地址返回值宽度：x86 保持 sdt_int 对齐原版 e.exe，x64 扩展为 sdt_ptr 避免截断。
inline constexpr edk::abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? edk::abi::sdt_ptr : edk::abi::sdt_int;

// 快速文本对象 (RapidString) 成员命令（共 29 个）
void cmd_StrObj_Constructor(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_CopyConstructor(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_Destructor(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_GetLength(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_GetText(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_SetText(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_EmptyText(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_AppendData(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_InsertData(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_DeleteChars(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_Find(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_FindReverse(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_ReplaceText(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_ReplaceSubText(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_SplitText(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_UpperCase(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_LowerCase(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_QJCase(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_BJCase(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_TrimLeft(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_TrimRight(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_Trim(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_TrimAll(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_ReadFromFile(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_WriteToFile(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_GetBuffer(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_ReleaseBuffer(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_SetMemLength(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_StrObj_SetMemGrowSize(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;

// 快速字节集对象 (RapidBinary) 成员命令（共 22 个）
void cmd_BinObj_Constructor(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_CopyConstructor(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_Destructor(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_GetLength(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_GetData(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_SetData(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_Empty(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_AppendData(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_InsertData(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_DeleteBytes(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_GetByte(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_Find(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_FindReverse(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_ReplaceBin(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_ReplaceSubBin(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_SplitBin(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_ReadFromFile(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_WriteToFile(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_GetBuffer(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_ReleaseBuffer(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_SetMemLength(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;
void cmd_BinObj_SetMemGrowSize(edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;

} // namespace edk_lib::commobj_lib
