#pragma once

#include <functional>
#include <string>

#include <algui/algui.h>

namespace easycore_ide {

struct IdeApp;

struct DiffTabRequest {
    std::string key;                 // 唯一标签键，如 "diff:git:<path>" / "diff:backup:<file>"
    std::string tab_title;           // 标签标题
    std::string left_label;          // 左侧版本说明（如 "HEAD (上次提交)"）
    std::string right_label;         // 右侧版本说明（如 "工作区 (当前修改)"）
    std::string left_text;           // 左侧 UTF-8 全文
    std::string right_text;          // 右侧 UTF-8 全文
    bool        side_by_side = true; // 默认左右并排对比
    // 可选写回回调（用于单块撤回与整文件还原）
    std::function<bool(const std::string& next_right_utf8)> on_apply_right_text;
    std::function<void()>                                   on_revert_whole_file;
};

// 在主文档区打开或刷新指定 key 的原生 Diff 对比页签（支持并排/行内切换、块跳转与单块撤回）
void open_or_update_diff_tab(IdeApp& app, DiffTabRequest req);

// 主题切换时刷新所有已打开的 Diff 对比页签配色
void refresh_all_diff_tabs_theme(IdeApp& app);

// 关闭 Diff 页签时清理关联的视图状态
void release_diff_tab_state(alg_widget page);

} // namespace easycore_ide
