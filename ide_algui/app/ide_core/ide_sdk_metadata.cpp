#include "ide_code_compiler_internal.hpp"
#include "ide_window_types.hpp"

#include "eobjparse/text.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

namespace {

eobjparse::text::Charset lib_charset_from_abi(edk::abi::lang lang) noexcept {
    switch (lang) {
        case edk::abi::lang::utf8:    return eobjparse::text::Charset::Utf8;
        case edk::abi::lang::big5:    return eobjparse::text::Charset::Big5;
        case edk::abi::lang::sjis_jp: return eobjparse::text::Charset::Sjis;
        case edk::abi::lang::english: return eobjparse::text::Charset::Ascii;
        case edk::abi::lang::gbk:
        default:                      return eobjparse::text::Charset::Gbk;
    }
}

std::string decode_cstr(const char* s, eobjparse::text::Charset cs) {
    if (!s || !s[0]) return {};
    return eobjparse::text::DecodeToUtf8(std::string_view(s), cs);
}

// 桥接与本机加载的元数据可能先于窗口库到达。只在 ERT 工程中重定向
// 已核对过的绝对类型引用，库自身的类型、命令编号及普通参数保持原样。
struct WindowReferences {
    const SdkMetadataIndex& index;
    bool ert = false;
    uint16_t win32 = 0;

    explicit WindowReferences(const SdkMetadataIndex& sdk) : index(sdk) {
        const auto* core = index.find_library_info(0);
        ert = core && edk::runtime::from_guid(core->guid) == edk::runtime::CoreKind::Ert;
        if (!ert) return;
        for (const auto& [slot, lib] : index.library_infos())
            if (slot && (!win32 || slot < win32) && edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid))
                win32 = slot;
    }

    // 返回值标识当前未加载所需的窗口库。恢复时先校验库和目标槽，避免覆盖同号本地类型。
    bool bind(uint16_t slot, uint32_t& id, bool restore = false) const {
        if (!ert || !slot || !id) return false;
        const auto* provider = index.find_library_info(slot);
        if (!provider) return false;
        if (restore) {
            const auto old = (id & 0x2000ffffu) | 0x10000u;
            if (win32 && edk::runtime::relocate_window_type(provider->guid, old, win32) == id)
                id = old;
            return false;
        }
        if (!win32) return edk::runtime::relocate_window_type(provider->guid, id, 1) != id;
        id = edk::runtime::relocate_window_type(provider->guid, id, win32);
        return false;
    }

    bool apply(SdkCommandMeta& command, bool restore = false) const {
        bool missing = bind(command.library_slot, command.return_type, restore);
        for (auto& arg : command.args) missing |= bind(command.library_slot, arg.type, restore);
        return missing;
    }

    void apply(SdkTypeMeta& type, bool restore = false) const {
        for (auto& property : type.properties) {
            // PropertyKind::Font 由 UnitPropertyDataType 统一映射为历史核心类型 0x00010004，
            // 在 ERT 工程中“字体”实际位于 win32 槽位；需把 win32 及所有扩展组件库的字体属性一并重绑。
            if (!property.is_element &&
                property.prop_kind == static_cast<int16_t>(edk::abi::PropertyKind::Font)) {
                if (ert && win32) {
                    const uint32_t win32_font =
                        ((static_cast<uint32_t>(win32) + 1u) << 16u) | (edk::abi::kFontDataType & 0xFFFFu);
                    if (restore) {
                        if (property.value_type == win32_font)
                            property.value_type = edk::abi::kFontDataType;
                    } else if (property.value_type == edk::abi::kFontDataType) {
                        property.value_type = win32_font;
                    }
                }
                continue;
            }
            bind(type.library_slot, property.value_type, restore);
        }
        for (auto& event : type.events) {
            bind(type.library_slot, event.return_type, restore);
            for (auto& arg : event.args) bind(type.library_slot, arg.type, restore);
        }
    }

    void before_replace(uint16_t slot, std::vector<SdkCommandMeta>& commands, std::vector<SdkTypeMeta>& types) const {
        if (!win32 || (slot && slot != win32)) return;
        for (auto& command : commands) apply(command, true);
        for (auto& type : types) apply(type, true);
    }
};

uint32_t qualify_sdk_type(uint32_t dt, uint16_t lib_slot) noexcept {
    if (dt == 0u) return 0u;
    if (edk::ids::IsLibraryDataType(dt) && (dt >> 16u) == 0u) {
        return dt | (static_cast<uint32_t>(lib_slot + 1u) << 16u);
    }
    return dt;
}

std::string decode_ary_spec(const uint8_t* spec) {
    if (!spec || spec[0] == 0 || spec[0] > 200) return {};
    const int dims = spec[0];
    std::string out;
    for (int i = 0; i < dims; ++i) {
        int32_t d = 0;
        std::memcpy(&d, spec + 1 + 4 * i, sizeof(int32_t));
        if (dims == 1 && d == 0) return "0";
        if (d > 0) out += std::to_string(d);
        if (i != dims - 1) out.push_back(',');
    }
    return out;
}

template <typename SlotPred>
void erase_slot_entries(std::vector<SdkCommandMeta>& commands,
                        std::vector<SdkTypeMeta>& types,
                        std::vector<SdkConstMeta>& consts,
                        std::vector<SdkAttrSchemaMeta>& attr_schemas,
                        SlotPred&& pred) {
    std::erase_if(commands, [&](const SdkCommandMeta& c) { return pred(c.library_slot); });
    std::erase_if(types, [&](const SdkTypeMeta& t) { return pred(t.library_slot); });
    std::erase_if(consts, [&](const SdkConstMeta& c) { return pred(c.library_slot); });
    std::erase_if(attr_schemas, [&](const SdkAttrSchemaMeta& a) {
        return a.origin == static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension) &&
               pred(a.library_slot);
    });
}

} // namespace

// SdkMetadataIndex 实现

SdkMetadataIndex::SdkMetadataIndex() {
    clear();
}

void SdkMetadataIndex::begin_batch() noexcept {
    ++batch_depth_;
}

void SdkMetadataIndex::end_batch() {
    if (batch_depth_ == 0u) return;
    --batch_depth_;
    if (batch_depth_ == 0u && lookup_dirty_) {
        rebuild_lookup_tables();
    }
}

void SdkMetadataIndex::flush_lookup_tables() {
    if (lookup_dirty_) {
        rebuild_lookup_tables();
    }
}

void SdkMetadataIndex::maybe_rebuild_lookup_tables(bool rebuild_now) {
    if (rebuild_now && batch_depth_ == 0u) {
        rebuild_lookup_tables();
    } else {
        lookup_dirty_ = true;
    }
}

void SdkMetadataIndex::clear() {
    global_commands_.clear();
    set_module_index({}, {});
    commands_.clear();
    types_.clear();
    consts_.clear();
    attr_schemas_.clear();
    live_slots_.clear();
    lib_infos_.clear();
    cmd_by_name_.clear();
    cmd_by_english_.clear();
    cmd_by_slot_id_.clear();
    type_by_name_.clear();
    type_by_low_name_.clear();
    type_by_id_.clear();
    const_by_name_.clear();
    const_by_low_name_.clear();
    const_by_id_.clear();
    lookup_dirty_ = false;
    window_refs_applied_ = false;
    seed_builtin_attr_schemas();
}

