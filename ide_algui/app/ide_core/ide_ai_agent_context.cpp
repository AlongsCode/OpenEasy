#include "ide_core/ide_ai_agent_internal.hpp"

#include "ide_core/ide_settings.hpp"
#include "platform/ec_platform_cpp.h"

#include <yyjson.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace fs = std::filesystem;

namespace ai_detail {

bool read_file_utf8_capped(const fs::path& p, size_t max_bytes, std::string& out) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || ec) return false;
    const auto sz = fs::file_size(p, ec);
    if (ec || sz > max_bytes) return false;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB &&
        static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

bool is_library_enabled_in_doc(const IdeProjectDoc& doc, std::string_view lib_stem) {
    if (lib_stem.empty()) return false;
    const std::string want = normalize_core_aware_lib_stem(lib_stem);
    for (const auto& l : doc.raw.program.libraries) {
        if (!l.file.empty() && normalize_core_aware_lib_stem(l.file) == want) return true;
        if (!l.name.empty() && lower_ascii(l.name) == want) return true;
    }
    return false;
}

const AiSkillEntry* find_skill_for_library(const AiWorkspaceKnowledge& kb, std::string_view lib_stem) {
    if (lib_stem.empty()) return nullptr;
    const std::string want = normalize_core_aware_lib_stem(lib_stem);
    const std::string want_low = lower_ascii(trim_copy(lib_stem));
    for (const auto& s : kb.skills) {
        if (s.library_stem.empty()) continue;
        if (lower_ascii(s.library_stem) == want_low ||
            normalize_core_aware_lib_stem(s.library_stem) == want) {
            return &s;
        }
    }
    return nullptr;
}

void accumulate_token_usage(AiTokenUsage& dst, const AiTokenUsage& step) noexcept {
    dst.prompt_tokens += std::max<int64_t>(0, step.prompt_tokens);
    dst.completion_tokens += std::max<int64_t>(0, step.completion_tokens);
    dst.cached_tokens += std::max<int64_t>(0, step.cached_tokens);
    const int64_t step_total = step.total_tokens > 0
        ? step.total_tokens
        : (std::max<int64_t>(0, step.prompt_tokens) + std::max<int64_t>(0, step.completion_tokens));
    dst.total_tokens += step_total;
    if (step.ttft_ms > 0.0) dst.ttft_ms = step.ttft_ms;
    if (step.elapsed_ms > 0.0) dst.elapsed_ms += step.elapsed_ms;
    if (step.tokens_per_sec > 0.0) {
        dst.tokens_per_sec = step.tokens_per_sec;
    } else if (dst.elapsed_ms > 0.0 && dst.completion_tokens > 0) {
        dst.tokens_per_sec = static_cast<double>(dst.completion_tokens) * 1000.0 / dst.elapsed_ms;
    }
}

std::string build_dynamic_project_context(const IdeProjectDoc& doc, size_t external_tool_count) {
    std::string tag = "\n\n<easylens_context>当前工程实时状态：窗口/页面数 ";
    tag += std::to_string(doc.raw.resource.forms.size());
    tag += "，程序集数 ";
    tag += std::to_string(doc.raw.program.assemblies.size());
    if (external_tool_count > 0) {
        tag += "，已挂载外部 MCP 工具 ";
        tag += std::to_string(external_tool_count);
        tag += " 个";
    }
    tag += "</easylens_context>";
    return tag;
}

int64_t estimate_request_tokens(std::string_view sys_prompt,
                                const std::vector<AiChatMessage>& msgs,
                                const std::vector<AiToolDefinition>& tools) noexcept {
    int64_t total = 16 + estimate_text_tokens(sys_prompt);
    for (const auto& t : tools) {
        total += 16 + estimate_text_tokens(t.name) + estimate_text_tokens(t.description) +
                 estimate_text_tokens(t.parameters_json);
    }
    for (const auto& m : msgs) {
        total += estimate_message_tokens(m);
    }
    return total;
}

} // namespace ai_detail

