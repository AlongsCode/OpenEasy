#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "scaffold.hpp"

#include "easyc/util/library_text.hpp"
#include <edk/meta_json.hpp>
#include <edk/text.hpp>

#include <cstring>
#include <deque>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fne_scaffold {
namespace {

std::size_t SafeReadableBytes(const void* pointer) noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    if (address < 0x10000u || address == abi::nr_err) return 0;
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(pointer, &memory, sizeof(memory)) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
        return 0;
    }
    const auto protection = memory.Protect & 0xff;
    if (protection == PAGE_EXECUTE) return 0;
    return memory.RegionSize - (address - reinterpret_cast<std::uintptr_t>(memory.BaseAddress));
}

bool IsEventTableV2(const abi::lib_data_type_info& type) noexcept {
    if (!type.m_pEventBegin || type.m_nEventCount <= 0) return true;
    static_assert(offsetof(abi::event_info, m_dwState) == offsetof(abi::event_info2, m_dwState));
    abi::EventState state{};
    const auto* bytes = reinterpret_cast<const char*>(type.m_pEventBegin);
    std::memcpy(&state, bytes + offsetof(abi::event_info, m_dwState), sizeof(state));
    return abi::HasFlag(state, abi::EventState::Version2);
}

std::string DecodeDependentLibsUtf8(std::string_view raw_double_nul, abi::lang language) {
    if (raw_double_nul.empty()) return {};
    std::string out;
    while (!raw_double_nul.empty() && raw_double_nul.front() != '\0') {
        const std::size_t sep = raw_double_nul.find('\0');
        const std::string_view entry = raw_double_nul.substr(0, sep);
        if (edk::text::validate_utf8(entry).valid) {
            out.append(entry);
        } else {
            out.append(DecodeText(entry, language));
        }
        out.push_back('\0');
        if (sep == std::string_view::npos) break;
        raw_double_nul.remove_prefix(sep + 1);
    }
    if (!out.empty()) out.push_back('\0'); // Double-NUL terminator
    return out;
}

struct SafeNotifyContext {
    abi::pfn_notify_lib_t orig_notify = nullptr;
    const char*           notify_sym  = nullptr;
    const char*           dep_libs    = nullptr;
};

thread_local const SafeNotifyContext* g_notify_ctx = nullptr;

struct ScopedNotifyContext {
    const SafeNotifyContext* prev = nullptr;
    explicit ScopedNotifyContext(const SafeNotifyContext* ctx) noexcept : prev(g_notify_ctx) {
        g_notify_ctx = ctx;
    }
    ~ScopedNotifyContext() { g_notify_ctx = prev; }
};

abi::notify_ret_t WINAPI SafeExportNotifyTrampoline(
    abi::NotifyLib msg, abi::notify_param_t p1, abi::notify_param_t p2)
{
    const auto* ctx = g_notify_ctx;
    if (!ctx) return abi::nr_err;
    switch (msg) {
        case abi::NotifyLib::GetNotifyLibFuncName:
            return (ctx->notify_sym && ctx->notify_sym[0] != '\0')
                ? abi::NotifyPtr(ctx->notify_sym)
                : abi::nr_err;
        case abi::NotifyLib::GetDependentLibs:
            return (ctx->dep_libs && ctx->dep_libs[0] != '\0')
                ? abi::NotifyPtr(ctx->dep_libs)
                : abi::nr_err;
        case abi::NotifyLib::NasGetAttrSchema:
        case abi::NotifyLib::NasGetPlatformTable:
            return ctx->orig_notify ? ctx->orig_notify(msg, p1, p2) : abi::nr_err;
        default:
            return abi::nr_err;
    }
}

class Utf8LibMirror {
public:
    explicit Utf8LibMirror(const abi::lib_info& src) : lang_(src.m_nLanguage), lib_(src) {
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
            std::string decoded = DecodeText(ReadStringList(src.m_szzCategory, src.m_nCategoryCount), lang_);
            decoded.push_back('\0');
            lib_.m_szzCategory = store_string(std::move(decoded));
        }
        if (src.m_szzDependFiles) {
            std::string decoded = DecodeText(ReadStringList(src.m_szzDependFiles), lang_);
            decoded.push_back('\0');
            lib_.m_szzDependFiles = store_string(std::move(decoded));
        }

