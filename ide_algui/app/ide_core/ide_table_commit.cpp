#include "ide_table_commit.hpp"
#include "ide_code_compiler_internal.hpp"
#include "ide_project_store.hpp"
#include "ide_universal_symbols.hpp"

#include "eobjparse/sections/resource.hpp"

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

namespace {

bool parse_unsigned(std::string_view text, uint64_t& value) {
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    if (hex) text.remove_prefix(2);
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, hex ? 16 : 10);
    return result.ec == std::errc{} && result.ptr == end;
}

bool parse_wide_uint64(std::string_view text, uint64_t& value) {
    // 0x17 stores binary64. Keep integer spellings outside the safe range
    // in the existing 0x24 token, before strtod can discard the low bits.
    return parse_unsigned(text, value) &&
           value >= (uint64_t{1} << std::numeric_limits<double>::digits);
}

bool parse_resource_directive(std::string_view line,
                              edk::ids::ResourceKind& out_kind,
                              std::string_view& out_rest) {
    struct Entry {
        std::string_view kw;
        edk::ids::ResourceKind kind;
    };
    static constexpr Entry kDirectives[] = {
        {".图片资源", edk::ids::ResourceKind::Picture},
        {".声音资源", edk::ids::ResourceKind::Sound},
        {".图片", edk::ids::ResourceKind::Picture},
        {".声音", edk::ids::ResourceKind::Sound},
        {".资源", edk::ids::ResourceKind::Picture},
    };
    for (const auto& e : kDirectives) {
        if (starts_with_directive(line, e.kw)) {
            out_kind = e.kind;
            out_rest = line.substr(e.kw.size());
            return true;
        }
    }
    return false;
}

bool parse_resource_placeholder_bytes(std::string_view val, size_t& out_bytes) {
    val = trim_ascii_sv(val);
    if (!val.empty() && val.front() != '<') {
        // 新格式：资源表内容列只显示字节数
        std::string_view num = val;
        static constexpr std::string_view kSuffix = "字节";
        if (num.ends_with(kSuffix)) num.remove_suffix(kSuffix.size());
        num = trim_ascii_sv(num);
        if (num.empty()) return false;
        size_t n = 0u;
        const auto res = std::from_chars(num.data(), num.data() + num.size(), n, 10);
        if (res.ec != std::errc{} || res.ptr != num.data() + num.size()) return false;
        out_bytes = n;
        return true;
    }
    if (val.size() < 6u || val.front() != '<' || val.back() != '>') return false;
    std::string_view inner = trim_ascii_sv(val.substr(1u, val.size() - 2u));
    static constexpr std::string_view kPrefixes[] = {"图片", "声音", "二进制", "资源"};
    bool matched_prefix = false;
    for (std::string_view p : kPrefixes) {
        if (inner.starts_with(p)) {
            inner.remove_prefix(p.size());
            matched_prefix = true;
            break;
        }
    }
    if (!matched_prefix) return false;
    inner = trim_ascii_sv(inner);
    static constexpr std::string_view kSuffix = "字节";
    if (!inner.ends_with(kSuffix)) return false;
    inner.remove_suffix(kSuffix.size());
    inner = trim_ascii_sv(inner);
    if (inner.empty()) return false;
    size_t n = 0u;
    const auto res = std::from_chars(inner.data(), inner.data() + inner.size(), n, 10);
    if (res.ec != std::errc{} || res.ptr != inner.data() + inner.size()) return false;
    out_bytes = n;
    return true;
}

} // namespace

