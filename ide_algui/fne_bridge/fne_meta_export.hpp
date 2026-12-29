#pragma once

// fne_meta_export.hpp — Safe UTF-8 Mirror & EDK v2 `lib.meta.json` Exporter
// for `easy_fne_host32.exe` / `easy_fne_host64.exe` (RpcOp::ProbeMetaJson)

#include "fne_text_codec.hpp"

#include <edk/abi.hpp>
#include <edk/meta_json.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::fne_bridge {

namespace meta_detail {

inline std::size_t safe_readable_bytes(const void* pointer) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    if (address < 0x10000u || address == edk::abi::nr_err) return 0;
    MEMORY_BASIC_INFORMATION memory{};
    if (!::VirtualQuery(pointer, &memory, sizeof(memory)) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
        return 0;
    }
    const auto protection = memory.Protect & 0xff;
    if (protection == PAGE_EXECUTE) return 0;
    return memory.RegionSize - (address - reinterpret_cast<std::uintptr_t>(memory.BaseAddress));
}

inline bool is_event_table_v2(const edk::abi::lib_data_type_info& type) noexcept {
    if (!type.m_pEventBegin || type.m_nEventCount <= 0) return true;
    static_assert(offsetof(edk::abi::event_info, m_dwState) ==
                  offsetof(edk::abi::event_info2, m_dwState));
    edk::abi::EventState state{};
    const auto* bytes = reinterpret_cast<const char*>(type.m_pEventBegin);
    std::memcpy(&state, bytes + offsetof(edk::abi::event_info, m_dwState), sizeof(state));
    return edk::abi::HasFlag(state, edk::abi::EventState::Version2);
}

inline std::string decode_double_nul_list(const char* raw, edk::abi::lang lang, int32_t fixed_count = -1) {
    if (!raw || safe_readable_bytes(raw) < 2u) return {};
    const UINT cp = fne_codec::codepage_of_lang(lang);
    std::string out;
    const char* p = raw;
    if (fixed_count >= 0) {
        for (int32_t i = 0; i < fixed_count; ++i) {
            const std::size_t rem = safe_readable_bytes(p);
            if (rem == 0u || !*p) break;
            const auto* nul = static_cast<const char*>(std::memchr(p, '\0', rem));
            if (!nul) break;
            const std::size_t len = static_cast<std::size_t>(nul - p);
            out.append(fne_codec::decode_cp_to_utf8(std::string_view(p, len), cp));
            out.push_back('\0');
            p += len + 1u;
        }
    } else {
        while (true) {
            const std::size_t rem = safe_readable_bytes(p);
            if (rem == 0u || !*p) break;
            const auto* nul = static_cast<const char*>(std::memchr(p, '\0', rem));
            if (!nul) break;
            const std::size_t len = static_cast<std::size_t>(nul - p);
            out.append(fne_codec::decode_cp_to_utf8(std::string_view(p, len), cp));
            out.push_back('\0');
            p += len + 1u;
        }
    }
    out.push_back('\0');
    return out;
}

inline bool safe_cstr_ptr(const char* raw) noexcept {
    if (!raw) return true;
    const std::size_t rem = safe_readable_bytes(raw);
    if (rem == 0u) return false;
    return std::memchr(raw, '\0', rem) != nullptr;
}

inline bool safe_arg_table_valid(const edk::abi::arg_info* args, int32_t count) noexcept {
    if (!args || count <= 0) return true;
    if (count > 256) return false;
    const std::size_t need = static_cast<std::size_t>(count) * sizeof(edk::abi::arg_info);
    if (safe_readable_bytes(args) < need) return false;
    for (int32_t i = 0; i < count; ++i) {
        if (!safe_cstr_ptr(args[i].m_szName) || !safe_cstr_ptr(args[i].m_szExplain)) {
            return false;
        }
    }
    return true;
}

