#include "ide_project_store_internal.hpp"

#include "edk/ids.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <new>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

bool rename_assembly(eobjparse::Project& raw,
                     size_t asm_index,
                     const std::string& new_name_utf8,
                     std::string& out_error) {
    out_error.clear();
    if (asm_index >= raw.program.assemblies.size()) {
        out_error = "程序集索引越界";
        return false;
    }
    if (raw.program.assemblies[asm_index].IsWindow()) {
        out_error = "窗口程序集不能直接重命名，请重命名对应的窗口";
        return false;
    }
    const std::string name = store_detail::trim_utf8(new_name_utf8);
    if (name.empty()) {
        out_error = "程序集名称不能为空";
        return false;
    }
    if (name.find_first_of("\r\n,") != std::string::npos) {
        out_error = "程序集名称不能包含逗号或换行符";
        return false;
    }
    for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
        if (i != asm_index && raw.program.assemblies[i].name == name) {
            out_error = "已存在同名程序集或类模块：" + name;
            return false;
        }
    }
    raw.program.assemblies[asm_index].name = name;
    return true;
}

bool delete_assembly(eobjparse::Project& raw,
                     size_t asm_index,
                     std::string& out_error) {
    out_error.clear();
    if (asm_index >= raw.program.assemblies.size()) {
        out_error = "程序集索引越界";
        return false;
    }
    const auto& target_asm = raw.program.assemblies[asm_index];
    if (target_asm.IsWindow()) {
        out_error = "窗口程序集不能直接删除，请删除对应的窗口";
        return false;
    }
    const bool is_winform_target =
        !raw.hasSystemInfo ||
        raw.systemInfo.target == eobjparse::sections::CompileTarget::WindowsForm;
    if ((!is_winform_target || raw.resource.forms.empty()) && raw.program.assemblies.size() <= 1u) {
        out_error = "工程至少需要保留一个程序集，不能删除最后一个程序集";
        return false;
    }

    const uint32_t asm_id = target_asm.id;
    std::unordered_set<uint32_t> removed_asm_ids{asm_id};
    std::unordered_set<uint32_t> removed_member_ids(target_asm.members.begin(), target_asm.members.end());

    std::unordered_set<uint32_t> erased_handlers;
    store_detail::erase_handlers_and_sync_pkg(raw, removed_asm_ids, removed_member_ids, erased_handlers);

    raw.program.assemblies.erase(raw.program.assemblies.begin() + static_cast<std::ptrdiff_t>(asm_index));

    if (raw.auxInfo2.present) {
        raw.auxInfo2.records.erase(
            std::remove_if(raw.auxInfo2.records.begin(), raw.auxInfo2.records.end(),
                           [asm_id](const eobjparse::sections::ClassPublicityRecord& r) {
                               return r.classId == asm_id;
                           }),
            raw.auxInfo2.records.end());
    }

    if (raw.program.mainMethod != 0u && erased_handlers.count(raw.program.mainMethod) != 0u) {
        uint32_t replacement = 0u;
        for (const auto& h : raw.program.handlers) {
            if (h.name == "_启动子程序") {
                const auto* owner = raw.program.FindAssembly(h.assembly);
                if (!owner || owner->IsOrdinary()) {
                    replacement = h.id;
                    break;
                }
                if (replacement == 0u) replacement = h.id;
            }
        }
        raw.program.mainMethod = replacement;
    }
    return true;
}

std::vector<BinaryResourceItem> list_binary_resources(const eobjparse::Project& raw,
                                                      edk::ids::ResourceKind kind) {
    std::vector<BinaryResourceItem> out;
    for (const auto& c : raw.resource.constants) {
        if (c.hidden || c.kind != kind) continue;
        BinaryResourceItem item;
        item.id = c.id;
        item.kind = c.kind;
        item.name = c.name;
        item.remark = c.remark;
        item.is_public = eobjparse::sections::IsConstantPublic(c.type);
        const auto payload = binary_resource_payload_span(c);
        if (!payload.empty()) {
            item.data.assign(payload.data(), payload.data() + payload.size());
        }
        out.push_back(std::move(item));
    }
    return out;
}

std::vector<BinaryResourceItem> list_all_binary_resources(const eobjparse::Project& raw) {
    std::vector<BinaryResourceItem> out;
    for (const auto& c : raw.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        BinaryResourceItem item;
        item.id = c.id;
        item.kind = c.kind;
        item.name = c.name;
        item.remark = c.remark;
        item.is_public = eobjparse::sections::IsConstantPublic(c.type);
        const auto payload = binary_resource_payload_span(c);
        if (!payload.empty()) {
            item.data.assign(payload.data(), payload.data() + payload.size());
        }
        out.push_back(std::move(item));
    }
    return out;
}