        // Commands + Args
        const std::int32_t cmd_count = (src.m_pBeginCmdInfo && src.m_nCmdCount > 0) ? src.m_nCmdCount : 0;
        commands_.resize(static_cast<std::size_t>(cmd_count));
        for (std::int32_t i = 0; i < cmd_count; ++i) {
            const auto& sc = src.m_pBeginCmdInfo[i];
            auto& dc = commands_[static_cast<std::size_t>(i)];
            dc = sc;
            dc.m_szName    = copy_cstr(sc.m_szName);
            dc.m_szEgName  = copy_cstr(sc.m_szEgName);
            dc.m_szExplain = copy_cstr(sc.m_szExplain);

            const std::int32_t arg_count = (sc.m_pBeginArgInfo && sc.m_nArgCount > 0) ? sc.m_nArgCount : 0;
            if (arg_count > 0) {
                auto& dst_args = cmd_args_.emplace_back(static_cast<std::size_t>(arg_count));
                for (std::int32_t a = 0; a < arg_count; ++a) {
                    const auto& sa = sc.m_pBeginArgInfo[a];
                    auto& da = dst_args[static_cast<std::size_t>(a)];
                    da = sa;
                    da.m_szName    = copy_cstr(sa.m_szName);
                    da.m_szExplain = copy_cstr(sa.m_szExplain);
                    if (sa.m_dtType == abi::sdt_text &&
                        abi::HasFlag(sa.m_dwState, abi::ArgState::HasDefaultValue)) {
                        da.m_nDefault = copy_text_default(sa.m_nDefault);
                    }
                }
                dc.m_pBeginArgInfo = dst_args.data();
            } else {
                dc.m_pBeginArgInfo = nullptr;
            }
        }
        lib_.m_pBeginCmdInfo = commands_.empty() ? nullptr : commands_.data();

