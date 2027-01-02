#include "ide_build_service_internal.hpp"

#include "../platform/ec_platform_cpp.h"
#include "eobjparse/program/statement.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <span>
#include <unordered_map>

namespace easycore_ide::core {

namespace {

using namespace build_service_detail;

std::vector<eobjparse::program::Statement> decode_handler_statements_for_source(
    const eobjparse::sections::HandlerCode& code,
    eobjparse::text::Charset charset) {
    auto display = eobjparse::program::DecodeHandlerCode(code, charset);
    const bool has_folded = std::any_of(display.statements.begin(), display.statements.end(),
                                        [](const eobjparse::program::Statement& row) {
                                            return row.hasCall && (row.flags & 8u) != 0u;
                                        });
    if (has_folded) {
        const std::span<const uint8_t> stream(code.statements.data(), code.statements.size());
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(stream, charset)) {
            return std::move(*expanded);
        }
    }
    return std::move(display.statements);
}

bool parse_structured_tag_utf8(std::string& text,
                               BuildDiagnostic& d,
                               bool& is_decl,
                               std::string& out_clean_line) {
    // 1. 声明类结构化定位标签："(0xXXXXXXXX @sub|@param:N|@local:N|@asmvar:N|@member:N|@dllparam:N)" 或 "(@global:N)"
    const size_t open = text.rfind(" (");
    if (open != std::string::npos && !text.empty() && text.back() == ')') {
        const std::string tag = text.substr(open + 2, text.size() - open - 3);
        unsigned id = 0;
        int idx = -1;
        bool matched_decl = false;
        if (std::sscanf(tag.c_str(), "0x%x @param:%d", &id, &idx) == 2) {
            d.target_kind = BuildDiagTargetKind::Parameter;
            d.handler_id = id;
            d.item_index = idx;
            matched_decl = true;
        } else if (std::sscanf(tag.c_str(), "0x%x @local:%d", &id, &idx) == 2) {
            d.target_kind = BuildDiagTargetKind::LocalVariable;
            d.handler_id = id;
            d.item_index = idx;
            matched_decl = true;
        } else if (std::sscanf(tag.c_str(), "0x%x @asmvar:%d", &id, &idx) == 2) {
            d.target_kind = BuildDiagTargetKind::AssemblyVariable;
            d.owner_id = id;
            d.item_index = idx;
            matched_decl = true;
        } else if (std::sscanf(tag.c_str(), "0x%x @member:%d", &id, &idx) == 2) {
            d.target_kind = BuildDiagTargetKind::DataTypeMember;
            d.owner_id = id;
            d.item_index = idx;
            matched_decl = true;
        } else if (std::sscanf(tag.c_str(), "0x%x @dllparam:%d", &id, &idx) == 2) {
            d.target_kind = BuildDiagTargetKind::DllParameter;
            d.owner_id = id;
            d.item_index = idx;
            matched_decl = true;
        } else if (std::sscanf(tag.c_str(), "@global:%d", &idx) == 1) {
            d.target_kind = BuildDiagTargetKind::GlobalVariable;
            d.item_index = idx;
            matched_decl = true;
        } else if (tag.ends_with(" @datatype") && std::sscanf(tag.c_str(), "0x%x @datatype", &id) == 1) {
            d.target_kind = BuildDiagTargetKind::DataType;
            d.owner_id = id;
            matched_decl = true;
        } else if (tag.ends_with(" @sub") && std::sscanf(tag.c_str(), "0x%x @sub", &id) == 1) {
            d.target_kind = BuildDiagTargetKind::Subroutine;
            d.handler_id = id;
            matched_decl = true;
        }
        if (matched_decl) {
            is_decl = true;
            text.erase(open);
            const size_t clean_open = out_clean_line.rfind(" (");
            if (clean_open != std::string::npos && !out_clean_line.empty() && out_clean_line.back() == ')') {
                out_clean_line.erase(clean_open);
            }
            return true;
        }

        // 2. 语句偏移标签："(0xXXXXXXXX +0xYY)" / "(0xXXXXXXXX +0xYY, declaration)" / "(子程序 foo，0xXXXXXXXX +0xYY)"
        const size_t first_hex = tag.find("0x");
        if (first_hex != std::string::npos) {
            const char* p = tag.c_str() + first_hex + 2;
            char* end1 = nullptr;
            const unsigned long h = std::strtoul(p, &end1, 16);
            if (end1 && end1 > p && std::strncmp(end1, " +0x", 4) == 0) {
                const char* p2 = end1 + 4;
                char* end2 = nullptr;
                const unsigned long off = std::strtoul(p2, &end2, 16);
                if (end2 && end2 > p2 && (*end2 == '\0' || *end2 == ',')) {
                    d.handler_id = static_cast<uint32_t>(h);
                    d.stmt_offset = static_cast<uint32_t>(off);
                    if (*end2 == ',' && std::strstr(end2, "declaration") != nullptr) {
                        is_decl = true;
                        d.target_kind = BuildDiagTargetKind::Subroutine;
                    } else {
                        d.target_kind = BuildDiagTargetKind::Statement;
                    }
                    if (first_hex == 0) {
                        text.erase(open);
                        // 纯语句定位标签供 IDE 跳转使用，输出窗保留可读的错误正文。
                        if (*end2 == '\0') {
                            const size_t tag_start = out_clean_line.rfind(" (");
                            if (tag_start != std::string::npos) out_clean_line.erase(tag_start);
                        }
                    }
                    return true;
                }
            }
        }
    }

    // 3. 回退匹配：行内全角括号 "（0xXXXXXXXX）"（如 x64 置入代码未发射警告）
    const size_t fw = text.find("（0x");
    if (fw != std::string::npos) {
        const char* p = text.c_str() + fw + std::strlen("（0x");
        char* end1 = nullptr;
        const unsigned long h = std::strtoul(p, &end1, 16);
        if (end1 && end1 > p && h != 0 && std::strncmp(end1, "）", std::strlen("）")) == 0) {
            d.handler_id = static_cast<uint32_t>(h);
            d.target_kind = BuildDiagTargetKind::Subroutine;
            is_decl = true;
            return true;
        }
    }
    return false;
}

std::string normalize_lib_stem_lower(std::string_view raw) {
    const size_t slash = raw.find_last_of("/\\");
    std::string s = (slash == std::string_view::npos) ? std::string(raw) : std::string(raw.substr(slash + 1));
    for (char& ch : s) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (s.size() > 4 && (s.ends_with(".fne") || s.ends_with(".fnl") || s.ends_with(".fnr") ||
                         s.ends_with(".npk") || s.ends_with(".opk"))) {
        s.resize(s.size() - 4);
    }
    return s;
}

std::string format_lib_ver(int32_t major, int32_t minor) {
    return std::to_string(major) + "." + std::to_string(minor);
}

std::string snapshot_file_display(const InstalledLibrarySnapshot& snap, const std::string& fallback_stem) {
    if (!snap.path_utf8.empty()) {
        const size_t sl = snap.path_utf8.find_last_of("/\\");
        return (sl == std::string::npos) ? snap.path_utf8 : snap.path_utf8.substr(sl + 1);
    }
    if (!snap.file_stem.empty()) return snap.file_stem + ".fne";
    if (!fallback_stem.empty()) return fallback_stem + ".fne";
    return "ert.fne";
}

} // namespace