namespace {

std::string get_exe_dir_utf8() { return ec::platform::executable_dir(); }

void parse_skill_frontmatter(std::string_view content, std::string& out_name, std::string& out_desc) {
    size_t pos = 0;
    auto next_line = [&](std::string_view& line) -> bool {
        if (pos >= content.size()) return false;
        size_t nl = content.find('\n', pos);
        if (nl == std::string_view::npos) nl = content.size();
        line = content.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = (nl < content.size()) ? (nl + 1) : nl;
        return true;
    };
    std::string_view first;
    if (!next_line(first) || trim_copy(first) != "---") return;
    std::string_view line;
    while (next_line(line)) {
        if (trim_copy(line) == "---") break;
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        const std::string key = lower_ascii(trim_copy(line.substr(0, colon)));
        std::string val = trim_copy(line.substr(colon + 1));
        if (val.size() >= 2 &&
            ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
            val = val.substr(1, val.size() - 2);
        }
        if (key == "name" && !val.empty()) out_name = val;
        else if (key == "description" && !val.empty()) out_desc = val;
    }
}

std::string canonicalize_builtin_skill_name(std::string_view raw_name) {
    const std::string low = lower_ascii(trim_copy(raw_name));
    if (low == "e26-modern-syntax" || low == "easy-modern-syntax") return "easy-modern-syntax";
    if (low == "e26-attributes" || low == "easy-attributes") return "easy-attributes";
    if (low == "e26-backend-concurrency" || low == "easy-backend-concurrency") return "easy-backend-concurrency";
    return std::string(raw_name);
}

std::string legacy_builtin_skill_dir_alias(std::string_view canonical_name) {
    const std::string low = lower_ascii(trim_copy(canonical_name));
    if (low == "easy-modern-syntax") return "e26-modern-syntax";
    if (low == "easy-attributes") return "e26-attributes";
    if (low == "easy-backend-concurrency") return "e26-backend-concurrency";
    return {};
}

void scan_skills_dir(const fs::path& skills_dir,
                     const std::string& source_label,
                     std::map<std::string, AiSkillEntry>& by_name) {
    std::error_code ec;
    if (!fs::is_directory(skills_dir, ec) || ec) return;
    for (fs::directory_iterator it(skills_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code iec;
        if (it->is_symlink(iec) || iec) continue;
        if (!it->is_directory(iec) || iec) continue;
        const std::string dir_name = fs_path_to_utf8(it->path().filename());
        if (!is_safe_leaf_utf8(dir_name)) continue;
        const fs::path md = it->path() / "SKILL.md";
        std::string text;
        if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
        AiSkillEntry entry;
        entry.name = dir_name;
        parse_skill_frontmatter(text, entry.name, entry.description);
        if (!is_safe_leaf_utf8(entry.name)) entry.name = dir_name;
        entry.name = canonicalize_builtin_skill_name(entry.name);
        entry.source = source_label;
        entry.path_utf8 = fs_path_to_utf8(md.lexically_normal());
        if (const auto prev = by_name.find(entry.name); prev != by_name.end() && !prev->second.library_stem.empty()) {
            entry.library_stem = prev->second.library_stem;
        }
        by_name[entry.name] = std::move(entry);
    }
}

void scan_library_skills_dir(const fs::path& libs_dir,
                             std::map<std::string, AiSkillEntry>& by_name) {
    std::error_code ec;
    if (!fs::is_directory(libs_dir, ec) || ec) return;
    for (fs::directory_iterator it(libs_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code iec;
        if (it->is_symlink(iec) || iec) continue;
        if (!it->is_directory(iec) || iec) continue;
        const std::string stem = fs_path_to_utf8(it->path().filename());
        if (!is_safe_leaf_utf8(stem)) continue;
        const fs::path md = it->path() / "SKILL.md";
        std::string text;
        if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
        AiSkillEntry entry;
        entry.name = "lib-" + stem;
        parse_skill_frontmatter(text, entry.name, entry.description);
        if (!is_safe_leaf_utf8(entry.name)) entry.name = "lib-" + stem;
        entry.source = "library";
        entry.path_utf8 = fs_path_to_utf8(md.lexically_normal());
        entry.library_stem = stem;
        by_name[entry.name] = std::move(entry);
    }
}

std::string utf8_truncate_single_line(std::string_view sv, size_t max_bytes) {
    std::string collapsed;
    collapsed.reserve(std::min(sv.size(), max_bytes + 8));
    bool prev_space = true;
    for (size_t i = 0; i < sv.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(sv[i]);
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!prev_space && !collapsed.empty()) {
                collapsed.push_back(' ');
                prev_space = true;
            }
        } else {
            collapsed.push_back(static_cast<char>(c));
            prev_space = false;
        }
        if (collapsed.size() >= max_bytes + 4) break;
    }
    while (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
    if (collapsed.size() <= max_bytes) return collapsed;
    size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(collapsed[cut]) & 0xC0u) == 0x80u) {
        --cut;
    }
    collapsed.resize(cut);
    while (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
    collapsed += "…";
    return collapsed;
}

int64_t builtin_tools_token_overhead() {
    static const int64_t kCached = []() {
        int64_t total = 32;
        for (const auto& t : builtin_ai_tool_definitions()) {
            total += 16;
            total += estimate_text_tokens(t.name);
            total += estimate_text_tokens(t.description);
            total += estimate_text_tokens(t.parameters_json);
        }
        return total;
    }();
    return kCached;
}

std::string build_local_extractive_summary(const std::vector<AiChatMessage>& history, size_t end_idx) {
    std::string out;
    out += "以下为较早对话轮次的本地提炼摘要（共压缩 " + std::to_string(end_idx) + " 条消息）：\n";
    size_t kept_lines = 0;
    constexpr size_t kMaxLines = 18;
    for (size_t i = 0; i < end_idx && kept_lines < kMaxLines; ++i) {
        const auto& m = history[i];
        if (m.role == AiMessageRole::User) {
            std::string snippet = utf8_truncate_single_line(m.content, 160);
            if (!m.images.empty()) {
                snippet += " [附图×" + std::to_string(m.images.size()) + "]";
            }
            if (!snippet.empty()) {
                out += "- 用户：" + snippet + "\n";
                ++kept_lines;
            }
        } else if (m.role == AiMessageRole::Assistant) {
            if (!m.tool_calls.empty()) {
                std::string tools_line;
                for (size_t k = 0; k < m.tool_calls.size(); ++k) {
                    if (k > 0) tools_line += "、";
                    tools_line += m.tool_calls[k].name;
                }
                out += "- 助手调用工具：" + tools_line;
                if (!m.content.empty()) {
                    out += "（说明：" + utf8_truncate_single_line(m.content, 90) + "）";
                }
                out += "\n";
                ++kept_lines;
            } else if (!m.content.empty()) {
                out += "- 助手回复：" + utf8_truncate_single_line(m.content, 180) + "\n";
                ++kept_lines;
            }
        } else if (m.role == AiMessageRole::Tool) {
            // 仅提炼写工具或失败工具的结果，避免冗长只读 JSON 撑爆摘要
            const bool is_write = is_ai_write_tool(m.tool_name);
            const bool is_fail = (m.content.find("\"ok\":false") != std::string::npos ||
                                  m.content.find("\"ok\": false") != std::string::npos);
            if (is_write || is_fail) {
                out += "- 工具结果[" + m.tool_name + "]：" + utf8_truncate_single_line(m.content, 120) + "\n";
                ++kept_lines;
            }
        }
    }
    if (kept_lines == 0) {
        out += "- （较早轮次包含多步工具交互与中间思考）\n";
    }
    return out;
}

std::string build_transcript_for_compaction(const std::vector<AiChatMessage>& history,
                                            size_t end_idx,
                                            size_t max_bytes) {
    std::string transcript;
    for (size_t i = 0; i < end_idx; ++i) {
        const auto& m = history[i];
        std::string line;
        switch (m.role) {
            case AiMessageRole::System:
                line = "[System] " + utf8_truncate_single_line(m.content, 300) + "\n";
                break;
            case AiMessageRole::User:
                line = "[User] " + utf8_truncate_single_line(m.content, 600);
                if (!m.images.empty()) {
                    line += " [附带图片 " + std::to_string(m.images.size()) + " 张]";
                }
                line += "\n";
                break;
            case AiMessageRole::Assistant:
                line = "[Assistant] " + utf8_truncate_single_line(m.content, 600);
                if (!m.tool_calls.empty()) {
                    line += " [tool_calls: ";
                    for (size_t k = 0; k < m.tool_calls.size(); ++k) {
                        if (k > 0) line += ", ";
                        line += m.tool_calls[k].name + "(" + utf8_truncate_single_line(m.tool_calls[k].arguments_json, 140) + ")";
                    }
                    line += "]";
                }
                line += "\n";
                break;
            case AiMessageRole::Tool:
                line = "[Tool:" + m.tool_name + "] " + utf8_truncate_single_line(m.content, 360) + "\n";
                break;
        }
        if (transcript.size() + line.size() > max_bytes) {
            transcript += "...（更早消息已截断）\n";
            break;
        }
        transcript += line;
    }
    return transcript;
}

std::string_view utf8_prefix_codepoints(std::string_view sv, size_t max_cps) noexcept {
    size_t cps = 0;
    for (size_t i = 0; i < sv.size(); ++i) {
        if ((static_cast<unsigned char>(sv[i]) & 0xC0u) != 0x80u) {
            if (cps == max_cps) return sv.substr(0, i);
            ++cps;
        }
    }
    return sv;
}

std::string_view utf8_suffix_codepoints(std::string_view sv, size_t max_cps) noexcept {
    if (max_cps == 0 || sv.empty()) return {};
    size_t cps = 0;
    for (size_t i = sv.size(); i > 0; --i) {
        const size_t idx = i - 1;
        if ((static_cast<unsigned char>(sv[idx]) & 0xC0u) != 0x80u) {
            ++cps;
            if (cps == max_cps) return sv.substr(idx);
        }
    }
    return sv;
}

yyjson_mut_val* copy_json_canonical(yyjson_mut_doc* mdoc, yyjson_val* val) {
    if (!val) return yyjson_mut_null(mdoc);
    switch (yyjson_get_type(val)) {
        case YYJSON_TYPE_NULL: return yyjson_mut_null(mdoc);
        case YYJSON_TYPE_BOOL: return yyjson_mut_bool(mdoc, yyjson_get_bool(val));
        case YYJSON_TYPE_NUM: {
            const auto sub = yyjson_get_subtype(val);
            if (sub == YYJSON_SUBTYPE_UINT) return yyjson_mut_uint(mdoc, yyjson_get_uint(val));
            if (sub == YYJSON_SUBTYPE_SINT) return yyjson_mut_sint(mdoc, yyjson_get_sint(val));
            return yyjson_mut_real(mdoc, yyjson_get_real(val));
        }
        case YYJSON_TYPE_STR:
            return yyjson_mut_strncpy(mdoc, yyjson_get_str(val), yyjson_get_len(val));
        case YYJSON_TYPE_ARR: {
            yyjson_mut_val* arr = yyjson_mut_arr(mdoc);
            size_t i = 0, m = 0;
            yyjson_val* elem = nullptr;
            yyjson_arr_foreach(val, i, m, elem) {
                yyjson_mut_arr_append(arr, copy_json_canonical(mdoc, elem));
            }
            return arr;
        }
        case YYJSON_TYPE_OBJ: {
            std::vector<std::pair<std::string_view, yyjson_val*>> kvs;
            kvs.reserve(yyjson_obj_size(val));
            size_t i = 0, m = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(val, i, m, k, v) {
                if (yyjson_is_str(k)) {
                    kvs.emplace_back(std::string_view(yyjson_get_str(k), yyjson_get_len(k)), v);
                }
            }
            std::sort(kvs.begin(), kvs.end(),
                      [](const auto& a, const auto& b) { return a.first < b.first; });
            yyjson_mut_val* obj = yyjson_mut_obj(mdoc);
            for (const auto& [ksv, child] : kvs) {
                yyjson_mut_val* mk = yyjson_mut_strncpy(mdoc, ksv.data(), ksv.size());
                yyjson_mut_obj_add(obj, mk, copy_json_canonical(mdoc, child));
            }
            return obj;
        }
        default:
            return yyjson_mut_null(mdoc);
    }
}

} // namespace

