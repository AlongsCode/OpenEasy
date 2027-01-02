#include "ide_core/ide_productivity.hpp"
#include "ide_core/ide_productivity_internal.hpp"

#include "ide_core/ide_project_store.hpp"
#include "ec_core/ec_formatter.h"
#include "../platform/ec_platform_cpp.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {
std::string decode_imported_text_file_owned(std::string raw, std::string* out_encoding = nullptr);

namespace fs = std::filesystem;

namespace productivity_detail {

std::string trim_ws(std::string_view s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return std::string(s.substr(b, e - b));
}

std::string to_lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}


std::string sanitize_resource_ident(std::string_view raw_stem, std::string_view prefix) {
    std::string base;
    base.reserve(prefix.size() + raw_stem.size() + 4);
    base.append(prefix);
    for (size_t i = 0; i < raw_stem.size(); ) {
        const unsigned char c = static_cast<unsigned char>(raw_stem[i]);
        if (c >= 0x80u) {
            size_t len = 1;
            if ((c & 0xE0u) == 0xC0u) len = 2;
            else if ((c & 0xF0u) == 0xE0u) len = 3;
            else if ((c & 0xF8u) == 0xF0u) len = 4;
            if (i + len > raw_stem.size()) len = 1;
            base.append(raw_stem.substr(i, len));
            i += len;
        } else if (std::isalnum(c) || c == '_') {
            base.push_back(static_cast<char>(c));
            ++i;
        } else {
            if (!base.empty() && base.back() != '_') base.push_back('_');
            ++i;
        }
    }
    while (!base.empty() && base.back() == '_') base.pop_back();
    if (base.empty()) base = "资源";
    if (static_cast<unsigned char>(base[0]) >= '0' && static_cast<unsigned char>(base[0]) <= '9') {
        base.insert(0, "资源_");
    }
    return base;
}


} // namespace productivity_detail

using namespace productivity_detail;

namespace {

bool is_ident_byte(unsigned char c) noexcept {
    if (c >= 0x80u) return true; // UTF-8 multi-byte (Chinese/Unicode identifier)
    return std::isalnum(c) != 0 || c == '_';
}

// 将逗号分隔的 EasyLanguage 声明行按顶层逗号拆分为各字段（跳过引号内逗号）
std::vector<std::string> split_decl_csv(std::string_view line) {
    std::vector<std::string> parts;
    std::string cur;
    bool in_ascii_q = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '"') {
            in_ascii_q = !in_ascii_q;
            cur.push_back(ch);
            continue;
        }
        if (!in_ascii_q && ch == ',') {
            parts.push_back(trim_ws(cur));
            cur.clear();
            continue;
        }
        cur.push_back(ch);
    }
    parts.push_back(trim_ws(cur));
    return parts;
}

uint32_t alloc_next_serial(eobjparse::Project& raw) {
    uint32_t max_serial = raw.program.allocatedId;
    auto bump = [&](uint32_t id) {
        const uint32_t low = id & 0x00FFFFFFu;
        if (low >= max_serial) max_serial = low + 1u;
    };
    for (const auto& c : raw.resource.constants) bump(c.id);
    for (const auto& f : raw.resource.forms) bump(f.id);
    for (const auto& a : raw.program.assemblies) bump(a.id);
    for (const auto& h : raw.program.handlers) bump(h.id);
    if (max_serial < 0x010001u) max_serial = 0x010001u;
    raw.program.allocatedId = max_serial + 1u;
    return max_serial;
}

void ensure_resource_section_slot(eobjparse::Project& raw) {
    raw.resource.present = true;
    raw.resource.rawConstantCollection.clear();
    if (raw.sectionSlots.empty()) return;
    const uint32_t target_id = eobjparse::archive::SectionKindId(eobjparse::archive::SectionKind::ProgramResource);
    for (const auto& s : raw.sectionSlots) {
        if (s.id == target_id) return;
    }
    eobjparse::SectionSlot slot;
    slot.id = target_id;
    slot.name = eobjparse::text::GbkToUtf8(
        eobjparse::archive::CanonicalSectionNameGbk(eobjparse::archive::SectionKind::ProgramResource));
    slot.align = 0u;
    slot.important = 1u;
    raw.sectionSlots.push_back(std::move(slot));
}


