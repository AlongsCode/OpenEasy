#pragma once

#include "ide_completion.hpp"
#include "ide_completion_internal.hpp"

#include <string>
#include <string_view>

namespace easycore_ide::core::signature_help_detail {

// ---- 签名结果填充与格式化辅助（定义于 ide_signature_help_format.cpp） ----

void fill_sig_from_live_sub(const LiveSubDecl& s,
                            std::string kind_tag,
                            SignatureHelpResult& out);

void fill_sig_from_live_dll(const LiveDllDecl& d,
                            SignatureHelpResult& out);

void fill_sig_from_handler(const eobjparse::sections::Handler& h,
                           const eobjparse::Project* proj,
                           const SdkMetadataIndex* sdk,
                           std::string kind_tag,
                           SignatureHelpResult& out);

void fill_sig_from_saved_dll(const eobjparse::sections::DllCommand& d,
                             const eobjparse::sections::ModuleRecord* mod_rec,
                             const eobjparse::Project* proj,
                             const SdkMetadataIndex* sdk,
                             std::string_view callee_expr,
                             bool is_qualified,
                             SignatureHelpResult& out);

void fill_sig_from_sdk_module_cmd(const ModuleCommand& cmd,
                                  std::string_view callee_expr,
                                  bool is_qualified,
                                  SignatureHelpResult& out);

void fill_sig_from_sdk_cmd(const SdkCommandMeta& cmd,
                           const eobjparse::Project* proj,
                           const SdkMetadataIndex* sdk,
                           std::string kind_tag,
                           SignatureHelpResult& out);

void fill_sig_synthetic_cond_switch(SignatureHelpResult& out);

void fill_sig_synthetic_switch(SignatureHelpResult& out);

} // namespace easycore_ide::core::signature_help_detail