namespace build_service_detail {

void resolve_diagnostic_location(const IdeProjectDoc& doc,
                                 uint32_t handler_id,
                                 uint32_t stmt_offset,
                                 bool is_declaration_level,
                                 BuildDiagnostic& d) {
    d.handler_id = handler_id;
    d.stmt_offset = stmt_offset;
    const auto& prog = doc.raw.program;

    switch (d.target_kind) {
        case BuildDiagTargetKind::GlobalVariable:
            d.file = "全局变量表";
            if (d.item_index >= 0) d.line = d.item_index + 1;
            return;
        case BuildDiagTargetKind::DataType:
            d.file = "自定义数据类型";
            for (const auto& dt : prog.dataTypes) {
                if (dt.id == d.owner_id && !dt.name.empty()) {
                    d.file = "自定义数据类型 › " + dt.name;
                    break;
                }
            }
            if (d.line <= 0) d.line = 1;
            return;
        case BuildDiagTargetKind::DataTypeMember:
            d.file = "自定义数据类型";
            for (const auto& dt : prog.dataTypes) {
                if (dt.id == d.owner_id && !dt.name.empty()) {
                    d.file = "自定义数据类型 › " + dt.name;
                    break;
                }
            }
            if (d.item_index >= 0) d.line = d.item_index + 1;
            return;
        case BuildDiagTargetKind::DllParameter:
            d.file = "动态库命令表";
            for (const auto& dll : prog.dllCommands) {
                if (dll.id == d.owner_id && !dll.name.empty()) {
                    d.file = "动态库命令表 › " + dll.name;
                    break;
                }
            }
            if (d.item_index >= 0) d.line = d.item_index + 1;
            return;
        case BuildDiagTargetKind::AssemblyVariable:
            if (const auto* a = prog.FindAssembly(d.owner_id)) {
                d.file = a->name + " [程序集变量]";
            }
            if (d.item_index >= 0) d.line = d.item_index + 1;
            if (!d.file.empty()) return;
            break;
        default:
            break;
    }

    if (handler_id != 0) {
        if (const auto* h = prog.FindHandler(handler_id)) {
            d.file = h->name;
            if (const auto* a = prog.FindAssembly(h->assembly)) {
                d.file = a->name + " › " + h->name;
            }
            if (d.target_kind == BuildDiagTargetKind::Parameter && d.item_index >= 0) {
                d.file += " [参数 " + std::to_string(d.item_index + 1) + "]";
            } else if (d.target_kind == BuildDiagTargetKind::LocalVariable && d.item_index >= 0) {
                d.file += " [局部变量 " + std::to_string(d.item_index + 1) + "]";
            } else if (!is_declaration_level &&
                       (d.target_kind == BuildDiagTargetKind::Statement ||
                        d.target_kind == BuildDiagTargetKind::None)) {
                const auto statements = decode_handler_statements_for_source(h->code, doc.raw.Charset());
                for (size_t i = 0; i < statements.size(); ++i) {
                    const uint32_t at = statements[i].offset;
                    const uint32_t next = (i + 1 < statements.size())
                        ? statements[i + 1].offset
                        : static_cast<uint32_t>(h->code.statements.size());
                    if (stmt_offset == at || (stmt_offset >= at && stmt_offset < next)) {
                        d.line = static_cast<int32_t>(i + 1);
                        break;
                    }
                }
            }
        }
    }
    if (d.file.empty()) {
        d.file = doc.path_utf8.empty() ? "<未保存工程>" : fs_path_to_utf8(utf8_to_fs_path(doc.path_utf8).filename());
    }
}

void parse_diagnostic_line(const std::string& line,
                           const IdeProjectDoc& doc,
                           std::vector<BuildDiagnostic>& out,
                           std::string& out_clean_line) {
    BuildDiagnostic d;
    if (parse_easycl_diagnostic_line(line, doc, d, out_clean_line)) {
        out.push_back(std::move(d));
    }
}

} // namespace build_service_detail