BatchResourceKind classify_resource_ext(std::string_view ext_lower) {
    if (ext_lower == ".png" || ext_lower == ".jpg" || ext_lower == ".jpeg" ||
        ext_lower == ".bmp" || ext_lower == ".gif" || ext_lower == ".ico" ||
        ext_lower == ".cur" || ext_lower == ".svg" || ext_lower == ".webp" ||
        ext_lower == ".tif" || ext_lower == ".tiff" || ext_lower == ".avif" ||
        ext_lower == ".heic" || ext_lower == ".heif" || ext_lower == ".jfif" ||
        ext_lower == ".apng") {
        return BatchResourceKind::Picture;
    }
    if (ext_lower == ".wav" || ext_lower == ".mp3" || ext_lower == ".ogg" ||
        ext_lower == ".mid" || ext_lower == ".midi" || ext_lower == ".flac" ||
        ext_lower == ".m4a" || ext_lower == ".m4r" || ext_lower == ".aac" ||
        ext_lower == ".opus" || ext_lower == ".aiff" || ext_lower == ".aif" ||
        ext_lower == ".wma" || ext_lower == ".amr" || ext_lower == ".ape" ||
        ext_lower == ".wv" || ext_lower == ".oga" || ext_lower == ".mka") {
        return BatchResourceKind::Sound;
    }
    if (ext_lower == ".txt" || ext_lower == ".json" || ext_lower == ".jsonc" ||
        ext_lower == ".css" || ext_lower == ".scss" || ext_lower == ".less" ||
        ext_lower == ".xml" || ext_lower == ".ini" || ext_lower == ".cfg" ||
        ext_lower == ".conf" || ext_lower == ".csv" || ext_lower == ".html" ||
        ext_lower == ".htm" || ext_lower == ".md" || ext_lower == ".sql" ||
        ext_lower == ".yaml" || ext_lower == ".yml" || ext_lower == ".toml" ||
        ext_lower == ".log" || ext_lower == ".ps1" || ext_lower == ".psm1" ||
        ext_lower == ".psd1" || ext_lower == ".bat" || ext_lower == ".cmd" ||
        ext_lower == ".py" || ext_lower == ".js" || ext_lower == ".ts" ||
        ext_lower == ".tsx" || ext_lower == ".jsx" || ext_lower == ".c" ||
        ext_lower == ".h" || ext_lower == ".cpp" || ext_lower == ".cc" ||
        ext_lower == ".cxx" || ext_lower == ".hpp" || ext_lower == ".hh" ||
        ext_lower == ".cs" || ext_lower == ".java" || ext_lower == ".kt" ||
        ext_lower == ".go" || ext_lower == ".rs" || ext_lower == ".php" ||
        ext_lower == ".rb" || ext_lower == ".sh" || ext_lower == ".bash" ||
        ext_lower == ".lua" || ext_lower == ".pl" || ext_lower == ".r" ||
        ext_lower == ".vb" || ext_lower == ".vbs" || ext_lower == ".asm" ||
        ext_lower == ".vue" || ext_lower == ".svelte") {
        return BatchResourceKind::TextConstant;
    }
    return BatchResourceKind::BinaryConstant;
}

// 未知扩展名时按内容嗅探：图片/音频魔数优先，其次判断是否为可读文本；其余视为未知二进制，不默认当图片导入。
BatchResourceKind classify_resource_file_content(const fs::path& file_path) {
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs) return BatchResourceKind::BinaryConstant;
    char buf[4096]{};
    ifs.read(buf, sizeof(buf));
    const std::streamsize got = ifs.gcount();
    if (got <= 0) return BatchResourceKind::TextConstant;
    const size_t n = static_cast<size_t>(got);
    const char* fmt = detect_binary_resource_format(reinterpret_cast<const uint8_t*>(buf), n,
                                                    edk::ids::ResourceKind::Picture);
    if (fmt) {
        const std::string_view f(fmt);
        if (f == "PNG" || f == "JPEG" || f == "BMP" || f == "GIF" || f == "ICO" ||
            f == "CUR" || f == "WEBP" || f == "TIFF") {
            return BatchResourceKind::Picture;
        }
        if (f == "WAV" || f == "MIDI" || f == "OGG" || f == "FLAC" || f == "MP3" ||
            f == "M4A" || f == "AIFF" || f == "WMA" || f == "AAC") {
            return BatchResourceKind::Sound;
        }
    }
    // 文本判定：前 4KB 无 NUL，且可打印字符/空白占比高（UTF-8/GBK 脚本、配置等）。
    size_t printable = 0;
    bool has_nul = false;
    for (size_t i = 0; i < n; ++i) {
        const unsigned char c = static_cast<unsigned char>(buf[i]);
        if (c == 0u) { has_nul = true; break; }
        if (c == '\t' || c == '\n' || c == '\r' || c >= 0x20u) ++printable;
    }
    if (!has_nul && printable * 100u >= n * 85u) return BatchResourceKind::TextConstant;
    return BatchResourceKind::BinaryConstant;
}