class Utf8LibMirror {
public:
    explicit Utf8LibMirror(const edk::abi::lib_info& src)
        : lang_(src.m_nLanguage), cp_(fne_codec::codepage_of_lang(src.m_nLanguage)), lib_(src) {
        lib_.m_szGuid     = copy_cstr(src.m_szGuid);
        lib_.m_szName     = copy_cstr(src.m_szName);
        lib_.m_szExplain  = copy_cstr(src.m_szExplain);
        lib_.m_szAuthor   = copy_cstr(src.m_szAuthor);
        lib_.m_szZipCode  = copy_cstr(src.m_szZipCode);
        lib_.m_szAddress  = copy_cstr(src.m_szAddress);
        lib_.m_szPhoto    = copy_cstr(src.m_szPhoto);
        lib_.m_szFax      = copy_cstr(src.m_szFax);
        lib_.m_szEmail    = copy_cstr(src.m_szEmail);
        lib_.m_szHomePage = copy_cstr(src.m_szHomePage);
        lib_.m_szOther    = copy_cstr(src.m_szOther);

        if (src.m_szzCategory && src.m_nCategoryCount > 0) {
            lib_.m_szzCategory = store_string(decode_double_nul_list(src.m_szzCategory, lang_, src.m_nCategoryCount));
        }
        if (src.m_szzDependFiles) {
            lib_.m_szzDependFiles = store_string(decode_double_nul_list(src.m_szzDependFiles, lang_));
        }

        const int32_t cmd_count = (src.m_pBeginCmdInfo && src.m_nCmdCount > 0) ? src.m_nCmdCount : 0;
        commands_.resize(static_cast<std::size_t>(cmd_count));
        for (int32_t i = 0; i < cmd_count; ++i) {
            const auto& sc = src.m_pBeginCmdInfo[i];
            auto& dc = commands_[static_cast<std::size_t>(i)];
            dc = sc;
            dc.m_szName    = copy_cstr(sc.m_szName);
            dc.m_szEgName  = copy_cstr(sc.m_szEgName);
            dc.m_szExplain = copy_cstr(sc.m_szExplain);

            const int32_t arg_count = (sc.m_pBeginArgInfo && sc.m_nArgCount > 0 &&
                                       safe_arg_table_valid(sc.m_pBeginArgInfo, sc.m_nArgCount))
                                      ? sc.m_nArgCount : 0;
            dc.m_nArgCount = arg_count;
            if (arg_count > 0) {
                auto& dst_args = cmd_args_.emplace_back(static_cast<std::size_t>(arg_count));
                for (int32_t a = 0; a < arg_count; ++a) {
                    const auto& sa = sc.m_pBeginArgInfo[a];
                    auto& da = dst_args[static_cast<std::size_t>(a)];
                    da = sa;
                    da.m_szName    = copy_cstr(sa.m_szName);
                    da.m_szExplain = copy_cstr(sa.m_szExplain);
                    if (sa.m_dtType == edk::abi::sdt_text &&
                        edk::abi::HasFlag(sa.m_dwState, edk::abi::ArgState::HasDefaultValue)) {
                        da.m_nDefault = copy_text_default(sa.m_nDefault);
                    }
                }
                dc.m_pBeginArgInfo = dst_args.data();
            } else {
                dc.m_pBeginArgInfo = nullptr;
            }
        }
        lib_.m_pBeginCmdInfo = commands_.empty() ? nullptr : commands_.data();

        const int32_t type_count = (src.m_pDataType && src.m_nDataTypeCount > 0) ? src.m_nDataTypeCount : 0;
        types_.resize(static_cast<std::size_t>(type_count));
        for (int32_t ti = 0; ti < type_count; ++ti) {
            const auto& st = src.m_pDataType[ti];
            auto& dt = types_[static_cast<std::size_t>(ti)];
            dt = st;
            dt.m_szName    = copy_cstr(st.m_szName);
            dt.m_szEgName  = copy_cstr(st.m_szEgName);
            dt.m_szExplain = copy_cstr(st.m_szExplain);

            const int32_t prop_count =
                (st.m_pPropertyBegin && st.m_nPropertyCount > 0 && st.m_nPropertyCount <= 65535)
                ? st.m_nPropertyCount : 0;
            if (prop_count > 0) {
                auto& dst_props = type_props_.emplace_back(static_cast<std::size_t>(prop_count));
                for (int32_t pi = 0; pi < prop_count; ++pi) {
                    const auto& sp = st.m_pPropertyBegin[pi];
                    auto& dp = dst_props[static_cast<std::size_t>(pi)];
                    dp = sp;
                    dp.m_szName    = copy_cstr(sp.m_szName);
                    dp.m_szEgName  = copy_cstr(sp.m_szEgName);
                    dp.m_szExplain = copy_cstr(sp.m_szExplain);
                    if (sp.m_szzPickStr) {
                        if (sp.m_shtType == edk::abi::PropertyKind::FileName) {
                            const char* p = sp.m_szzPickStr;
                            std::string buf;
                            for (int k = 0; k < 4; ++k) {
                                const std::size_t len = std::strlen(p);
                                buf.append(fne_codec::decode_cp_to_utf8(std::string_view(p, len), cp_));
                                buf.push_back('\0');
                                p += len + 1u;
                            }
                            buf.push_back('\0');
                            dp.m_szzPickStr = store_string(std::move(buf));
                        } else {
                            dp.m_szzPickStr = store_string(decode_double_nul_list(sp.m_szzPickStr, lang_));
                        }
                    }
                }
                dt.m_pPropertyBegin = dst_props.data();
            } else {
                dt.m_pPropertyBegin = nullptr;
            }

            const bool has_elem_table = !edk::abi::HasFlag(st.m_dwState, edk::abi::DataTypeState::NoElementTable);
            const int32_t elem_count =
                (has_elem_table && st.m_pElementBegin && st.m_nElementCount > 0) ? st.m_nElementCount : 0;
            if (elem_count > 0) {
                auto& dst_elems = type_elems_.emplace_back(static_cast<std::size_t>(elem_count));
                for (int32_t ei = 0; ei < elem_count; ++ei) {
                    const auto& se = st.m_pElementBegin[ei];
                    auto& de = dst_elems[static_cast<std::size_t>(ei)];
                    de = se;
                    de.m_szName    = copy_cstr(se.m_szName);
                    de.m_szEgName  = copy_cstr(se.m_szEgName);
                    de.m_szExplain = copy_cstr(se.m_szExplain);
                    if (se.m_dtType == edk::abi::sdt_text &&
                        edk::abi::HasFlag(se.m_dwState, edk::abi::ElementState::HasDefaultValue)) {
                        de.m_nDefault = copy_text_default(se.m_nDefault);
                    }
                }
                dt.m_pElementBegin = dst_elems.data();
            } else {
                dt.m_pElementBegin = nullptr;
            }

            const int32_t ev_count =
                (st.m_pEventBegin && st.m_nEventCount > 0 && st.m_nEventCount <= 65535)
                ? st.m_nEventCount : 0;
            if (ev_count > 0) {
                if (is_event_table_v2(st)) {
                    auto& dst_evs = type_events_v2_.emplace_back(static_cast<std::size_t>(ev_count));
                    for (int32_t evi = 0; evi < ev_count; ++evi) {
                        const auto& sev = st.m_pEventBegin[evi];
                        auto& dev = dst_evs[static_cast<std::size_t>(evi)];
                        dev = sev;
                        dev.m_szName    = copy_cstr(sev.m_szName);
                        dev.m_szExplain = copy_cstr(sev.m_szExplain);
                        const int32_t eac = (sev.m_pEventArgInfo && sev.m_nArgCount > 0) ? sev.m_nArgCount : 0;
                        if (eac > 0) {
                            auto& dst_ea = event_args_v2_.emplace_back(static_cast<std::size_t>(eac));
                            for (int32_t ea = 0; ea < eac; ++ea) {
                                const auto& sa = sev.m_pEventArgInfo[ea];
                                auto& da = dst_ea[static_cast<std::size_t>(ea)];
                                da = sa;
                                da.m_szName    = copy_cstr(sa.m_szName);
                                da.m_szExplain = copy_cstr(sa.m_szExplain);
                            }
                            dev.m_pEventArgInfo = dst_ea.data();
                        } else {
                            dev.m_pEventArgInfo = nullptr;
                        }
                    }
                    dt.m_pEventBegin = dst_evs.data();
                } else {
                    const auto* src_v1 = reinterpret_cast<const edk::abi::event_info*>(st.m_pEventBegin);
                    auto& dst_evs = type_events_v1_.emplace_back(static_cast<std::size_t>(ev_count));
                    for (int32_t evi = 0; evi < ev_count; ++evi) {
                        const auto& sev = src_v1[evi];
                        auto& dev = dst_evs[static_cast<std::size_t>(evi)];
                        dev = sev;
                        dev.m_szName    = copy_cstr(sev.m_szName);
                        dev.m_szExplain = copy_cstr(sev.m_szExplain);
                        const int32_t eac = (sev.m_pEventArgInfo && sev.m_nArgCount > 0) ? sev.m_nArgCount : 0;
                        if (eac > 0) {
                            auto& dst_ea = event_args_v1_.emplace_back(static_cast<std::size_t>(eac));
                            for (int32_t ea = 0; ea < eac; ++ea) {
                                const auto& sa = sev.m_pEventArgInfo[ea];
                                auto& da = dst_ea[static_cast<std::size_t>(ea)];
                                da = sa;
                                da.m_szName    = copy_cstr(sa.m_szName);
                                da.m_szExplain = copy_cstr(sa.m_szExplain);
                            }
                            dev.m_pEventArgInfo = dst_ea.data();
                        } else {
                            dev.m_pEventArgInfo = nullptr;
                        }
                    }
                    dt.m_pEventBegin = reinterpret_cast<const edk::abi::event_info2*>(dst_evs.data());
                }
            } else {
                dt.m_pEventBegin = nullptr;
            }
        }
        lib_.m_pDataType = types_.empty() ? nullptr : types_.data();

        const int32_t const_count = (src.m_pLibConst && src.m_nLibConstCount > 0) ? src.m_nLibConstCount : 0;
        consts_.resize(static_cast<std::size_t>(const_count));
        for (int32_t ci = 0; ci < const_count; ++ci) {
            const auto& sc = src.m_pLibConst[ci];
            auto& dc = consts_[static_cast<std::size_t>(ci)];
            dc = sc;
            dc.m_szName    = copy_cstr(sc.m_szName);
            dc.m_szEgName  = copy_cstr(sc.m_szEgName);
            dc.m_szExplain = copy_cstr(sc.m_szExplain);
            if (sc.m_shtType == edk::abi::ConstType::Text) {
                dc.m_szText = copy_cstr(sc.m_szText);
            }
        }
        lib_.m_pLibConst = consts_.empty() ? nullptr : consts_.data();
    }