void SdkMetadataIndex::seed_builtin_attr_schemas() {
    std::erase_if(attr_schemas_, [](const SdkAttrSchemaMeta& a) {
        return a.origin == static_cast<uint8_t>(edk::attrs::Origin::SystemBuiltin);
    });
    for (const auto& item : edk::attrs::builtin_attr_schemas()) {
        attr_schemas_.push_back(make_sdk_attr_schema(item));
    }
}

const SdkAttrSchemaMeta* SdkMetadataIndex::find_attr_schema(std::string_view name_or_alias_utf8) const {
    const std::string norm = eobjparse::sections::NormalizeAttributeName(name_or_alias_utf8);
    if (norm.empty()) return nullptr;
    for (const auto& a : attr_schemas_) {
        if (edk::attrs::matches_attr_name(a.name, a.alias, norm)) return &a;
    }
    return nullptr;
}

void SdkMetadataIndex::add_library_metadata(uint16_t lib_slot,
                                            const edk::abi::lib_info* info,
                                            eobjparse::text::Charset project_charset,
                                            const std::string& file_path_utf8,
                                            bool rebuild_now) {
    if (!info) return;
    if (window_refs_applied_) {
        const WindowReferences refs(*this);
        if (refs.win32 && (!lib_slot || lib_slot == refs.win32)) {
            refs.before_replace(lib_slot, commands_, types_);
            window_refs_applied_ = false;
        }
    }
    const auto lib_cs = lib_charset_from_abi(info->m_nLanguage);

    // 移除该槽位旧元数据，以当前加载的 LIB_INFO 替换
    erase_slot_entries(commands_, types_, consts_, attr_schemas_,
                       [lib_slot](uint16_t s) { return s == lib_slot; });

    // 0. 库级元信息（含版本、OS 需求、作者信息块与路径）
    const edk::platform::platform_support_table* platform_tbl = nullptr;
    if (info->m_pfnNotify) {
        const auto ret = info->m_pfnNotify(edk::abi::NotifyLib::NasGetPlatformTable, 0, 0);
        const auto raw = static_cast<uintptr_t>(ret);
        if (ret != 0 && ret != edk::abi::Raw(edk::abi::NotifyResult::Err) &&
            raw >= 0x10000u && raw <= (static_cast<uintptr_t>(-1) - 0x10000u)) {
            const auto* candidate = reinterpret_cast<const edk::platform::platform_support_table*>(raw);
            if (edk::platform::is_valid_table(candidate)) platform_tbl = candidate;
        }
    }
    {
        SdkLibraryInfo li;
        li.slot = lib_slot;
        li.state = edk::abi::Raw(info->m_dwState);
        li.ext_os_mask = edk::platform::resolve_library_os(li.state, platform_tbl);
        li.language = static_cast<int32_t>(info->m_nLanguage);
        li.req_sys_major = info->m_nRqSysMajorVer;
        li.req_sys_minor = info->m_nRqSysMinorVer;
        li.file_path = file_path_utf8;
        if (!file_path_utf8.empty()) {
            const size_t sl = file_path_utf8.find_last_of("/\\");
            std::string fn = (sl == std::string::npos) ? file_path_utf8 : file_path_utf8.substr(sl + 1);
            const std::string low = to_lower_ascii(fn);
            if (low.ends_with(".fne") || low.ends_with(".fnl") || low.ends_with(".fnr")) fn.resize(fn.size() - 4);
            li.file_stem = std::move(fn);
        } else if (lib_slot == 0u) {
            li.file_stem = "ert";
        }
        li.name = decode_cstr(info->m_szName, lib_cs);
        li.guid = decode_cstr(info->m_szGuid, lib_cs);
        li.explain = decode_cstr(info->m_szExplain, lib_cs);
        li.major_ver = info->m_nMajorVersion;
        li.minor_ver = info->m_nMinorVersion;
        li.author = decode_cstr(info->m_szAuthor, lib_cs);
        li.zip_code = decode_cstr(info->m_szZipCode, lib_cs);
        li.address = decode_cstr(info->m_szAddress, lib_cs);
        li.phone = decode_cstr(info->m_szPhoto, lib_cs);
        li.qq_fax = decode_cstr(info->m_szFax, lib_cs);
        li.email = decode_cstr(info->m_szEmail, lib_cs);
        li.homepage = decode_cstr(info->m_szHomePage, lib_cs);
        li.other = decode_cstr(info->m_szOther, lib_cs);
        if (info->m_szzCategory) {
            const char* p = info->m_szzCategory;
            while (*p) {
                li.categories.push_back(decode_cstr(p, lib_cs));
                p += std::strlen(p) + 1;
            }
        }
        lib_infos_[lib_slot] = std::move(li);
    }

    // 1. 命令表
    if (info->m_pBeginCmdInfo && info->m_nCmdCount > 0) {
        for (int32_t k = 0; k < info->m_nCmdCount; ++k) {
            const edk::abi::cmd_info& e = info->m_pBeginCmdInfo[k];
            SdkCommandMeta m;
            m.library_slot = lib_slot;
            m.command_id = static_cast<uint32_t>(k);
            m.state = edk::abi::Raw(e.m_wState);
            m.syntax_key = e.m_wReserved;
            m.return_type = qualify_sdk_type(e.m_dtRetValType, lib_slot);
            m.arg_count = e.m_nArgCount;
            m.category = e.m_shtCategory;
            m.user_level = static_cast<int16_t>(e.m_shtUserLevel);
            m.hidden = e.m_shtCategory == -1 ||
                       edk::abi::HasFlag(e.m_wState, edk::abi::CommandState::Hidden | edk::abi::CommandState::Error);
            m.name = decode_cstr(e.m_szName, lib_cs);
            m.english = decode_cstr(e.m_szEgName, lib_cs);
            m.explain = decode_cstr(e.m_szExplain, lib_cs);

            if (e.m_pBeginArgInfo && e.m_nArgCount > 0) {
                m.args.reserve(static_cast<size_t>(e.m_nArgCount));
                for (int32_t n = 0; n < e.m_nArgCount; ++n) {
                    const edk::abi::arg_info& arg = e.m_pBeginArgInfo[n];
                    SdkArgMeta am;
                    am.type = qualify_sdk_type(arg.m_dtType, lib_slot);
                    am.state = edk::abi::Raw(arg.m_dwState);
                    am.name = decode_cstr(arg.m_szName, lib_cs);
                    am.explain = decode_cstr(arg.m_szExplain, lib_cs);
                    if (edk::abi::HasFlag(arg.m_dwState, edk::abi::ArgState::HasDefaultValue)) {
                        if ((arg.m_dtType & 0xFFFF0000u) == 0x80000000u && (arg.m_dtType & 0xFFu) == 1u) {
                            am.default_token.push_back(0x17u);
                            detail::push_f64(am.default_token, static_cast<double>(arg.m_nDefault));
                        } else if (arg.m_dtType == edk::abi::sdt_bool) {
                            am.default_token.push_back(0x18u);
                            detail::push_u16(am.default_token, arg.m_nDefault ? 0xFFFFu : 0x0000u);
                        } else if (arg.m_dtType == edk::abi::sdt_text && arg.m_nDefault != 0) {
                            const std::string def_u8 = decode_cstr(
                                reinterpret_cast<const char*>(static_cast<intptr_t>(arg.m_nDefault)), lib_cs);
                            detail::push_text_token(am.default_token, def_u8, project_charset);
                        }
                    }
                    m.args.push_back(std::move(am));
                }
            }
            const auto cmd_os = edk::platform::resolve_command_os(m.state, m.command_id, platform_tbl);
            m.ext_os_mask = cmd_os.mask;
            m.explicit_os_mask = cmd_os.explicit_mask;
            commands_.push_back(std::move(m));
        }
    }

    // 2. 数据类型表（含属性、成员/枚举元素、组件事件、方法索引）
    if (info->m_pDataType && info->m_nDataTypeCount > 0) {
        for (int32_t t_idx = 0; t_idx < info->m_nDataTypeCount; ++t_idx) {
            const edk::abi::lib_data_type_info& dt = info->m_pDataType[t_idx];
            SdkTypeMeta tm;
            tm.library_slot = lib_slot;
            tm.type_id = (static_cast<uint32_t>(lib_slot + 1u) << 16u) | static_cast<uint32_t>(t_idx + 1u);
            tm.state = edk::abi::Raw(dt.m_dwState);
            tm.name = decode_cstr(dt.m_szName, lib_cs);
            tm.english = decode_cstr(dt.m_szEgName, lib_cs);
            tm.explain = decode_cstr(dt.m_szExplain, lib_cs);
            tm.is_enum = edk::abi::HasFlag(dt.m_dwState, edk::abi::DataTypeState::Enum);
            tm.is_window_unit = edk::abi::HasFlag(dt.m_dwState, edk::abi::DataTypeState::WindowUnit);
            tm.hidden = edk::abi::HasFlag(dt.m_dwState, edk::abi::DataTypeState::Hidden | edk::abi::DataTypeState::Error);

            if (dt.m_pPropertyBegin && dt.m_nPropertyCount > 0) {
                for (int32_t i = 0; i < dt.m_nPropertyCount; ++i) {
                    const edk::abi::unit_property& prop = dt.m_pPropertyBegin[i];
                    if (edk::abi::HasFlag(prop.m_wState, edk::abi::PropertyState::Hidden) || !prop.m_szName) continue;
                    SdkPropertyMeta pm;
                    pm.owner_type = tm.type_id;
                    pm.member_id = static_cast<uint32_t>(i + 1);
                    pm.value_type = edk::abi::UnitPropertyDataType(prop.m_shtType);
                    pm.prop_state = edk::abi::Raw(prop.m_wState);
                    pm.prop_kind = static_cast<int16_t>(prop.m_shtType);
                    pm.is_element = false;
                    pm.name = decode_cstr(prop.m_szName, lib_cs);
                    pm.english = decode_cstr(prop.m_szEgName, lib_cs);
                    pm.explain = decode_cstr(prop.m_szExplain, lib_cs);
                    if (prop.m_szzPickStr && prop.m_szzPickStr[0] != '\0' &&
                        (prop.m_shtType == edk::abi::PropertyKind::PickSpecInt ||
                         prop.m_shtType == edk::abi::PropertyKind::PickInt ||
                         prop.m_shtType == edk::abi::PropertyKind::PickText ||
                         prop.m_shtType == edk::abi::PropertyKind::EditPickText)) {
                        const char* p = prop.m_szzPickStr;
                        while (*p) {
                            pm.pick_options.push_back(decode_cstr(p, lib_cs));
                            p += std::strlen(p) + 1;
                        }
                    }
                    tm.properties.push_back(std::move(pm));
                }
            }
            if (dt.m_pElementBegin && dt.m_nElementCount > 0 &&
                !edk::abi::HasFlag(dt.m_dwState, edk::abi::DataTypeState::NoElementTable)) {
                for (int32_t i = 0; i < dt.m_nElementCount; ++i) {
                    const edk::abi::lib_data_type_element& el = dt.m_pElementBegin[i];
                    if (edk::abi::HasFlag(el.m_dwState, edk::abi::ElementState::Hidden) || !el.m_szName) continue;
                    SdkPropertyMeta pm;
                    pm.owner_type = tm.type_id;
                    pm.member_id = static_cast<uint32_t>(i + 1);
                    pm.value_type = qualify_sdk_type(el.m_dtType, lib_slot);
                    pm.is_element = true;
                    pm.element_state = edk::abi::Raw(el.m_dwState);
                    pm.default_value = static_cast<int32_t>(el.m_nDefault);
                    if (edk::abi::HasFlag(el.m_dwState, edk::abi::ElementState::HasDefaultValue) &&
                        el.m_dtType == edk::abi::sdt_text && el.m_nDefault != 0) {
                        pm.default_text = decode_cstr(
                            reinterpret_cast<const char*>(static_cast<intptr_t>(el.m_nDefault)), lib_cs);
                    }
                    if (!tm.is_enum) pm.array_spec = decode_ary_spec(el.m_pArySpec);
                    pm.name = decode_cstr(el.m_szName, lib_cs);
                    pm.english = decode_cstr(el.m_szEgName, lib_cs);
                    pm.explain = decode_cstr(el.m_szExplain, lib_cs);
                    tm.properties.push_back(std::move(pm));
                }
            }

            // 组件事件表（兼容 3.2 以前的 EVENT_INFO 与 3.2+ 的 EVENT_INFO2）
            if (dt.m_pEventBegin && dt.m_nEventCount > 0) {
                const bool ev_v2 = edk::abi::HasFlag(dt.m_pEventBegin[0].m_dwState, edk::abi::EventState::Version2);
                const auto* evs1 = reinterpret_cast<const edk::abi::event_info*>(dt.m_pEventBegin);
                tm.events.reserve(static_cast<size_t>(dt.m_nEventCount));
                for (int32_t i = 0; i < dt.m_nEventCount; ++i) {
                    SdkEventMeta em;
                    if (ev_v2) {
                        const edk::abi::event_info2& ev = dt.m_pEventBegin[i];
                        if (!ev.m_szName || edk::abi::HasFlag(ev.m_dwState, edk::abi::EventState::Hidden)) continue;
                        em.state = edk::abi::Raw(ev.m_dwState);
                        em.return_type = qualify_sdk_type(ev.m_dtRetDataType, lib_slot);
                        em.name = decode_cstr(ev.m_szName, lib_cs);
                        em.explain = decode_cstr(ev.m_szExplain, lib_cs);
                        if (ev.m_pEventArgInfo && ev.m_nArgCount > 0) {
                            em.args.reserve(static_cast<size_t>(ev.m_nArgCount));
                            for (int32_t a = 0; a < ev.m_nArgCount; ++a) {
                                const auto& ea = ev.m_pEventArgInfo[a];
                                if (!ea.m_szName) break;
                                SdkEventArgMeta am;
                                am.type = qualify_sdk_type(ea.m_dtDataType, lib_slot);
                                am.by_ref = edk::abi::HasFlag(ea.m_dwState, edk::abi::EventArgState::ByRef);
                                am.name = decode_cstr(ea.m_szName, lib_cs);
                                am.explain = decode_cstr(ea.m_szExplain, lib_cs);
                                em.args.push_back(std::move(am));
                            }
                        }
                    } else {
                        const edk::abi::event_info& ev = evs1[i];
                        if (!ev.m_szName || edk::abi::HasFlag(ev.m_dwState, edk::abi::EventState::Hidden)) continue;
                        em.state = edk::abi::Raw(ev.m_dwState);
                        if (edk::abi::HasFlag(ev.m_dwState, edk::abi::EventState::ReturnInt)) em.return_type = edk::abi::sdt_int;
                        else if (edk::abi::HasFlag(ev.m_dwState, edk::abi::EventState::ReturnBool)) em.return_type = edk::abi::sdt_bool;
                        em.name = decode_cstr(ev.m_szName, lib_cs);
                        em.explain = decode_cstr(ev.m_szExplain, lib_cs);
                        if (ev.m_pEventArgInfo && ev.m_nArgCount > 0) {
                            em.args.reserve(static_cast<size_t>(ev.m_nArgCount));
                            for (int32_t a = 0; a < ev.m_nArgCount; ++a) {
                                const auto& ea = ev.m_pEventArgInfo[a];
                                if (!ea.m_szName) break;
                                SdkEventArgMeta am;
                                am.type = edk::abi::HasFlag(ea.m_dwState, edk::abi::EventArgState::Bool)
                                    ? edk::abi::sdt_bool : edk::abi::sdt_int;
                                am.by_ref = edk::abi::HasFlag(ea.m_dwState, edk::abi::EventArgState::ByRef);
                                am.name = decode_cstr(ea.m_szName, lib_cs);
                                am.explain = decode_cstr(ea.m_szExplain, lib_cs);
                                em.args.push_back(std::move(am));
                            }
                        }
                    }
                    if (edk::runtime::is_universal_unit(tm.state)) em.decode_universal_description();
                    tm.events.push_back(std::move(em));
                }
            }

            if (dt.m_pnCmdsIndex && dt.m_nCmdCount > 0) {
                tm.method_cmd_ids.reserve(static_cast<size_t>(dt.m_nCmdCount));
                for (int32_t k = 0; k < dt.m_nCmdCount; ++k) {
                    if (dt.m_pnCmdsIndex[k] >= 0) {
                        tm.method_cmd_ids.push_back(static_cast<uint32_t>(dt.m_pnCmdsIndex[k]));
                    }
                }
            }
            const auto dt_os = edk::platform::resolve_type_os(tm.state, static_cast<uint32_t>(t_idx), platform_tbl);
            tm.ext_os_mask = dt_os.mask;
            tm.explicit_os_mask = dt_os.explicit_mask;
            for (auto& pm : tm.properties) {
                if (pm.is_element) continue;
                const auto po = edk::platform::resolve_property_os(pm.prop_state, tm.ext_os_mask);
                pm.ext_os_mask = po.mask;
                pm.explicit_os_mask = po.explicit_mask;
            }
            for (auto& em : tm.events) {
                const auto eo = edk::platform::resolve_event_os(em.state, tm.ext_os_mask);
                em.ext_os_mask = eo.mask;
                em.explicit_os_mask = eo.explicit_mask;
            }
            types_.push_back(std::move(tm));
        }
    }

    // 3. 库常量表（0x1C 编码规则：((const_index + 1) << 16) | (lib_slot + 1)，含类型与常量值）
    if (info->m_pLibConst && info->m_nLibConstCount > 0) {
        for (int32_t n = 0; n < info->m_nLibConstCount; ++n) {
            const edk::abi::lib_const_info& lc = info->m_pLibConst[n];
            SdkConstMeta cm;
            cm.library_slot = lib_slot;
            cm.encoded_id = (static_cast<uint32_t>(n + 1) << 16u) | static_cast<uint32_t>(lib_slot + 1u);
            cm.const_type = static_cast<int16_t>(lc.m_shtType);
            cm.num_value = lc.m_dbValue;
            if (lc.m_shtType == edk::abi::ConstType::Text && lc.m_szText) {
                cm.text_value = decode_cstr(lc.m_szText, lib_cs);
            }
            cm.name = decode_cstr(lc.m_szName, lib_cs);
            cm.english = decode_cstr(lc.m_szEgName, lib_cs);
            cm.explain = decode_cstr(lc.m_szExplain, lib_cs);
            consts_.push_back(std::move(cm));
        }
    }

    // 4. 若支持库实现 NotifyLib::NasGetAttrSchema (1040)，拉取其扩展属性 Schema 表
    if (info->m_pfnNotify) {
        const auto ret = info->m_pfnNotify(edk::abi::NotifyLib::NasGetAttrSchema, 0, 0);
        if (ret != 0 && ret != edk::abi::Raw(edk::abi::NotifyResult::Err)) {
            const auto* tbl = reinterpret_cast<const edk::attrs::attr_schema_table*>(static_cast<uintptr_t>(ret));
            if (tbl && edk::attrs::is_valid_attr_schema_table(tbl, 512u) &&
                tbl->items && tbl->count > 0) {
                const std::string ns = (tbl->namespace_utf8 && tbl->namespace_utf8[0])
                    ? std::string(tbl->namespace_utf8)
                    : (lib_infos_.count(lib_slot) ? lib_infos_[lib_slot].name : std::string("扩展支持库"));
                for (uint32_t i = 0; i < tbl->count; ++i) {
                    const auto it = edk::attrs::read_attr_schema_item_at(*tbl, i);
                    if (!it.name_utf8 || !it.name_utf8[0]) continue;
                    SdkAttrSchemaMeta sm = make_sdk_attr_schema(it, lib_slot, ns);
                    sm.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
                    attr_schemas_.push_back(std::move(sm));
                }
            }
        }
    }

    live_slots_[lib_slot] = true;
    maybe_rebuild_lookup_tables(rebuild_now);
}