bool read_file_bytes(const fs::path& p, std::vector<uint8_t>& out, std::string& err) {
    out.clear();
    err.clear();
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        err = "无法打开文件：" + fs_path_to_utf8(p);
        return false;
    }
    ifs.seekg(0, std::ios::end);
    const std::streamoff sz = ifs.tellg();
    if (sz < 0) {
        err = "读取文件长度失败：" + fs_path_to_utf8(p);
        return false;
    }
    constexpr std::streamoff kMaxBatchResBytes = static_cast<std::streamoff>(256u * 1024u * 1024u);
    if (sz > kMaxBatchResBytes) {
        err = "文件超过 256 MB 资源导入上限（超大文件建议改为外部文件随程序读取）：" + fs_path_to_utf8(p);
        return false;
    }
    ifs.seekg(0, std::ios::beg);
    try {
        out.resize(static_cast<size_t>(sz));
    } catch (const std::bad_alloc&) {
        out.clear();
        err = "内存不足，无法读取文件：" + fs_path_to_utf8(p);
        return false;
    }
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(out.data()), sz)) {
        out.clear();
        err = "读取文件内容失败：" + fs_path_to_utf8(p);
        return false;
    }
    return true;
}

// 替换单行中的全部匹配项（支持大小写敏感与全词匹配）
int32_t replace_line_occurrences(std::string_view line,
                                 std::string_view needle,
                                 std::string_view replacement,
                                 bool match_case,
                                 bool whole_word,
                                 std::string& out_replaced) {
    out_replaced.clear();
    if (needle.empty()) {
        out_replaced.assign(line);
        return 0;
    }
    const std::string hay_cmp = match_case ? std::string(line) : to_lower_ascii(line);
    const std::string ndl_cmp = match_case ? std::string(needle) : to_lower_ascii(needle);
    int32_t count = 0;
    size_t pos = 0;
    while (pos < line.size()) {
        const size_t found = hay_cmp.find(ndl_cmp, pos);
        if (found == std::string::npos) {
            out_replaced.append(line.substr(pos));
            break;
        }
        bool word_ok = true;
        if (whole_word) {
            const bool left_ident = found > 0 && is_ident_byte(static_cast<unsigned char>(line[found - 1]));
            const size_t after = found + needle.size();
            const bool right_ident = after < line.size() && is_ident_byte(static_cast<unsigned char>(line[after]));
            word_ok = !left_ident && !right_ident;
        }
        if (word_ok) {
            out_replaced.append(line.substr(pos, found - pos));
            out_replaced.append(replacement);
            ++count;
            pos = found + needle.size();
        } else {
            out_replaced.append(line.substr(pos, (found + 1) - pos));
            pos = found + 1;
        }
    }
    return count;
}

} // namespace

//  1) 类成员一键生成访问方法