    edk::abi::lib_info& lib() noexcept { return lib_; }

private:
    const char* store_string(std::string s) {
        strings_.push_back(std::move(s));
        return strings_.back().c_str();
    }

    const char* copy_cstr(const char* raw) {
        if (!raw) return nullptr;
        const std::size_t readable = safe_readable_bytes(raw);
        if (readable == 0u) return nullptr;
        const auto* nul = static_cast<const char*>(std::memchr(raw, '\0', readable));
        if (!nul) return nullptr;
        return store_string(fne_codec::decode_cp_to_utf8(
            std::string_view(raw, static_cast<std::size_t>(nul - raw)), cp_));
    }

    std::intptr_t copy_text_default(std::intptr_t raw_default) {
        const auto ptr_raw = static_cast<edk::abi::notify_ret_t>(static_cast<std::uintptr_t>(raw_default));
        if (!edk::meta::detail::is_plausible_ptr(ptr_raw)) return 0;
        const auto* cstr = reinterpret_cast<const char*>(ptr_raw);
        const std::size_t readable = safe_readable_bytes(cstr);
        if (readable == 0) return 0;
        const auto* nul = static_cast<const char*>(std::memchr(cstr, '\0', readable));
        if (!nul) return 0;
        const char* utf8 = store_string(
            fne_codec::decode_cp_to_utf8(std::string_view(cstr, static_cast<std::size_t>(nul - cstr)), cp_));
        return reinterpret_cast<std::intptr_t>(utf8);
    }