void SdkMetadataIndex::replace_library_metadata(uint16_t lib_slot,
                                                std::vector<SdkCommandMeta> commands,
                                                std::vector<SdkTypeMeta> types,
                                                std::vector<SdkConstMeta> consts,
                                                SdkLibraryInfo lib_info,
                                                std::vector<SdkAttrSchemaMeta> attr_schemas,
                                                std::optional<edk::platform::TableSnapshot> platform_table,
                                                bool rebuild_now) {
    if (window_refs_applied_) {
        const WindowReferences refs(*this);
        if (refs.win32 && (!lib_slot || lib_slot == refs.win32)) {
            refs.before_replace(lib_slot, commands_, types_);
            window_refs_applied_ = false;
        }
    }
    erase_slot_entries(commands_, types_, consts_, attr_schemas_,
                       [lib_slot](uint16_t s) { return s == lib_slot; });

    const auto abi_pt = platform_table ? std::optional<edk::platform::platform_support_table>(platform_table->as_abi_table())
                                       : std::nullopt;
    const edk::platform::platform_support_table* pt_ptr = abi_pt ? &*abi_pt : nullptr;
    for (auto& c : commands) {
        if (pt_ptr || !c.explicit_os_mask) {
            const auto resolved = edk::platform::resolve_command_os(c.state, c.command_id, pt_ptr);
            c.ext_os_mask = resolved.mask;
            c.explicit_os_mask = resolved.explicit_mask;
        }
    }
    for (size_t ti = 0; ti < types.size(); ++ti) {
        auto& t = types[ti];
        const uint32_t ordinal = t.type_id & 0xFFFFu;
        const uint32_t type_idx = ordinal > 0u ? (ordinal - 1u) : static_cast<uint32_t>(ti);
        if (pt_ptr || !t.explicit_os_mask) {
            const auto resolved = edk::platform::resolve_type_os(t.state, type_idx, pt_ptr);
            t.ext_os_mask = resolved.mask;
            t.explicit_os_mask = resolved.explicit_mask;
        }
        for (auto& pm : t.properties) {
            if (pm.is_element) continue;
            if (pt_ptr || !pm.explicit_os_mask) {
                const auto po = edk::platform::resolve_property_os(pm.prop_state, t.ext_os_mask);
                pm.ext_os_mask = po.mask;
                pm.explicit_os_mask = po.explicit_mask;
            }
        }
        for (auto& em : t.events) {
            if (pt_ptr || !em.explicit_os_mask) {
                const auto eo = edk::platform::resolve_event_os(em.state, t.ext_os_mask);
                em.ext_os_mask = eo.mask;
                em.explicit_os_mask = eo.explicit_mask;
            }
        }
    }
    commands_.insert(commands_.end(),
                     std::make_move_iterator(commands.begin()),
                     std::make_move_iterator(commands.end()));
    types_.insert(types_.end(),
                  std::make_move_iterator(types.begin()),
                  std::make_move_iterator(types.end()));
    consts_.insert(consts_.end(),
                   std::make_move_iterator(consts.begin()),
                   std::make_move_iterator(consts.end()));
    for (auto& sm : attr_schemas) {
        sm.library_slot = lib_slot;
        sm.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
        attr_schemas_.push_back(std::move(sm));
    }
    if (!lib_info.guid.empty() || !lib_info.name.empty() || !lib_info.file_stem.empty() || !lib_info.categories.empty()) {
        lib_info.slot = lib_slot;
        if (pt_ptr || lib_info.ext_os_mask == 0ull) {
            lib_info.ext_os_mask = edk::platform::resolve_library_os(lib_info.state, pt_ptr);
        }
        lib_infos_[lib_slot] = std::move(lib_info);
    } else {
        lib_infos_.erase(lib_slot);
    }
    live_slots_[lib_slot] = true;
    maybe_rebuild_lookup_tables(rebuild_now);
}