// 知识规范与技能加载器

AiWorkspaceKnowledge load_ai_workspace_knowledge(const std::string& install_root_utf8,
                                                 const std::string& config_dir_utf8,
                                                 const std::string& project_dir_utf8) {
    AiWorkspaceKnowledge out;
    std::map<std::string, AiSkillEntry> skills_by_name;

    auto find_builtin_ai_dir = [&]() -> fs::path {
        std::vector<fs::path> roots;
        if (!install_root_utf8.empty()) {
            roots.push_back(utf8_to_fs_path(install_root_utf8));
        } else if (const std::string exe_dir = get_exe_dir_utf8(); !exe_dir.empty()) {
            fs::path cur = utf8_to_fs_path(exe_dir);
            for (int i = 0; i < 5 && !cur.empty(); ++i) {
                roots.push_back(cur);
                if (!cur.has_parent_path() || cur == cur.parent_path()) break;
                cur = cur.parent_path();
            }
        }
        std::error_code ec;
        for (const auto& r : roots) {
            for (const char* sub : {"ai", "tools/ai"}) {
                const fs::path cand = r / sub;
                if (fs::is_regular_file(cand / "AGENTS.md", ec) || fs::is_directory(cand / "skills", ec)) {
                    return cand;
                }
            }
        }
        return {};
    };

    const fs::path builtin_dir = find_builtin_ai_dir();
    std::vector<fs::path> lib_skill_dirs;
    {
        std::error_code ec;
        if (!install_root_utf8.empty()) {
            const fs::path cand = utf8_to_fs_path(install_root_utf8) / "libs";
            if (fs::is_directory(cand, ec)) lib_skill_dirs.push_back(cand);
        } else if (const std::string exe_dir = get_exe_dir_utf8(); !exe_dir.empty()) {
            fs::path cur = utf8_to_fs_path(exe_dir);
            for (int i = 0; i < 5 && !cur.empty(); ++i) {
                if (fs::is_directory(cur / "libs", ec)) {
                    lib_skill_dirs.push_back(cur / "libs");
                    break;
                }
                const bool has_bin_libs = fs::is_directory(cur / "bin" / "libs", ec);
                const bool has_thirdrt = fs::is_directory(cur / "thirdrt", ec);
                if (has_bin_libs || has_thirdrt) {
                    if (has_bin_libs) lib_skill_dirs.push_back(cur / "bin" / "libs");
                    if (has_thirdrt) lib_skill_dirs.push_back(cur / "thirdrt");
                    break;
                }
                if (!cur.has_parent_path() || cur == cur.parent_path()) break;
                cur = cur.parent_path();
            }
        }
    }
    fs::path user_dir;
    if (!config_dir_utf8.empty()) {
        user_dir = utf8_to_fs_path(config_dir_utf8);
    } else {
        const fs::path sp = utf8_to_fs_path(resolve_ide_settings_path());
        if (sp.has_parent_path()) user_dir = sp.parent_path();
    }
    const fs::path proj_dir = resolve_ai_project_dir(project_dir_utf8);

    // 1. 先加载各支持库随带技能 libs/<库名>/SKILL.md（可被 builtin/user/project 覆写）
    for (const auto& ld : lib_skill_dirs) {
        scan_library_skills_dir(ld, skills_by_name);
    }

    struct Layer {
        const char* label;
        const char* header;
        fs::path    dir;
    };
    const Layer layers[3] = {
        {"builtin", "## Built-in Workspace Rules (AGENTS.md)", builtin_dir},
        {"user",    "## User Rules (AGENTS.md)",               user_dir},
        {"project", "## Project Rules (AGENTS.md)",            proj_dir},
    };

    for (const auto& layer : layers) {
        if (layer.dir.empty()) continue;
        const fs::path agents_path = layer.dir / "AGENTS.md";
        std::string text;
        if (read_file_utf8_capped(agents_path, 128u * 1024u, text) && !trim_copy(text).empty()) {
            if (!out.merged_agents_md.empty()) out.merged_agents_md += "\n\n";
            out.merged_agents_md += layer.header;
            out.merged_agents_md += "\n\n";
            out.merged_agents_md += text;
            out.agents_sources.push_back(fs_path_to_utf8(agents_path.lexically_normal()));
        }
        scan_skills_dir(layer.dir / "skills", layer.label, skills_by_name);
    }

    out.skills.reserve(skills_by_name.size());
    for (auto& [_, entry] : skills_by_name) {
        out.skills.push_back(std::move(entry));
    }
    return out;
}

