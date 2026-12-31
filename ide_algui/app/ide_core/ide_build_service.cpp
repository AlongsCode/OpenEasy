#include "ide_build_service.hpp"
#include "ide_settings.hpp"
#include <edk/runtime_identity.hpp>

#include "../platform/ec_platform_cpp.h"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <thread>
#include <unordered_map>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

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

std::string make_unique_token() {
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%08llx%08llx",
                  static_cast<unsigned long long>(gen() & 0xFFFFFFFFull),
                  static_cast<unsigned long long>(gen() & 0xFFFFFFFFull));
    return buf;
}

bool same_file_contents(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    return fa && fb && std::equal(std::istreambuf_iterator<char>(fa), {},
                                  std::istreambuf_iterator<char>(fb), {});
}

bool publish_single_file(const fs::path& src, const fs::path& dst, bool replace, std::string& out_err) {
    std::error_code ec;
    if (dst.has_parent_path()) fs::create_directories(dst.parent_path(), ec);
    if (!replace) {
        // A 32-bit and a 64-bit runtime have the same name. Never replace
        // another executable's dependencies, even on POSIX where rename overwrites.
        if (fs::copy_file(src, dst, fs::copy_options::none, ec) || same_file_contents(src, dst))
            return true;
        out_err = "运行库无法发布或与现有文件冲突，请选择独立输出目录：" + fs_path_to_utf8(dst);
        return false;
    }

    fs::path tmp = dst.parent_path() / utf8_to_fs_path("." + make_unique_token() + ".tmp");
    fs::copy_file(src, tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        out_err = "复制构建产物失败：" + fs_path_to_utf8(dst) + " (" + ec.message() + ")";
        return false;
    }

    fs::rename(tmp, dst, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        out_err = "发布目标文件失败：" + fs_path_to_utf8(dst) + " (" + ec.message() + ")";
        return false;
    }
    return true;
}

bool publish_build_artifacts(const fs::path& staged_image, const fs::path& final_target,
                             std::string& out_err,
                             const fs::path* companion_src = nullptr,
                             const fs::path* companion_dst = nullptr) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(staged_image.parent_path(), ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        const fs::path p = entry.path();
        if (p == staged_image) continue;
        if (companion_src && p == *companion_src) continue;
        const std::string ext = fs_path_to_utf8(p.extension());
        if (ext == ".ll" || ext == ".e") continue;
        const fs::path dst = final_target.parent_path() / p.filename();
        if (!publish_single_file(p, dst, false, out_err)) return false;
    }
    if (!publish_single_file(staged_image, final_target, true, out_err)) return false;
    if (companion_src && companion_dst) {
        if (!publish_single_file(*companion_src, *companion_dst, true, out_err)) return false;
    }
    return true;
}

std::string trim_ascii_ws(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r' || sv[b] == '\n')) ++b;
    while (e > b && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) --e;
    return std::string(sv.substr(b, e - b));
}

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

    // 3. 兜底：行内全角括号 "（0xXXXXXXXX）"（如 x64 置入代码未发射警告）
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

void parse_diagnostic_line(const std::string& line,
                           const IdeProjectDoc& doc,
                           std::vector<BuildDiagnostic>& out,
                           std::string& out_clean_line) {
    BuildDiagnostic d;
    if (parse_easycl_diagnostic_line(line, doc, d, out_clean_line)) {
        out.push_back(std::move(d));
    }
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

std::string default_output_extension(eobjparse::sections::CompileTarget target) {
    using CT = eobjparse::sections::CompileTarget;
    switch (target) {
        case CT::WindowsDll:       return ".dll";
        case CT::WindowsModule:
        case CT::LinuxModule:      return ".ec";
        case CT::LinuxConsole:     return "";
        case CT::AndroidNativeApp: return ".kt";
        case CT::HarmonyNativeApp: return ".ets";
        default:                   return ".exe";
    }
}

std::string sanitize_output_stem(std::string_view raw) {
    std::string out = trim_ascii_ws(raw);
    for (char& ch : out) {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            ch = '_';
        }
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty() || out == "." || out == "..") return "program";
    return out;
}

std::string ascii_lower_copy(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

} // namespace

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

namespace {

fs::path find_ide_portable_root() {
    std::error_code ec;
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (exe_dir_str.empty()) return {};
    const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
    for (const fs::path& dir : {exe_dir, exe_dir.has_parent_path() ? exe_dir.parent_path() : fs::path{}}) {
        if (!dir.empty() && fs::exists(dir / "portable", ec) && !ec)
            return fs::weakly_canonical(dir, ec);
    }
    return {};
}

} // namespace

std::string resolve_easycl_path() {
    std::error_code ec;
#ifdef _WIN32
    constexpr const char* kExeName = "easycl.exe";
#else
    constexpr const char* kExeName = "easycl";
#endif

    // 0) 便携模式严格锁死在当前便携目录，屏蔽宿主机环境变量
    if (const fs::path portable = find_ide_portable_root(); !portable.empty()) {
        for (const fs::path& c : {portable / "easycl" / kExeName, portable / kExeName}) {
            if (fs::is_regular_file(c, ec) && !ec)
                return fs_path_to_utf8(fs::weakly_canonical(c, ec));
        }
        return {};
    }

    // 1) 显式编译器路径覆盖：OPENEASY_COMPILER > EASYCL_PATH > EASYCORE_COMPILER
    for (const char* env_var : {"OPENEASY_COMPILER", "EASYCL_PATH", "EASYCORE_COMPILER"}) {
        const std::string env_path = ec::platform::env_get(env_var);
        if (env_path.empty()) continue;
        const fs::path p = utf8_to_fs_path(env_path);
        if (fs::is_regular_file(p, ec) && !ec) return env_path;
        if (fs::is_regular_file(p / kExeName, ec) && !ec)
            return fs_path_to_utf8(fs::weakly_canonical(p / kExeName, ec));
    }

    // 2) 当前 IDE 同目录随附 easycl（优先于历史环境目录，防多安装串台）
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (!exe_dir_str.empty()) {
        const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
        const std::vector<fs::path> candidates = {
            exe_dir / "easycl" / kExeName,
            exe_dir / kExeName,
            exe_dir.parent_path().parent_path() / "bin" / "easycl" / kExeName,
            exe_dir.parent_path().parent_path() / "easycl" / "build-x86" / kExeName,
            exe_dir.parent_path().parent_path() / "easycl" / "build" / kExeName,
        };
        for (const auto& c : candidates) {
            if (fs::is_regular_file(c, ec) && !ec) {
                return fs_path_to_utf8(fs::weakly_canonical(c, ec));
            }
        }
    }

    // 3) 根目录环境变量兜底：OPENEASY_HOME > EASYCORE_HOME
    for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
        const std::string env_home = ec::platform::env_get(env_var);
        if (env_home.empty()) continue;
        const fs::path home = utf8_to_fs_path(env_home);
        for (const fs::path& c : {home / "easycl" / kExeName, home / kExeName}) {
            if (fs::is_regular_file(c, ec) && !ec)
                return fs_path_to_utf8(fs::weakly_canonical(c, ec));
        }
    }
    return {};
}

std::string resolve_toolchain_root(const std::string& easycl_path_utf8) {
    std::error_code ec;
    // 0) 便携模式严格锁定在便携目录
    if (const fs::path portable = find_ide_portable_root(); !portable.empty())
        return fs_path_to_utf8(portable);

    auto has_toolchain_layout = [&](const fs::path& dir) -> bool {
        if (dir.empty() || !fs::is_directory(dir, ec)) return false;
        return fs::is_directory(dir / "libs", ec) ||
               fs::is_directory(dir / "sysroot", ec) ||
               fs::is_directory(dir / "lib", ec) ||
               fs::is_directory(dir / "static_lib", ec);
    };

    // 1) 优先使用当前 easycl / EasyLens 随附目录（防旧版 EASY_TOOLCHAIN_ROOT 劫持）
    std::vector<fs::path> candidates;
    if (!easycl_path_utf8.empty()) {
        const fs::path ep = utf8_to_fs_path(easycl_path_utf8);
        candidates.push_back(ep.parent_path().parent_path());
        candidates.push_back(ep.parent_path());
    }
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (!exe_dir_str.empty()) {
        const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
        candidates.push_back(exe_dir);
        candidates.push_back(exe_dir.parent_path().parent_path() / "bin");
    }

    for (const auto& dir : candidates) {
        if (has_toolchain_layout(dir)) {
            return fs_path_to_utf8(fs::weakly_canonical(dir, ec));
        }
    }

    // 2) 环境变量兜底（须通过有效工具链目录校验）：OPENEASY_HOME > EASY_TOOLCHAIN_ROOT > EASYCORE_HOME
    for (const char* env_var : {"OPENEASY_HOME", "EASY_TOOLCHAIN_ROOT", "EASYCORE_HOME"}) {
        const std::string env_root = ec::platform::env_get(env_var);
        if (env_root.empty()) continue;
        const fs::path dir = utf8_to_fs_path(env_root);
        if (has_toolchain_layout(dir))
            return fs_path_to_utf8(fs::weakly_canonical(dir, ec));
    }
    return {};
}

