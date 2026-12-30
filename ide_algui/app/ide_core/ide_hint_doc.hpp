#pragma once

// 提示面板「表格化显示」的数据模型（纯数据，不依赖任何 GUI/平台头，供 core 构建器与 app 视图共用）。
// 结构对齐 epp 的提示表格：多段，每段有列宽权重与列默认角色，行有类型（表头/强调/分组/间隔）。

#include <cstdint>
#include <string>
#include <vector>

namespace easycore_ide::core {

// 单元格角色（顺序与 settings.json 的 ui.hintTable.colors 一致）
enum HintRole : int32_t {
    kHintRoleText = 0, // 正文
    kHintRoleCmd,      // 命令 / 标签
    kHintRoleParam,    // 参数名 / 成员名
    kHintRoleVar,      // 变量 / 可空标记 / 所属
    kHintRoleRet,      // 返回值
    kHintRoleNote,     // 注释 / 说明
    kHintRoleType,     // 类型
};

struct HintCell {
    std::string text;
    int         span = 1;
    int32_t     role = -1; // -1 = 按列/行角色
};

struct HintRow {
    std::vector<HintCell> cells;
    int     kind = 0;  // 0 普通, 1 表头/标题(加粗), 3 摘要/强调, 4 间隔
    int32_t role = -1; // 整行默认角色
};

struct HintSeg {
    std::vector<float>   weights;   // 各列宽度权重
    std::vector<int32_t> col_roles; // 各列默认角色
    std::vector<HintRow> rows;
};

struct HintTableDoc {
    std::vector<HintSeg> segs;
    // 前 fixed_cols 列按内容（表头/名称/类型等文字实测宽度）定宽，各段同列等宽对齐；
    // 其余列再按 weights 比例分掉剩余宽度。0 = 全部按 weights。
    int fixed_cols = 0;
    std::string source_library; // 命令所属库，直接取 SDK 元数据，不从摘要反推。
    bool empty() const { return segs.empty(); }
};

} // namespace easycore_ide::core