bool read_ai_skill_content(const AiWorkspaceKnowledge& knowledge,
                           std::string_view skill_name,
                           std::string& out_content,
                           std::string& out_error) {
    const std::string name = trim_copy(skill_name);
    if (!is_safe_leaf_utf8(name)) {
        out_error = "技能名称包含非法路径字符。";
        return false;
    }
    const std::string canon = canonicalize_builtin_skill_name(name);
    const std::string legacy_alias = legacy_builtin_skill_dir_alias(canon);
    const AiSkillEntry* matched = nullptr;
    for (const auto& s : knowledge.skills) {
        if (s.name == name || s.name == canon || (!legacy_alias.empty() && s.name == legacy_alias)) {
            matched = &s;
            break;
        }
    }
    if (!matched) {
        const std::string low = lower_ascii(name);
        const std::string canon_low = lower_ascii(canon);
        const std::string legacy_low = lower_ascii(legacy_alias);
        for (const auto& s : knowledge.skills) {
            const std::string s_low = lower_ascii(s.name);
            if (s_low == low || s_low == canon_low || (!legacy_low.empty() && s_low == legacy_low) ||
                (!s.library_stem.empty() &&
                 (lower_ascii(s.library_stem) == low || lower_ascii("lib-" + s.library_stem) == low))) {
                matched = &s;
                break;
            }
        }
    }
    if (matched) {
        const fs::path primary = utf8_to_fs_path(matched->path_utf8);
        if (read_file_utf8_capped(primary, 256u * 1024u, out_content)) {
            return true;
        }
        // 兼容技能目录名在 easy-* 与旧名 e26-* 之间切换后的回退读取
        if (primary.has_parent_path() && primary.parent_path().has_parent_path()) {
            const fs::path skills_root = primary.parent_path().parent_path();
            for (const std::string& alt_dir : {canon, legacy_alias}) {
                if (!alt_dir.empty() && read_file_utf8_capped(skills_root / alt_dir / "SKILL.md", 256u * 1024u, out_content)) {
                    return true;
                }
            }
        }
        out_error = "无法读取技能文件：" + matched->path_utf8;
        return false;
    }
    out_error = "未找到名为“" + name + "”的技能（请先调用 list_skills 查看可用列表）。";
    return false;
}