bool SdkMetadataIndex::copy_library_slot(const SdkMetadataIndex& src,
                                         uint16_t src_slot,
                                         uint16_t dst_slot,
                                         bool rebuild_now) {
    const SdkLibraryInfo* src_info = src.find_library_info(src_slot);
    if (!src_info && !src.has_live_lib_info(src_slot)) return false;

    const auto remap_type_id = [src_slot, dst_slot](uint32_t dt) noexcept -> uint32_t {
        if (src_slot == dst_slot || dt == 0u) return dt;
        const uint32_t base = dt & ~0x20000000u;
        if (edk::ids::IsLibraryDataType(base) &&
            (base >> 16u) == static_cast<uint32_t>(src_slot) + 1u) {
            return (dt & 0x2000FFFFu) | (static_cast<uint32_t>(dst_slot + 1u) << 16u);
        }
        return dt;
    };

    std::vector<SdkCommandMeta> copied_cmds;
    for (const auto& c : src.commands_) {
        if (c.library_slot != src_slot) continue;
        SdkCommandMeta m = c;
        m.library_slot = dst_slot;
        m.return_type = remap_type_id(m.return_type);
        for (auto& a : m.args) {
            a.type = remap_type_id(a.type);
        }
        copied_cmds.push_back(std::move(m));
    }

    std::vector<SdkTypeMeta> copied_types;
    for (const auto& t : src.types_) {
        if (t.library_slot != src_slot) continue;
        SdkTypeMeta tm = t;
        tm.library_slot = dst_slot;
        tm.type_id = remap_type_id(tm.type_id);
        for (auto& pm : tm.properties) {
            pm.owner_type = tm.type_id;
            pm.value_type = remap_type_id(pm.value_type);
        }
        for (auto& em : tm.events) {
            em.return_type = remap_type_id(em.return_type);
            for (auto& ea : em.args) {
                ea.type = remap_type_id(ea.type);
            }
        }
        copied_types.push_back(std::move(tm));
    }

    std::vector<SdkConstMeta> copied_consts;
    for (const auto& c : src.consts_) {
        if (c.library_slot != src_slot) continue;
        SdkConstMeta cm = c;
        cm.library_slot = dst_slot;
        if (src_slot != dst_slot) {
            cm.encoded_id = (cm.encoded_id & 0xFFFF0000u) | static_cast<uint32_t>(dst_slot + 1u);
        }
        copied_consts.push_back(std::move(cm));
    }

    std::vector<SdkAttrSchemaMeta> copied_attrs;
    for (const auto& a : src.attr_schemas_) {
        if (a.origin != static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension) ||
            a.library_slot != src_slot) {
            continue;
        }
        SdkAttrSchemaMeta sm = a;
        sm.library_slot = dst_slot;
        copied_attrs.push_back(std::move(sm));
    }

    SdkLibraryInfo copied_info = src_info ? *src_info : SdkLibraryInfo{};
    copied_info.slot = dst_slot;
    replace_library_metadata(dst_slot, std::move(copied_cmds), std::move(copied_types),
                             std::move(copied_consts), std::move(copied_info),
                             std::move(copied_attrs), std::nullopt, rebuild_now);
    return true;
}