bool generate_class_accessors(eobjparse::Project& proj,
                              size_t asm_index,
                              const SdkMetadataIndex& sdk,
                              std::string_view member_name_utf8,
                              bool gen_getter,
                              bool gen_setter,
                              ClassAccessorGenResult& out_result) {
    out_result = ClassAccessorGenResult{};
    if (!gen_getter && !gen_setter) {
        out_result.error = "未选择要生成的访问方法（取方法/置方法）";
        return false;
    }
    if (asm_index >= proj.program.assemblies.size()) {
        out_result.error = "程序集索引越界";
        return false;
    }
    const auto& assem = proj.program.assemblies[asm_index];
    if (!assem.IsClass()) {
        out_result.error = "当前程序集不是类模块，仅类模块支持生成成员访问方法";
        return false;
    }

    const std::string src = ec::core::format_assembly_source(proj, asm_index, &sdk);
    struct MemberDecl {
        std::string name;
        std::string type;
        std::string array_spec;
        std::string remark;
    };
    std::vector<MemberDecl> members;
    std::unordered_set<std::string> existing_subs;

    std::istringstream iss(src);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string t = trim_ws(line);
        constexpr std::string_view kAsmVar = ".程序集变量 ";
        constexpr std::string_view kSub = ".子程序 ";
        if (t.starts_with(kAsmVar)) {
            const auto cols = split_decl_csv(std::string_view(t).substr(kAsmVar.size()));
            if (!cols.empty() && !cols[0].empty()) {
                MemberDecl m;
                m.name = cols[0];
                m.type = (cols.size() > 1 && !cols[1].empty()) ? cols[1] : "整数型";
                m.array_spec = (cols.size() > 3) ? cols[3] : "";
                m.remark = (cols.size() > 4) ? cols[4] : "";
                members.push_back(std::move(m));
            }
        } else if (t.starts_with(kSub)) {
            const auto cols = split_decl_csv(std::string_view(t).substr(kSub.size()));
            if (!cols.empty() && !cols[0].empty()) {
                existing_subs.insert(cols[0]);
            }
        }
    }

    if (members.empty()) {
        out_result.error = "当前类模块尚无程序集变量（类成员）";
        return false;
    }

    std::string appended;
    const std::string filter_name = trim_ws(member_name_utf8);
    bool matched_any = false;
    for (const auto& m : members) {
        if (!filter_name.empty() && m.name != filter_name) continue;
        matched_any = true;
        const bool is_array = !m.array_spec.empty() && m.array_spec != "\"\"";

        if (gen_getter) {
            const std::string get_name = "取" + m.name;
            if (existing_subs.count(get_name) > 0) {
                ++out_result.skipped_existing;
            } else if (!is_array) {
                // 标量/对象类成员生成标准公开 getter
                appended += "\n.子程序 " + get_name + ", " + m.type + ", 公开, 返回类成员 " + m.name + " 的值\n";
                appended += "返回 (" + m.name + ")\n";
                existing_subs.insert(get_name);
                ++out_result.getters_added;
                out_result.created_methods.push_back(get_name);
            } else {
                // 数组类成员生成通过参考参数返回的 getter（符合易语言数组返回惯例）
                appended += "\n.子程序 " + get_name + ", 整数型, 公开, 读取数组成员 " + m.name + " 并返回成员数\n";
                appended += ".参数 输出数组, " + m.type + ", 参考 数组\n";
                appended += "输出数组 ＝ " + m.name + "\n";
                appended += "返回 (取数组成员数 (" + m.name + "))\n";
                existing_subs.insert(get_name);
                ++out_result.getters_added;
                out_result.created_methods.push_back(get_name);
            }
        }
        if (gen_setter) {
            const std::string set_name = "置" + m.name;
            if (existing_subs.count(set_name) > 0) {
                ++out_result.skipped_existing;
            } else {
                appended += "\n.子程序 " + set_name + ", , 公开, 设置类成员 " + m.name + " 的值\n";
                if (is_array) {
                    appended += ".参数 新值, " + m.type + ", 数组\n";
                } else {
                    appended += ".参数 新值, " + m.type + "\n";
                }
                appended += m.name + " ＝ 新值\n";
                existing_subs.insert(set_name);
                ++out_result.setters_added;
                out_result.created_methods.push_back(set_name);
            }
        }
    }

    if (!matched_any) {
        out_result.error = "未在当前类模块中找到成员“" + filter_name + "”";
        return false;
    }
    if (appended.empty()) {
        out_result.ok = true;
        return true;
    }

    std::string merged = src;
    if (!merged.empty() && merged.back() != '\n') merged.push_back('\n');
    merged += appended;

    CodeCommitResult cres;
    if (!commit_assembly_source(proj, asm_index, merged, sdk, cres) || !cres.ok) {
        if (!cres.diagnostics.empty()) {
            out_result.error = cres.diagnostics.front().message;
        } else {
            out_result.error = "写回类模块访问方法失败";
        }
        return false;
    }
    out_result.ok = true;
    return true;
}

