#pragma once

#include "ide_app.hpp"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_table_commit.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace easycore_ide {

// 外部（右键菜单 / 工程 IO / 命令模块等）复用的自由函数声明
uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row);
void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);

namespace code_ws_detail {

// ---- 实时诊断行工具（定义于 ide_code_live_check.cpp） ----
std::string editor_tab_title(const IdeApp& app, alg_widget ed);
bool is_live_stmt_diag_code(const std::string& c) noexcept;
std::string validate_editor_attr_row(IdeApp& app, alg_widget ed, int32_t row, int32_t col);
void revalidate_errored_statement_rows(IdeApp& app, alg_widget ed);

// ---- 编译与 easycl 诊断归并（定义于 ide_code_diag_merge.cpp） ----
void collect_commit_diagnostics_for_tab(IdeApp& app, const DocTabInfo& tab,
                                        const std::string& src,
                                        const core::CodeCommitResult& commit_res,
                                        std::vector<core::BuildDiagnostic>& out);
void apply_tab_compile_diagnostics(IdeApp& app, const DocTabInfo& tab,
                                   std::vector<core::BuildDiagnostic> merged);
void parse_and_merge_easycl_lines(IdeApp& app, const DocTabInfo& tab,
                                  const core::IdeProjectDoc& tdoc,
                                  const std::string& project_path,
                                  const std::vector<std::string>& raw_lines,
                                  std::vector<core::BuildDiagnostic>& merged);

// ---- 声明表即时写回与符号重命名同步（定义于 ide_code_rename.cpp） ----
struct PendingSymbolRename {
    alg_widget  editor = 0;
    int32_t     row = -1;
    int32_t     col = -1;
    int32_t     decl_kind = ALGUI_CODE_DECL_NONE;
    std::string old_name;
    std::string enclosing_sub;
};

bool is_symbol_rename_busy() noexcept;
void capture_pending_symbol_rename(alg_widget ed, int32_t row, int32_t col);
void clear_pending_symbol_rename_for_editor(alg_widget ed);
PendingSymbolRename take_pending_symbol_rename();
std::string apply_pending_symbol_rename(IdeApp& app, alg_widget ed, int32_t row, int32_t col,
                                        const PendingSymbolRename& pending,
                                        const char* committed_text);
bool live_commit_decl_table_to_raw(IdeApp& app, const std::string& key, alg_widget ed,
                                   bool mark_dirty);

} // namespace code_ws_detail

} // namespace easycore_ide