bool upsert_binary_resource(eobjparse::Project& raw,
                            const BinaryResourceItem& item,
                            uint32_t& out_id,
                            std::string& out_error) {
    out_id = 0u;
    out_error.clear();
    if (item.kind != edk::ids::ResourceKind::Picture &&
        item.kind != edk::ids::ResourceKind::Sound) {
        out_error = "二进制资源仅支持图片资源或声音资源";
        return false;
    }
    const std::string name = store_detail::trim_utf8(item.name);
    if (name.empty()) {
        out_error = "资源名称不能为空";
        return false;
    }
    if (name.find_first_of("\r\n,") != std::string::npos) {
        out_error = "资源名称不能包含逗号或换行符";
        return false;
    }

    size_t existing_idx = std::string::npos;
    edk::ids::ResourceKind effective_kind = item.kind;
    if (item.id != 0u) {
        for (size_t i = 0; i < raw.resource.constants.size(); ++i) {
            if (raw.resource.constants[i].id == item.id) {
                existing_idx = i;
                break;
            }
        }
        if (existing_idx != std::string::npos) {
            const auto cur_kind = raw.resource.constants[existing_idx].kind;
            if (cur_kind != edk::ids::ResourceKind::Picture &&
                cur_kind != edk::ids::ResourceKind::Sound) {
                out_error = "资源 ID 对应的条目不是二进制资源";
                return false;
            }
            // 编辑/替换已有资源时保留其原始 ID 高字节（0x28 或 0x38），确保旧代码与字节码引用不断裂
            effective_kind = cur_kind;
        }
    }

    for (size_t i = 0; i < raw.resource.constants.size(); ++i) {
        if (i == existing_idx) continue;
        const auto& c = raw.resource.constants[i];
        if (!c.hidden && c.name == name) {
            out_error = "已存在同名常量或资源：" + name;
            return false;
        }
    }

    eobjparse::sections::ResourceConstant rc;
    if (existing_idx != std::string::npos) {
        rc = raw.resource.constants[existing_idx];
        rc.type = static_cast<uint16_t>((rc.type & ~(eobjparse::sections::kConstantPublicFlag | 0x01u)) |
                                        (item.is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u));
    } else {
        const uint32_t serial = store_detail::next_project_serial(raw);
        // 高 4 位：2 = Picture (0x28xxxxxx)，3 = Sound (0x38xxxxxx)；组类型均为 kKindResource (0x08000000)
        const uint32_t hi = (effective_kind == edk::ids::ResourceKind::Picture)
                                ? ((2u << 28u) | edk::ids::kKindResource)
                                : ((3u << 28u) | edk::ids::kKindResource);
        rc.id = edk::ids::SetLow24(hi, serial);
        raw.program.allocatedId = serial + 1u;
        rc.type = item.is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u;
    }
    rc.kind = effective_kind;
    rc.hidden = (rc.type & eobjparse::sections::kConstantHiddenFlag) != 0u;
    rc.name = name;
    rc.remark = item.remark;
    try {
        rc.decodedValue = eobjparse::sections::ConstantValue{};
        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
        if (!item.data.empty()) {
            rc.decodedValue.binary.assign(item.data.data(), item.data.size());
        } else {
            rc.decodedValue.binary.clear();
        }
        rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw.Charset());
    } catch (const std::bad_alloc&) {
        out_error = "内存不足，无法保存该资源（" + std::to_string(item.data.size() / (1024u * 1024u)) +
                    " MB），建议减小体积或改用外部文件加载";
        return false;
    }
    rc.rawBody.clear();
    rc.complete = true;

    const uint32_t saved_id = rc.id;
    if (existing_idx != std::string::npos) {
        raw.resource.constants[existing_idx] = std::move(rc);
    } else {
        raw.resource.constants.push_back(std::move(rc));
    }
    raw.resource.rawConstantCollection.clear();
    raw.resource.present = true;
    store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ProgramResource);

    out_id = saved_id;
    return true;
}