//  2) 批量导入资源

std::vector<BatchResourcePlanItem> plan_batch_resource_import(
    const eobjparse::Project& proj,
    const std::vector<std::string>& paths_or_dirs_utf8,
    std::string_view name_prefix_utf8,
    bool recursive) {
    std::unordered_set<std::string> batch_used_names;
    std::unordered_set<std::string> existing_names;
    std::unordered_map<std::string, std::string> existing_hash_by_name;
    for (const auto& c : proj.resource.constants) {
        if (c.hidden || c.name.empty()) continue;
        existing_names.insert(c.name);
        if (c.kind != edk::ids::ResourceKind::Picture && c.kind != edk::ids::ResourceKind::Sound) continue;
        const auto sp = binary_resource_payload_span(c);
        if (sp.size() == 0) continue;
        existing_hash_by_name[c.name] = ec::platform::md5_hex(
            std::string_view(reinterpret_cast<const char*>(sp.data()), sp.size()));
    }

    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& raw_path : paths_or_dirs_utf8) {
        if (raw_path.empty()) continue;
        const fs::path p = utf8_to_fs_path(raw_path);
        if (fs::is_regular_file(p, ec) && !ec) {
            files.push_back(p);
        } else if (fs::is_directory(p, ec) && !ec) {
            if (recursive) {
                for (const auto& ent : fs::recursive_directory_iterator(p, ec)) {
                    if (ent.is_regular_file(ec) && !ec) files.push_back(ent.path());
                }
            } else {
                for (const auto& ent : fs::directory_iterator(p, ec)) {
                    if (ent.is_regular_file(ec) && !ec) files.push_back(ent.path());
                }
            }
        }
    }
    std::sort(files.begin(), files.end());

    std::vector<BatchResourcePlanItem> plan;
    plan.reserve(files.size());
    for (const auto& f : files) {
        const std::string ext = to_lower_ascii(fs_path_to_utf8(f.extension()));
        (void)ext;
        // 不做任何格式/类型限制：任何文件（含 .e/.ec）都按原始字节集导入为资源文件
        const std::string stem = fs_path_to_utf8(f.stem());
        std::string candidate = sanitize_resource_ident(stem, name_prefix_utf8);
        // 同名且内容相同（同文件再次导入）：追加 _2、_3… 作为重复资源导入；
        // 同名但内容已变化：沿用原名覆盖更新原资源。
        bool same_file_exists = false;
        auto ehit = existing_hash_by_name.find(candidate);
        if (ehit != existing_hash_by_name.end()) {
            const std::string fh = ec::platform::md5_file_hex(fs_path_to_utf8(f));
            same_file_exists = (!fh.empty() && fh == ehit->second);
        }
        if (same_file_exists || batch_used_names.count(candidate) > 0) {
            for (int n = 1; n < 10000; ++n) {
                std::string numbered = candidate + "_" + std::to_string(n);
                if (existing_names.count(numbered) == 0 && batch_used_names.count(numbered) == 0) {
                    candidate = std::move(numbered);
                    break;
                }
            }
        }
        batch_used_names.insert(candidate);

        BatchResourcePlanItem item;
        item.source_path_utf8 = fs_path_to_utf8(f);
        item.resource_name = std::move(candidate);
        // IDE 只负责存字节集，不判断文件类型：统一按资源文件（0x28 字节集）保存
        item.kind = BatchResourceKind::Picture;
        item.size_bytes = fs::file_size(f, ec);
        if (ec) item.size_bytes = 0;
        item.selected = true;
        plan.push_back(std::move(item));
    }
    return plan;
}