bool parse_easycl_diagnostic_line(const std::string& line,
                                  const IdeProjectDoc& doc,
                                  BuildDiagnostic& out_diag,
                                  std::string& out_clean_line) {
    out_clean_line = line;
    out_diag = BuildDiagnostic{};
    std::string trimmed = trim_ascii_ws(line);
    if (trimmed.empty()) return false;

    bool recognized = false;
    bool explicit_warn = false;
    bool explicit_err = false;

    constexpr std::string_view kWarnFull = "[警告！！]";
    constexpr std::string_view kWarnAscii = "[警告!!]";
    constexpr std::string_view kWarnBangFull = "!!! 警告：";
    constexpr std::string_view kWarnBangAscii = "!!! 警告:";
    constexpr std::string_view kWarnParen = "警告(";
    constexpr std::string_view kWarnPlainFull = "警告：";
    constexpr std::string_view kWarnPlainAscii = "警告:";
    constexpr std::string_view kErrParen = "错误(";
    constexpr std::string_view kErrPlainFull = "错误：";
    constexpr std::string_view kErrPlainAscii = "错误:";

    if (trimmed.rfind(kWarnFull, 0) == 0) {
        explicit_warn = true;
        out_diag.code = "D1007";
        trimmed = trim_ascii_ws(trimmed.substr(kWarnFull.size()));
        recognized = true;
    } else if (trimmed.rfind(kWarnAscii, 0) == 0) {
        explicit_warn = true;
        out_diag.code = "D1007";
        trimmed = trim_ascii_ws(trimmed.substr(kWarnAscii.size()));
        recognized = true;
    } else if (trimmed.rfind(kWarnBangFull, 0) == 0) {
        explicit_warn = true;
        trimmed = trim_ascii_ws(trimmed.substr(kWarnBangFull.size()));
        out_diag.code = (trimmed.find("重名") != std::string::npos) ? "D1008" : "ECW";
        recognized = true;
    } else if (trimmed.rfind(kWarnBangAscii, 0) == 0) {
        explicit_warn = true;
        trimmed = trim_ascii_ws(trimmed.substr(kWarnBangAscii.size()));
        out_diag.code = (trimmed.find("重名") != std::string::npos) ? "D1008" : "ECW";
        recognized = true;
    } else if (trimmed.rfind(kWarnParen, 0) == 0) {
        const size_t close = trimmed.find(')', kWarnParen.size());
        if (close != std::string::npos) {
            explicit_warn = true;
            out_diag.code = trimmed.substr(kWarnParen.size(), close - kWarnParen.size());
            size_t body = close + 1;
            if (body < trimmed.size() && trimmed[body] == ':') ++body;
            else if (trimmed.compare(body, std::strlen("："), "：") == 0) body += std::strlen("：");
            trimmed = trim_ascii_ws(trimmed.substr(body));
            recognized = true;
        }
    } else if (trimmed.rfind(kWarnPlainFull, 0) == 0) {
        explicit_warn = true;
        out_diag.code = "ECW";
        trimmed = trim_ascii_ws(trimmed.substr(kWarnPlainFull.size()));
        recognized = true;
    } else if (trimmed.rfind(kWarnPlainAscii, 0) == 0) {
        explicit_warn = true;
        out_diag.code = "ECW";
        trimmed = trim_ascii_ws(trimmed.substr(kWarnPlainAscii.size()));
        recognized = true;
    } else if (trimmed.rfind(kErrParen, 0) == 0) {
        const size_t close = trimmed.find(')', kErrParen.size());
        if (close != std::string::npos) {
            explicit_err = true;
            out_diag.code = trimmed.substr(kErrParen.size(), close - kErrParen.size());
            size_t body = close + 1;
            if (body < trimmed.size() && trimmed[body] == ':') ++body;
            else if (trimmed.compare(body, std::strlen("："), "：") == 0) body += std::strlen("：");
            trimmed = trim_ascii_ws(trimmed.substr(body));
            recognized = true;
        }
    } else if (trimmed.rfind("easycl:", 0) == 0) {
        trimmed = trim_ascii_ws(trimmed.substr(7));
        if (!trimmed.empty() && trimmed.front() == '[') {
            const size_t close = trimmed.find(']');
            if (close != std::string::npos) {
                out_diag.code = trimmed.substr(1, close - 1);
                trimmed = trim_ascii_ws(trimmed.substr(close + 1));
            }
        }
        explicit_err = true;
        if (out_diag.code.empty()) out_diag.code = "ECL";
        recognized = true;
    } else if (trimmed.size() > 3 && trimmed.front() == '[') {
        const size_t close = trimmed.find(']');
        if (close != std::string::npos && close > 1 && close <= 10) {
            const std::string code = trimmed.substr(1, close - 1);
            bool all_alnum = true;
            for (unsigned char ch : code) {
                if (!std::isalnum(ch)) { all_alnum = false; break; }
            }
            if (all_alnum && std::isdigit(static_cast<unsigned char>(code.back()))) {
                out_diag.code = code;
                trimmed = trim_ascii_ws(trimmed.substr(close + 1));
                if (code.front() == 'W' || trimmed.find("警告") != std::string::npos) {
                    explicit_warn = true;
                } else {
                    explicit_err = true;
                }
                recognized = true;
            }
        }
    } else if (trimmed.rfind(kErrPlainFull, 0) == 0) {
        explicit_err = true;
        out_diag.code = "ECL";
        trimmed = trim_ascii_ws(trimmed.substr(kErrPlainFull.size()));
        recognized = true;
    } else if (trimmed.rfind(kErrPlainAscii, 0) == 0) {
        explicit_err = true;
        out_diag.code = "ECL";
        trimmed = trim_ascii_ws(trimmed.substr(kErrPlainAscii.size()));
        recognized = true;
    }

    if (!recognized &&
        ((trimmed.find("的待编译语句") != std::string::npos && trimmed.find("出错") != std::string::npos) ||
         (trimmed.find("子程序“") != std::string::npos && trimmed.find("编译失败：") != std::string::npos))) {
        explicit_err = true;
        const size_t ep = trimmed.find("(error ");
        if (ep != std::string::npos) {
            size_t q = ep + 7; std::string num;
            while (q < trimmed.size() && trimmed[q] >= '0' && trimmed[q] <= '9') num.push_back(trimmed[q++]);
            if (!num.empty()) out_diag.code = num;
        }
        if (out_diag.code.empty()) {
            constexpr std::string_view kCnErr = "（错误 ";
            const size_t cp = trimmed.find(kCnErr);
            if (cp != std::string::npos) {
                size_t q = cp + kCnErr.size(); std::string num;
                while (q < trimmed.size() && trimmed[q] >= '0' && trimmed[q] <= '9') num.push_back(trimmed[q++]);
                if (!num.empty()) out_diag.code = num;
            }
        }
        if (out_diag.code.empty()) out_diag.code = "ECL";
        recognized = true;
        // 快照 .e 编译没有 sourceMap，错误附带“字节偏移 N”；在可读性润色剥离偏移前先提取 handler_id + stmt_offset
        // 实现精确行映射，避免多条相似语句退回前缀匹配时误定位到上一行（整合 PR #19）。
        const size_t bp = trimmed.find("字节偏移 ");
        if (bp != std::string::npos) {
            constexpr std::string_view kSub = "子程序“";
            const size_t sp = trimmed.find(kSub);
            const size_t sq = sp == std::string::npos ? std::string::npos : trimmed.find("”", sp + kSub.size());
            if (sq != std::string::npos && sq > sp + kSub.size()) {
                const std::string sub_name = trimmed.substr(sp + kSub.size(), sq - sp - kSub.size());
                uint32_t off = 0;
                bool digits = false;
                for (size_t i = bp + std::strlen("字节偏移 "); i < trimmed.size(); ++i) {
                    if (trimmed[i] < '0' || trimmed[i] > '9') break;
                    digits = true;
                    off = off * 10u + static_cast<uint32_t>(trimmed[i] - '0');
                }
                if (digits) {
                    const eobjparse::sections::Handler* fallback_h = nullptr;
                    const eobjparse::sections::Handler* exact_h = nullptr;
                    for (const auto& h : doc.raw.program.handlers) {
                        if (h.name != sub_name) continue;
                        if (!fallback_h) fallback_h = &h;
                        if (std::ranges::find(h.code.offsets, off) != h.code.offsets.end()) {
                            exact_h = &h;
                            break;
                        }
                    }
                    if (const auto* chosen = exact_h ? exact_h : fallback_h) {
                        out_diag.handler_id = chosen->id;
                        out_diag.target_kind = BuildDiagTargetKind::Statement;
                        out_diag.stmt_offset = off;
                    }
                }
            }
        }
    }
    if (!recognized) {
        // 跳过 easycl check 的纯汇总行（例如 "语义: 程序集 1 / ... / 错误 0 / 警告 0" 或 "共 12 条警告/错误..."）
        if (trimmed.rfind("语义:", 0) == 0 || trimmed.rfind("语义：", 0) == 0) return false;
        if (trimmed.rfind("共", 0) == 0 && trimmed.size() > std::strlen("共")) {
            const unsigned char after = static_cast<unsigned char>(trimmed[std::strlen("共")]);
            if ((after == ' ' || (after >= '0' && after <= '9')) &&
                (trimmed.find("条警告") != std::string::npos || trimmed.find("条错误") != std::string::npos)) {
                return false;
            }
        }
        const bool has_warn =
            trimmed.find("warning:") != std::string::npos ||
            trimmed.find("警告") != std::string::npos;
        const bool has_err =
            trimmed.find("error:") != std::string::npos ||
            trimmed.find("错误") != std::string::npos ||
            trimmed.find("失败") != std::string::npos ||
            trimmed.find("fatal") != std::string::npos ||
            trimmed.find("LNK") != std::string::npos ||
            trimmed.find("unsupported") != std::string::npos;
        if (!has_err && !has_warn) {
            bool dummy_decl = false;
            if (!parse_structured_tag_utf8(trimmed, out_diag, dummy_decl, out_clean_line)) {
                return false;
            }
            explicit_err = true;
            out_diag.code = "ECL";
        } else {
            explicit_err = has_err;
            explicit_warn = !has_err && has_warn;
            if (trimmed.rfind("error:", 0) == 0) {
                trimmed = trim_ascii_ws(trimmed.substr(6));
            } else if (trimmed.rfind("warning:", 0) == 0) {
                trimmed = trim_ascii_ws(trimmed.substr(8));
            }
            if (!trimmed.empty() && trimmed.front() == '[') {
                const size_t close = trimmed.find(']');
                if (close != std::string::npos) {
                    out_diag.code = trimmed.substr(1, close - 1);
                    trimmed = trim_ascii_ws(trimmed.substr(close + 1));
                }
            }
            if (out_diag.code.empty()) out_diag.code = explicit_err ? "ECL" : "ECW";
        }
    }

    bool is_decl = false;
    if (out_diag.target_kind == BuildDiagTargetKind::None) {
        (void)parse_structured_tag_utf8(trimmed, out_diag, is_decl, out_clean_line);
    }

    out_diag.kind = explicit_warn && !explicit_err ? 1 : 0;
    if (out_diag.code.empty()) out_diag.code = (out_diag.kind == 0) ? "ECL" : "ECW";
    out_diag.message = trim_ascii_ws(trimmed);
    if (out_diag.message.empty()) return false;

    // 面向用户的报错/警告可读性润色：去掉底层字节偏移与英文内部异常，补全易懂中文提示
    {
        std::string& msg = out_diag.message;
        auto replace_all = [](std::string& s, std::string_view from, std::string_view to) {
            if (from.empty()) return;
            size_t pos = 0;
            while ((pos = s.find(from, pos)) != std::string::npos) {
                s.replace(pos, from.size(), to);
                pos += to.size();
            }
        };
        // 1) 兼容旧版或外部工具输出的英文 "cannot compile saved statement in X (error N, symbol S)"
        if (const size_t cc = msg.find("cannot compile saved statement in "); cc != std::string::npos) {
            std::string sym;
            if (const size_t sp = msg.find(", symbol ", cc); sp != std::string::npos) {
                const size_t se = msg.find(')', sp + 9);
                if (se != std::string::npos) sym = trim_ascii_ws(msg.substr(sp + 9, se - (sp + 9)));
            }
            const size_t end_paren = msg.find(')', cc);
            std::string tail = (end_paren != std::string::npos) ? msg.substr(end_paren + 1) : std::string{};
            std::string friendly;
            if (out_diag.code == "27") {
                friendly = sym.empty() ? "找不到指定的子程序名称（无法取子程序地址）"
                                       : ("找不到子程序“" + sym + "”（无法取其地址，请检查拼写或所属程序集）");
            } else if (out_diag.code == "30") {
                friendly = sym.empty() ? "找不到指定的变量、窗口或组件"
                                       : ("找不到变量、窗口或组件“" + sym + "”（请检查是否已定义）");
            } else if (out_diag.code == "34") {
                friendly = sym.empty() ? "找不到对象成员或属性"
                                       : ("找不到对象成员或属性“" + sym + "”");
            } else if (out_diag.code == "36") {
                friendly = sym.empty() ? "找不到对象方法"
                                       : ("找不到对象方法“" + sym + "”");
            } else if (out_diag.code == "37") {
                friendly = sym.empty() ? "找不到指定的命令、子程序或 DLL 命令"
                                       : ("找不到命令、子程序或 DLL 命令“" + sym + "”（请检查拼写或支持库/模块引用）");
            } else if (out_diag.code == "55") {
                friendly = sym.empty() ? "找不到指定的常量或资源"
                                       : ("找不到常量或资源“#" + sym + "”（请检查常量表、资源表或支持库）");
            } else {
                friendly = sym.empty() ? "该语句语法有误或无法编译" : ("语句中的符号“" + sym + "”无法解析");
            }
            msg = msg.substr(0, cc) + friendly + tail;
        }
        // 2) 精简“的待编译语句”与底层“字节偏移 N”为易懂中文
        replace_all(msg, "的待编译语句（", "（");
        replace_all(msg, "）出错，", "）：");
        if (const size_t bp = msg.find("，字节偏移 "); bp != std::string::npos) {
            size_t q = bp + std::strlen("，字节偏移 ");
            while (q < msg.size() && msg[q] >= '0' && msg[q] <= '9') ++q;
            msg.erase(bp, q - bp);
        }
        // 3) 重名变量警告润色（保留清晰语义）
        if (out_diag.code == "D1008") {
            replace_all(msg, "发现子程序“", "变量重名：子程序“");
            replace_all(msg, "”中的参数或局部变量名称“", "”的参数或局部变量“");
            replace_all(msg, "”与另一程序集变量重名", "”与程序集变量重名（子程序内将优先使用局部定义）");
        }
        // 4) 常见链接器英文错误补充人话说明
        if (msg.find("LNK2019") != std::string::npos || msg.find("unresolved external symbol") != std::string::npos) {
            if (msg.find("链接失败：") == std::string::npos) {
                msg = "链接失败：找不到外部符号（通常缺少依赖静态库，或 DLL/静态库函数名、调用约定不匹配） — " + msg;
            }
        } else if (msg.find("LNK2005") != std::string::npos || msg.find("already defined in") != std::string::npos) {
            if (msg.find("链接失败：") == std::string::npos) {
                msg = "链接失败：符号重复定义（多个支持库或模块存在同名导出） — " + msg;
            }
        } else if (msg.find("LNK1104") != std::string::npos || msg.find("cannot open file") != std::string::npos) {
            if (msg.find("链接失败：") == std::string::npos) {
                msg = "链接失败：无法打开文件（请确认输出程序未在运行被占用，或静态库路径存在） — " + msg;
            }
        } else if (msg.find("LNK1120") != std::string::npos) {
            if (msg.find("链接失败：") == std::string::npos) {
                msg = "链接失败：存在未解析的外部符号，请先解决上方具体的 LNK2019 错误 — " + msg;
            }
        } else if (msg.find("undefined reference to") != std::string::npos) {
            if (msg.find("链接失败：") == std::string::npos) {
                msg = "链接失败：找不到引用的外部函数或符号（请检查静态库依赖与导出名） — " + msg;
            }
        }
    }

    out_diag.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
    resolve_diagnostic_location(doc, out_diag.handler_id, out_diag.stmt_offset, is_decl, out_diag);
    return true;
}