bool delete_binary_resource(eobjparse::Project& raw,
                            uint32_t res_id,
                            std::string& out_error) {
    out_error.clear();
    if (res_id == 0u) {
        out_error = "无效的资源 ID";
        return false;
    }
    auto it = std::find_if(raw.resource.constants.begin(), raw.resource.constants.end(),
                           [res_id](const eobjparse::sections::ResourceConstant& c) {
                               return c.id == res_id;
                           });
    if (it == raw.resource.constants.end()) {
        out_error = "未找到指定的资源项";
        return false;
    }
    raw.resource.constants.erase(it);
    raw.resource.rawConstantCollection.clear();
    return true;
}

const char* detect_binary_resource_format(const uint8_t* data,
                                          size_t size,
                                          edk::ids::ResourceKind /*kind*/) noexcept {
    if (!data || size == 0u) return "(无)";
    if (size >= 8u && data[0] == 0x89u && data[1] == 'P' && data[2] == 'N' && data[3] == 'G' &&
        data[4] == 0x0Du && data[5] == 0x0Au && data[6] == 0x1Au && data[7] == 0x0Au) {
        return "PNG";
    }
    if (size >= 3u && data[0] == 0xFFu && data[1] == 0xD8u && data[2] == 0xFFu) {
        return "JPEG";
    }
    if (size >= 2u && data[0] == 'B' && data[1] == 'M') {
        return "BMP";
    }
    if (size >= 6u && data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8' &&
        (data[4] == '7' || data[4] == '9') && data[5] == 'a') {
        return "GIF";
    }
    if (size >= 4u && data[0] == 0x00u && data[1] == 0x00u &&
        data[2] == 0x01u && data[3] == 0x00u) {
        return "ICO";
    }
    if (size >= 4u && data[0] == 0x00u && data[1] == 0x00u &&
        data[2] == 0x02u && data[3] == 0x00u) {
        return "CUR";
    }
    if (size >= 12u && std::memcmp(data, "RIFF", 4u) == 0 &&
        std::memcmp(data + 8u, "WEBP", 4u) == 0) {
        return "WEBP";
    }
    if (size >= 12u && std::memcmp(data, "RIFF", 4u) == 0 &&
        std::memcmp(data + 8u, "WAVE", 4u) == 0) {
        return "WAV";
    }
    if (size >= 4u && std::memcmp(data, "MThd", 4u) == 0) {
        return "MIDI";
    }
    if (size >= 4u && std::memcmp(data, "OggS", 4u) == 0) {
        return "OGG";
    }
    if (size >= 4u && std::memcmp(data, "fLaC", 4u) == 0) {
        return "FLAC";
    }
    if ((size >= 3u && std::memcmp(data, "ID3", 3u) == 0) ||
        (size >= 2u && data[0] == 0xFFu && (data[1] & 0xE0u) == 0xE0u)) {
        return "MP3";
    }
    if (size >= 12u && std::memcmp(data, "FORM", 4u) == 0 &&
        (std::memcmp(data + 8u, "AIFF", 4u) == 0 || std::memcmp(data + 8u, "AIFC", 4u) == 0)) {
        return "AIFF";
    }
    if (size >= 12u && std::memcmp(data + 4u, "ftyp", 4u) == 0) {
        return "M4A";
    }
    if (size >= 16u && data[0] == 0x30u && data[1] == 0x26u && data[2] == 0xB2u &&
        data[3] == 0x75u && data[4] == 0x8Eu && data[5] == 0x66u && data[6] == 0xCFu &&
        data[7] == 0x11u) {
        return "WMA";
    }
    if (size >= 2u && data[0] == 0xFFu && (data[1] & 0xF6u) == 0xF0u) {
        return "AAC";
    }
    if (size >= 4u && data[0] == 'P' && data[1] == 'K' && data[2] == 0x03u && data[3] == 0x04u) {
        return "ZIP";
    }
    if (size >= 4u && std::memcmp(data, "%PDF", 4u) == 0) {
        return "PDF";
    }
    return "二进制数据";
}

size_t count_utf8_codepoints(std::string_view utf8) noexcept {
    size_t count = 0u;
    for (unsigned char ch : utf8) {
        if ((ch & 0xC0u) != 0x80u) ++count;
    }
    return count;
}

void split_program_description_and_remark(std::string_view combined,
                                          std::string& out_description,
                                          std::string& out_remark) {
    if (const size_t pos = combined.find(kProgramRemarkSeparator); pos != std::string_view::npos) {
        out_description.assign(combined.substr(0u, pos));
        out_remark.assign(combined.substr(pos + kProgramRemarkSeparator.size()));
        return;
    }
    constexpr std::string_view kLfSep = "\n@备注:\n";
    if (const size_t pos = combined.find(kLfSep); pos != std::string_view::npos) {
        out_description.assign(combined.substr(0u, pos));
        out_remark.assign(combined.substr(pos + kLfSep.size()));
        return;
    }
    out_description.assign(combined);
    out_remark.clear();
}