bool execute_batch_resource_import(
    eobjparse::Project& proj,
    const std::vector<BatchResourcePlanItem>& plan,
    BatchResourceImportSummary& out_summary) {
    out_summary = BatchResourceImportSummary{};
    for (const auto& item : plan) {
        if (!item.selected) continue;
        std::vector<uint8_t> data;
        std::string io_err;
        if (!read_file_bytes(utf8_to_fs_path(item.source_path_utf8), data, io_err)) {
            ++out_summary.failed;
            out_summary.errors.push_back(io_err);
            continue;
        }
        const std::string file_note = "批量导入：" + fs_path_to_utf8(utf8_to_fs_path(item.source_path_utf8));

        constexpr size_t kMaxBatchTextConstBytes = 8u * 1024u * 1024u;
        if (item.kind == BatchResourceKind::BinaryConstant) {
            ++out_summary.failed;
            out_summary.errors.push_back("不支持的文件类型（已跳过）：" + item.resource_name);
            continue;
        }
        const bool store_as_binary =
            item.kind == BatchResourceKind::Picture ||
            item.kind == BatchResourceKind::Sound ||
            data.size() > kMaxBatchTextConstBytes;

        if (store_as_binary) {
            BinaryResourceItem bin;
            // 任意二进制资源统一落入 0x28 (Picture) 资源槽，确保 easycl 编译期按 sdt_bin 字节集正常加载
            bin.kind = (item.kind == BatchResourceKind::Sound)
                           ? edk::ids::ResourceKind::Sound
                           : edk::ids::ResourceKind::Picture;
            // 同名资源已存在时按更新处理（覆盖内容/备注，不新增也不改名）
            bin.id = 0u;
            for (const auto& c : proj.resource.constants) {
                if (!c.hidden && c.name == item.resource_name &&
                    (c.kind == edk::ids::ResourceKind::Picture ||
                     c.kind == edk::ids::ResourceKind::Sound)) {
                    bin.id = c.id;
                    break;
                }
            }
            bin.name = item.resource_name;
            bin.remark = file_note;
            bin.is_public = false;
            bin.data = std::move(data);
            uint32_t new_id = 0;
            std::string err;
            if (upsert_binary_resource(proj, bin, new_id, err)) {
                if (item.kind == BatchResourceKind::Picture) ++out_summary.pictures_added;
                else if (item.kind == BatchResourceKind::Sound) ++out_summary.sounds_added;
                else ++out_summary.constants_added;
                out_summary.imported_names.push_back(item.resource_name);
            } else {
                ++out_summary.failed;
                out_summary.errors.push_back(item.resource_name + ": " + err);
            }
        } else {
            // 文本常量资源
            const bool dup = std::any_of(
                proj.resource.constants.begin(), proj.resource.constants.end(),
                [&](const eobjparse::sections::ResourceConstant& c) {
                    return !c.hidden && c.name == item.resource_name;
                });
            if (dup) {
                ++out_summary.failed;
                out_summary.errors.push_back("常量“" + item.resource_name + "”已存在");
                continue;
            }
            const uint32_t serial = alloc_next_serial(proj);
            eobjparse::sections::ResourceConstant rc;
            rc.id = edk::ids::SetLow24((1u << 28u) | edk::ids::kKindResource, serial);
            rc.kind = edk::ids::ResourceKind::Constant;
            rc.type = 0u;
            rc.hidden = false;
            rc.name = item.resource_name;
            rc.remark = file_note;
            rc.complete = true;
            std::string raw_text(reinterpret_cast<const char*>(data.data()), data.size());
            // 文本常量导入统一解码为 UTF-8（自动识别 UTF-8/16/32/GBK/GB18030 等），避免把 GBK 字节直接当 UTF-8 显示成乱码
            std::string text = decode_imported_text_file_owned(std::move(raw_text), nullptr);
            if (text.size() > 200u ||
                text.find('\n') != std::string::npos ||
                text.find('\r') != std::string::npos) {
                rc.type |= eobjparse::sections::kConstantLongTextFlag;
            }
            rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            rc.decodedValue.text = std::move(text);
            rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, proj.Charset());
            proj.resource.constants.push_back(std::move(rc));
            proj.resource.rawConstantCollection.clear();
            ensure_resource_section_slot(proj);
            ++out_summary.constants_added;
            out_summary.imported_names.push_back(item.resource_name);
        }
    }
    return (out_summary.pictures_added + out_summary.sounds_added + out_summary.constants_added) > 0;
}

//  3) 整体搜索替换