    edk::abi::lang                                      lang_;
    UINT                                                cp_;
    edk::abi::lib_info                                  lib_;
    std::deque<std::string>                             strings_;
    std::vector<edk::abi::cmd_info>                     commands_;
    std::deque<std::vector<edk::abi::arg_info>>         cmd_args_;
    std::vector<edk::abi::lib_data_type_info>           types_;
    std::deque<std::vector<edk::abi::unit_property>>    type_props_;
    std::deque<std::vector<edk::abi::lib_data_type_element>> type_elems_;
    std::deque<std::vector<edk::abi::event_info2>>      type_events_v2_;
    std::deque<std::vector<edk::abi::event_arg_info2>>  event_args_v2_;
    std::deque<std::vector<edk::abi::event_info>>       type_events_v1_;
    std::deque<std::vector<edk::abi::event_arg_info>>   event_args_v1_;
    std::vector<edk::abi::lib_const_info>               consts_;
};

} // namespace meta_detail

inline std::string export_probed_lib_to_meta_json(
    const edk::abi::lib_info& info,
    std::string_view file_stem,
    bool pretty = true) {
    edk::meta::ExportMetaOptions opts{};
    opts.file_stem = file_stem;
    opts.pretty = pretty;

    if (info.m_nLanguage == edk::abi::lang::utf8) {
        return edk::meta::export_library_meta_json(info, opts);
    }
    meta_detail::Utf8LibMirror mirror(info);
    return edk::meta::export_library_meta_json(mirror.lib(), opts);
}

} // namespace easycore_ide::fne_bridge