std::string truncate_ai_tool_output_utf8(std::string_view text,
                                         size_t max_codepoints,
                                         size_t head_codepoints,
                                         size_t tail_codepoints) {
    const size_t total = count_utf8_codepoints(text);
    if (total <= max_codepoints || max_codepoints < 64) {
        return std::string(text);
    }
    if (head_codepoints + tail_codepoints >= max_codepoints) {
        head_codepoints = (max_codepoints * 6) / 10;
        tail_codepoints = max_codepoints - head_codepoints;
    }
    const std::string_view head = utf8_prefix_codepoints(text, head_codepoints);
    const std::string_view tail = utf8_suffix_codepoints(text, tail_codepoints);
    const size_t kept = head_codepoints + tail_codepoints;
    const size_t omitted = total > kept ? (total - kept) : 0;

    std::string out;
    out.reserve(head.size() + tail.size() + 160);
    out.append(head);
    out += "\n...[输出过长，已省略中间 ";
    out += std::to_string(omitted);
    out += " 字符（原始共 ";
    out += std::to_string(total);
    out += " 字符），请缩小查询范围或分段读取]...\n";
    out.append(tail);
    return out;
}

std::string canonicalize_ai_json_args(std::string_view raw_json) {
    const std::string trimmed = trim_copy(raw_json);
    if (trimmed.empty()) return "{}";
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return trimmed;
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return trimmed;
    yyjson_mut_doc_set_root(mdoc.get(), copy_json_canonical(mdoc.get(), yyjson_doc_get_root(doc.get())));
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) return trimmed;
    std::string out(raw, len);
    std::free(raw);
    return out;
}

bool is_ai_context_overflow_error(int32_t http_status, std::string_view error_text) noexcept {
    if (http_status != 0 && http_status != 400 && http_status != 413 && http_status != 422) {
        return false;
    }
    const std::string low = lower_ascii(error_text);
    if (low.find("context_length_exceeded") != std::string::npos ||
        low.find("maximum context length") != std::string::npos ||
        low.find("prompt is too long") != std::string::npos ||
        low.find("request too large") != std::string::npos ||
        low.find("too many tokens") != std::string::npos ||
        low.find("exceeds the context") != std::string::npos ||
        low.find("context window") != std::string::npos ||
        low.find("token limit") != std::string::npos ||
        (low.find("input length") != std::string::npos && low.find("exceed") != std::string::npos) ||
        (low.find("tokens") != std::string::npos && low.find("exceed") != std::string::npos)) {
        return true;
    }
    if (error_text.find("上下文") != std::string_view::npos &&
        (error_text.find("超") != std::string_view::npos || error_text.find("过长") != std::string_view::npos)) {
        return true;
    }
    return false;
}

