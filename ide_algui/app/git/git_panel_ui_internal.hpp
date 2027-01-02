#pragma once

#include "git/git_subsystem.hpp"

#include <cstdint>
#include <string>

namespace easycore_ide::git::detail {

void style_git_btn(alg_widget btn, bool lt, bool primary = false, bool active = false, bool danger = false);
void style_git_edit(alg_widget ed, bool lt);
void style_git_listview(alg_widget lv, bool lt);

void open_git_working_diff_for_file(IdeGitPanelState& st, const core::GitFileStatus& f);
void open_git_commit_file_diff(IdeGitPanelState& st,
                               const std::string& commit_hash,
                               const core::GitCommitFile& cf);
void trigger_ai_commit_message(IdeGitPanelState& st);
void trigger_git_commit_now(IdeGitPanelState& st);
void trigger_git_sync_op(IdeGitPanelState& st, int op_kind, const std::string& specific_remote = {});
void load_commit_files_async(IdeGitPanelState& st, const std::string& commit_hash);
void show_git_change_context_menu(IdeGitPanelState& st, int32_t row, float x, float y);

void bind_panel_events(IdeGitHost& host, IdeGitPanelState& st);

} // namespace easycore_ide::git::detail