std::string join_program_description_and_remark(std::string_view description,
                                                std::string_view remark) {
    std::string out(description);
    if (!remark.empty()) {
        out.append(kProgramRemarkSeparator);
        out.append(remark);
    }
    return out;
}

bool validate_ico_bytes(const uint8_t* data,
                        size_t size,
                        uint16_t* out_image_count,
                        std::string* out_error) {
    if (out_image_count) *out_image_count = 0u;
    if (out_error) out_error->clear();
    constexpr size_t kMaxIconBytes = 16u * 1024u * 1024u;
    if (!data || size < 6u) {
        if (out_error) *out_error = "图标文件为空或头长度不足 6 字节";
        return false;
    }
    if (size > kMaxIconBytes) {
        if (out_error) *out_error = "图标文件超过 16 MB 上限";
        return false;
    }
    auto rd_u16 = [](const uint8_t* p) noexcept -> uint16_t {
        return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                     (static_cast<uint16_t>(p[1]) << 8u));
    };
    auto rd_u32 = [](const uint8_t* p) noexcept -> uint32_t {
        return static_cast<uint32_t>(p[0]) |
               (static_cast<uint32_t>(p[1]) << 8u) |
               (static_cast<uint32_t>(p[2]) << 16u) |
               (static_cast<uint32_t>(p[3]) << 24u);
    };
    if (rd_u16(data) != 0u || rd_u16(data + 2u) != 1u) {
        if (out_error) *out_error = "不是有效的 Windows ICO 图标文件";
        return false;
    }
    const uint16_t count = rd_u16(data + 4u);
    if (count == 0u || static_cast<size_t>(count) > (size - 6u) / 16u) {
        if (out_error) *out_error = "ICO 图标目录项数量无效";
        return false;
    }
    for (uint16_t i = 0u; i < count; ++i) {
        const uint8_t* entry = data + 6u + static_cast<size_t>(i) * 16u;
        const uint32_t img_size = rd_u32(entry + 8u);
        const uint32_t img_off = rd_u32(entry + 12u);
        if (img_size == 0u || img_off > size || img_size > size - img_off) {
            if (out_error) *out_error = "ICO 图标内嵌图像数据越界或损坏";
            return false;
        }
    }
    if (out_image_count) *out_image_count = count;
    return true;
}

bool load_project_icon_from_file(const std::string& ico_path_utf8,
                                 eobjparse::bytes& out_icon_bytes,
                                 std::string& out_error) {
    out_icon_bytes.clear();
    out_error.clear();
    if (ico_path_utf8.empty()) {
        out_error = "图标文件路径为空";
        return false;
    }
    const std::filesystem::path fsp = utf8_to_fs_path(ico_path_utf8);
    std::ifstream ifs(fsp, std::ios::binary | std::ios::ate);
    if (!ifs) {
        out_error = "无法打开图标文件：" + ico_path_utf8;
        return false;
    }
    const std::streamoff sz = ifs.tellg();
    constexpr std::streamoff kMaxIconBytes = static_cast<std::streamoff>(16u * 1024u * 1024u);
    if (sz <= 0 || sz > kMaxIconBytes) {
        out_error = "图标文件为空或超过 16 MB 上限";
        return false;
    }
    const size_t n = static_cast<size_t>(sz);
    eobjparse::bytes buf(n);
    ifs.seekg(0, std::ios::beg);
    ifs.read(reinterpret_cast<char*>(buf.mutable_data()), static_cast<std::streamsize>(n));
    if (ifs.gcount() != static_cast<std::streamsize>(n)) {
        out_error = "读取图标文件不完整：" + ico_path_utf8;
        return false;
    }
    if (!validate_ico_bytes(buf.data(), buf.size(), nullptr, &out_error)) {
        return false;
    }
    out_icon_bytes = std::move(buf);
    return true;
}