std::vector<AiChatMessage> prune_ai_messages_for_request(
    const std::vector<AiChatMessage>& history,
    const AiContextPruneOptions& opts,
    AiContextPruneStats* out_stats) {
    AiContextPruneStats stats;
    std::vector<AiChatMessage> out = history;
    if (out.empty()) {
        if (out_stats) *out_stats = stats;
        return out;
    }

    const size_t keep_blocks = opts.aggressive
        ? std::min<size_t>(opts.keep_recent_blocks, 2u)
        : opts.keep_recent_blocks;
    const size_t threshold = opts.aggressive
        ? std::min<size_t>(opts.tool_result_threshold_chars, 600u)
        : opts.tool_result_threshold_chars;
    const size_t head_cp = opts.aggressive
        ? std::min<size_t>(opts.tool_result_head_chars, 250u)
        : opts.tool_result_head_chars;
    const size_t tail_cp = opts.aggressive
        ? std::min<size_t>(opts.tool_result_tail_chars, 150u)
        : opts.tool_result_tail_chars;
    const size_t max_img_msgs = opts.aggressive
        ? std::min<size_t>(opts.max_recent_image_messages, 1u)
        : opts.max_recent_image_messages;
    const size_t max_imgs = opts.aggressive
        ? std::min<size_t>(opts.max_total_images, 1u)
        : opts.max_total_images;
    const size_t max_img_bytes = opts.aggressive
        ? std::min<size_t>(opts.max_total_image_base64_bytes, 2u * 1024u * 1024u)
        : opts.max_total_image_base64_bytes;

    // 1. 按原子块划分历史（Assistant+Tool 归为同一块），保护尾部最近 keep_blocks 块不做工具内容折叠
    struct MsgBlock { size_t begin = 0; size_t end = 0; };
    std::vector<MsgBlock> blocks;
    blocks.reserve(out.size());
    size_t idx = 0;
    while (idx < out.size()) {
        const size_t start = idx;
        if (out[idx].role == AiMessageRole::Assistant && !out[idx].tool_calls.empty()) {
            ++idx;
            while (idx < out.size() && out[idx].role == AiMessageRole::Tool) ++idx;
            blocks.push_back({start, idx});
        } else if (out[idx].role == AiMessageRole::Tool) {
            ++idx;
            while (idx < out.size() && out[idx].role == AiMessageRole::Tool) ++idx;
            if (!blocks.empty()) blocks.back().end = idx;
            else blocks.push_back({start, idx});
        } else {
            ++idx;
            blocks.push_back({start, idx});
        }
    }

    size_t protect_from = 0;
    if (blocks.size() > keep_blocks) {
        protect_from = blocks[blocks.size() - keep_blocks].begin;
    }

    // 2. 免模型工具结果剪枝（保留首尾语义，折叠中间大块 JSON/源码输出）
    for (size_t i = 0; i < protect_from; ++i) {
        auto& m = out[i];
        if (m.role != AiMessageRole::Tool) continue;
        const size_t total_cps = count_utf8_codepoints(m.content);
        if (total_cps <= threshold) continue;
        const std::string_view head = utf8_prefix_codepoints(m.content, head_cp);
        const std::string_view tail = utf8_suffix_codepoints(m.content, tail_cp);
        const size_t kept = head_cp + tail_cp;
        if (total_cps <= kept + 32) continue;
        const size_t omitted = total_cps - kept;

        std::string pruned;
        pruned.reserve(head.size() + tail.size() + 128);
        pruned.append(head);
        pruned += "\n...[较早工具输出已折叠，省略中间 ";
        pruned += std::to_string(omitted);
        pruned += " 字符以节省上下文]...\n";
        pruned.append(tail);
        m.content = std::move(pruned);
        ++stats.pruned_tool_results;
        stats.saved_chars += omitted;
    }

    // 3. 图片卸载（Image Offload）：从新到旧保留预算内的最近图片，较早或超预算的替换为轻量文本占位
    size_t kept_img_msgs = 0;
    size_t kept_imgs = 0;
    size_t kept_img_bytes = 0;
    for (size_t rev = out.size(); rev > 0; --rev) {
        auto& m = out[rev - 1];
        if (m.images.empty()) continue;

        const bool allow_this_msg = kept_img_msgs < max_img_msgs;
        std::vector<AiImageAttachment> kept_list;
        std::vector<std::string> offloaded_labels;
        for (auto& img : m.images) {
            const size_t bsz = img.base64_data.size();
            if (allow_this_msg && kept_imgs < max_imgs && (kept_img_bytes + bsz) <= max_img_bytes) {
                kept_img_bytes += bsz;
                ++kept_imgs;
                kept_list.push_back(std::move(img));
            } else {
                ++stats.offloaded_images;
                stats.saved_image_bytes += bsz;
                std::string lbl = img.label.empty() ? "图片" : img.label;
                if (img.width > 0 && img.height > 0) {
                    lbl += " (" + std::to_string(img.width) + "×" + std::to_string(img.height) + ")";
                }
                offloaded_labels.push_back(std::move(lbl));
            }
        }
        if (!kept_list.empty()) {
            ++kept_img_msgs;
        }
        m.images = std::move(kept_list);
        if (!offloaded_labels.empty()) {
            std::string note = "\n[较早轮次图片已卸载以节省上下文：";
            for (size_t li = 0; li < offloaded_labels.size(); ++li) {
                if (li > 0) note += "、";
                note += offloaded_labels[li];
            }
            note += "]";
            m.content += note;
        }
    }

    if (out_stats) *out_stats = stats;
    return out;
}

