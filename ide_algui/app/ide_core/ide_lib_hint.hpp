#pragma once

#include "ide_code_compiler.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace easycore_ide::core {

// 跨平台支持库树与底部「提示」面板格式化器（对齐传统易语言支持库说明格式）
//   - 无平台 UI 依赖，Windows / Linux 行为一致
//   - 覆盖全部节点类型：支持库根、命令类别、全局命令/对象方法、数据类型组、数据类型、
//     成员属性、结构成员/枚举常量值、组件事件、常量组、库常量

inline constexpr const char* kLibCategoryGroupHint =
    "命令类别将支持库中的命令分为若干类，以便于用户寻找所需要的命令。";
inline constexpr const char* kLibDataTypeGroupHint =
    "库定义数据类型列表。";
inline constexpr const char* kLibConstantGroupHint =
    "库常量为支持库所定义的逻辑值、数值或文本，可以直接在程序中使用。";

/// 剥离传统支持库类别字符串前 4 位数字编号（如 "0001流程控制" -> "流程控制"）
std::string strip_lib_category_prefix(std::string_view raw);

namespace detail {

bool ends_with_sentence_punct(std::string_view s) noexcept;
const char* system_type_cn(uint32_t dt) noexcept;
const char* system_type_en(uint32_t dt) noexcept;
bool lookup_type_names(const SdkMetadataIndex& sdk, uint32_t dt,
                       std::string& out_cn, std::string& out_en);
void append_type_clause(const SdkMetadataIndex& sdk, uint32_t dt, std::string& out);
void append_ext_os_requirements(uint64_t ext_os_mask, std::string& out);
void append_os_requirements(uint16_t os_bits, std::string& out);
const char* library_lang_text(int32_t lang) noexcept;
std::string escape_constant_text(std::string_view value);
void append_property_pick_list(const SdkPropertyMeta& prop, std::string& out);
void append_element_default_clause(const SdkPropertyMeta& el, std::string& out);

} // namespace detail

/// 支持库根节点的说明块
std::string format_lib_root_hint(const SdkLibraryInfo& info,
                                 int32_t type_count,
                                 int32_t cmd_count,
                                 int32_t const_count);

/// 命令 / 对象成员方法完整说明块
std::string format_lib_command_hint(const SdkCommandMeta& cmd,
                                    const SdkMetadataIndex& sdk,
                                    std::string_view owner_type_name = {});

/// 单个成员属性 / 结构成员 / 枚举常量值的说明块
std::string format_lib_property_hint(const SdkTypeMeta& owner,
                                     const SdkPropertyMeta& prop,
                                     const SdkMetadataIndex& sdk);

/// 单个组件事件的说明块
std::string format_lib_event_hint(const SdkTypeMeta& owner,
                                  const SdkEventMeta& ev,
                                  const SdkMetadataIndex& sdk);

/// 数据类型的完整说明块
std::string format_lib_datatype_hint(const SdkTypeMeta& dt,
                                     const SdkMetadataIndex& sdk);

/// 库常量的完整说明块
std::string format_lib_constant_hint(const SdkConstMeta& c);

} // namespace easycore_ide::core
