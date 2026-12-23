#pragma once

#include "ide_code_compiler.hpp"
#include "ide_settings.hpp"
#include "eobjparse/project.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

enum class SmartVarScope : int32_t { Local = 0, Assembly = 1, Global = 2 };

struct SmartVarCandidate {
    std::string   name;             // raw undefined identifier
    std::string   inferred_type;    // e.g. "文本型", "整数型", "双精度小数型", "逻辑型", "字节集", "日期时间型", custom type, or "整数型" fallback
    bool          inferred_array = false;
    bool          has_inference  = false; // true if inferred from context (false if pure fallback)
    SmartVarScope default_scope  = SmartVarScope::Local;
    std::string   matched_prefix;   // e.g. "g_" or "全_" if prefix routing matched
    std::string   reason;           // concise Chinese reason e.g. "由赋值右值推导" / "由「信息框」第 1 个参数推导" / "由子程序返回值推导"
};

struct SmartVarRequest {
    std::string_view          statement_utf8;
    std::string_view          assembly_source_utf8;
    int32_t                   statement_row = -1; // row or approximate line in assembly_source_utf8 to locate enclosing subprogram (also accept sub_name_hint)
    std::string_view          sub_name_hint;      // optional explicit enclosing subprogram name
    const eobjparse::Project* project  = nullptr;
    const SdkMetadataIndex*   sdk      = nullptr;
    const IdeGeneralSettings* settings = nullptr;
};

std::vector<SmartVarCandidate> analyze_undefined_variables(const SmartVarRequest& req);

} // namespace easycore_ide::core