void SdkMetadataIndex::remove_library_metadata(uint16_t lib_slot, bool rebuild_now) {
    if (lib_slot == 0u) return;
    if (window_refs_applied_) {
        const WindowReferences refs(*this);
        if (refs.win32 && lib_slot == refs.win32) {
            refs.before_replace(lib_slot, commands_, types_);
            window_refs_applied_ = false;
        }
    }
    erase_slot_entries(commands_, types_, consts_, attr_schemas_,
                       [lib_slot](uint16_t s) { return s == lib_slot; });
    live_slots_.erase(lib_slot);
    lib_infos_.erase(lib_slot);
    maybe_rebuild_lookup_tables(rebuild_now);
}

void SdkMetadataIndex::clear_extra_libraries(bool rebuild_now) {
    erase_slot_entries(commands_, types_, consts_, attr_schemas_,
                       [](uint16_t s) { return s != 0u; });
    for (auto it = live_slots_.begin(); it != live_slots_.end();) {
        if (it->first != 0u) it = live_slots_.erase(it);
        else ++it;
    }
    for (auto it = lib_infos_.begin(); it != lib_infos_.end();) {
        if (it->first != 0u) it = lib_infos_.erase(it);
        else ++it;
    }
    window_refs_applied_ = false;
    maybe_rebuild_lookup_tables(rebuild_now);
}

const SdkLibraryInfo* SdkMetadataIndex::find_library_info(uint16_t lib_slot) const {
    auto it = lib_infos_.find(lib_slot);
    return it != lib_infos_.end() ? &it->second : nullptr;
}