std::string format_project_icon_summary(const eobjparse::bytes& icon_bytes) {
    if (icon_bytes.empty()) return {};
    uint16_t count = 0u;
    const bool valid = validate_ico_bytes(icon_bytes.data(), icon_bytes.size(), &count, nullptr);
    char size_buf[48]{};
    if (icon_bytes.size() < 1024u) {
        std::snprintf(size_buf, sizeof(size_buf), "%zu 字节", icon_bytes.size());
    } else if (icon_bytes.size() < 1024u * 1024u) {
        std::snprintf(size_buf, sizeof(size_buf), "%.1f KB",
                      static_cast<double>(icon_bytes.size()) / 1024.0);
    } else {
        std::snprintf(size_buf, sizeof(size_buf), "%.2f MB",
                      static_cast<double>(icon_bytes.size()) / (1024.0 * 1024.0));
    }
    if (valid && count > 0u) {
        return "已嵌入自定义图标（" + std::to_string(count) + " 帧，" + size_buf + "）";
    }
    return std::string("已嵌入图标数据（") + size_buf + "）";
}

bool validate_compiler_plugin_name(std::string_view plugin_utf8,
                                   eobjparse::text::Charset charset,
                                   std::string& out_error) {
    out_error.clear();
    if (plugin_utf8.empty()) return true;
    if (plugin_utf8.find('\0') != std::string_view::npos) {
        out_error = "编译插件名称不能包含空字节";
        return false;
    }
    const std::string encoded = eobjparse::text::EncodeFromUtf8(plugin_utf8, charset);
    if (plugin_utf8.size() > eobjparse::sections::kUserInfoCompilerPluginBytes ||
        encoded.size() > eobjparse::sections::kUserInfoCompilerPluginBytes) {
        out_error = "编译插件名称长度不能超过 20 字节";
        return false;
    }
    return true;
}

bool apply_module_protection_change(eobjparse::Project& raw,
                                    std::string_view old_password_utf8,
                                    std::string_view new_password_utf8,
                                    std::string_view confirm_password_utf8,
                                    bool change_password,
                                    std::string_view hint_utf8,
                                    std::string& out_error) {
    out_error.clear();
    if (change_password) {
        if (raw.auxInfo3.HasPassword() && old_password_utf8 != raw.auxInfo3.password) {
            out_error = "易模块旧密码不正确";
            return false;
        }
        if (new_password_utf8 != confirm_password_utf8) {
            out_error = "易模块新密码与复核不一致";
            return false;
        }
        if (new_password_utf8.find('\0') != std::string_view::npos) {
            out_error = "易模块密码不能包含空字节";
            return false;
        }
    }
    if (count_utf8_codepoints(hint_utf8) > kMaxModulePasswordHintChars) {
        out_error = "易模块密码提示不能超过 500 字";
        return false;
    }
    const std::string encoded_hint = eobjparse::text::EncodeFromUtf8(hint_utf8, raw.Charset());
    if (hint_utf8.size() > kMaxModulePasswordHintBytes ||
        encoded_hint.size() > kMaxModulePasswordHintBytes) {
        out_error = "易模块密码提示超出 1024 字节上限";
        return false;
    }

    if (change_password) {
        raw.auxInfo3.password.assign(new_password_utf8);
    }
    raw.auxInfo3.hint.assign(hint_utf8);
    // 密码、提示、外部文件全塞在辅助段3，原版的段划分真是想到哪写到哪
    const bool need_aux3 = !raw.auxInfo3.password.empty() ||
                           !raw.auxInfo3.hint.empty() ||
                           !raw.auxInfo3.relatedExternalFiles.empty() ||
                           !raw.auxInfo3.extraTrailing.empty();
    raw.auxInfo3.present = need_aux3;
    if (need_aux3) {
        store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::AuxInfo3);
    }
    return true;
}

bool apply_source_password_change(IdeProjectDoc& doc,
                                  std::string_view old_password_utf8,
                                  std::string_view new_password_utf8,
                                  std::string_view confirm_password_utf8,
                                  bool change_password,
                                  std::string& out_error) {
    out_error.clear();
    if (!change_password) return true;
    const bool has_existing = !doc.source_password.empty();
    if (has_existing && old_password_utf8 != doc.source_password) {
        out_error = "源程序旧密码不正确";
        return false;
    }
    if (new_password_utf8 != confirm_password_utf8) {
        out_error = "源程序新密码与复核不一致";
        return false;
    }
    if (!new_password_utf8.empty()) {
        if (new_password_utf8.find('\0') != std::string_view::npos) {
            out_error = "源程序密码不能包含空字节";
            return false;
        }
        if (!utf8_lossless_in_gbk(new_password_utf8)) {
            out_error = "源程序密码须可用 GBK 无损表示（兼容 WTLE 源码加密外壳）";
            return false;
        }
    }
    doc.source_password.assign(new_password_utf8);
    doc.raw.wasEncrypted = !doc.source_password.empty();
    return true;
}

} // namespace easycore_ide::core