std::string AiRepeatToolGuard::record_and_maybe_remind(std::string_view tool_name,
                                                       std::string_view arguments_json) {
    const std::string canon = canonicalize_ai_json_args(arguments_json);
    std::string sig;
    sig.reserve(tool_name.size() + 1 + canon.size());
    sig.append(tool_name);
    sig.push_back('\n');
    sig.append(canon);

    if (sig == last_sig_) {
        ++consecutive_count_;
    } else {
        last_sig_ = std::move(sig);
        consecutive_count_ = 1;
    }

    if (consecutive_count_ == 3) {
        return "\n\n[系统提醒] 你已连续 3 次以完全相同的参数调用工具 `" + std::string(tool_name) +
               "`。请仔细检查已有结果，调整参数或改用其他工具，避免原地循环。";
    }
    if (consecutive_count_ == 5 || consecutive_count_ == 8 ||
        (consecutive_count_ > 8 && (consecutive_count_ % 3) == 0)) {
        std::string preview = canon;
        if (count_utf8_codepoints(preview) > 400) {
            preview = std::string(utf8_prefix_codepoints(preview, 400)) + "...";
        }
        return "\n\n[循环警告] 你已连续 " + std::to_string(consecutive_count_) +
               " 次重复调用工具 `" + std::string(tool_name) + "`（参数：" + preview +
               "）。禁止继续重复相同调用；请改变排查策略、换用其他工具，或向用户说明当前卡点并请求确认。";
    }
    return {};
}

std::string AiAgentSession::build_system_prompt(const IdeProjectDoc& doc, const IdeAiSettings& settings) const {
    std::string out;
    if (!knowledge_.merged_agents_md.empty()) {
        out += knowledge_.merged_agents_md;
        out += "\n\n";
    } else {
        out += "你是易镜 IDE（EasyLens）内置 AI 编程助手。请严格遵循易语言 2.0 文本语法（.版本 2、.程序集、.子程序、.参数、.局部变量、全角“＝”与引号“”），"
               "修改前先调用 get_project_overview 与 search_sdk 核对真实符号，严禁编造支持库命令或属性，修改完成后调用 check_project 确认 0 错误。\n\n";
    }

    if (!knowledge_.skills.empty()) {
        std::vector<const AiSkillEntry*> general_skills;
        std::vector<const AiSkillEntry*> active_lib_skills;
        size_t inactive_lib_skills = 0;
        for (const auto& s : knowledge_.skills) {
            if (s.library_stem.empty()) {
                general_skills.push_back(&s);
            } else if (is_library_enabled_in_doc(doc, s.library_stem)) {
                active_lib_skills.push_back(&s);
            } else {
                ++inactive_lib_skills;
            }
        }
        out += "## 可用按需技能目录（调用 read_skill 按需读取完整文档）\n";
        for (const auto* s : general_skills) {
            out += "- `" + s->name + "` (" + s->source + ")";
            if (!s->description.empty()) out += ": " + s->description;
            out += "\n";
        }
        if (!active_lib_skills.empty()) {
            out += "\n### 当前工程已启用支持库专属避坑技能（强烈建议写入前 read_skill 读取）\n";
            for (const auto* s : active_lib_skills) {
                out += "- `" + s->name + "` (library: " + s->library_stem + ")";
                if (!s->description.empty()) out += ": " + s->description;
                out += "\n";
            }
        }
        if (inactive_lib_skills > 0) {
            out += "- （另有 " + std::to_string(inactive_lib_skills) +
                   " 个已安装支持库自带专属技能；调用 `list_skills` 查看，或调用 `ensure_support_library` 启用后按提示 `read_skill` 读取）\n";
        }
        out += "\n";
    }

    // 仅将跨步骤稳定的静态信息留在 System Prompt 前缀（确保 KV-Cache 高命中）；
    // 窗口/程序集数量等易变状态改由每步请求尾部 <easylens_context> 动态注入。
    out += "## 当前工程摘要\n";
    out += "- 工程名：" + (doc.raw.userInfo.programName.empty() ? std::string("未命名") : doc.raw.userInfo.programName) + "\n";
    out += "- 工程类型：" + std::string(compile_target_name(doc.raw.systemInfo.target)) + "\n";
    if (settings.auto_check) {
        out += "- 自动编译校验已开启：完成任何界面或代码写入后，请务必调用 `check_project` 直到错误数为 0。\n";
    }
    const IdeAiModelProfile* prof = active_ai_profile(settings);
    if (prof && prof->supports_vision) {
        out += "- 当前模型已启用视觉多模态：修改界面布局后可调用 `capture_designer_preview`，系统会自动附带设计器预览截图供你目视检查排版与留白。\n";
    }
    return out;
}

int64_t AiAgentSession::estimate_context_tokens_with_prompt(std::string_view sys_prompt) const {
    int64_t total = 16 + estimate_text_tokens(sys_prompt) + builtin_tools_token_overhead();
    for (const auto& h : history_) {
        total += estimate_message_tokens(h);
    }
    return total;
}

int64_t AiAgentSession::estimate_context_tokens(const IdeProjectDoc& doc, const IdeAiSettings& settings) const {
    return estimate_context_tokens_with_prompt(build_system_prompt(doc, settings));
}