void SdkMetadataIndex::set_ui_kind(edk::runtime::UiKind kind, bool rebuild_now) {
    if (ui_kind_ == kind) return;
    ui_kind_ = kind;
    maybe_rebuild_lookup_tables(rebuild_now);
}

void SdkMetadataIndex::rebuild_lookup_tables() {
    global_commands_.clear();
    cmd_by_name_.clear();
    cmd_by_english_.clear();
    cmd_by_slot_id_.clear();
    type_by_name_.clear();
    type_by_low_name_.clear();
    type_by_id_.clear();
    const_by_name_.clear();
    const_by_low_name_.clear();
    const_by_id_.clear();

    const WindowReferences refs(*this);
    for (size_t i = 0; i < types_.size(); ++i) {
        auto& t = types_[i];
        refs.apply(t);
        type_by_id_[t.type_id] = i;
        if (!t.name.empty()) type_by_low_name_.emplace(to_lower_ascii(t.name), i);
        if (!t.english.empty() && !eobjparse::text::CaseInsensitiveEqualUtf8(t.name, t.english)) {
            type_by_low_name_.emplace(to_lower_ascii(t.english), i);
        }
        t.ui_unavailable = t.is_window_unit && !edk::runtime::component_supported(ui_kind_, t.state);
        if (t.hidden || t.ui_unavailable) continue;
        if (!t.name.empty()) type_by_name_.try_emplace(t.name, i);
        if (!t.english.empty()) type_by_name_.try_emplace(to_lower_ascii(t.english), i);
    }
    const auto unavailable = [this](uint32_t id) {
        const auto* t = find_type_by_id(id & ~0x20000000u);
        return t && t->ui_unavailable;
    };
    for (size_t i = 0; i < commands_.size(); ++i) {
        auto& c = commands_[i];
        const uint64_t key = (static_cast<uint64_t>(c.library_slot) << 32u) | c.command_id;
        cmd_by_slot_id_[key] = i;
        const auto* lib = find_library_info(c.library_slot);
        c.ui_unavailable = refs.apply(c) || (lib && !edk::runtime::window_command_supported(ui_kind_, lib->guid, c.name)) ||
            unavailable(c.return_type) ||
            std::any_of(c.args.begin(), c.args.end(), [&](const SdkArgMeta& arg) { return unavailable(arg.type); });
        if (!c.hidden && !c.ui_unavailable) {
            if (c.category != -1 && !(c.state & edk::abi::Raw(edk::abi::CommandState::Error))) {
                if (!c.name.empty()) global_commands_.emplace(to_lower_ascii(c.name), i);
                if (!c.english.empty() && !eobjparse::text::CaseInsensitiveEqualUtf8(c.name, c.english))
                    global_commands_.emplace(to_lower_ascii(c.english), i);
            }
            if (!c.name.empty()) cmd_by_name_.try_emplace(c.name, i);
            if (!c.english.empty()) cmd_by_english_.try_emplace(to_lower_ascii(c.english), i);
        }
    }
    // 成员命令的 category 为 -1，只在全局列表中隐藏。按 ABI 状态排除真正的
    // 内部方法，避免属性访问器或构造、复制、释放方法被当作用户可调用的方法。
    for (auto& type : types_) {
        std::erase_if(type.method_cmd_ids, [&](uint32_t id) {
            const auto* cmd = find_command_by_id(type.library_slot, id);
            return cmd && edk::abi::HasFlag(cmd->state,
                edk::abi::CommandState::Hidden | edk::abi::CommandState::Error);
        });
    }
    for (size_t i = 0; i < consts_.size(); ++i) {
        const auto& c = consts_[i];
        const_by_id_[c.encoded_id] = i;
        if (!c.name.empty()) {
            const_by_name_.try_emplace(c.name, i);
            const_by_low_name_.emplace(to_lower_ascii(c.name), i);
        }
        if (!c.english.empty()) {
            const std::string low_eng = to_lower_ascii(c.english);
            const_by_name_.try_emplace(low_eng, i);
            if (!eobjparse::text::CaseInsensitiveEqualUtf8(c.name, c.english)) {
                const_by_low_name_.emplace(low_eng, i);
            }
        }
    }
    lookup_dirty_ = false;
    window_refs_applied_ = (refs.ert && refs.win32 != 0u);
}

const SdkMetadataIndex::ModuleIndex& SdkMetadataIndex::module_commands() const {
    static const ModuleIndex empty;
    if (!module_index_.valid() || module_index_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return empty;
    return module_index_.get();
}

bool SdkMetadataIndex::matches_library(uint16_t slot, std::string_view source) const {
    if (source.empty()) return true;
    if (slot == 0u && is_core_runtime_qualifier(source)) return true;
    const auto* lib = find_library_info(slot);
    if (!lib) return false;
    if (!lib->file_stem.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(source, lib->file_stem)) {
        return true;
    }
    if (!lib->file_path.empty()) {
        const std::string_view stem = eobjparse::library_identity::stem(lib->file_path);
        if (!stem.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(source, stem)) {
            return true;
        }
    }
    return matches_name_or_compact_utf8(source, lib->name);
}

bool SdkMetadataIndex::type_available(const SdkTypeMeta& type, edk::platform::ExtOs os) const {
    if (const auto* lib = find_library_info(type.library_slot); type.library_slot && lib &&
        !library_supports_os(*lib, os)) return false;
    return is_type_supported_on_os(type, os, has_live_lib_info(type.library_slot));
}

bool SdkMetadataIndex::type_available(const SdkTypeMeta& type, edk::abi::OsFlag os) const {
    return type_available(type, edk::platform::from_legacy_os(os));
}

bool SdkMetadataIndex::command_available(const SdkCommandMeta& cmd, edk::platform::ExtOs os) const {
    // Member commands have category -1 and are hidden only from the global command list.
    if (cmd.ui_unavailable || (cmd.hidden && cmd.category != -1) ||
        edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Hidden | edk::abi::CommandState::Error)) return false;
    if (const auto* lib = find_library_info(cmd.library_slot); cmd.library_slot && lib) {
        if (!library_supports_os(*lib, os)) return false;
        if (!cmd.explicit_os_mask && !(cmd.state & edk::abi::cmd_os(edk::abi::os_all))) return true;
    }
    return is_command_supported_on_os(cmd, os, has_live_lib_info(cmd.library_slot));
}

bool SdkMetadataIndex::command_available(const SdkCommandMeta& cmd, edk::abi::OsFlag os) const {
    return command_available(cmd, edk::platform::from_legacy_os(os));
}