std::vector<BuildDiagnostic> inspect_project_library_compatibility(
    const IdeProjectDoc& doc,
    const std::vector<InstalledLibrarySnapshot>& installed_libraries) {
    std::vector<BuildDiagnostic> out;
    if (!doc.loaded || installed_libraries.empty()) return out;

    const auto& prog = doc.raw.program;
    const std::string proj_name = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;

    // 1. 按槽位索引和归一化短名建立已安装支持库查找表（仅纳入真实探测 loaded==true 的条目，避免离线误报）
    std::unordered_map<uint16_t, const InstalledLibrarySnapshot*> by_slot;
    std::unordered_map<std::string, const InstalledLibrarySnapshot*> by_stem;
    for (const auto& s : installed_libraries) {
        if (!s.loaded) continue;
        by_slot[s.slot] = &s;
        const std::string stem = normalize_lib_stem_lower(!s.file_stem.empty() ? s.file_stem : s.path_utf8);
        if (!stem.empty()) by_stem[stem] = &s;
    }
    if (by_slot.empty() && by_stem.empty()) return out;

    auto find_installed = [&](uint16_t slot, const std::string& lib_file) -> const InstalledLibrarySnapshot* {
        if (auto it = by_slot.find(slot); it != by_slot.end()) return it->second;
        if (slot > 0 && !lib_file.empty()) {
            const std::string stem = normalize_lib_stem_lower(lib_file);
            if (auto it = by_stem.find(stem); it != by_stem.end()) return it->second;
        }
        return nullptr;
    };

    // 2. 扫描工程声明与全部子程序解码语句，统计每个支持库槽位的实际最大类型/命令/常量索引
    struct SlotUsage {
        uint32_t max_type = 0;    // 1-based 数据类型序号（例如核心 JSON 0x00010034 -> 52）
        uint32_t max_cmd = 0;     // 1-based 命令数量需求（command_id + 1）
        uint32_t max_const = 0;   // 1-based 库常量序号
        uint32_t hit_handler = 0;
        uint32_t hit_offset = 0;
        bool     hit_is_decl = false;
    };
    std::unordered_map<uint16_t, SlotUsage> usage;

    auto record_type = [&](uint32_t dt, uint32_t hid, uint32_t off, bool is_decl) {
        // 排除基本类型 (0x80xxxxxx) 与用户自定义类型/程序集/窗口 (高字节 != 0)
        if (dt == 0u || (dt & 0xFF000000u) != 0u) return;
        const uint32_t lib_one_based = (dt >> 16) & 0xFFFFu;
        const uint32_t type_idx = dt & 0xFFFFu;
        if (lib_one_based == 0u || type_idx == 0u) return;
        const uint16_t slot = static_cast<uint16_t>(lib_one_based - 1u);
        auto& u = usage[slot];
        if (type_idx > u.max_type) u.max_type = type_idx;
        if (u.hit_handler == 0u && hid != 0u) {
            const std::string f = (slot < prog.libraries.size()) ? prog.libraries[slot].file : std::string();
            if (const auto* snap = find_installed(slot, f);
                snap && snap->type_count > 0 && type_idx > static_cast<uint32_t>(snap->type_count)) {
                u.hit_handler = hid;
                u.hit_offset = off;
                u.hit_is_decl = is_decl;
            }
        }
    };

    auto record_cmd = [&](uint16_t lib_slot, uint32_t cmd_id, uint32_t hid, uint32_t off) {
        if (lib_slot >= 0xFF00u) return; // 特殊调用族（用户子程序/DLL/数组操作等）
        auto& u = usage[lib_slot];
        const uint32_t needed = cmd_id + 1u;
        if (needed > u.max_cmd) u.max_cmd = needed;
        if (u.hit_handler == 0u && hid != 0u) {
            const std::string f = (lib_slot < prog.libraries.size()) ? prog.libraries[lib_slot].file : std::string();
            if (const auto* snap = find_installed(lib_slot, f);
                snap && snap->cmd_count > 0 && needed > static_cast<uint32_t>(snap->cmd_count)) {
                u.hit_handler = hid;
                u.hit_offset = off;
                u.hit_is_decl = false;
            }
        }
    };

    for (const auto& g : prog.globals) record_type(g.type, 0u, 0u, true);
    for (const auto& a : prog.assemblies) {
        for (const auto& v : a.variableList) record_type(v.type, 0u, 0u, true);
    }
    for (const auto& dt : prog.dataTypes) {
        for (const auto& m : dt.memberList) record_type(m.type, 0u, 0u, true);
    }
    for (const auto& d : prog.dllCommands) {
        record_type(d.returnType, 0u, 0u, true);
        for (const auto& p : d.parameterList) record_type(p.type, 0u, 0u, true);
    }

    auto walk_arg = [&](auto&& self, const eobjparse::program::Argument& arg, uint32_t hid, uint32_t off) -> void {
        using AK = eobjparse::program::Argument::Kind;
        if (arg.kind == AK::Call) {
            record_cmd(arg.library, arg.command, hid, off);
        } else if (arg.kind == AK::Constant && arg.token == 0x1Cu) {
            const uint32_t lib_one_based = (arg.id >> 16) & 0xFFFFu;
            const uint32_t const_idx = arg.id & 0xFFFFu;
            if (lib_one_based > 0u && const_idx > 0u) {
                const uint16_t slot = static_cast<uint16_t>(lib_one_based - 1u);
                auto& u = usage[slot];
                if (const_idx > u.max_const) u.max_const = const_idx;
            }
        }
        if (arg.owner != 0u) record_type(arg.owner, hid, off, false);
        for (const auto& r : arg.receiver) self(self, r, hid, off);
        for (const auto& a : arg.args) self(self, a, hid, off);
        for (const auto& acc : arg.accessors) self(self, acc, hid, off);
    };

    for (const auto& h : prog.handlers) {
        record_type(h.resultType, h.id, 0u, true);
        for (const auto& p : h.argumentVariables) record_type(p.type, h.id, 0u, true);
        for (const auto& l : h.localVariables) record_type(l.type, h.id, 0u, true);
        const auto statements = decode_handler_statements_for_source(h.code, doc.raw.Charset());
        for (const auto& st : statements) {
            if (st.hasCall) record_cmd(st.library, st.command, h.id, st.offset);
            walk_arg(walk_arg, st.receiver, h.id, st.offset);
            for (const auto& a : st.arguments) walk_arg(walk_arg, a, h.id, st.offset);
        }
    }

    // 3. 逐槽位比对源码需求与当前已安装支持库版本/容量
    const size_t slot_count = std::max<size_t>(prog.libraries.size(), usage.count(0u) ? 1u : 0u);
    for (size_t s = 0; s < slot_count; ++s) {
        const uint16_t slot = static_cast<uint16_t>(s);
        const eobjparse::sections::LibraryDescriptor* desc = (s < prog.libraries.size()) ? &prog.libraries[s] : nullptr;
        const std::string desc_file = desc ? desc->file : (slot == 0u ? "ert" : "");
        const auto* snap = find_installed(slot, desc_file);
        if (!snap) continue;

        const SlotUsage u = usage.count(slot) ? usage[slot] : SlotUsage{};
        uint32_t req_types = 0, req_cmds = 0, req_consts = 0;
        if (s < prog.libraryRequirements.size()) {
            req_types = prog.libraryRequirements[s].types;
            req_cmds = prog.libraryRequirements[s].commands;
            req_consts = prog.libraryRequirements[s].constants;
        }
        const uint32_t need_types = std::max(u.max_type, req_types);
        const uint32_t need_cmds = std::max(u.max_cmd, req_cmds);
        const uint32_t need_consts = std::max(u.max_const, req_consts);

        const bool type_short = (snap->type_count > 0 && need_types > static_cast<uint32_t>(snap->type_count));
        const bool cmd_short = (snap->cmd_count > 0 && need_cmds > static_cast<uint32_t>(snap->cmd_count));
        const bool const_short = (snap->const_count > 0 && need_consts > static_cast<uint32_t>(snap->const_count));

        int32_t need_maj = desc ? static_cast<int32_t>(desc->major) : 0;
        int32_t need_min = desc ? static_cast<int32_t>(desc->minor) : 0;
        const bool ver_short =
            (need_maj > 0 && snap->major_ver > 0) &&
            (snap->major_ver < need_maj || (snap->major_ver == need_maj && snap->minor_ver < need_min));

        if (!type_short && !cmd_short && !const_short && !ver_short) continue;

        std::string lib_name = (desc && !desc->name.empty()) ? desc->name : snap->name;
        if (lib_name.empty()) lib_name = (slot == 0u) ? "系统核心支持库" : desc_file;
        const std::string lib_file = snapshot_file_display(*snap, desc_file);
        const std::string cur_ver = (snap->major_ver > 0) ? format_lib_ver(snap->major_ver, snap->minor_ver) : "未知";
        const std::string need_ver = (need_maj > 0) ? format_lib_ver(need_maj, need_min) : "";

        auto cap_pair = [](uint32_t t, uint32_t c, uint32_t k, bool inc_t, bool inc_c, bool inc_k) -> std::string {
            std::string s_out;
            auto append = [&](const std::string& item) {
                if (!s_out.empty()) s_out += " / ";
                s_out += item;
            };
            if (inc_t) append(std::to_string(t) + " 个类型");
            if (inc_c) append(std::to_string(c) + " 条命令");
            if (inc_k) append(std::to_string(k) + " 个常量");
            return s_out;
        };

        const bool show_cap = type_short || cmd_short || const_short;
        const std::string need_cap = cap_pair(need_types, need_cmds, need_consts,
                                              type_short,
                                              cmd_short, const_short);
        const std::string cur_cap = cap_pair(static_cast<uint32_t>(std::max(0, snap->type_count)),
                                             static_cast<uint32_t>(std::max(0, snap->cmd_count)),
                                             static_cast<uint32_t>(std::max(0, snap->const_count)),
                                             type_short,
                                             cmd_short, const_short);

        std::string msg;
        if (ver_short && show_cap) {
            msg = "支持库版本过低：源码需求「" + lib_name + " (" + lib_file + ")」版本为 " + need_ver +
                  "（至少需要 " + need_cap + "），但当前支持库版本为 " + cur_ver + "（仅 " + cur_cap +
                  "）。请更新该支持库后重新编译。";
        } else if (show_cap) {
            msg = "支持库版本过低：源码使用了新版「" + lib_name + " (" + lib_file + ")」的扩展功能（至少需要 " +
                  need_cap + "），但当前支持库版本为 " + cur_ver + "（仅 " + cur_cap +
                  "）。请更新该支持库后重新编译。";
        } else {
            msg = "支持库版本过低：源码需求「" + lib_name + " (" + lib_file + ")」版本为 " + need_ver +
                  "，但当前支持库版本为 " + cur_ver + "。请更新支持库版本后重新编译。";
        }

        BuildDiagnostic d;
        d.kind = 0;
        d.code = "ECL-LIB";
        d.message = std::move(msg);
        d.project = proj_name;
        resolve_diagnostic_location(doc, u.hit_handler, u.hit_offset, u.hit_is_decl, d);
        out.push_back(std::move(d));
    }

    return out;
}

} // namespace easycore_ide::core