bool commit_resources_source(eobjparse::Project& proj,
                             std::string_view source_utf8,
                             CodeCommitResult& out_result) {
    out_result = CodeCommitResult{};
    out_result.ok = false;

    const auto charset = proj.Charset();
    std::vector<eobjparse::sections::ResourceConstant> preserved;
    std::vector<const eobjparse::sections::ResourceConstant*> existing_visible;
    std::unordered_map<std::string, size_t> existing_by_name;
    std::unordered_set<std::string> non_res_visible_names;
    preserved.reserve(proj.resource.constants.size());

    for (const auto& c : proj.resource.constants) {
        const bool is_bin =
            (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound);
        if (c.hidden || !is_bin) {
            preserved.push_back(c);
            if (!c.hidden && !c.name.empty()) {
                non_res_visible_names.insert(c.name);
            }
        } else {
            if (!c.name.empty()) {
                existing_by_name.try_emplace(c.name, existing_visible.size());
            }
            existing_visible.push_back(&c);
        }
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);
    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    std::unordered_set<std::string> incoming_names;
    for (const auto& raw_line : lines) {
        const std::string_view t = trim_ascii_sv(raw_line);
        edk::ids::ResourceKind dk = edk::ids::ResourceKind::Picture;
        std::string_view rest;
        if (!parse_resource_directive(t, dk, rest)) continue;
        const auto fields = split_decl_fields(rest, 4, true);
        if (!fields.empty() && !fields[0].empty()) incoming_names.insert(fields[0]);
    }

    std::unordered_set<size_t> claimed_existing;
    std::unordered_set<std::string> emitted_names;
    size_t visible_row_idx = 0;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;

        edk::ids::ResourceKind dir_kind = edk::ids::ResourceKind::Picture;
        std::string_view rest;
        if (!parse_resource_directive(t, dir_kind, rest)) continue;

        const auto fields = split_decl_fields(rest, 4, true);
        if (fields.empty() || fields[0].empty()) {
            out_result.diagnostics.push_back({ln, "E6001", "资源声明缺少名称", {}});
            ++visible_row_idx;
            continue;
        }
        const std::string& name = fields[0];
        if (non_res_visible_names.count(name) != 0u) {
            out_result.diagnostics.push_back({ln, "E6003", "资源“" + name + "”与已有常量重名", name});
            ++visible_row_idx;
            continue;
        }
        if (!emitted_names.insert(name).second) {
            out_result.diagnostics.push_back({ln, "E6003", "资源“" + name + "”重复声明", name});
            ++visible_row_idx;
            continue;
        }

        const std::string_view val_sv = fields.size() > 1 ? trim_ascii_sv(fields[1]) : std::string_view{};
        size_t placeholder_bytes = 0u;
        const bool has_placeholder = parse_resource_placeholder_bytes(val_sv, placeholder_bytes);

        const eobjparse::sections::ResourceConstant* matched = nullptr;
        if (auto it = existing_by_name.find(name);
            it != existing_by_name.end() && !claimed_existing.count(it->second)) {
            claimed_existing.insert(it->second);
            matched = existing_visible[it->second];
        } else if (has_placeholder) {
            // 在资源表第 0 列直接改名时，按同行序/载荷字节数承接原二进制载荷与原始 0x28/0x38 ID
            auto can_claim_renamed = [&](size_t k) -> bool {
                if (k >= existing_visible.size() || claimed_existing.count(k)) return false;
                const auto* old = existing_visible[k];
                if (incoming_names.count(old->name) != 0u) return false;
                return binary_resource_payload_span(*old).size() == placeholder_bytes;
            };
            if (can_claim_renamed(visible_row_idx)) {
                claimed_existing.insert(visible_row_idx);
                matched = existing_visible[visible_row_idx];
            } else {
                for (size_t k = 0; k < existing_visible.size(); ++k) {
                    if (can_claim_renamed(k)) {
                        claimed_existing.insert(k);
                        matched = existing_visible[k];
                        break;
                    }
                }
            }
        }

        eobjparse::sections::ResourceConstant c;
        const bool is_public = (fields.size() > 2 && fields[2].find("公开") != std::string::npos);
        if (matched) {
            c = *matched;
            c.name = name;
            c.type = static_cast<uint16_t>(
                (c.type & ~(eobjparse::sections::kConstantPublicFlag | 0x01u)) |
                (is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u));
            c.hidden = (c.type & eobjparse::sections::kConstantHiddenFlag) != 0u;
            c.remark = fields.size() > 3 ? fields[3] : std::string{};
            if (c.rawValue.empty()) {
                c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
                c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, charset);
            }
            c.rawBody.clear();
            c.complete = true;
        } else {
            const uint32_t hi = (dir_kind == edk::ids::ResourceKind::Sound)
                                    ? ((3u << 28u) | edk::ids::kKindResource)
                                    : ((2u << 28u) | edk::ids::kKindResource);
            c.id = id_alloc.next(hi);
            c.kind = dir_kind;
            c.name = name;
            c.type = is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u;
            c.hidden = false;
            c.remark = fields.size() > 3 ? fields[3] : std::string{};
            c.decodedValue = eobjparse::sections::ConstantValue{};
            c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
            c.decodedValue.binary.clear();
            c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, charset);
            c.rawBody.clear();
            c.complete = true;
        }

        preserved.push_back(std::move(c));
        ++visible_row_idx;
    }

    if (!out_result.diagnostics.empty()) {
        out_result.ok = false;
        return false;
    }

    id_alloc.commit_to(proj);
    proj.resource.present = true;
    proj.resource.constants = std::move(preserved);
    proj.resource.rawConstantCollection.clear();
    out_result.ok = true;
    return true;
}