const SdkCommandMeta* SdkMetadataIndex::find_global_command(std::string_view spelling, edk::platform::ExtOs os,
                                                            std::string* diagnostic,
                                                            bool* out_ambiguous) const {
    if (out_ambiguous) *out_ambiguous = false;
    const CallName key(spelling);
    const std::string low_name = to_lower_ascii(key.name);
    const auto [first, end] = global_commands_.equal_range(low_name);
    const SdkCommandMeta* match = nullptr;
    bool unavailable = false;
    for (auto it = first; it != end; ++it) {
        const auto& cmd = commands_[it->second];
        if (!matches_library(cmd.library_slot, key.source)) continue;
        if (!command_available(cmd, os)) { unavailable = true; continue; }
        if (match) {
            if (out_ambiguous) *out_ambiguous = true;
            if (diagnostic) *diagnostic = "命令“" + std::string(spelling) + "”有多个定义，请使用 支持库名::命令。";
            return nullptr;
        }
        match = &cmd;
    }
    if (!match && !key.source.empty()) {
        // 显式指定 支持库名::命令（如 spec::调试输出、spec::延迟）时，兜底匹配该库中的隐藏兼容命令
        auto hidden_os_available = [&](const SdkCommandMeta& cmd) {
            if (cmd.ui_unavailable || cmd.category == -1 ||
                edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Error)) return false;
            if (const auto* lib = find_library_info(cmd.library_slot); cmd.library_slot && lib) {
                if (!library_supports_os(*lib, os)) return false;
                if (!cmd.explicit_os_mask && !(cmd.state & edk::abi::cmd_os(edk::abi::os_all))) return true;
            }
            return is_command_supported_on_os(cmd, os, has_live_lib_info(cmd.library_slot));
        };
        for (const auto& cmd : commands_) {
            if (!cmd.hidden || cmd.category == -1 ||
                edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Error)) continue;
            const auto* lib = find_library_info(cmd.library_slot);
            if (!lib || !eobjparse::library_identity::matches(lib->guid, "A512548E76954B6E92C21055517615B0")) continue;
            if (!matches_library(cmd.library_slot, key.source)) continue;
            if (to_lower_ascii(cmd.name) != low_name &&
                (cmd.english.empty() || to_lower_ascii(cmd.english) != low_name)) continue;
            if (!hidden_os_available(cmd)) { unavailable = true; continue; }
            if (match) {
                if (out_ambiguous) *out_ambiguous = true;
                if (diagnostic) *diagnostic = "命令“" + std::string(spelling) + "”有多个定义，请使用 支持库名::命令。";
                return nullptr;
            }
            match = &cmd;
        }
    }
    if (!match && unavailable && diagnostic)
        *diagnostic = "命令「" + std::string(spelling) + "」不支持当前 " +
                      std::string(target_os_display_name(os)) + " 目标平台";
    return match;
}

const SdkCommandMeta* SdkMetadataIndex::find_global_command(std::string_view spelling, edk::abi::OsFlag os,
                                                            std::string* diagnostic,
                                                            bool* out_ambiguous) const {
    return find_global_command(spelling, edk::platform::from_legacy_os(os), diagnostic, out_ambiguous);
}

const SdkCommandMeta* SdkMetadataIndex::find_command(std::string_view name_utf8, bool allow_hidden) const {
    if (name_utf8.contains("::"))
        return find_global_command(name_utf8, edk::abi::OsFlag::Windows);
    const std::string exact(name_utf8);
    if (auto it = cmd_by_name_.find(exact); it != cmd_by_name_.end()) {
        return &commands_[it->second];
    }
    const std::string low = to_lower_ascii(name_utf8);
    if (auto it = cmd_by_english_.find(low); it != cmd_by_english_.end()) {
        return &commands_[it->second];
    }
    if (allow_hidden) {
        for (const auto& c : commands_) {
            if (c.ui_unavailable) continue;
            if (c.name == exact || (!c.english.empty() && to_lower_ascii(c.english) == low)) {
                return &c;
            }
        }
    }
    return nullptr;
}

const SdkCommandMeta* SdkMetadataIndex::find_command_by_id(uint16_t lib_slot, uint32_t cmd_id) const {
    const uint64_t key = (static_cast<uint64_t>(lib_slot) << 32u) | cmd_id;
    auto it = cmd_by_slot_id_.find(key);
    return it == cmd_by_slot_id_.end() ? nullptr : &commands_[it->second];
}

const SdkCommandMeta* SdkMetadataIndex::find_method(uint32_t owner_type_id, std::string_view name_utf8) const {
    const SdkTypeMeta* tm = find_type_by_id(owner_type_id);
    if (!tm || tm->ui_unavailable) return nullptr;
    const std::string exact(name_utf8);
    const std::string low = to_lower_ascii(name_utf8);
    auto search_in = [&](const SdkTypeMeta& type_meta, bool inherited, bool func_provider) -> const SdkCommandMeta* {
        for (uint32_t cid : type_meta.method_cmd_ids) {
            if (inherited && !window_base_method_inherited(cid, func_provider)) {
                continue;
            }
            if (const auto* cmd = find_command_by_id(type_meta.library_slot, cid)) {
                if (cmd->ui_unavailable) continue;
                if (cmd->name == exact || (!cmd->english.empty() && to_lower_ascii(cmd->english) == low)) {
                    return cmd;
                }
            }
        }
        return nullptr;
    };
    if (const auto* own = search_in(*tm, false, false)) return own;
    const auto root_type = window_root_type(this);
    if (root_type && tm->is_window_unit && owner_type_id != root_type && owner_type_id != window_menu_type(root_type)) {
        const bool is_func_provider = edk::abi::HasFlag(tm->state, edk::abi::DataTypeState::FunctionProvider);
        if (const SdkTypeMeta* base_win = find_type_by_id(root_type)) {
            if (const auto* base_cmd = search_in(*base_win, true, is_func_provider)) return base_cmd;
        }
    }
    return nullptr;
}

const SdkTypeMeta* SdkMetadataIndex::find_type_by_name(std::string_view name_utf8) const {
    if (const size_t sep = name_utf8.find("::"); sep != std::string_view::npos) {
        const std::string_view qual = trim_ascii_sv(name_utf8.substr(0, sep));
        const std::string_view bare = trim_ascii_sv(name_utf8.substr(sep + 2));
        if (!bare.empty()) {
            const std::string low_bare = to_lower_ascii(bare);
            const SdkTypeMeta* fallback = nullptr;
            const auto [first, end] = type_by_low_name_.equal_range(low_bare);
            for (auto it = first; it != end; ++it) {
                const auto& t = types_[it->second];
                if (!matches_library(t.library_slot, qual)) continue;
                if (t.name != bare && (t.english.empty() || to_lower_ascii(t.english) != low_bare)) continue;
                if (!t.hidden && !t.ui_unavailable) return &t;
                if (!fallback) fallback = &t;
            }
            if (fallback) return fallback;
            return find_type_by_name(bare);
        }
    }
    const std::string exact(name_utf8);
    if (auto it = type_by_name_.find(exact); it != type_by_name_.end()) return &types_[it->second];
    const std::string low = to_lower_ascii(name_utf8);
    if (auto it = type_by_name_.find(low); it != type_by_name_.end()) return &types_[it->second];
    return nullptr;
}

const SdkTypeMeta* SdkMetadataIndex::find_type_by_id(uint32_t type_id) const {
    auto it = type_by_id_.find(type_id);
    return it == type_by_id_.end() ? nullptr : &types_[it->second];
}

const SdkPropertyMeta* SdkMetadataIndex::find_property(uint32_t owner_type_id, std::string_view name_utf8) const {
    const SdkTypeMeta* tm = find_type_by_id(owner_type_id);
    if (!tm || tm->ui_unavailable) return nullptr;
    const std::string exact(name_utf8);
    const std::string low = to_lower_ascii(name_utf8);
    for (const auto& p : tm->properties) {
        if (p.name == exact || (!p.english.empty() && to_lower_ascii(p.english) == low)) {
            return &p;
        }
    }
    return nullptr;
}

