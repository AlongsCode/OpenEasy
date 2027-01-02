#pragma once

#include "ide_core/ide_code_compiler.hpp"
#include "ide_core/ide_completion.hpp"
#include "ide_core/ide_libmeta_adapter.hpp"
#include "ide_core/ide_project_store.hpp"
#include <edk/abi.hpp>
#include "platform/ec_os_platform.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core_selftest {

struct CoreLibGuard {
    ec_dynlib*                handle = nullptr;
    const edk::abi::lib_info* info   = nullptr;
    std::string               path_utf8;
    ~CoreLibGuard() {
        if (handle) ec_dynlib_close(handle);
    }
};

struct CoreTestContext {
    bool ok = true;
    std::filesystem::path tmp;
    const core::SdkMetadataIndex& sdk;
    const CoreLibGuard& core_lib;
    const CoreLibGuard& win32_lib;

    void req(bool cond, const char* what) {
        std::printf("[easy_ide_core_test] %s: %s\n", cond ? "PASS" : "FAIL", what);
        if (!cond) ok = false;
    }
};

inline bool has_completion_label(const core::CompletionResult& r, std::string_view lbl) {
    return std::any_of(r.items.begin(), r.items.end(),
                       [&](const core::CompletionCandidate& c) { return c.label == lbl; });
}

inline const core::CompletionCandidate* find_completion_candidate(const core::CompletionResult& r,
                                                                  std::string_view lbl) {
    for (const auto& c : r.items) {
        if (c.label == lbl) return &c;
    }
    return nullptr;
}

inline void write_test_file(const std::filesystem::path& p, std::string_view content,
                            bool create_parents = true) {
    if (create_parents && p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
}

inline bool accept_x86_stub_file(const std::string& path_utf8) {
    std::ifstream ifs(core::utf8_to_fs_path(path_utf8), std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return content == "x86";
}

inline bool has_cli_arg(const std::vector<std::string>& args, std::string_view flag) {
    return std::find(args.begin(), args.end(), flag) != args.end();
}

inline void append_le16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

inline void append_le32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

inline bool has_commit_error_code(const core::CodeCommitResult& cr, std::string_view code) {
    return std::any_of(cr.diagnostics.begin(), cr.diagnostics.end(),
                       [&](const core::CodeCompileDiagnostic& d) {
                           return d.kind == 0 && d.code == code;
                       });
}

void run_core_tests_project_io(CoreTestContext& ctx);
void run_core_tests_project_modules_mobile(CoreTestContext& ctx);
void run_core_tests_completion(CoreTestContext& ctx);
void run_core_tests_libraries(CoreTestContext& ctx);
void run_core_tests_designer_debug_build(CoreTestContext& ctx);
void run_core_tests_compiler(CoreTestContext& ctx);
void run_core_tests_attrs_flow(CoreTestContext& ctx);
void run_core_tests_ai_wave3(CoreTestContext& ctx);
void run_core_tests_ai_multimodal(CoreTestContext& ctx, const core::SdkMetadataIndex& ai_sdk);
void run_core_tests_ai_mcp_plugins(CoreTestContext& ctx, const core::SdkMetadataIndex& ai_sdk);
void run_core_tests_git(CoreTestContext& ctx);

} // namespace easycore_ide::core_selftest