bool commit_constants_source(eobjparse::Project& proj,
                             edk::ids::ResourceKind kind,
                             std::string_view source_utf8,
                             CodeCommitResult& out_result,
                             const SdkMetadataIndex* sdk) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    if (kind != edk::ids::ResourceKind::Constant) {
        return commit_resources_source(proj, source_utf8, out_result);
    }

    const auto charset = proj.Charset();
    std::unordered_map<std::string, eobjparse::sections::ResourceConstant> existing;
    std::vector<const eobjparse::sections::ResourceConstant*> existing_visible;
    std::vector<eobjparse::sections::ResourceConstant> preserved;
    for (const auto& c : proj.resource.constants) {
        if (c.hidden || c.kind != kind) {
            preserved.push_back(c);
        } else {
            existing_visible.push_back(&c);
            if (!c.name.empty()) existing.emplace(c.name, c);
        }
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    std::unordered_set<std::string> incoming_names;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (!starts_with_directive(t, ".常量")) continue;
        const auto fields = split_decl_fields(t.substr(std::string_view(".常量").size()), 4, true);
        if (!fields.empty() && !fields[0].empty()) incoming_names.insert(fields[0]);
    }
    std::unordered_set<size_t> claimed_existing;
    auto text_byte_len = [](const std::string& s) noexcept -> size_t {
        const size_t p = s.find('\0');
        return p == std::string::npos ? s.size() : p;
    };
    size_t visible_row_idx = 0;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;
        if (!starts_with_directive(t, ".常量")) continue;

        const auto fields = split_decl_fields(t.substr(std::string_view(".常量").size()), 4, true);
        if (fields.empty() || fields[0].empty()) {
            out_result.diagnostics.push_back({ln, "E6001", "常量声明缺少名称", {}});
            ++visible_row_idx;
            continue;
        }
        if (fields[0] == "程序版本" && fields.size() > 3 &&
            fields[3].find("暂无工程常量") != std::string::npos) {
            continue;
        }

        eobjparse::sections::ResourceConstant c;
        c.kind = edk::ids::ResourceKind::Constant;
        c.name = fields[0];
        bool dup_const = false;
        for (const auto& prev_c : preserved) {
            if (!prev_c.hidden && prev_c.name == c.name) {
                dup_const = true;
                out_result.diagnostics.push_back(
                    {ln, "E6003",
                     prev_c.kind == edk::ids::ResourceKind::Constant
                         ? ("常量“" + c.name + "”重复声明")
                         : ("常量“" + c.name + "”与已有资源重名"),
                     c.name});
                break;
            }
        }
        if (!dup_const) {
            if (auto it = existing.find(c.name); it != existing.end()) c.id = it->second.id;
            else c.id = id_alloc.next(0x18000000u);
        } else {
            c.id = id_alloc.next(0x18000000u);
        }
        c.type = (fields.size() > 2 && fields[2].find("公开") != std::string::npos) ? eobjparse::sections::kConstantPublicFlag : 0x00u;
        if (fields.size() > 3) c.remark = fields[3];

        const std::string_view val_sv = fields.size() > 1 ? trim_ascii_sv(fields[1]) : std::string_view{};
        using CVK = eobjparse::sections::ConstantValue::Kind;
        bool reused_raw_value = false;
        size_t placeholder_len = 0;
        if (val_sv.empty()) {
            c.decodedValue.kind = CVK::Empty;
        } else if (is_constant_length_placeholder(val_sv, &placeholder_len)) {
            const eobjparse::sections::ResourceConstant* matched = nullptr;
            if (auto it = existing.find(c.name);
                it != existing.end() && it->second.decodedValue.kind == CVK::Text) {
                matched = &it->second;
                for (size_t k = 0; k < existing_visible.size(); ++k) {
                    if (existing_visible[k]->name == c.name) {
                        claimed_existing.insert(k);
                        break;
                    }
                }
            } else {
                // 支持在常量表第 0 列重命名长文本常量时按同行序/字节长度承接原文本
                auto can_claim_renamed = [&](size_t k) -> bool {
                    if (k >= existing_visible.size() || claimed_existing.count(k)) return false;
                    const auto* old = existing_visible[k];
                    if (incoming_names.count(old->name)) return false;
                    return old->decodedValue.kind == CVK::Text &&
                           text_byte_len(old->decodedValue.text) == placeholder_len;
                };
                if (can_claim_renamed(visible_row_idx)) {
                    claimed_existing.insert(visible_row_idx);
                    matched = existing_visible[visible_row_idx];
                } else {
                    for (size_t k = 0; k < existing_visible.size(); ++k) {
                        if (can_claim_renamed(k)) {
                            claimed_existing.insert(k);
                            matched = existing_visible[k];
                            break;
                        }
                    }
                }
                if (matched && !dup_const) c.id = matched->id;
            }
            if (matched) {
                c.decodedValue = matched->decodedValue;
                if ((matched->type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                    constant_text_uses_length_placeholder(c.decodedValue.text)) {
                    c.type |= eobjparse::sections::kConstantLongTextFlag;
                }
                if (!matched->rawValue.empty()) {
                    c.rawValue = matched->rawValue;
                    reused_raw_value = true;
                }
            } else {
                out_result.diagnostics.push_back(
                    {ln, "E6002", "长文本占位符未关联原常量内容，请双击单元格在多行编辑器中输入: " + c.name, c.name});
                ++visible_row_idx;
                continue;
            }
        } else if (val_sv == "真" || val_sv == "假") {
            c.decodedValue.kind = CVK::Boolean;
            c.decodedValue.booleanRaw = (val_sv == "真") ? 0xFFFFu : 0x0000u;
        } else if (detail::is_quoted_easy_literal(val_sv)) {
            c.decodedValue.kind = CVK::Text;
            c.decodedValue.text = unquote_easy_literal(val_sv);
            c.decodedValue.textHasNul = true;
            c.decodedValue.textLengthZero = false;
            if (constant_text_uses_length_placeholder(c.decodedValue.text)) {
                c.type |= eobjparse::sections::kConstantLongTextFlag;
            }
        } else if (val_sv.size() >= 2 && val_sv.front() == '[' && val_sv.back() == ']') {
            double serial = 0.0;
            if (!easy_lang::parse_statement_ole_datetime(val_sv.substr(1, val_sv.size() - 2), serial)) {
                out_result.diagnostics.push_back({ln, "E6002", "无效的日期时间常量值: " + std::string(val_sv), c.name});
                ++visible_row_idx;
                continue;
            }
            c.decodedValue.kind = CVK::DateTime;
            c.decodedValue.dateTime = serial;
        } else {
            uint64_t u64 = 0;
            if (parse_wide_uint64(val_sv, u64)) {
                c.decodedValue.kind = CVK::UInt64;
                c.decodedValue.uint64Value = u64;
            } else {
                char* endp = nullptr;
                const std::string vs(val_sv);
                const double d = std::strtod(vs.c_str(), &endp);
                if (endp && *endp == '\0') {
                    c.decodedValue.kind = CVK::Number;
                    c.decodedValue.number = d;
                } else {
                    // 未加引号的文本回退存为文本常量
                    c.decodedValue.kind = CVK::Text;
                    c.decodedValue.text = vs;
                    c.decodedValue.textHasNul = true;
                    c.decodedValue.textLengthZero = false;
                    if (constant_text_uses_length_placeholder(c.decodedValue.text)) {
                        c.type |= eobjparse::sections::kConstantLongTextFlag;
                    }
                }
            }
        }

        if (!reused_raw_value) {
            c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, charset);
        }
        c.rawBody.clear();
        c.complete = true;
        preserved.push_back(std::move(c));
        ++visible_row_idx;
    }

    if (!out_result.diagnostics.empty()) {
        out_result.ok = false;
        return false;
    }

    if (proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp &&
        !proj.resource.forms.empty()) {
        // Commit the edited text and component identities together. Do not
        // detach a designer from its resources on an invalid constants edit.
        eobjparse::Project staged;
        staged.program.allocatedId = id_alloc.cursor;
        staged.resource.forms = proj.resource.forms;
        staged.resource.constants = std::move(preserved);
        for (size_t i = 0; i < staged.resource.forms.size(); ++i) {
            const auto& f = staged.resource.forms[i];
            if (!eobjparse::universal::style(staged.resource, f) ||
                !(sdk ? sync_universal_form(staged, i, *sdk)
                      : sync_universal_form(staged, i, SdkMetadataIndex{}))) {
                out_result.ok = false;
                out_result.diagnostics.push_back({1, "E6005", f.name + " 的布局或样式无效，请保留设计器所用的文本常量", {}});
                return false;
            }
        }
        proj.resource.forms = std::move(staged.resource.forms);
        preserved = std::move(staged.resource.constants);
        id_alloc.cursor = staged.program.allocatedId;
    }
    id_alloc.commit_to(proj);
    proj.resource.present = true;
    proj.resource.constants = std::move(preserved);
    proj.resource.rawConstantCollection.clear();
    out_result.ok = true;
    return true;
}

} // namespace easycore_ide::core
