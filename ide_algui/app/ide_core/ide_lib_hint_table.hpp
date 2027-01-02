#pragma once

// 提示面板表格文档构建器：由 SDK 元数据与签名参数结构生成 core::HintTableDoc 数据；
// 表格结构覆盖命令/方法三段四列、常量五列、成员五列、数据类型摘要+成员+事件、支持库根两列。
// 绘制由 app/ide_hint_table.cpp 在 AlGUI 跨平台画布上完成。

#include "ide_completion.hpp"
#include "ide_lib_hint.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

namespace ht {

HintCell cell(std::string text, int span = 1, int32_t role = -1);
HintRow head(std::vector<HintCell> cells);
HintRow row(std::vector<HintCell> cells, int kind = 0);

} // namespace ht

/// 命令 / 对象成员方法：三段四列（子程序段 / 英文名·系统需求·命令所属 / 参数段），前 3 列按内容定宽。
HintTableDoc build_lib_command_table(const SdkCommandMeta& cmd,
                                     const SdkMetadataIndex& sdk,
                                     std::string_view owner_type_name = {});

/// 库常量：五列（常量名 / 类型 / 值 / 英文名 / 备注）。
HintTableDoc build_lib_constant_table(const SdkConstMeta& c);

/// 单个成员属性 / 结构成员 / 枚举常量值：五列（成员名称 / 类型 / 所属组件 / 英文名称 / 备注）。
HintTableDoc build_lib_property_table(const SdkTypeMeta& owner,
                                      const SdkPropertyMeta& prop,
                                      const SdkMetadataIndex& sdk);

/// 单个事件：五列（事件名称 / 类型 / 所属组件 / 英文名称 / 备注）+ 参数缩进子行。
HintTableDoc build_lib_event_table(const SdkTypeMeta& owner,
                                   const SdkEventMeta& ev,
                                   const SdkMetadataIndex& sdk);

/// 数据类型：摘要段 + 成员段 + 组件事件段（带参事件展开参数段）+ 成员命令段。
HintTableDoc build_lib_datatype_table(const SdkTypeMeta& dt, const SdkMetadataIndex& sdk);

/// 支持库根节点：两列（项目 / 内容）。
HintTableDoc build_lib_root_table(const SdkLibraryInfo& info,
                                  int32_t type_count,
                                  int32_t cmd_count,
                                  int32_t const_count);

/// 调用签名提示（子程序 / DLL 命令 / 支持库命令 / 对象方法等）：由 SignatureHelpResult 参数结构生成。
HintTableDoc build_sig_hint_table(const SignatureHelpResult& sig,
                                  const std::string& owner_text,
                                  const std::string& desc_override = {},
                                  bool is_public = false,
                                  bool compact = false);

} // namespace easycore_ide::core