std::vector<GlobalReplaceHit> collect_global_replace_hits(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    const GlobalReplaceQuery& query) {
    std::vector<GlobalReplaceHit> hits;
    if (query.find_text.empty()) return hits;

    for (size_t ai = 0; ai < proj.program.assemblies.size(); ++ai) {
        const auto& a = proj.program.assemblies[ai];
        if (query.scope == 1 && !a.IsWindow()) continue;
        if (query.scope == 2 && a.IsWindow()) continue;

        const std::string src = ec::core::format_assembly_source(proj, ai, &sdk);
        std::istringstream iss(src);
        std::string line;
        int32_t line_no = 0;
        while (std::getline(iss, line)) {
            ++line_no;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // 不允许破坏 .版本 头部行
            if (line_no == 1 && trim_ws(line).starts_with(".版本")) continue;
            std::string after;
            const int32_t n = replace_line_occurrences(
                line, query.find_text, query.replace_text, query.match_case, query.whole_word, after);
            if (n > 0) {
                GlobalReplaceHit h;
                h.asm_index = ai;
                h.asm_name = a.name.empty() ? ("程序集" + std::to_string(ai + 1)) : a.name;
                h.line_number = line_no;
                h.match_count = n;
                h.before_line = line;
                h.after_line = std::move(after);
                h.checked = true;
                hits.push_back(std::move(h));
                if (hits.size() >= 2000u) return hits;
            }
        }
    }
    return hits;
}

bool apply_global_replace_hits(
    eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    const GlobalReplaceQuery& query,
    const std::vector<GlobalReplaceHit>& hits,
    GlobalReplaceApplyResult& out_result) {
    out_result = GlobalReplaceApplyResult{};
    if (query.find_text.empty() || hits.empty()) return false;

    std::unordered_map<size_t, std::unordered_map<int32_t, const GlobalReplaceHit*>> selected_lines;
    const auto stale = [&] {
        out_result.errors.emplace_back("代码或替换条件已变化，请重新预览");
        return false;
    };
    for (const auto& h : hits) {
        if (!h.checked || h.line_number <= 0) continue;
        if (h.asm_index >= proj.program.assemblies.size()) return stale();
        selected_lines[h.asm_index][h.line_number] = &h;
    }
    if (selected_lines.empty()) return false;

    // 所有程序集都写回成功后才替换当前工程，避免留下半次替换。
    auto candidate = proj;
    GlobalReplaceApplyResult applied;
    for (size_t ai = 0; ai < proj.program.assemblies.size(); ++ai) {
        const auto it = selected_lines.find(ai);
        if (it == selected_lines.end() || it->second.empty()) continue;

        const std::string src = ec::core::format_assembly_source(proj, ai, &sdk);
        std::istringstream iss(src);
        std::string line;
        std::string rebuilt;
        rebuilt.reserve(src.size() + 256);
        int32_t line_no = 0;
        int32_t asm_lines = 0;
        int32_t asm_occ = 0;

        while (std::getline(iss, line)) {
            ++line_no;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (const auto hit = it->second.find(line_no); hit != it->second.end()) {
                if (line != hit->second->before_line) return stale();
                std::string after;
                const int32_t n = replace_line_occurrences(
                    line, query.find_text, query.replace_text, query.match_case, query.whole_word, after);
                if (n != hit->second->match_count || after != hit->second->after_line) return stale();
                rebuilt += after;
                ++asm_lines;
                asm_occ += n;
            } else {
                rebuilt += line;
            }
            rebuilt.push_back('\n');
        }
        if (static_cast<size_t>(asm_lines) != it->second.size()) return stale();

        CodeCommitResult cres;
        if (commit_assembly_source(candidate, ai, rebuilt, sdk, cres) && cres.ok) {
            ++applied.assemblies_modified;
            applied.lines_modified += asm_lines;
            applied.occurrences_replaced += asm_occ;
            applied.modified_asm_indices.push_back(ai);
        } else {
            std::string msg = proj.program.assemblies[ai].name + ": ";
            msg += cres.diagnostics.empty() ? "替换后编译写回失败" : cres.diagnostics.front().message;
            out_result.errors.push_back(std::move(msg));
            return false;
        }
    }
    proj = std::move(candidate);
    out_result = std::move(applied);
    return true;
}

} // namespace easycore_ide::core