std::string default_build_output_path(const IdeProjectDoc& doc,
                                      BuildMode mode,
                                      BuildArch arch,
                                      const std::string& default_output_dir_utf8) {
    const auto proj_target = doc.raw.systemInfo.target;
    if (eobjparse::sections::IsMobileNativeTarget(proj_target)) {
        fs::path base_dir;
        if (!default_output_dir_utf8.empty()) {
            base_dir = utf8_to_fs_path(default_output_dir_utf8);
            if (base_dir.is_relative() && !doc.path_utf8.empty()) {
                const fs::path origin = utf8_to_fs_path(doc.path_utf8);
                if (origin.has_parent_path()) base_dir = origin.parent_path() / base_dir;
            }
        } else if (!doc.path_utf8.empty()) {
            base_dir = utf8_to_fs_path(doc.path_utf8).parent_path();
        } else {
            std::error_code ec;
            base_dir = fs::temp_directory_path(ec) / "easy_ide_algui_out";
        }
        const bool is_harmony = (proj_target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
        return fs_path_to_utf8(base_dir / "out" / (is_harmony ? "harmony" : "android") /
                               (is_harmony ? "GeneratedMobileApp.ets" : "GeneratedMobileApp.kt"));
    }
    const bool is_package = (mode == BuildMode::Package);
    const bool is_module =
        proj_target == eobjparse::sections::CompileTarget::WindowsModule ||
        proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool effective_ec_module = is_module && !is_package;
    const bool is_linux_console =
        proj_target == eobjparse::sections::CompileTarget::LinuxConsole;
    const bool is_linux_project =
        is_linux_console || proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool want_linux_x64 =
        !effective_ec_module && ((is_package ? is_linux_project : is_linux_console) || arch == BuildArch::LinuxX64);

    std::string ext;
    if (is_android_arch(arch)) {
        ext = ".apk";
    } else if (is_package) {
        ext = ".epk";
    } else if (want_linux_x64) {
        ext.clear();
    } else if (mode == BuildMode::Debug) {
        ext = ".exe";
    } else {
        ext = default_output_extension(proj_target);
    }

    std::string stem;
    if (!doc.path_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(doc.path_utf8);
        const std::string ext_low = ascii_lower_copy(fs_path_to_utf8(p.extension()));
        if (ext_low == ".eproj" || ext_low == ".e") {
            stem = fs_path_to_utf8(p.stem());
        } else if (doc.project_format == ProjectFormat::EzDir) {
            fs::path dir = p;
            if (!dir.empty() && dir.filename().empty()) dir = dir.parent_path();
            stem = fs_path_to_utf8(dir.filename());
        } else {
            stem = fs_path_to_utf8(p.stem());
        }
    }
    if (stem.empty()) {
        stem = sanitize_output_stem(doc.raw.userInfo.programName);
    }

    const bool need_win64_subdir =
        !effective_ec_module && !want_linux_x64 &&
        (mode == BuildMode::Dynamic || mode == BuildMode::Package) &&
        arch == BuildArch::X64;

    fs::path base_dir;
    if (!default_output_dir_utf8.empty()) {
        base_dir = utf8_to_fs_path(default_output_dir_utf8);
        if (base_dir.is_relative() && !doc.path_utf8.empty()) {
            const fs::path origin = utf8_to_fs_path(doc.path_utf8);
            if (origin.has_parent_path()) base_dir = origin.parent_path() / base_dir;
        }
    } else if (!doc.path_utf8.empty()) {
        base_dir = utf8_to_fs_path(doc.path_utf8).parent_path();
    } else {
        std::error_code ec;
        base_dir = fs::temp_directory_path(ec) / "easy_ide_algui_out";
    }

    if (is_android_arch(arch)) {
        base_dir /= build_arch_key(arch);
    } else if (need_win64_subdir) {
        base_dir /= "win64";
    }
    return fs_path_to_utf8(base_dir / utf8_to_fs_path(stem + ext));
}

std::vector<std::string> build_android_package_args(
    const IdeProjectDoc& doc, const std::string& snapshot_path_utf8, const std::string& staged_apk_utf8,
    BuildArch arch, const std::string& toolchain_utf8, const std::string& device) {
    if (!is_android_arch(arch) || toolchain_utf8.empty()) return {};
    auto label = doc.raw.userInfo.programName;
    if (label.empty() && !doc.path_utf8.empty())
        label = fs_path_to_utf8(utf8_to_fs_path(doc.path_utf8).stem());
    if (label.empty()) label = "OpenEasy";
    const auto& guid = doc.raw.program.programGuid;
    std::string app_id = "org.alongscode.openeasy.p";
    if (doc.raw.program.hasProgramGuid && std::any_of(guid.begin(), guid.end(), [](auto b) { return b != 0; })) {
        constexpr char hex[] = "0123456789abcdef";
        for (const auto byte : guid) {
            app_id.push_back(hex[byte >> 4]);
            app_id.push_back(hex[byte & 15u]);
        }
    } else {
        // 无 GUID 的旧工程以逻辑名标识，同一工程换目录或换 ABI 后仍可覆盖安装。
        app_id += ec::platform::sha256_hex(label).substr(0, 32);
    }
    std::vector<std::string> args{"--project", snapshot_path_utf8, "--abi", android_abi(arch),
                                  "--toolchain", toolchain_utf8, "--output", staged_apk_utf8,
                                  "--default-app-id", app_id, "--default-label", label};
    if (!doc.path_utf8.empty()) {
        args.emplace_back("--source-origin");
        args.push_back(doc.path_utf8);
    }
    if (!device.empty()) {
        args.emplace_back("--device");
        args.push_back(device);
    }
    return args;
}

std::string android_packager_path(const std::string& toolchain) {
    std::error_code ec;
    const auto override_path = ec::platform::env_get("EASY_ANDROID_TOOL");
    if (!override_path.empty())
        return fs::is_regular_file(utf8_to_fs_path(override_path), ec) ? override_path : std::string{};
    if (toolchain.empty()) return {};
#ifdef _WIN32
    const auto file = utf8_to_fs_path(toolchain) / "tools" / "easy_android.exe";
#else
    const auto file = utf8_to_fs_path(toolchain) / "tools" / "easy_android";
#endif
    return fs::is_regular_file(file, ec) ? fs_path_to_utf8(file) : std::string{};
}

static bool choose_android_device(const std::string& packager,
                                  const std::string& stop_file,
                                  std::string& serial, BuildResult& result) {
    int32_t code = -1;
    std::string detail;
    bool pending = false;
    const bool started = ec::platform::run_process_capture(
        packager, {"--list-devices"}, "",
        [&](const std::string& line) {
            const auto end = line.find('\t');
            if (end != std::string::npos && end > 0) {
                const auto split = line.find('\t', end + 1);
                const auto state = line.substr(end + 1, split - end - 1);
                if (state == "device") {
                    result.android_devices.push_back({line.substr(0, end),
                        split == std::string::npos ? "" : line.substr(split + 1)});
                    return;
                }
                pending |= state == "unauthorized" || state == "offline";
            }
            if (!line.empty() && detail.size() < 512) detail += " " + line;
        }, code, stop_file);
    if (!started || code != 0 || result.android_devices.empty()) {
        result.android_devices.clear();
        result.summary = !started || code != 0 ? "读取 ADB 设备列表失败。" :
            "未发现在线设备，请启动模拟器或连接手机并授权 USB 调试。";
        result.summary += detail;
        return false;
    }
    // A newly connected phone can still be awaiting USB authorization while
    // an emulator is ready. Never silently deploy to the other device.
    if (pending || result.android_devices.size() > 1) {
        result.summary = pending ? "有设备离线或未授权。请选择在线设备，或取消并在手机上授权后重试。"
                                 : "检测到多台在线设备，请选择安装和调试目标";
        return false;
    }
    serial = result.android_devices.front().serial;
    result.android_devices.clear();
    return true;
}

std::vector<std::string> build_easycl_compile_args(
    const std::string& snapshot_path_utf8,
    const std::string& source_origin_utf8,
    const std::string& staged_image_utf8,
    BuildMode mode,
    BuildArch arch,
    bool is_module,
    const std::string& toolchain_utf8,
    bool is_linux_target,
    const BuildCompilerOptions* compiler_opts,
    const std::string& password_utf8,
    const std::vector<std::pair<std::string, std::string>>& module_passwords) {
    std::vector<std::string> args;
    args.push_back("compile");
    args.push_back(snapshot_path_utf8);
    if (!source_origin_utf8.empty()) {
        args.push_back("--source-origin");
        args.push_back(source_origin_utf8);
    }
    args.push_back("-o");
    args.push_back(staged_image_utf8);
    const bool is_package = (mode == BuildMode::Package);
    const bool effective_ec_module = is_module && !is_package;
    const bool want_linux_x64 = !effective_ec_module && (is_linux_target || arch == BuildArch::LinuxX64);
    if (is_android_arch(arch)) {
        if (is_module || is_package || mode == BuildMode::Debug || is_linux_target) return {};
        args.push_back("--static");
        args.push_back(std::string("--") + build_arch_key(arch));
    } else if (want_linux_x64) {
        args.push_back("--static");
        args.push_back("--linux-x64");
        if (mode == BuildMode::Debug) args.push_back("--source-debug");
    } else if (mode == BuildMode::Debug) {
        args.push_back("--debug");
        if (arch == BuildArch::X64) {
            args.push_back("--x64");
        }
    } else if (!effective_ec_module && (mode == BuildMode::Static || arch == BuildArch::X64)) {
        if (mode == BuildMode::Static) args.push_back("--static");
        if (arch == BuildArch::X64) {
            args.push_back("--x64");
        }
    }
    // 无论编译 EXE/DLL 还是 .ec 易模块，均透传 --toolchain 锁定当前安装目录的支持库
    if (!toolchain_utf8.empty()) {
        args.push_back("--toolchain");
        args.push_back(toolchain_utf8);
    }
    if (compiler_opts != nullptr) {
        args.push_back("--entry-preference");
        args.push_back(compiler_opts->entry_preference == 2u ? "2" : "1");
        args.push_back(compiler_opts->fast_array_access ? "--no-bounds-check" : "--bounds-check");
        args.push_back(compiler_opts->dll_stack_check ? "--dll-stack-check" : "--no-dll-stack-check");
        args.push_back(compiler_opts->check_byref ? "--check-byref" : "--no-check-byref");
        args.push_back(compiler_opts->check_dead_loop ? "--check-dead-loop" : "--no-check-dead-loop");
        args.push_back("--noise-level");
        args.push_back(std::to_string(std::min<uint32_t>(10u, compiler_opts->noise_level)));
        if (!effective_ec_module && !want_linux_x64 && !is_android_arch(arch)) {
            if (compiler_opts->manifest_mode == 1) {
                args.push_back("--no-manifest");
            } else if (compiler_opts->manifest_mode == 2 && !compiler_opts->custom_manifest_path.empty()) {
                args.push_back("--manifest");
                args.push_back(compiler_opts->custom_manifest_path);
            }
        }
    }
    if (!password_utf8.empty()) {
        args.push_back("--password");
        args.push_back(password_utf8);
    }
    for (const auto& [mod_key, mod_pw] : module_passwords) {
        if (mod_key.empty() || mod_pw.empty()) continue;
        args.push_back("--module-password");
        args.push_back(mod_key + "=" + mod_pw);
    }
    return args;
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

namespace {

std::string trim_ascii_copy(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string strip_matching_quotes(std::string s) {
    s = trim_ascii_copy(s);
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string format_byte_size_label(uint64_t bytes) {
    // 千分位逗号 + 易读单位
    const std::string digits = std::to_string(bytes);
    std::string grouped;
    grouped.reserve(digits.size() + digits.size() / 3);
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && ((digits.size() - i) % 3 == 0)) grouped.push_back(',');
        grouped.push_back(digits[i]);
    }
    char buf[64]{};
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%s 字节 (%.2f MB)", grouped.c_str(),
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
        return buf;
    }
    if (bytes >= 1024ull) {
        std::snprintf(buf, sizeof(buf), "%s 字节 (%.1f KB)", grouped.c_str(),
                      static_cast<double>(bytes) / 1024.0);
        return buf;
    }
    return grouped + " 字节";
}

const char* build_mode_key(BuildMode mode) noexcept {
    switch (mode) {
        case BuildMode::Static:  return "static";
        case BuildMode::Debug:   return "debug";
        case BuildMode::Package: return "package";
        default:                 return "dynamic";
    }
}

BuildActionContext make_build_action_context(const IdeProjectDoc& doc,
                                             const fs::path& target_path,
                                             const fs::path& companion_ec_path,
                                             BuildMode mode,
                                             BuildArch arch,
                                             bool want_linux_x64) {
    BuildActionContext ctx;
    ctx.target_path = fs_path_to_utf8(target_path);
    ctx.target_dir = target_path.has_parent_path() ? fs_path_to_utf8(target_path.parent_path()) : std::string{};
    ctx.target_name = fs_path_to_utf8(target_path.stem());
    ctx.target_file_name = fs_path_to_utf8(target_path.filename());
    ctx.target_ext = fs_path_to_utf8(target_path.extension());
    ctx.project_path = doc.path_utf8;
    if (!doc.path_utf8.empty()) {
        const fs::path pp = utf8_to_fs_path(doc.path_utf8);
        if (pp.has_parent_path()) ctx.project_dir = fs_path_to_utf8(pp.parent_path());
    }
    ctx.project_name = doc.raw.userInfo.programName;
    if (ctx.project_name.empty()) ctx.project_name = ctx.target_name;
    ctx.arch = want_linux_x64 ? "linux-x64" : build_arch_key(arch);
    ctx.mode = build_mode_key(mode);
    if (!companion_ec_path.empty()) {
        ctx.companion_ec_path = fs_path_to_utf8(companion_ec_path);
    }
    return ctx;
}

bool try_parse_hash_algos(std::string_view token, bool& want_md5, bool& want_sha256) {
    if (token.empty()) return false;
    bool md5 = false;
    bool sha256 = false;
    size_t pos = 0;
    size_t count = 0;
    while (pos <= token.size()) {
        size_t sep = token.find_first_of(",+|/", pos);
        if (sep == std::string_view::npos) sep = token.size();
        const std::string part = ascii_lower_copy(trim_ascii_copy(token.substr(pos, sep - pos)));
        if (part.empty()) {
            if (sep == token.size()) break;
            return false;
        }
        ++count;
        if (part == "md5") {
            md5 = true;
        } else if (part == "sha256" || part == "sha-256" || part == "sha_256") {
            sha256 = true;
        } else if (part == "all") {
            md5 = true;
            sha256 = true;
        } else {
            return false;
        }
        if (sep == token.size()) break;
        pos = sep + 1;
    }
    if (count == 0 || (!md5 && !sha256)) return false;
    want_md5 = md5;
    want_sha256 = sha256;
    return true;
}

bool run_builtin_hash_action(std::string_view arg_tail,
                             const BuildActionContext& ctx,
                             const std::function<void(const std::string&)>& emit,
                             std::string& out_err) {
    bool want_md5 = true;
    bool want_sha256 = true;
    std::string target_file = ctx.target_path;

    const std::string trimmed = trim_ascii_copy(arg_tail);
    if (!trimmed.empty()) {
        // 如果首词未加引号且符合算法规格（md5 / sha256 / md5,sha256 / all），则将其作为算法表，剩余部分为文件路径
        if (trimmed.front() != '"' && trimmed.front() != '\'') {
            size_t sp = 0;
            while (sp < trimmed.size() && !std::isspace(static_cast<unsigned char>(trimmed[sp]))) ++sp;
            const std::string first_tok = trimmed.substr(0, sp);
            bool parsed_md5 = false;
            bool parsed_sha256 = false;
            if (try_parse_hash_algos(first_tok, parsed_md5, parsed_sha256)) {
                want_md5 = parsed_md5;
                want_sha256 = parsed_sha256;
                const std::string rest = strip_matching_quotes(trimmed.substr(sp));
                if (!rest.empty()) target_file = rest;
            } else {
                target_file = strip_matching_quotes(trimmed);
            }
        } else {
            target_file = strip_matching_quotes(trimmed);
        }
    }

    if (target_file.empty()) {
        out_err = "内置 @hash 缺少目标文件路径";
        return false;
    }

    std::error_code ec;
    const fs::path fp = utf8_to_fs_path(target_file);
    if (!fs::is_regular_file(fp, ec) || ec) {
        out_err = "内置 @hash 目标文件不存在：" + target_file;
        return false;
    }
    const uint64_t fsize = fs::file_size(fp, ec);
    const std::string size_text = ec ? std::string("大小未知") : format_byte_size_label(fsize);

    std::string md5_val;
    std::string sha256_val;
    if (want_md5) {
        md5_val = ec::platform::md5_file_hex(target_file);
        if (md5_val.empty()) {
            out_err = "内置 @hash 读取文件计算 MD5 失败：" + target_file;
            return false;
        }
    }
    if (want_sha256) {
        sha256_val = ec::platform::sha256_file_hex(target_file);
        if (sha256_val.empty()) {
            out_err = "内置 @hash 读取文件计算 SHA-256 失败：" + target_file;
            return false;
        }
    }

    if (emit) {
        emit("[哈希校验] 文件   : " + target_file + " (" + size_text + ")");
        if (want_md5)    emit("[哈希校验] MD5    : " + md5_val);
        if (want_sha256) emit("[哈希校验] SHA-256: " + sha256_val);
    }
    return true;
}

} // namespace

std::string expand_build_action_macros(std::string_view command_template,
                                       const BuildActionContext& ctx) {
    std::string out;
    out.reserve(command_template.size() + 64u);
    size_t i = 0;
    while (i < command_template.size()) {
        if (command_template[i] == '$' && i + 2 < command_template.size() && command_template[i + 1] == '(') {
            const size_t close = command_template.find(')', i + 2);
            if (close != std::string_view::npos) {
                const std::string key = ascii_lower_copy(
                    trim_ascii_copy(command_template.substr(i + 2, close - (i + 2))));
                const std::string* val = nullptr;
                if (key == "targetpath")          val = &ctx.target_path;
                else if (key == "targetdir")      val = &ctx.target_dir;
                else if (key == "targetname")     val = &ctx.target_name;
                else if (key == "targetfilename") val = &ctx.target_file_name;
                else if (key == "targetext")      val = &ctx.target_ext;
                else if (key == "projectpath")    val = &ctx.project_path;
                else if (key == "projectdir")     val = &ctx.project_dir;
                else if (key == "projectname")    val = &ctx.project_name;
                else if (key == "arch")           val = &ctx.arch;
                else if (key == "mode")           val = &ctx.mode;
                else if (key == "companionecpath") val = &ctx.companion_ec_path;
                if (val) {
                    out += *val;
                    i = close + 1;
                    continue;
                }
            }
        }
        out.push_back(command_template[i]);
        ++i;
    }
    return out;
}

bool build_action_ignores_failure(const IdeBuildAction& action) noexcept {
    if (action.ignore_failure) return true;
    size_t b = 0;
    while (b < action.command.size() && std::isspace(static_cast<unsigned char>(action.command[b]))) ++b;
    return b < action.command.size() && action.command[b] == '-';
}

bool run_build_action_list(const std::vector<IdeBuildAction>& actions,
                           bool is_post_build,
                           const BuildActionContext& ctx,
                           const std::function<void(const std::string&)>& on_log_line,
                           std::string& out_error_summary) {
    out_error_summary.clear();
    const char* stage_tag = is_post_build ? "[编译后]" : "[编译前]";
    const char* stage_name = is_post_build ? "编译后动作" : "编译前动作";

    // 先筛选出启用且非空的有效动作，以便输出清晰的 [k/N] 顺序编号
    std::vector<const IdeBuildAction*> active;
    active.reserve(actions.size());
    for (const auto& act : actions) {
        if (!act.enabled) continue;
        if (trim_ascii_copy(act.command).empty()) continue;
        active.push_back(&act);
    }
    if (active.empty()) return true;

    auto emit = [&](const std::string& line) {
        if (on_log_line) on_log_line(line);
    };

    // 决定工作目录：编译后优先产物目录，编译前优先源码目录
    auto pick_cwd = [&]() -> std::string {
        std::error_code ec;
        const std::string& first = is_post_build ? ctx.target_dir : ctx.project_dir;
        const std::string& second = is_post_build ? ctx.project_dir : ctx.target_dir;
        if (!first.empty() && fs::is_directory(utf8_to_fs_path(first), ec) && !ec) return first;
        ec.clear();
        if (!second.empty() && fs::is_directory(utf8_to_fs_path(second), ec) && !ec) return second;
        return {};
    };
    const std::string cwd = pick_cwd();

    for (size_t idx = 0; idx < active.size(); ++idx) {
        const IdeBuildAction& act = *active[idx];
        std::string raw_cmd = trim_ascii_copy(act.command);
        bool ignore_fail = act.ignore_failure;
        if (!raw_cmd.empty() && raw_cmd.front() == '-') {
            ignore_fail = true;
            raw_cmd = trim_ascii_copy(std::string_view(raw_cmd).substr(1));
        }
        if (raw_cmd.empty()) continue;

        const std::string expanded = expand_build_action_macros(raw_cmd, ctx);
        const std::string display_name = trim_ascii_copy(act.name);
        const std::string step_prefix = std::string(stage_tag) + " [" + std::to_string(idx + 1) + "/" +
                                        std::to_string(active.size()) + "] ";
        if (!display_name.empty()) {
            emit(step_prefix + display_name + ": " + expanded);
        } else {
            emit(step_prefix + "执行: " + expanded);
        }

        // 检查内置 @hash 动作（不区分大小写）
        const std::string low_head = ascii_lower_copy(
            expanded.size() >= 5 ? expanded.substr(0, 5) : expanded);
        const bool is_builtin_hash =
            (low_head == "@hash") &&
            (expanded.size() == 5 || std::isspace(static_cast<unsigned char>(expanded[5])));

        if (is_builtin_hash) {
            std::string hash_err;
            const std::string_view tail =
                expanded.size() > 5 ? std::string_view(expanded).substr(5) : std::string_view{};
            if (!run_builtin_hash_action(tail, ctx, emit, hash_err)) {
                if (ignore_fail) {
                    emit("[警告] " + std::string(stage_name) + "未完成（已按忽略规则继续）：" + hash_err);
                    continue;
                }
                out_error_summary = std::string(stage_name) + "失败：" + hash_err;
                emit("[错误] " + out_error_summary);
                return false;
            }
            continue;
        }

        // 外部 Shell 命令
        int32_t exit_code = -1;
        const bool launched = ec::platform::run_shell_capture(
            expanded, cwd,
            [&](const std::string& line) { emit("  " + line); },
            exit_code);
        if (!launched) {
            const std::string msg = "无法启动命令解释器执行：" + expanded;
            if (ignore_fail) {
                emit("[警告] " + std::string(stage_name) + "未启动（已按忽略规则继续）：" + msg);
                continue;
            }
            out_error_summary = std::string(stage_name) + "失败：" + msg;
            emit("[错误] " + out_error_summary);
            return false;
        }
        if (exit_code != 0) {
            const std::string label = display_name.empty() ? expanded : display_name;
            const std::string msg = label + " 返回退出码 " + std::to_string(exit_code);
            if (ignore_fail) {
                emit("[警告] " + std::string(stage_name) + " " + msg + "（已按忽略规则继续）");
                continue;
            }
            out_error_summary = std::string(stage_name) + "失败（退出码 " + std::to_string(exit_code) + "）：" + label;
            emit("[错误] " + out_error_summary);
            return false;
        }
    }

    return true;
}

namespace {

std::string resolve_mobilec_path(const BuildRequest& req) {
    std::error_code ec;
#ifdef _WIN32
    constexpr const char* kMobilecExe = "openeasy-mobilec.exe";
#else
    constexpr const char* kMobilecExe = "openeasy-mobilec";
#endif

    auto try_candidate = [&](const fs::path& p) -> std::string {
        ec.clear();
        if (p.empty()) return {};
        if (fs::is_regular_file(p, ec) && !ec) {
            const fs::path canon = fs::weakly_canonical(p, ec);
            return fs_path_to_utf8(!ec && !canon.empty() ? canon : p);
        }
        return {};
    };

    // 1) Explicit env override: OPENEASY_MOBILEC
    const std::string env_override = ec::platform::env_get("OPENEASY_MOBILEC");
    if (!env_override.empty()) {
        const fs::path p = utf8_to_fs_path(env_override);
        if (auto found = try_candidate(p); !found.empty()) return found;
        if (auto found = try_candidate(p / kMobilecExe); !found.empty()) return found;
    }

    // 2) Toolchain root: <toolchain_root>/tools/openeasy-mobilec(.exe)
    const std::string toolchain_root = !req.toolchain_root_utf8.empty()
        ? req.toolchain_root_utf8
        : resolve_toolchain_root(req.easycl_path_utf8.empty() ? resolve_easycl_path() : req.easycl_path_utf8);
    if (!toolchain_root.empty()) {
        const fs::path tc = utf8_to_fs_path(toolchain_root);
        if (auto found = try_candidate(tc / "tools" / kMobilecExe); !found.empty()) return found;
    }

    // 3) Executable directory: <exe_dir>/tools/openeasy-mobilec(.exe)
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (!exe_dir_str.empty()) {
        const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
        if (auto found = try_candidate(exe_dir / "tools" / kMobilecExe); !found.empty()) return found;
    }

    // 4) Development repo build outputs: <repo>/mobile_rt/compiler/target/{release,debug}/openeasy-mobilec(.exe)
    auto probe_ancestors = [&](fs::path start, int max_levels) -> std::string {
        for (int depth = 0; depth <= max_levels && !start.empty(); ++depth) {
            for (const char* profile : {"release", "debug"}) {
                if (auto found = try_candidate(start / "mobile_rt" / "compiler" / "target" / profile / kMobilecExe);
                    !found.empty()) {
                    return found;
                }
            }
            const fs::path parent = start.parent_path();
            if (parent == start) break;
            start = parent;
        }
        return {};
    };
    if (!exe_dir_str.empty()) {
        if (auto found = probe_ancestors(utf8_to_fs_path(exe_dir_str), 5); !found.empty()) return found;
    }
    ec.clear();
    const fs::path cwd = fs::current_path(ec);
    if (!ec && !cwd.empty()) {
        if (auto found = probe_ancestors(cwd, 4); !found.empty()) return found;
    }

    return {};
}

BuildResult build_mobile_native_project(
    const IdeProjectDoc& doc,
    const BuildRequest& req,
    const std::function<void(const std::string&)>& emit) {
    BuildResult res;
    std::error_code ec;

    const auto proj_target = doc.raw.systemInfo.target;
    const bool is_harmony = (proj_target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
    const std::string target_flag = is_harmony ? "harmony" : "android";
    const char* target_label = is_harmony
        ? "鸿蒙原生 (HarmonyOS NEXT ArkTS/ArkUI + MiniERT)"
        : "安卓原生 (Android Jetpack Compose + MiniERT)";
    const std::string proj_name = doc.raw.userInfo.programName.empty()
        ? std::string("新建程序") : doc.raw.userInfo.programName;

    // 1) Resolve openeasy-mobilec compiler binary
    const std::string mobilec = resolve_mobilec_path(req);
    if (mobilec.empty()) {
        res.summary =
            "缺少移动原生编译器 openeasy-mobilec（请点击「工具 -> 工具链管理器…」或运行 scripts\\sync-bin.ps1 -BuildMobileTools 安装）";
        emit("[错误] " + res.summary);
        BuildDiagnostic d;
        d.kind = 0;
        d.code = "MOB-TOOLCHAIN";
        d.message = res.summary;
        d.project = proj_name;
        d.file = doc.path_utf8;
        res.diagnostics.push_back(std::move(d));
        return res;
    }

    // 2) Verify doc.path_utf8 points to an existing .eproj, or stage starter mobile e26 files for unsaved docs
    fs::path eproj_path;
    fs::path project_root;
    fs::path stage_dir;
    bool staged_temp = false;

    if (!doc.path_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(doc.path_utf8);
        if (fs::is_regular_file(p, ec) && !ec &&
            ascii_lower_copy(fs_path_to_utf8(p.extension())) == ".eproj") {
            eproj_path = p;
            project_root = p.parent_path();
        }
    }

    auto cleanup_stage = [&] {
        if (staged_temp && !stage_dir.empty()) {
            std::error_code ignored;
            fs::remove_all(stage_dir, ignored);
        }
    };

    if (eproj_path.empty()) {
        ec.clear();
        const fs::path stage_parent = fs::temp_directory_path(ec) / "easy_ide_algui_mobile_build";
        if (!ec) fs::create_directories(stage_parent, ec);
        stage_dir = stage_parent / ("session-" + make_unique_token());
        if (ec || !fs::create_directory(stage_dir, ec)) {
            res.summary = "创建移动原生构建临时目录失败：" + fs_path_to_utf8(stage_dir);
            emit("[错误] " + res.summary);
            return res;
        }
        staged_temp = true;

        std::string scaffold_err;
        if (!scaffold_mobile_native_project_dir(proj_target, proj_name, stage_dir, eproj_path, scaffold_err)) {
            res.summary = "生成移动原生临时工程脚手架失败：" + scaffold_err;
            emit("[错误] " + res.summary);
            cleanup_stage();
            return res;
        }
        // 将内存中设计器实时修改的 *.ui.ez 写入临时编译目录，确保未保存工程也可直接编译最新界面
        for (const auto& [page_name, ui_src] : doc.mobile_page_uis) {
            if (page_name.empty() || ui_src.empty()) continue;
            const fs::path ui_path = stage_dir / utf8_to_fs_path("src/" + page_name + ".ui.ez");
            std::ofstream ofs(ui_path, std::ios::binary | std::ios::trunc);
            if (ofs) {
                ofs.write(ui_src.data(), static_cast<std::streamsize>(ui_src.size()));
            }
        }
        project_root = stage_dir;
    }

    // 3) Compute Android / Harmony output targets
    fs::path out_android = project_root / "out" / "android";
    fs::path out_harmony = project_root / "out" / "harmony";
    if (!req.output_path_utf8.empty()) {
        const fs::path req_out = utf8_to_fs_path(req.output_path_utf8);
        const std::string ext_low = ascii_lower_copy(fs_path_to_utf8(req_out.extension()));
        if (!is_harmony && ext_low == ".kt") {
            out_android = req_out;
            out_harmony = req_out.parent_path() / "harmony";
        } else if (is_harmony && ext_low == ".ets") {
            out_harmony = req_out;
            out_android = req_out.parent_path() / "android";
        } else {
            out_android = req_out / "android";
            out_harmony = req_out / "harmony";
        }
    }
    const fs::path expected_out = is_harmony
        ? (ascii_lower_copy(fs_path_to_utf8(out_harmony.extension())) == ".ets"
               ? out_harmony : (out_harmony / "GeneratedMobileApp.ets"))
        : (ascii_lower_copy(fs_path_to_utf8(out_android.extension())) == ".kt"
               ? out_android : (out_android / "GeneratedMobileApp.kt"));

    const std::string eproj_utf8 = fs_path_to_utf8(eproj_path);
    const std::string work_dir_utf8 = fs_path_to_utf8(project_root);

    emit("[构建] 启动移动原生编译器 openeasy-mobilec: " + mobilec);
    emit(std::string("[构建] 移动原生目标: ") + target_label);
    emit("[构建] 工程清单: " + eproj_utf8);

    auto run_mobilec_step = [&](const char* step_label, const std::vector<std::string>& args) -> bool {
        int32_t exit_code = -1;
        std::string last_line;
        const bool launched = ec::platform::run_process_capture(
            mobilec, args, work_dir_utf8,
            [&](const std::string& line) {
                if (!trim_ascii_ws(line).empty()) last_line = line;
                emit(line);
            },
            exit_code);
        res.exit_code = exit_code;
        if (!launched) {
            res.summary = "无法启动移动原生编译器 openeasy-mobilec：" + mobilec;
            emit("[错误] " + res.summary);
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "MOB-LAUNCH";
            d.message = res.summary;
            d.project = proj_name;
            d.file = eproj_utf8;
            res.diagnostics.push_back(std::move(d));
            return false;
        }
        if (exit_code != 0) {
            res.summary = std::string("移动原生") + step_label + "失败（退出码 " + std::to_string(exit_code) + "）";
            emit("[错误] " + res.summary);
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "MOB";
            d.message = last_line.empty() ? res.summary : last_line;
            d.project = proj_name;
            d.file = eproj_utf8;
            res.diagnostics.push_back(std::move(d));
            return false;
        }
        return true;
    };

    // 4) Run `openeasy-mobilec check` then `openeasy-mobilec compile`
    const std::vector<std::string> check_args = {
        "check", eproj_utf8, "--target", target_flag
    };
    if (!run_mobilec_step("静态检查", check_args)) {
        cleanup_stage();
        return res;
    }

    const std::vector<std::string> compile_args = {
        "compile", eproj_utf8, "--target", target_flag,
        "--out-android", fs_path_to_utf8(out_android),
        "--out-harmony", fs_path_to_utf8(out_harmony)
    };
    if (!run_mobilec_step("编译", compile_args)) {
        cleanup_stage();
        return res;
    }

    ec.clear();
    if (!fs::is_regular_file(expected_out, ec) || ec) {
        res.summary = "openeasy-mobilec 返回 0 但未生成目标文件：" + fs_path_to_utf8(expected_out);
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    // If output was written outside the temporary stage dir, clean up stage_dir now;
    // otherwise retain stage_dir so output_path_utf8 remains readable on disk.
    if (staged_temp && !req.output_path_utf8.empty()) {
        ec.clear();
        const fs::path norm_stage = fs::weakly_canonical(stage_dir, ec);
        const fs::path norm_out = fs::weakly_canonical(expected_out, ec);
        const std::string stage_s = fs_path_to_utf8(norm_stage);
        const std::string out_s = fs_path_to_utf8(norm_out);
        if (!stage_s.empty() && !out_s.starts_with(stage_s)) {
            cleanup_stage();
        } else {
            res.stage_dir_utf8 = fs_path_to_utf8(stage_dir);
        }
    } else if (staged_temp) {
        res.stage_dir_utf8 = fs_path_to_utf8(stage_dir);
    }

    res.ok = true;
    res.exit_code = 0;
    res.output_path_utf8 = fs_path_to_utf8(expected_out);
    res.summary = is_harmony
        ? ("鸿蒙原生编译成功 (实验性)：" + res.output_path_utf8)
        : ("安卓原生编译成功 (实验性)：" + res.output_path_utf8);
    emit("[构建] " + res.summary);
    return res;
}

} // namespace

BuildResult run_easycl_build(const IdeProjectDoc& doc,
                             const BuildRequest& req,
                             const std::function<void(const std::string&)>& on_log_line) {
    BuildResult res;
    auto emit = [&](const std::string& line) {
        res.log_lines.push_back(line);
        if (on_log_line) on_log_line(line);
    };

    if (!doc.loaded) {
        res.summary = "没有已加载的工程";
        emit("[构建] " + res.summary);
        return res;
    }

    if (eobjparse::sections::IsMobileNativeTarget(doc.raw.systemInfo.target)) {
        return build_mobile_native_project(doc, req, emit);
    }

    if (!doc.source_statement_issues.empty()) {
        res.summary = "编译已阻止：源码可能被篡改";
        for (const auto& issue : doc.source_statement_issues) {
            BuildDiagnostic diagnostic;
            diagnostic.kind = 0;
            diagnostic.code = issue.diagnostic.code;
            diagnostic.message = issue.diagnostic.message;
            diagnostic.file = doc.path_utf8;
            diagnostic.handler_id = issue.handlerId;
            diagnostic.stmt_offset = issue.statementOffset;
            diagnostic.target_kind = BuildDiagTargetKind::Subroutine;
            res.diagnostics.push_back(std::move(diagnostic));
            emit("[错误] " + issue.diagnostic.ToString());
        }
        return res;
    }

    const bool android = is_android_arch(req.arch);
    const bool android_debug = android && req.mode == BuildMode::Debug;
    if (auto error = eobjparse::universal::form_target_error(
            doc.raw.resource, doc.raw.systemInfo.target); !error.empty()) {
        res.summary = std::move(error);
        emit("[错误] " + res.summary);
        BuildDiagnostic diagnostic;
        diagnostic.kind = 0;
        diagnostic.code = "10202";
        diagnostic.message = res.summary;
        diagnostic.file = doc.path_utf8;
        res.diagnostics.push_back(std::move(diagnostic));
        return res;
    }
    if (android) {
        if (doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp ||
            doc.raw.systemInfo.fileType != eobjparse::sections::FileType::Source)
            res.summary = "Android 打包仅支持全平台程序，请切换工程或编译目标。";
        else if (android_debug && (!req.source_debug_port || req.source_debug_token.empty()))
            res.summary = "Android 源码断点需要先启动 IDE 调试会话。";
        else if (req.mode == BuildMode::Package)
            res.summary = "Android 目标不能生成易包，请使用编译生成 APK。";
#ifndef _WIN32
        else
            res.summary = "当前 Android 打包工具需要 Windows 主机。";
#endif
        if (!res.summary.empty()) {
            emit("[错误] " + res.summary);
            return res;
        }
    }

    const std::string easycl = req.easycl_path_utf8.empty() ? resolve_easycl_path() : req.easycl_path_utf8;
    std::error_code ec;
    if (easycl.empty() || !fs::is_regular_file(utf8_to_fs_path(easycl), ec)) {
        res.summary = "缺少编译器工具链 easycl（请在菜单点击「T.工具 -> 工具链管理器…」检查安装，或设置环境变量 EASYCL_PATH）";
        emit("[错误] " + res.summary);
        return res;
    }

    const std::string toolchain =
        req.toolchain_root_utf8.empty() ? resolve_toolchain_root(easycl) : req.toolchain_root_utf8;
    const std::string executable = android ? android_packager_path(toolchain) : easycl;
    std::string device = req.android_device;
    if (android) {
        if (toolchain.empty() || executable.empty()) {
#ifdef _WIN32
            res.summary = "缺少 Android 工具链（未找到 tools/easy_android.exe）。请在菜单点击「T.工具 -> 工具链管理器…」，勾选「Android」后点击安装。";
#else
            res.summary = "缺少 Android 工具链（未找到 tools/easy_android）。请在菜单点击「T.工具 -> 工具链管理器…」，勾选「Android」后点击安装。";
#endif
            emit("[错误] " + res.summary);
            return res;
        }
        if (!req.android_stop_file.empty() && fs::exists(utf8_to_fs_path(req.android_stop_file), ec)) {
            res.summary = "Android 任务已停止";
            return res;
        }
        if (android_debug && device.empty()) {
            emit("[构建] 正在检查 Android ADB 设备...");
            if (!choose_android_device(executable, req.android_stop_file, device, res)) {
                if (!req.android_stop_file.empty() && fs::exists(utf8_to_fs_path(req.android_stop_file), ec)) {
                    res.android_devices.clear();
                    res.summary = "Android 任务已停止";
                    return res;
                }
                if (res.android_devices.empty()) emit("[错误] " + res.summary);
                return res;
            }
        }
    }

    // 1. 准备暂存目录（Debug 放工程旁 debug_out/session-* 或系统临时目录）
    fs::path stage_parent;
    if (req.mode == BuildMode::Debug && !android && !doc.path_utf8.empty()) {
        const fs::path origin = utf8_to_fs_path(doc.path_utf8);
        if (origin.has_parent_path()) stage_parent = origin.parent_path() / "debug_out";
    }
    if (stage_parent.empty()) {
        stage_parent = fs::temp_directory_path(ec) / "easy_ide_algui_build";
    }
    if (!ec) fs::create_directories(stage_parent, ec);
    // A sibling may belong to a live debugger or to the user. Cleanup is
    // owned by this build, then transferred to the session on debug success.
    const fs::path stage_dir = stage_parent / ("session-" + make_unique_token());
    if (ec || !fs::create_directory(stage_dir, ec)) {
        res.summary = "创建构建临时目录失败：" + fs_path_to_utf8(stage_dir);
        emit("[错误] " + res.summary);
        return res;
    }

    auto cleanup_stage = [&] {
        std::error_code ignored;
        fs::remove_all(stage_dir, ignored);
    };

    // 2. 写出当前内存工程快照 .e（即便工程未保存也能编译）
    const fs::path snapshot_path = stage_dir / "snapshot.e";
    std::string snap_err;
    if (!write_project_snapshot(doc, fs_path_to_utf8(snapshot_path), snap_err)) {
        res.summary = "写出临时编译快照失败：" + snap_err;
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    const auto proj_target = doc.raw.systemInfo.target;
    const bool is_package = (req.mode == BuildMode::Package);
    const bool is_module =
        proj_target == eobjparse::sections::CompileTarget::WindowsModule ||
        proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool effective_ec_module = is_module && !is_package;
    const bool is_linux_console =
        proj_target == eobjparse::sections::CompileTarget::LinuxConsole;
    const bool is_linux_project =
        is_linux_console || proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool is_linux_target_for_args = is_package ? is_linux_project : is_linux_console;
    const bool want_linux_x64 = !effective_ec_module && (is_linux_target_for_args || req.arch == BuildArch::LinuxX64);

    if (is_package && doc.raw.systemInfo.fileType != eobjparse::sections::FileType::Source) {
        res.summary = "编译易包 (.epk) 仅支持 .e 源程序工程";
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
    if (proj_target == eobjparse::sections::CompileTarget::LinuxModule && req.mode == BuildMode::Debug) {
        res.summary = "Linux 易语言模块 (.ec) 不支持本地调试运行，请使用「编译」输出 .ec 模块文件";
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
    if (!is_package && want_linux_x64 &&
        proj_target != eobjparse::sections::CompileTarget::LinuxConsole &&
        proj_target != eobjparse::sections::CompileTarget::WindowsConsole &&
        proj_target != eobjparse::sections::CompileTarget::UniversalApp) {
        res.summary = "Linux x64 交叉编译支持控制台和全平台程序（当前工程为 Windows 窗口程序 / DLL，请改选 Win32/x64 或在「程序配置」切换为控制台程序）";
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    // 解析系统配置中的编译标志、默认输出目录、调试输出文件名与编译前/后动作
    BuildCompilerOptions eff_opts = req.compiler_options;
    std::string eff_out_dir = req.default_output_dir_utf8;
    std::string eff_dbg_out = req.debug_output_file_utf8;
    std::vector<IdeBuildAction> eff_pre_actions = req.pre_build_actions;
    std::vector<IdeBuildAction> eff_post_actions = req.post_build_actions;
    bool eff_run_actions_on_debug = req.run_build_actions_on_debug;
    if (req.use_saved_settings) {
        const IdeGeneralSettings gs = load_ide_general_settings();
        eff_opts.entry_preference = gs.effective_entry_preference();
        eff_opts.fast_array_access = gs.fast_array_access;
        eff_opts.dll_stack_check = gs.dll_stack_check;
        eff_opts.check_byref = gs.check_byref;
        eff_opts.check_dead_loop = gs.check_dead_loop;
        eff_opts.noise_level = gs.effective_noise_level();
        eff_opts.manifest_mode = std::clamp(gs.manifest_mode, 0, 2);
        eff_opts.custom_manifest_path = gs.custom_manifest_path;
        eff_out_dir = gs.default_output_dir;
        eff_dbg_out = gs.debug_output_file;
        eff_pre_actions = gs.pre_build_actions;
        eff_post_actions = gs.post_build_actions;
        eff_run_actions_on_debug = gs.run_build_actions_on_debug;
    }

    fs::path final_target = !req.output_path_utf8.empty()
        ? utf8_to_fs_path(req.output_path_utf8)
        : utf8_to_fs_path(default_build_output_path(doc, req.mode, req.arch, eff_out_dir));
    if (is_package && ascii_lower_copy(fs_path_to_utf8(final_target.extension())) != ".epk") {
        final_target.replace_extension(utf8_to_fs_path(".epk"));
    }
    if (android && ascii_lower_copy(fs_path_to_utf8(final_target.extension())) != ".apk")
        final_target.replace_extension(".apk");

    // easycl 契约：
    // - 易包 (.epk) 的配套 .ec 会把目标文件 stem 写入 PackageInfo，必须在 stage_dir 中以最终 stem.epk 暂存
    // - Linux x64 输出无后缀静态 ELF；Windows Debug 对 DLL 和易模块一律输出调试 .exe 载体
    const std::string ext = android ? ".apk" : is_package
        ? std::string(".epk")
        : (want_linux_x64
               ? std::string("")
               : ((req.mode == BuildMode::Debug)
                      ? std::string(".exe")
                      : default_output_extension(proj_target)));
    fs::path staged_image;
    fs::path staged_companion_ec;
    if (is_package) {
        std::string epk_stem = fs_path_to_utf8(final_target.stem());
        if (epk_stem.empty()) epk_stem = "program";
        staged_image = stage_dir / utf8_to_fs_path(epk_stem + ".epk");
        staged_companion_ec = stage_dir / utf8_to_fs_path(epk_stem + ".ec");
    } else {
        staged_image = stage_dir / ("program" + ext);
    }
    const bool debug_run = req.mode == BuildMode::Debug;
    if (debug_run && !android && !want_linux_x64 && !eff_dbg_out.empty()) {
        fs::path dbg_p = utf8_to_fs_path(eff_dbg_out);
        if (!dbg_p.empty()) {
            if (!dbg_p.has_filename() || dbg_p.filename() == "." || dbg_p.filename() == "..") {
                dbg_p /= "program.exe";
            } else if (!dbg_p.has_extension()) {
                dbg_p += ".exe";
            }
            fs::path candidate = dbg_p.is_absolute() ? dbg_p : (stage_dir / dbg_p);
            std::error_code dir_ec;
            if (candidate.has_parent_path()) {
                fs::create_directories(candidate.parent_path(), dir_ec);
            }
            if (!dir_ec) {
                staged_image = std::move(candidate);
            } else {
                emit("[警告] 无法创建调试输出目录，已回退至临时目录：" + fs_path_to_utf8(staged_image));
            }
        }
    }
    if (!android && !effective_ec_module && !want_linux_x64 && eff_opts.manifest_mode == 2 && eff_opts.custom_manifest_path.empty()) {
        emit("[警告] 系统配置选择了自定义清单但未填写文件路径，本次将回退为默认清单 (ComCtl 6.0)。");
    }

    // 2.5 编译前动作（严格按配置顺序执行；仅在常规/静态/易包编译，或勾选调试运行时也执行）
    const bool run_build_events = !debug_run || eff_run_actions_on_debug;
    const auto action_mode = android && !android_debug ? BuildMode::Static : req.mode;
    fs::path predicted_companion_ec;
    if (is_package) {
        predicted_companion_ec = final_target;
        predicted_companion_ec.replace_extension(utf8_to_fs_path(".ec"));
    }
    const BuildActionContext pre_act_ctx = make_build_action_context(
        doc, debug_run ? staged_image : final_target, predicted_companion_ec,
        action_mode, req.arch, want_linux_x64);
    if (run_build_events && !eff_pre_actions.empty()) {
        std::string pre_err;
        if (!run_build_action_list(eff_pre_actions, /*is_post_build=*/false, pre_act_ctx, emit, pre_err)) {
            res.summary = pre_err;
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "ECL-PRE";
            d.message = pre_err;
            d.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
            d.file = doc.path_utf8;
            res.diagnostics.push_back(std::move(d));
            cleanup_stage();
            return res;
        }
    }

    // 3. 拼装 easycl 参数（遵循 easycl CLI 契约，含架构/静态/编译检查/清单/花指令/加密模块密码）
    const auto build_module_passwords = resolve_build_module_passwords(doc);
    const std::string build_password =
        !doc.source_password.empty() ? doc.source_password
                                     : (build_module_passwords.empty() ? resolve_build_password(doc) : std::string());
    std::vector<std::string> args = android
        ? build_android_package_args(doc, fs_path_to_utf8(snapshot_path), fs_path_to_utf8(staged_image),
                                     req.arch, toolchain, device)
        : build_easycl_compile_args(fs_path_to_utf8(snapshot_path), doc.path_utf8, fs_path_to_utf8(staged_image),
                                    req.mode, req.arch, is_module, toolchain, is_linux_target_for_args, &eff_opts,
                                    build_password, build_module_passwords);

    if (!android) emit("[构建] 启动 easycl: " + easycl);
    if (!android && (!build_password.empty() || !build_module_passwords.empty())) {
        emit("[构建] 已附带加密易模块/源码访问密码");
    }
    if (!android) {
        std::string flags_msg = std::string("[构建] 编译选项: 启动=") +
            (eff_opts.entry_preference == 2u ? "子程序优先(2)" : "窗口优先(1)") +
            "，数组越界检查=" + (eff_opts.fast_array_access ? "关(快速访问)" : "开") +
            "，DLL堆栈检查=" + (eff_opts.dll_stack_check ? "开" : "关") +
            "，严格传址检查=" + (eff_opts.check_byref ? "开" : "关") +
            "，死循环检查=" + (eff_opts.check_dead_loop ? "开" : "关") +
            "，花指令级别=" + std::to_string(eff_opts.noise_level);
        if (!effective_ec_module && !want_linux_x64) {
            flags_msg += (eff_opts.manifest_mode == 1)
                ? "，清单=不写入"
                : ((eff_opts.manifest_mode == 2 && !eff_opts.custom_manifest_path.empty())
                       ? ("，清单=" + eff_opts.custom_manifest_path)
                       : "，清单=默认(ComCtl 6.0)");
        }
        emit(flags_msg);
    }
    if (android) {
        if (android_debug) {
            args.insert(args.end(), {"--adb-debug", "--source-debug", std::to_string(req.source_debug_port),
                                     "--debug-token", req.source_debug_token});
        } else if (!req.android_signing_input.empty()) {
            args.emplace_back("--signing-stdin");
        }
        if (!req.android_stop_file.empty()) {
            if (fs::exists(utf8_to_fs_path(req.android_stop_file), ec)) {
                cleanup_stage();
                return res;
            }
            args.insert(args.end(), {"--adb-stop-file", req.android_stop_file});
        }
        emit(std::string("[构建] Android ") + android_abi(req.arch) +
             (android_debug ? "，使用调试签名构建 APK" : "，按工程配置构建并签名 APK"));
        if (!device.empty()) emit("[构建] 目标设备 " + device);
    } else if (want_linux_x64) {
        if (is_package) {
            emit("[构建] 目标架构: Linux x64 易包 (.epk ELF 共享库 + 配套 .ec)");
        } else if (req.mode == BuildMode::Debug) {
            emit("[构建] 目标架构: Linux x64 (glibc 2.28，源码调试)");
        } else {
            emit("[构建] 目标架构: Linux x64 (glibc 2.28 静态交叉链接 ELF)");
        }
    } else if (req.mode == BuildMode::Debug && req.arch == BuildArch::X64) {
        emit("[构建] 目标架构: x64 (Windows 64位动态调试)");
    } else if (is_package) {
        emit(req.arch == BuildArch::X64
                 ? "[构建] 目标架构: x64 易包 (Windows 64位 .epk + 配套 .ec)"
                 : "[构建] 目标架构: x86 易包 (Windows 32位 .epk + 配套 .ec)");
    } else if (!effective_ec_module && req.arch == BuildArch::X64) {
        if (req.mode == BuildMode::Dynamic) {
            emit("[构建] 目标架构: x64 (Windows 64位动态链接)");
        } else {
            emit("[构建] 目标架构: x64 (Windows 64位静态链接)");
        }
    } else if (!effective_ec_module) {
        emit("[构建] 目标架构: x86 (Windows 32位)");
    }
    if (!toolchain.empty()) emit("[构建] 工具链目录: " + toolchain);

    int32_t exit_code = -1;
    bool logcat = false;
    const bool launched = ec::platform::run_process_capture(
        executable, args, "",
        [&](const std::string& line) {
            // 日志可持续数小时，不能累计到编译结果或被误读为编译器诊断。
            if (android_debug && line.starts_with("[ADB] serial=")) logcat = true;
            if (logcat) {
                if (on_log_line) on_log_line(line);
                return;
            }
            std::string clean_line = line;
            parse_diagnostic_line(line, doc, res.diagnostics, clean_line);
            emit(clean_line);
        },
        exit_code,
        android ? req.android_stop_file : std::string{},
        android && !android_debug ? req.android_signing_input : std::string{});
    std::stable_sort(res.diagnostics.begin(), res.diagnostics.end(),
                     [](const BuildDiagnostic& a, const BuildDiagnostic& b) {
                         return a.kind < b.kind;
                     });

    res.exit_code = exit_code;
    if (!launched) {
        res.summary = "无法启动构建工具：" + executable;
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    if (exit_code != 0) {
        res.summary = std::string(android_debug ? "Android 构建或调试失败" :
                                   android ? "Android 打包失败" : "easycl 编译失败") +
                      "（退出码 " + std::to_string(exit_code) + "）";
        if (res.diagnostics.empty()) {
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "ECL";
            d.message = res.log_lines.empty() ? res.summary : res.log_lines.back();
            d.project = doc.raw.userInfo.programName;
            resolve_diagnostic_location(doc, 0u, 0u, false, d);
            res.diagnostics.push_back(std::move(d));
        }
        // 编译失败时把常见环境问题（缺工具链 / 缺支持库 / 版本不够）挑出来置顶，免得用户盯着底层报错发懵
        auto compat = inspect_project_library_compatibility(doc, req.installed_libraries);
        if (compat.empty()) {
            const std::string proj_name = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
            auto make_env_diag = [&](const char* code, std::string msg) {
                BuildDiagnostic d;
                d.kind = 0;
                d.code = code;
                d.project = proj_name;
                d.message = std::move(msg);
                resolve_diagnostic_location(doc, 0u, 0u, false, d);
                compat.push_back(std::move(d));
            };

            auto extract_lib_name = [](const std::string& ln) -> std::string {
                for (const char* prefix : {"缺少支持库：", "缺少 64 位动态支持库: libs/", "支持库 "}) {
                    const size_t p = ln.find(prefix);
                    if (p == std::string::npos) continue;
                    std::string rest = ln.substr(p + std::strlen(prefix));
                    size_t end = rest.find_first_of(" /\\（(：:。\r\n");
                    if (end != std::string::npos) rest.resize(end);
                    if (rest.size() > 4 && ascii_lower_copy(rest.substr(rest.size() - 4)) == ".fne") {
                        rest.resize(rest.size() - 4);
                    }
                    if (!rest.empty()) return rest;
                }
                const size_t st = ln.find("_static.");
                if (st != std::string::npos && st > 0) {
                    size_t beg = st;
                    while (beg > 0 && (std::isalnum(static_cast<unsigned char>(ln[beg - 1])) || ln[beg - 1] == '_')) {
                        --beg;
                    }
                    std::string stem = ln.substr(beg, st - beg);
                    if (stem.rfind("lib", 0) == 0 && stem.size() > 3) stem.erase(0, 3);
                    if (!stem.empty()) return stem;
                }
                return {};
            };

            for (const auto& ln : res.log_lines) {
                const std::string low = ascii_lower_copy(ln);

                // 1) 缺少支持库（优先于工具链判断，避免误导）
                if (ln.find("缺少支持库") != std::string::npos ||
                    ln.find("缺少 64 位动态支持库") != std::string::npos ||
                    ln.find("静态支持库") != std::string::npos ||
                    ln.find("目标静态库") != std::string::npos ||
                    (ln.find("支持库 ") != std::string::npos && ln.find("未提供") != std::string::npos) ||
                    (low.find("_static.lib") != std::string::npos &&
                     (low.find("cannot open") != std::string::npos || low.find("could not open") != std::string::npos ||
                      ln.find("缺少") != std::string::npos || ln.find("找不到") != std::string::npos))) {
                    const std::string lib_name = extract_lib_name(ln);
                    const std::string who = lib_name.empty() ? "所需支持库" : ("「" + lib_name + "」");
                    make_env_diag("ECL-MISSING-LIB",
                                  "缺少支持库" + who + "（属于支持库缺失，不是工具链问题）。"
                                  "请在菜单栏点击「T.工具 -> 支持库包管理...」安装" + who +
                                  "，或点击「T.工具 -> L.支持库配置...」检查本地目录。");
                    break;
                }

                // 2) 缺少编译工具链（MSVC/Windows SDK / Clang / LLD / Linux sysroot / Android JDK/NDK/SDK）
                // 注意：仅当报错行确实指明“打不开/找不到”对应 CRT/SDK 库时才判为缺少工具链，
                // 避免链接器命令行回显里的 libcmt.lib / kernel32.lib 字样误报。
                const bool mentions_crt_lib =
                    low.find("libcmt.lib") != std::string::npos ||
                    low.find("libvcruntime.lib") != std::string::npos ||
                    low.find("libcpmt.lib") != std::string::npos ||
                    low.find("libucrt.lib") != std::string::npos ||
                    low.find("kernel32.lib") != std::string::npos;
                const bool is_missing_lib_err =
                    low.find("cannot open") != std::string::npos ||
                    low.find("could not open") != std::string::npos ||
                    low.find("lnk1104") != std::string::npos ||
                    low.find("lnk1181") != std::string::npos ||
                    low.find("unable to find") != std::string::npos ||
                    low.find("no such file") != std::string::npos;
                if ((mentions_crt_lib && is_missing_lib_err) ||
                    ln.find("Windows SDK") != std::string::npos ||
                    ln.find("未找到 MSVC") != std::string::npos) {
                    make_env_diag("ECL-TOOLCHAIN",
                                  "缺少 Windows 静态编译工具链（未找到 MSVC/Windows SDK 静态库）。"
                                  "请在菜单栏点击「T.工具 -> 工具链管理器…」，勾选「Windows」后点击安装。");
                    break;
                }
                if (ln.find("找不到 clang.exe") != std::string::npos ||
                    ln.find("找不到 lld-link.exe") != std::string::npos ||
                    ln.find("找不到 ld.lld.exe") != std::string::npos ||
                    ln.find("Linux x64 工具链缺少") != std::string::npos ||
                    ln.find("工具链缺少") != std::string::npos) {
                    make_env_diag("ECL-TOOLCHAIN",
                                  "缺少编译工具链组件（" + ln + "）。"
                                  "请在菜单栏点击「T.工具 -> 工具链管理器…」，勾选对应平台后点击安装。");
                    break;
                }
                if (ln.find("JDK 17") != std::string::npos ||
                    ln.find("JAVA_HOME") != std::string::npos ||
                    ln.find("Android NDK") != std::string::npos ||
                    ln.find("ANDROID_NDK") != std::string::npos ||
                    ln.find("ANDROID_HOME") != std::string::npos ||
                    ln.find("Android SDK") != std::string::npos) {
                    make_env_diag("ECL-TOOLCHAIN",
                                  "缺少 Android 打包工具链（JDK / Android SDK / NDK）。"
                                  "请在菜单栏点击「T.工具 -> 工具链管理器…」，勾选「Android」后点击安装。");
                    break;
                }

                // 3) 支持库版本/容量过低
                const size_t pos = ln.find("insufficient library capacity:");
                if (pos != std::string::npos) {
                    std::string lib_id = ln.substr(pos + std::strlen("insufficient library capacity:"));
                    while (!lib_id.empty() && std::isspace(static_cast<unsigned char>(lib_id.front()))) lib_id.erase(0, 1);
                    while (!lib_id.empty() && std::isspace(static_cast<unsigned char>(lib_id.back()))) lib_id.pop_back();
                    if (lib_id.empty()) {
                        const auto& libs = doc.raw.program.libraries;
                        lib_id = libs.empty() || libs.front().file.empty() ? "ert" : libs.front().file;
                    }
                    make_env_diag("ECL-LIB",
                                  "支持库「" + lib_id + "」版本低于当前工程要求。"
                                  "请在菜单栏点击「H.帮助 -> 检查更新...」或「T.工具 -> 支持库包管理...」更新该支持库。");
                    break;
                }
            }
        }
        if (!compat.empty()) {
            for (const auto& c : compat) {
                emit("[错误] " + c.message);
            }
            const std::string& lead = compat.front().message;
            const size_t dot = lead.find("。");
            res.summary = "编译失败：" + (dot == std::string::npos ? lead : lead.substr(0, dot));
            res.diagnostics.insert(res.diagnostics.begin(),
                                   std::make_move_iterator(compat.begin()),
                                   std::make_move_iterator(compat.end()));
        }
        cleanup_stage();
        return res;
    }

    if (!fs::is_regular_file(staged_image, ec)) {
        res.summary = "构建工具返回 0 但未生成输出产物：" + fs_path_to_utf8(staged_image);
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
    if (is_package && !fs::is_regular_file(staged_companion_ec, ec)) {
        res.summary = "easycl 返回 0 但未生成配套易模块产物：" + fs_path_to_utf8(staged_companion_ec);
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    // 本机调试需要保留可执行文件和映射。Android 调试结束后清理插桩 APK，避免覆盖 F7 产物。
    if (debug_run) {
        res.ok = true;
        if (android) {
            res.summary = "Android 调试已结束";
        } else {
            res.output_path_utf8 = fs_path_to_utf8(staged_image);
            res.stage_dir_utf8 = fs_path_to_utf8(stage_dir);
            res.snapshot_path_utf8 = fs_path_to_utf8(snapshot_path);
            fs::path payload_path = staged_image;
            payload_path.replace_extension(utf8_to_fs_path(".debug.bin"));
            if (fs::is_regular_file(payload_path, ec) && !ec) {
                res.debug_payload_path_utf8 = fs_path_to_utf8(payload_path);
            }
            res.summary = "调试编译成功：" + res.output_path_utf8;
        }
        emit("[构建] " + res.summary);
        if (run_build_events && !eff_post_actions.empty()) {
            const BuildActionContext post_ctx = make_build_action_context(
                doc, staged_image, {}, req.mode, req.arch, want_linux_x64);
            std::string post_err;
            if (!run_build_action_list(eff_post_actions, /*is_post_build=*/true, post_ctx, emit, post_err)) {
                res.ok = false;
                res.summary = post_err;
                BuildDiagnostic d;
                d.kind = 0;
                d.code = "ECL-POST";
                d.message = post_err;
                d.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
                d.file = doc.path_utf8;
                res.diagnostics.push_back(std::move(d));
            }
        }
        if (android || !res.ok) cleanup_stage();
        return res;
    }

    fs::path final_companion_ec;
    if (is_package) {
        final_companion_ec = final_target;
        final_companion_ec.replace_extension(utf8_to_fs_path(".ec"));
    }

    std::string pub_err;
    const bool published = android ? publish_single_file(staged_image, final_target, true, pub_err)
        : publish_build_artifacts(staged_image, final_target, pub_err,
                                  is_package ? &staged_companion_ec : nullptr,
                                  is_package ? &final_companion_ec : nullptr);
    if (!published) {
        res.summary = pub_err;
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
#ifndef _WIN32
    if (want_linux_x64 && !is_package) {
        std::error_code pec;
        fs::permissions(final_target,
                        fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                        fs::perm_options::add, pec);
    }
#endif

    cleanup_stage();
    // TODO: 原版另存/发布时会问要不要把依赖的支持库和模块一起拷过去，我们还没有
    res.ok = true;
    res.output_path_utf8 = fs_path_to_utf8(final_target);
    if (is_package) {
        res.companion_ec_path_utf8 = fs_path_to_utf8(final_companion_ec);
        const std::string arch_tag = want_linux_x64
            ? " (Linux x64 ELF)"
            : (req.arch == BuildArch::X64 ? " (x64)" : "");
        res.summary = "易包编译成功" + arch_tag + "：" + res.output_path_utf8 +
                      "（配套模块：" + res.companion_ec_path_utf8 + "）";
        emit("[构建] 配套易模块：" + res.companion_ec_path_utf8);
    } else if (android) {
        res.summary = std::string("Android APK 打包成功（") + android_abi(req.arch) + "）：" + res.output_path_utf8;
    } else if (want_linux_x64) {
        res.summary = "交叉编译成功 (Linux x64 ELF)：" + res.output_path_utf8;
    } else {
        const bool effective_static = !effective_ec_module && req.mode == BuildMode::Static;
        const std::string arch_tag = (!effective_ec_module && req.arch == BuildArch::X64) ? " (x64)" : "";
        res.summary = std::string(effective_static ? "静态编译成功" : "编译成功") + arch_tag + "：" +
                      res.output_path_utf8;
    }
    emit("[构建] " + res.summary);
    if (run_build_events && !eff_post_actions.empty()) {
        const BuildActionContext post_ctx = make_build_action_context(
            doc, final_target, final_companion_ec, action_mode, req.arch, want_linux_x64);
        std::string post_err;
        if (!run_build_action_list(eff_post_actions, /*is_post_build=*/true, post_ctx, emit, post_err)) {
            res.ok = false;
            res.summary = post_err;
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "ECL-POST";
            d.message = post_err;
            d.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
            d.file = doc.path_utf8;
            res.diagnostics.push_back(std::move(d));
        }
    }
    return res;
}

AndroidBuildSession::~AndroidBuildSession() {
    if (!active()) return;
    request_stop();
    task_.wait();
    std::error_code ignored;
    fs::remove(utf8_to_fs_path(stop_file_), ignored);
}

bool AndroidBuildSession::start(const IdeProjectDoc& doc, BuildRequest req, std::string& error) {
    if (active()) {
        error = "Android 任务正在运行。";
        return false;
    }
    std::error_code ec;
    const auto temp = fs::temp_directory_path(ec);
    if (ec) {
        error = "无法获取 Android 构建临时目录。";
        return false;
    }
    stopping_ = false;
    stop_file_ = fs_path_to_utf8(temp / ("easy-android-" + make_unique_token() + ".stop"));
    req.android_stop_file = stop_file_;
    task_ = std::async(std::launch::async, [this, doc, req = std::move(req)] {
        return run_easycl_build(doc, req, [this](const std::string& line) {
            std::lock_guard lock(mutex_);
            if (pending_.size() >= 1024) pending_.pop_front();
            pending_.push_back(line);
        });
    });
    return true;
}

bool AndroidBuildSession::request_stop() {
    if (!active() || stopping_) return stopping_;
    std::ofstream signal(utf8_to_fs_path(stop_file_), std::ios::binary);
    stopping_ = signal.good();
    return stopping_;
}

bool AndroidBuildSession::poll(std::deque<std::string>& lines, BuildResult& result) {
    if (!active()) return false;
    const bool done = task_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    {
        std::lock_guard lock(mutex_);
        pending_.swap(lines);
    }
    if (!done) return false;
    result = task_.get();
    std::error_code ignored;
    fs::remove(utf8_to_fs_path(stop_file_), ignored);
    return true;
}

IdeRunSession::~IdeRunSession() {
    (void)stop();
}

void IdeRunSession::cleanup_stage_dir() {
    if (temp_stage_dir_.empty()) return;
    const auto stage = utf8_to_fs_path(temp_stage_dir_);
    std::error_code ec;
    fs::remove_all(stage, ec);
#ifdef _WIN32
    // wsl.exe 退出时，Linux 可能还在释放对临时 ELF 的映射。
    for (int i = 0; i < 10 && (ec == std::errc::permission_denied ||
             ec == std::errc::device_or_resource_busy || ec == std::errc::directory_not_empty); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        fs::remove_all(stage, ec);
    }
#endif
    temp_stage_dir_.clear();
}

bool IdeRunSession::start(const std::string& exe_utf8,
                          const std::string& cwd_utf8,
                          bool new_console,
                          const std::string& temp_dir_to_cleanup,
                          std::string& out_error,
                          const std::vector<std::string>& args_utf8) {
    (void)stop();
    if (exe_utf8.empty()) {
        out_error = "运行目标路径为空";
        return false;
    }
    std::vector<const char*> argv_ptrs;
    if (!args_utf8.empty()) {
        argv_ptrs.reserve(args_utf8.size() + 1u);
        for (const auto& arg : args_utf8) {
            argv_ptrs.push_back(arg.c_str());
        }
        argv_ptrs.push_back(nullptr);
    }
    ec_proc* p = ec_process_spawn(exe_utf8.c_str(),
                                  argv_ptrs.empty() ? nullptr : argv_ptrs.data(),
                                  cwd_utf8.empty() ? nullptr : cwd_utf8.c_str(),
                                  new_console ? 1 : 0);
    if (!p) {
        out_error = "无法启动目标进程：" + exe_utf8;
        return false;
    }
    proc_ = p;
    exe_utf8_ = exe_utf8;
    temp_stage_dir_ = temp_dir_to_cleanup;
    return true;
}

bool IdeRunSession::is_alive() const {
    return proc_ && ec_process_is_alive(proc_) != 0;
}

bool IdeRunSession::stop() {
    bool stopped = false;
    if (proc_) {
        if (ec_process_is_alive(proc_)) {
            ec_process_terminate(proc_);
            stopped = true;
        }
        ec_process_close(proc_);
        proc_ = nullptr;
    }
    exe_utf8_.clear();
    cleanup_stage_dir();
    return stopped;
}

} // namespace easycore_ide::core