bool AiAgentSession::compact_history(const IdeAiSettings& settings,
                                     std::string* out_summary,
                                     std::atomic<bool>* cancel) {
    if (history_.size() < 3) return false;

    // 1. 将 history_ 划分为不可拆分的原子块：每个 Assistant(tool_calls) 与其后紧邻的全部 Tool 结果必须归属同一块。
    struct MsgBlock {
        size_t begin = 0;
        size_t end = 0;
    };
    std::vector<MsgBlock> blocks;
    blocks.reserve(history_.size());
    size_t i = 0;
    while (i < history_.size()) {
        const size_t start = i;
        const auto& m = history_[i];
        if (m.role == AiMessageRole::Assistant && !m.tool_calls.empty()) {
            ++i;
            while (i < history_.size() && history_[i].role == AiMessageRole::Tool) {
                ++i;
            }
            blocks.push_back({start, i});
        } else if (m.role == AiMessageRole::Tool) {
            ++i;
            while (i < history_.size() && history_[i].role == AiMessageRole::Tool) {
                ++i;
            }
            if (!blocks.empty()) {
                blocks.back().end = i;
            } else {
                blocks.push_back({start, i});
            }
        } else {
            ++i;
            blocks.push_back({start, i});
        }
    }

    if (blocks.size() < 3) return false;

    // 2. 选择切分点：保留最近若干原子块完整不动，压缩较早前缀 [0, cut_msg_idx)
    size_t keep_blocks = 1;
    if (blocks.size() >= 8) keep_blocks = 4;
    else if (blocks.size() >= 5) keep_blocks = 3;
    else if (blocks.size() >= 4) keep_blocks = 2;
    else keep_blocks = 1;

    size_t cut_block = blocks.size() - keep_blocks;
    if (history_[blocks[cut_block].begin].role != AiMessageRole::User) {
        // 优先向后对齐到最近的 User 边界（保证至少保留 1 个完整块，同时最大化释放旧工具大块）
        bool aligned = false;
        for (size_t cand = cut_block + 1; cand < blocks.size(); ++cand) {
            if (history_[blocks[cand].begin].role == AiMessageRole::User) {
                cut_block = cand;
                aligned = true;
                break;
            }
        }
        if (!aligned) {
            for (size_t cand = cut_block; cand >= 2; --cand) {
                if (history_[blocks[cand - 1].begin].role == AiMessageRole::User) {
                    cut_block = cand - 1;
                    aligned = true;
                    break;
                }
            }
        }
    }
    if (cut_block == 0 || cut_block >= blocks.size()) return false;

    const size_t cut_msg_idx = blocks[cut_block].begin;
    if (cut_msg_idx == 0 || cut_msg_idx >= history_.size()) return false;
    // 防御性不变量检查：保留后缀的起点绝不能是孤立的 Tool 消息
    if (history_[cut_msg_idx].role == AiMessageRole::Tool) return false;

    // 3. 优先调用模型生成高质量中文摘要；离线/无配置/失败时自动退回确定性本地提炼摘要
    std::string summary;
    const IdeAiModelProfile* active_prof = active_ai_profile(settings);
    const int32_t ctx_window = active_prof ? std::clamp(active_prof->context_window, 4096, 2000000) : 128000;
    const bool can_call_model = !trim_copy(settings.model).empty() &&
                                (has_custom_completion_fn_ || !trim_copy(settings.base_url).empty());
    if (can_call_model) {
        if (cancel && cancel->load()) return false;
        const size_t max_transcript_bytes = std::min<size_t>(24000u, static_cast<size_t>(ctx_window) * 2u);
        const std::string transcript = build_transcript_for_compaction(history_, cut_msg_idx, max_transcript_bytes);
        AiCompletionRequest sum_req;
        sum_req.settings = settings;
        sum_req.settings.temperature = 0.2;
        sum_req.max_tokens = 1024;
        sum_req.stream = false;

        AiChatMessage sys_m;
        sys_m.role = AiMessageRole::System;
        sys_m.content = "你是对话历史压缩器。请用简洁中文要点总结较早轮次中：用户的核心需求、已修改的窗口/程序集/文件、已确认的 SDK 结论或编译错误、以及尚未完成的事项。不要虚构细节，控制在 400 字以内。";
        sum_req.messages.push_back(std::move(sys_m));

        AiChatMessage usr_m;
        usr_m.role = AiMessageRole::User;
        usr_m.content = "请压缩以下较早对话记录：\n\n" + transcript;
        sum_req.messages.push_back(std::move(usr_m));

        AiStreamCallbacks dummy_cbs;
        const AiCompletionResponse sum_resp = completion_fn_(sum_req, dummy_cbs, cancel);
        if (sum_resp.cancelled || (cancel && cancel->load())) return false;
        if (sum_resp.ok) {
            summary = trim_copy(sum_resp.text);
        }
    }

    if (summary.empty()) {
        summary = build_local_extractive_summary(history_, cut_msg_idx);
    }

    // 4. 重建 history_：摘要消息 + （若保留后缀以 User 开头则插入简短 Assistant 确认以兼容 Anthropic 交替约束） + 保留后缀
    std::vector<AiChatMessage> compacted;
    compacted.reserve((history_.size() - cut_msg_idx) + 2);

    AiChatMessage sum_user;
    sum_user.role = AiMessageRole::User;
    sum_user.content = "[对话历史已压缩，以下是较早轮次的关键摘要]\n" + summary;
    compacted.push_back(std::move(sum_user));

    if (history_[cut_msg_idx].role == AiMessageRole::User) {
        AiChatMessage sum_ack;
        sum_ack.role = AiMessageRole::Assistant;
        sum_ack.content = "已了解较早对话摘要，我将在此基础上继续处理后续需求。";
        compacted.push_back(std::move(sum_ack));
    }

    for (size_t k = cut_msg_idx; k < history_.size(); ++k) {
        compacted.push_back(std::move(history_[k]));
    }
    history_ = std::move(compacted);
    last_provider_prompt_tokens_ = 0;

    if (out_summary) *out_summary = summary;
    return true;
}

} // namespace easycore_ide::core