const SdkConstMeta* SdkMetadataIndex::find_qualified_const(std::string_view qualifier_utf8,
                                                           std::string_view bare_name_utf8) const {
    const std::string_view qual = trim_ascii_sv(qualifier_utf8);
    const std::string_view bare = trim_ascii_sv(bare_name_utf8);
    if (bare.empty()) return nullptr;
    const std::string low_bare = to_lower_ascii(bare);
    const auto [first, end] = const_by_low_name_.equal_range(low_bare);
    for (auto it = first; it != end; ++it) {
        const auto& lc = consts_[it->second];
        if (!matches_library(lc.library_slot, qual)) continue;
        if (lc.name == bare || (!lc.english.empty() && to_lower_ascii(lc.english) == low_bare)) {
            return &lc;
        }
    }
    return nullptr;
}

const SdkConstMeta* SdkMetadataIndex::find_const_in_slot(uint16_t lib_slot,
                                                         std::string_view bare_name_utf8) const {
    const std::string_view bare = trim_ascii_sv(bare_name_utf8);
    if (bare.empty()) return nullptr;
    const std::string low_bare = to_lower_ascii(bare);
    const auto [first, end] = const_by_low_name_.equal_range(low_bare);
    for (auto it = first; it != end; ++it) {
        const auto& lc = consts_[it->second];
        if (lc.library_slot != lib_slot) continue;
        if (lc.name == bare || (!lc.english.empty() && to_lower_ascii(lc.english) == low_bare)) {
            return &lc;
        }
    }
    return nullptr;
}

const SdkCommandMeta* SdkMetadataIndex::find_global_command_in_slot(uint16_t lib_slot,
                                                                    std::string_view bare_name_utf8,
                                                                    edk::platform::ExtOs os,
                                                                    bool* out_unavailable) const {
    if (out_unavailable) *out_unavailable = false;
    const std::string_view bare = trim_ascii_sv(bare_name_utf8);
    if (bare.empty()) return nullptr;
    const std::string low_bare = to_lower_ascii(bare);
    const auto [first, end] = global_commands_.equal_range(low_bare);
    for (auto it = first; it != end; ++it) {
        const auto& cmd = commands_[it->second];
        if (cmd.library_slot != lib_slot) continue;
        if (!command_available(cmd, os)) {
            if (out_unavailable) *out_unavailable = true;
            continue;
        }
        return &cmd;
    }
    if (const auto* slot_lib = find_library_info(lib_slot);
        slot_lib && eobjparse::library_identity::matches(slot_lib->guid, "A512548E76954B6E92C21055517615B0")) {
        for (const auto& cmd : commands_) {
            if (cmd.library_slot != lib_slot || !cmd.hidden || cmd.category == -1 ||
                cmd.ui_unavailable || edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Error)) {
                continue;
            }
            if (to_lower_ascii(cmd.name) != low_bare &&
                (cmd.english.empty() || to_lower_ascii(cmd.english) != low_bare)) {
                continue;
            }
            bool avail = true;
            if (!library_supports_os(*slot_lib, os)) avail = false;
            else if (cmd.explicit_os_mask || (cmd.state & edk::abi::cmd_os(edk::abi::os_all))) {
                avail = is_command_supported_on_os(cmd, os, has_live_lib_info(cmd.library_slot));
            }
            if (!avail) {
                if (out_unavailable) *out_unavailable = true;
                continue;
            }
            return &cmd;
        }
    }
    return nullptr;
}

const SdkConstMeta* SdkMetadataIndex::find_const(std::string_view name_utf8) const {
    if (const size_t sep = name_utf8.find("::"); sep != std::string_view::npos) {
        return find_qualified_const(name_utf8.substr(0u, sep), name_utf8.substr(sep + 2u));
    }
    const std::string exact(name_utf8);
    if (auto it = const_by_name_.find(exact); it != const_by_name_.end()) return &consts_[it->second];
    const std::string low = to_lower_ascii(name_utf8);
    if (auto it = const_by_name_.find(low); it != const_by_name_.end()) return &consts_[it->second];
    return nullptr;
}

std::string SdkMetadataIndex::resolve_command_name(uint16_t lib_slot, uint32_t cmd_id) const {
    if (const auto* c = find_command_by_id(lib_slot, cmd_id)) return c->name;
    return {};
}

std::string SdkMetadataIndex::resolve_type_name(uint32_t type_id) const {
    switch (static_cast<edk::abi::SystemDataType>(type_id)) {
        case edk::abi::SystemDataType::Byte:         return "字节型";
        case edk::abi::SystemDataType::Short:        return "短整数型";
        case edk::abi::SystemDataType::Int:          return "整数型";
        case edk::abi::SystemDataType::Int64:        return "长整数型";
        case edk::abi::SystemDataType::Float:        return "小数型";
        case edk::abi::SystemDataType::Double:       return "双精度小数型";
        case edk::abi::SystemDataType::Bool:         return "逻辑型";
        case edk::abi::SystemDataType::DateTime:     return "日期时间型";
        case edk::abi::SystemDataType::SubPtr:       return "子程序指针";
        case edk::abi::SystemDataType::Text:         return "文本型";
        case edk::abi::SystemDataType::Bin:          return "字节集";
        case edk::abi::SystemDataType::All:          return "通用型";
        case edk::abi::SystemDataType::Statement:    return "条件语句型";
        case edk::abi::SystemDataType::UInt16:       return "短正整数型";
        case edk::abi::SystemDataType::UInt32:       return "正整数型";
        case edk::abi::SystemDataType::UInt64:       return "长正整数型";
        case edk::abi::SystemDataType::PlatformInt:  return "平台整数型";
        case edk::abi::SystemDataType::PlatformUInt: return "平台正整数型";
        default: break;
    }
    if (const auto* t = find_type_by_id(type_id)) {
        if (!t->name.empty() && !t->hidden) return t->name;
    }
    if (type_id == edk::abi::kFontDataType) {
        if (const auto* ft = find_type_by_name("字体")) return ft->name;
    }
    if (type_id == edk::abi::kJsonDataType) return "JSON";
    if (type_id == edk::abi::kTimerDataType) return "定时器";
    return {};
}

std::string SdkMetadataIndex::resolve_property_name(uint32_t owner_type_id, uint32_t member_id) const {
    if (const auto* t = find_type_by_id(owner_type_id)) {
        for (const auto& p : t->properties) {
            if (p.member_id == member_id) return p.name;
        }
    }
    if (owner_type_id == edk::abi::kFontDataType) {
        if (const auto* ft = find_type_by_name("字体")) {
            for (const auto& p : ft->properties) {
                if (p.member_id == member_id) return p.name;
            }
        }
    }
    return {};
}

std::string SdkMetadataIndex::resolve_const_name(uint32_t encoded_id) const {
    auto it = const_by_id_.find(encoded_id);
    return it == const_by_id_.end() ? std::string{} : consts_[it->second].name;
}

bool SdkMetadataIndex::has_live_lib_info(uint16_t lib_slot) const {
    auto it = live_slots_.find(lib_slot);
    return it != live_slots_.end() && it->second;
}

} // namespace easycore_ide::core
