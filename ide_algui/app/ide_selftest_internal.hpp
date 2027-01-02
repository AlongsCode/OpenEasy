#pragma once

#include "ide_selftest_common.hpp"

#include <string>

namespace easycore_ide {

int capture_feature_showcase_frames(IdeApp& app, const char* out_dir_utf8);
int verify_diag_projects(IdeApp& app, const std::string& paths);

namespace selftest_detail {

void run_selftest_dock_and_hint_tables(IdeSelfTestContext& ctx, const alg_rect& initial_prog_rect);
void run_selftest_context_trees_and_diff(IdeSelfTestContext& ctx);

} // namespace selftest_detail
} // namespace easycore_ide