        // Types + Properties + Elements + Events (v1 & v2)
        const std::int32_t type_count = (src.m_pDataType && src.m_nDataTypeCount > 0) ? src.m_nDataTypeCount : 0;
        types_.resize(static_cast<std::size_t>(type_count));
        for (std::int32_t ti = 0; ti < type_count; ++ti) {
            const auto& st = src.m_pDataType[ti];
            auto& dt = types_[static_cast<std::size_t>(ti)];
            dt = st;
            dt.m_szName    = copy_cstr(st.m_szName);
            dt.m_szEgName  = copy_cstr(st.m_szEgName);
            dt.m_szExplain = copy_cstr(st.m_szExplain);

            // Properties (preserving ALL 4 NUL-separated entries for PropertyKind::FileName = 1016)
            const std::int32_t prop_count =
                (st.m_pPropertyBegin && st.m_nPropertyCount > 0) ? st.m_nPropertyCount : 0;
            if (prop_count > 0) {
                auto& dst_props = type_props_.emplace_back(static_cast<std::size_t>(prop_count));
                for (std::int32_t pi = 0; pi < prop_count; ++pi) {
                    const auto& sp = st.m_pPropertyBegin[pi];
                    auto& dp = dst_props[static_cast<std::size_t>(pi)];
                    dp = sp;
                    dp.m_szName    = copy_cstr(sp.m_szName);
                    dp.m_szEgName  = copy_cstr(sp.m_szEgName);
                    dp.m_szExplain = copy_cstr(sp.m_szExplain);
                    if (sp.m_szzPickStr) {
                        if (sp.m_shtType == abi::PropertyKind::FileName) {
                            const char* p = sp.m_szzPickStr;
                            std::string buf;
                            for (int k = 0; k < 4; ++k) {
                                const std::size_t len = std::strlen(p);
                                buf.append(DecodeText(std::string_view(p, len), lang_));
                                buf.push_back('\0');
                                p += len + 1u;
                            }
                            buf.push_back('\0');
                            dp.m_szzPickStr = store_string(std::move(buf));
                        } else {
                            std::string buf = DecodeText(ReadStringList(sp.m_szzPickStr), lang_);
                            buf.push_back('\0');
                            dp.m_szzPickStr = store_string(std::move(buf));
                        }
                    }
                }
                dt.m_pPropertyBegin = dst_props.data();
            } else {
                dt.m_pPropertyBegin = nullptr;
            }

            // Elements (preserving unnamed object_handle_element and m_pArySpec)
            const bool has_elem_table = !abi::HasFlag(st.m_dwState, abi::DataTypeState::NoElementTable);
            const std::int32_t elem_count =
                (has_elem_table && st.m_pElementBegin && st.m_nElementCount > 0) ? st.m_nElementCount : 0;
            if (elem_count > 0) {
                auto& dst_elems = type_elems_.emplace_back(static_cast<std::size_t>(elem_count));
                for (std::int32_t ei = 0; ei < elem_count; ++ei) {
                    const auto& se = st.m_pElementBegin[ei];
                    auto& de = dst_elems[static_cast<std::size_t>(ei)];
                    de = se;
                    de.m_szName    = copy_cstr(se.m_szName);
                    de.m_szEgName  = copy_cstr(se.m_szEgName);
                    de.m_szExplain = copy_cstr(se.m_szExplain);
                    if (se.m_dtType == abi::sdt_text &&
                        abi::HasFlag(se.m_dwState, abi::ElementState::HasDefaultValue)) {
                        de.m_nDefault = copy_text_default(se.m_nDefault);
                    }
                }
                dt.m_pElementBegin = dst_elems.data();
            } else {
                dt.m_pElementBegin = nullptr;
            }

            // Events (respect v1 event_info vs v2 event_info2)
            const std::int32_t ev_count = (st.m_pEventBegin && st.m_nEventCount > 0) ? st.m_nEventCount : 0;
            if (ev_count > 0) {
                if (IsEventTableV2(st)) {
                    auto& dst_evs = type_events_v2_.emplace_back(static_cast<std::size_t>(ev_count));
                    for (std::int32_t evi = 0; evi < ev_count; ++evi) {
                        const auto& sev = st.m_pEventBegin[evi];
                        auto& dev = dst_evs[static_cast<std::size_t>(evi)];
                        dev = sev;
                        dev.m_szName    = copy_cstr(sev.m_szName);
                        dev.m_szExplain = copy_cstr(sev.m_szExplain);
                        const std::int32_t eac =
                            (sev.m_pEventArgInfo && sev.m_nArgCount > 0) ? sev.m_nArgCount : 0;
                        if (eac > 0) {
                            auto& dst_ea = event_args_v2_.emplace_back(static_cast<std::size_t>(eac));
                            for (std::int32_t ea = 0; ea < eac; ++ea) {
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
                    const auto* src_v1 = reinterpret_cast<const abi::event_info*>(st.m_pEventBegin);
                    auto& dst_evs = type_events_v1_.emplace_back(static_cast<std::size_t>(ev_count));
                    for (std::int32_t evi = 0; evi < ev_count; ++evi) {
                        const auto& sev = src_v1[evi];
                        auto& dev = dst_evs[static_cast<std::size_t>(evi)];
                        dev = sev;
                        dev.m_szName    = copy_cstr(sev.m_szName);
                        dev.m_szExplain = copy_cstr(sev.m_szExplain);
                        const std::int32_t eac =
                            (sev.m_pEventArgInfo && sev.m_nArgCount > 0) ? sev.m_nArgCount : 0;
                        if (eac > 0) {
                            auto& dst_ea = event_args_v1_.emplace_back(static_cast<std::size_t>(eac));
                            for (std::int32_t ea = 0; ea < eac; ++ea) {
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
                    dt.m_pEventBegin = reinterpret_cast<const abi::event_info2*>(dst_evs.data());
                }
            } else {
                dt.m_pEventBegin = nullptr;
            }
        }
        lib_.m_pDataType = types_.empty() ? nullptr : types_.data();

        // Constants
        const std::int32_t const_count = (src.m_pLibConst && src.m_nLibConstCount > 0) ? src.m_nLibConstCount : 0;
        consts_.resize(static_cast<std::size_t>(const_count));
        for (std::int32_t ci = 0; ci < const_count; ++ci) {
            const auto& sc = src.m_pLibConst[ci];
            auto& dc = consts_[static_cast<std::size_t>(ci)];
            dc = sc;
            dc.m_szName    = copy_cstr(sc.m_szName);
            dc.m_szEgName  = copy_cstr(sc.m_szEgName);
            dc.m_szExplain = copy_cstr(sc.m_szExplain);
            if (sc.m_shtType == abi::ConstType::Text) {
                dc.m_szText = copy_cstr(sc.m_szText);
            }
        }
        lib_.m_pLibConst = consts_.empty() ? nullptr : consts_.data();
    }

    abi::lib_info& lib() noexcept { return lib_; }

private:
    const char* store_string(std::string s) {
        strings_.push_back(std::move(s));
        return strings_.back().c_str();
    }

    const char* copy_cstr(const char* raw) {
        if (!raw) return nullptr;
        return store_string(DecodeText(raw, lang_));
    }

    std::intptr_t copy_text_default(std::intptr_t raw_default) {
        const auto ptr_raw = static_cast<abi::notify_ret_t>(static_cast<std::uintptr_t>(raw_default));
        if (!edk::meta::detail::is_plausible_ptr(ptr_raw)) return 0;
        const auto* cstr = reinterpret_cast<const char*>(ptr_raw);
        const std::size_t readable = SafeReadableBytes(cstr);
        if (readable == 0) return 0;
        const auto* nul = static_cast<const char*>(std::memchr(cstr, '\0', readable));
        if (!nul) return 0;
        const char* utf8 = store_string(DecodeText(std::string_view(cstr, static_cast<std::size_t>(nul - cstr)), lang_));
        return reinterpret_cast<std::intptr_t>(utf8);
    }

    abi::lang                                        lang_;
    abi::lib_info                                    lib_;
    std::deque<std::string>                          strings_;
    std::vector<abi::cmd_info>                       commands_;
    std::deque<std::vector<abi::arg_info>>           cmd_args_;
    std::vector<abi::lib_data_type_info>             types_;
    std::deque<std::vector<abi::unit_property>>      type_props_;
    std::deque<std::vector<abi::lib_data_type_element>> type_elems_;
    std::deque<std::vector<abi::event_info2>>        type_events_v2_;
    std::deque<std::vector<abi::event_arg_info2>>    event_args_v2_;
    std::deque<std::vector<abi::event_info>>         type_events_v1_;
    std::deque<std::vector<abi::event_arg_info>>     event_args_v1_;
    std::vector<abi::lib_const_info>                 consts_;
};

} // namespace

std::string ExportLibraryMetaJson(const std::filesystem::path& source,
                                  const abi::lib_info& library,
                                  const Symbols& symbols,
                                  std::string_view dependencies,
                                  std::string_view file_stem_override,
                                  bool pretty)
{
    for (std::int32_t i = 0; i < library.m_nDataTypeCount; ++i) {
        const auto& type = library.m_pDataType[i];
        if (type.m_nPropertyCount < 0 || type.m_nPropertyCount > 65535 ||
            (type.m_nPropertyCount > 0 && !type.m_pPropertyBegin)) {
            throw std::runtime_error("支持库数据类型的属性表无效");
        }
        if (type.m_nEventCount < 0 || type.m_nEventCount > 65535 ||
            (type.m_nEventCount > 0 && !type.m_pEventBegin)) {
            throw std::runtime_error("支持库数据类型的事件表无效");
        }
    }

    const std::string stem = file_stem_override.empty()
        ? LowerAscii(BinaryStem(source))
        : std::string(file_stem_override);

    std::vector<std::string> decoded_cmd_syms;
    std::vector<const char*> cmd_sym_ptrs;
    decoded_cmd_syms.reserve(symbols.commands.size());
    cmd_sym_ptrs.reserve(symbols.commands.size());
    for (const auto& cs : symbols.commands) {
        if (edk::text::validate_utf8(cs.original).valid) {
            decoded_cmd_syms.push_back(cs.original);
        } else {
            decoded_cmd_syms.push_back(DecodeText(cs.original, library.m_nLanguage));
        }
        cmd_sym_ptrs.push_back(decoded_cmd_syms.back().c_str());
    }

    const std::string notify_sym = edk::text::validate_utf8(symbols.original_notify).valid
        ? symbols.original_notify
        : DecodeText(symbols.original_notify, library.m_nLanguage);
    const std::string dep_libs_utf8 = DecodeDependentLibsUtf8(dependencies, library.m_nLanguage);

    SafeNotifyContext ctx{};
    ctx.orig_notify = library.m_pfnNotify;
    ctx.notify_sym  = notify_sym.empty() ? nullptr : notify_sym.c_str();
    ctx.dep_libs    = dep_libs_utf8.empty() ? nullptr : dep_libs_utf8.c_str();

    edk::meta::ExportMetaOptions opts{};
    opts.file_stem = stem;
    opts.cmd_syms  = cmd_sym_ptrs;
    opts.pretty    = pretty;

    ScopedNotifyContext guard(&ctx);
    if (library.m_nLanguage == abi::lang::utf8) {
        abi::lib_info view = library;
        view.m_pfnNotify = &SafeExportNotifyTrampoline;
        return edk::meta::export_library_meta_json(view, opts);
    }

    Utf8LibMirror mirror(library);
    mirror.lib().m_pfnNotify = &SafeExportNotifyTrampoline;
    return edk::meta::export_library_meta_json(mirror.lib(), opts);
}

} // namespace fne_scaffold
