// 独立沙盒宿主：支持库加载/卸载、离线 lib.meta.json 探测与 SDK 元数据全量序列化 RPC

#include "fne_host_internal.hpp"
#include "fne_meta_export.hpp"

#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>
#include <eobjparse/text.hpp>

#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide::fne_host {

void write_lib_summary(fb::WireWriter& w, const abi::lib_info* info, const std::string& file_name,
                       const std::string& path_utf8, uint32_t slot, bool cwnd_ok) {
    const abi::lang lang = info ? static_cast<abi::lang>(info->m_nLanguage) : abi::lang::gbk;
    auto safe_dec = [&](const char* s) -> std::string {
        if (!s || !seh_touch_cstr(s)) return {};
        return decode_lib_str(s, lang);
    };
    w.str(file_name);
    w.str(path_utf8);
    w.str(info ? safe_dec(info->m_szName) : std::string{});
    w.str(info ? safe_dec(info->m_szGuid) : std::string{});
    w.str(info ? safe_dec(info->m_szExplain) : std::string{});
    w.i32(info ? info->m_nMajorVersion : 0);
    w.i32(info ? info->m_nMinorVersion : 0);
    w.u32(static_cast<uint32_t>(lang));
    w.i32(info ? info->m_nCmdCount : 0);
    w.i32(info ? info->m_nDataTypeCount : 0);
    w.i32(info ? info->m_nLibConstCount : 0);
    w.b(cwnd_ok);

    std::vector<std::string> cats;
    if (info && info->m_szzCategory && seh_touch_zz(info->m_szzCategory)) {
        const char* p = info->m_szzCategory;
        while (*p) {
            cats.push_back(safe_dec(p));
            p += std::strlen(p) + 1;
        }
    }
    w.u32(static_cast<uint32_t>(cats.size()));
    for (const auto& c : cats) w.str(c);

    struct Wu {
        uint32_t dt; std::string name, en, exp; bool cont, win; int32_t pc, ec; uint8_t extra_flags;
    };
    std::vector<Wu> units;
    if (info && info->m_pDataType && info->m_nDataTypeCount > 0 &&
        seh_touch_bytes(info->m_pDataType, static_cast<size_t>(info->m_nDataTypeCount) * sizeof(abi::lib_data_type_info))) {
        for (int32_t i = 0; i < info->m_nDataTypeCount; ++i) {
            const auto& dt = info->m_pDataType[i];
            if (!abi::HasFlag(dt.m_dwState, abi::DataTypeState::WindowUnit)) continue;
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::Hidden)) continue;
            const uint32_t code = (slot << 16) | static_cast<uint32_t>(i + 1);
            const bool is_win = i == 0 && (is_win32_provider(info) || is_legacy_core(info));
            uint8_t extra_fl = 0;
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::FunctionProvider)) extra_fl |= 0x01u;
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::TabUnit)) extra_fl |= 0x02u;
            units.push_back(Wu{
                code,
                safe_dec(dt.m_szName),
                safe_dec(dt.m_szEgName),
                safe_dec(dt.m_szExplain),
                abi::HasFlag(dt.m_dwState, abi::DataTypeState::Container),
                is_win,
                dt.m_nPropertyCount,
                dt.m_nEventCount,
                extra_fl
            });
        }
    }
    w.u32(static_cast<uint32_t>(units.size()));
    for (const auto& u : units) {
        w.u32(u.dt);
        w.str(u.name);
        w.str(u.en);
        w.str(u.exp);
        w.b(u.cont);
        w.b(u.win);
        w.i32(u.pc);
        w.i32(u.ec);
    }
    for (const auto& u : units) {
        w.u8(u.extra_flags);
    }
    w.u32(info ? abi::Raw(info->m_dwState) : 0u);
    uint64_t ext_os = 0ull;
    if (info) {
        if (const auto pt = query_platform_table_safe(info)) {
            const auto abi_tbl = pt->as_abi_table();
            ext_os = edk::platform::resolve_library_os(abi::Raw(info->m_dwState), &abi_tbl);
        } else {
            ext_os = edk::platform::resolve_library_os(abi::Raw(info->m_dwState), nullptr);
        }
    }
    w.u64(ext_os);
}

void handle_load_core(RpcContext& ctx) {
    const std::string path_utf8 = ctx.rd.str();
    if (!ctx.rd.ok() || path_utf8.empty()) {
        ctx.err(-1, "核心支持库路径无效");
        return;
    }
    const std::string core_fname = file_name_from_utf8(path_utf8);
    if (g_core.module && g_core.info && g_core.path_utf8 == path_utf8) {
        write_lib_summary(ctx.rep, g_core.info, g_core.file_name, path_utf8, 1u, is_legacy_core(g_core.info));
        ctx.ok();
        return;
    }
    if (g_core.module) {
        ctx.state.clear_forms();
        ::FreeLibrary(g_core.module);
        g_core = {};
    }
    const std::wstring wpath = utf8_to_wide(path_utf8);
    HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) {
        ctx.err(-2, "LoadLibraryExW 载入核心库 " + core_fname + " 失败 (err=" + std::to_string(::GetLastError()) + ")");
        return;
    }
    const abi::lib_info* info = nullptr;
    DWORD exc_code = 0;
    if (!seh_query_lib_info(mod, &host_notify_sys, info, exc_code) ||
        !info || !info->m_pDataType || info->m_nDataTypeCount <= 0) {
        ::FreeLibrary(mod);
        if (exc_code != 0) {
            char hex[32]{};
            std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
            ctx.err(-3, "核心库 " + core_fname + " GetNewInf 发生异常 (" + hex + ")");
        } else {
            ctx.err(-3, "核心库 " + core_fname + " 返回无效 LIB_INFO");
        }
        return;
    }
    g_core.module = mod;
    g_core.info = info;
    g_core.language = static_cast<abi::lang>(info->m_nLanguage);
    g_core.file_name = core_fname;
    g_core.path_utf8 = path_utf8;
    const bool is_ert = edk::runtime::from_guid(decode_lib_str(info->m_szGuid, g_core.language)) ==
                        edk::runtime::CoreKind::Ert;
    const bool cwnd_ok = !is_ert && probe_core_cwnd(info->m_pfnNotify);
    if (!is_ert && !cwnd_ok) {
        ctx.err(-4, "核心库 " + core_fname + " 缺少 NAS_CREATE_CWND_OBJECT_FROM_HWND 通知支持");
        return;
    }
    write_lib_summary(ctx.rep, info, g_core.file_name, path_utf8, 1u, cwnd_ok);
    ctx.ok();
}

void handle_probe_library(RpcContext& ctx) {
    const std::string file_name = ctx.rd.str();
    const std::string path_utf8 = ctx.rd.str();
    if (!ctx.rd.ok() || path_utf8.empty()) {
        ctx.err(-1, "支持库路径无效");
        return;
    }
    const std::wstring wpath = utf8_to_wide(path_utf8);
    HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) {
        ctx.err(-2, "LoadLibraryExW 载入失败 (" + std::to_string(::GetLastError()) + ")");
        return;
    }
    const abi::lib_info* info = nullptr;
    DWORD exc_code = 0;
    if (!seh_query_lib_info(mod, nullptr, info, exc_code) || !info) {
        ::FreeLibrary(mod);
        if (exc_code != 0) {
            char hex[32]{};
            std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
            ctx.err(-3, std::string("GetNewInf 发生异常 (") + hex + ")");
        } else {
            ctx.err(-3, "无效的 LIB_INFO");
        }
        return;
    }
    write_lib_summary(ctx.rep, info, file_name, path_utf8, 2u, false);
    ::FreeLibrary(mod);
    ctx.ok();
}

void handle_probe_meta_json(RpcContext& ctx) {
    const std::string file_stem = ctx.rd.str();
    const std::string path_utf8 = ctx.rd.str();
    const bool pretty = ctx.rd.remaining() > 0 ? ctx.rd.b() : true;
    if (!ctx.rd.ok() || path_utf8.empty()) {
        ctx.err(-1, "支持库路径无效");
        return;
    }
    const std::wstring wpath = utf8_to_wide(path_utf8);
    HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) {
        ctx.err(-2, "LoadLibraryExW 载入失败 (" + std::to_string(::GetLastError()) + ")");
        return;
    }
    const abi::lib_info* info = nullptr;
    DWORD exc_code = 0;
    if (!seh_query_lib_info(mod, nullptr, info, exc_code) || !info) {
        ::FreeLibrary(mod);
        if (exc_code != 0) {
            char hex[32]{};
            std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
            ctx.err(-3, std::string("GetNewInf 发生异常 (") + hex + ")");
        } else {
            ctx.err(-3, "无效的 LIB_INFO");
        }
        return;
    }
    std::string stem = file_stem;
    if (stem.empty()) {
        stem = file_name_from_utf8(path_utf8);
        const size_t dot = stem.rfind('.');
        if (dot != std::string::npos && dot > 0) stem.resize(dot);
    }
    std::string meta_json;
    std::string export_err;
    try {
        meta_json = fb::export_probed_lib_to_meta_json(*info, stem, pretty);
    } catch (const std::exception& ex) {
        export_err = ex.what();
    } catch (...) {
        export_err = "导出 lib.meta.json 时发生未知异常";
    }
    ::FreeLibrary(mod);
    if (!export_err.empty() || meta_json.empty()) {
        ctx.err(-4, export_err.empty() ? "导出元数据为空" : export_err);
        return;
    }
    ctx.rep.u32(kHostBitness);
    ctx.rep.str(meta_json);
    ctx.ok();
}

void handle_load_library_slot(RpcContext& ctx) {
    const uint16_t slot = static_cast<uint16_t>(ctx.rd.u32());
    const std::string file_name = ctx.rd.str();
    const std::string path_utf8 = ctx.rd.str();
    if (!ctx.rd.ok() || slot == 0u || path_utf8.empty()) {
        ctx.err(-1, "支持库槽位或路径无效");
        return;
    }
    if (auto it = g_extra_libs.find(slot); it != g_extra_libs.end()) {
        if (it->second.info && it->second.path_utf8 == path_utf8) {
            write_lib_summary(ctx.rep, it->second.info, file_name, path_utf8,
                              static_cast<uint32_t>(slot) + 1u, window_root_type() >> 16 == slot + 1u);
            ctx.ok();
            return;
        }
        if (is_win32_provider(it->second.info)) ctx.state.clear_forms();
        destroy_host_main_proxy_window();
        ensure_host_main_proxy_window(ctx.state.hinst);
        if (it->second.module) ::FreeLibrary(it->second.module);
        g_extra_libs.erase(it);
    }
    const std::wstring wpath = utf8_to_wide(path_utf8);
    prepare_library_cwd_for_load(wpath, slot);
    HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) {
        ctx.err(-2, "LoadLibraryExW 载入失败 (" + std::to_string(::GetLastError()) + ")");
        return;
    }
    const abi::lib_info* info = nullptr;
    DWORD exc_code = 0;
    if (!seh_query_lib_info(mod, &host_notify_sys, info, exc_code) || !info) {
        ::FreeLibrary(mod);
        if (exc_code != 0) {
            char hex[32]{};
            std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
            ctx.err(-3, std::string("支持库初始化异常 (") + hex + ")");
        } else {
            ctx.err(-3, "无效的 LIB_INFO");
        }
        return;
    }
    if (is_win32_provider(info) && window_root_type() != 0u) {
        ::FreeLibrary(mod);
        ctx.err(-3, "已有窗口提供者，不能重复加载 Win32 基础支持库");
        return;
    }
    CoreSlot cs{};
    cs.module = mod;
    cs.info = info;
    cs.language = static_cast<abi::lang>(info->m_nLanguage);
    cs.file_name = file_name;
    cs.path_utf8 = path_utf8;
    g_extra_libs[slot] = std::move(cs);
    write_lib_summary(ctx.rep, info, file_name, path_utf8,
                      static_cast<uint32_t>(slot) + 1u, window_root_type() >> 16 == slot + 1u);
    ctx.ok();
}

void handle_unload_library_slot(RpcContext& ctx) {
    const uint16_t slot = static_cast<uint16_t>(ctx.rd.u32());
    if (!ctx.rd.ok() || slot == 0u) {
        ctx.err(-1, "不可卸载核心支持库槽位 0");
        return;
    }
    const uint32_t dt_hi = static_cast<uint32_t>(slot) + 1u;
    for (auto& kv : ctx.state.forms) {
        if (!kv.second) continue;
        auto& units = kv.second->units;
        for (size_t i = units.size(); i-- > 1; ) {
            if ((units[i].data_type >> 16) == dt_hi) {
                if (units[i].hwnd && ::IsWindow(units[i].hwnd)) {
                    ::DestroyWindow(units[i].hwnd);
                }
                units.erase(units.begin() + static_cast<ptrdiff_t>(i));
            }
        }
    }
    if (auto it = g_extra_libs.find(slot); it != g_extra_libs.end()) {
        if (is_win32_provider(it->second.info)) ctx.state.clear_forms();
        destroy_host_main_proxy_window();
        ensure_host_main_proxy_window(ctx.state.hinst);
        if (it->second.module) ::FreeLibrary(it->second.module);
        g_extra_libs.erase(it);
    }
    ctx.ok_empty();
}

void handle_export_sdk_meta(RpcContext& ctx) {
    const uint16_t lib_slot = static_cast<uint16_t>(ctx.rd.u32());
    const uint32_t proj_cs_raw = ctx.rd.u32(); // 0 = GBK, 1 = UTF-8
    const CoreSlot* slot_ptr = lib_slot_for(lib_slot);
    if (!ctx.rd.ok() || !slot_ptr || !slot_ptr->info) {
        ctx.err(-1, "目标支持库槽位未载入");
        return;
    }
    const auto* info = slot_ptr->info;
    const auto lib_lang = slot_ptr->language;
    const auto proj_cs = (proj_cs_raw == 1u) ? eobjparse::text::Charset::Utf8 : eobjparse::text::Charset::Gbk;
    auto dec = [&](const char* s) -> std::string {
        if (!s || !seh_touch_cstr(s)) return {};
        return decode_lib_str(s, lib_lang);
    };
    auto qualify = [&](uint32_t dt) -> uint32_t {
        if (dt == 0u) return 0u;
        if (edk::ids::IsLibraryDataType(dt) && (dt >> 16u) == 0u) {
            return dt | (static_cast<uint32_t>(lib_slot + 1u) << 16u);
        }
        return dt;
    };
    auto push_u16_b = [](std::vector<uint8_t>& b, uint16_t v) {
        b.push_back(static_cast<uint8_t>(v & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    };
    auto push_u32_b = [](std::vector<uint8_t>& b, uint32_t v) {
        b.push_back(static_cast<uint8_t>(v & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
        b.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    };
    auto push_f64_b = [](std::vector<uint8_t>& b, double d) {
        uint64_t bits = 0; std::memcpy(&bits, &d, 8);
        for (int i = 0; i < 8; ++i) b.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFFu));
    };

    auto& rep = ctx.rep;
    rep.str(dec(info->m_szName));
    rep.str(dec(info->m_szGuid));
    rep.str(dec(info->m_szExplain));
    rep.i32(info->m_nMajorVersion);
    rep.i32(info->m_nMinorVersion);
    rep.u32(abi::Raw(info->m_dwState));
    rep.i32(static_cast<int32_t>(info->m_nLanguage));
    rep.i32(info->m_nRqSysMajorVer);
    rep.i32(info->m_nRqSysMinorVer);
    rep.str(dec(info->m_szAuthor));
    rep.str(dec(info->m_szZipCode));
    rep.str(dec(info->m_szAddress));
    rep.str(dec(info->m_szPhoto));
    rep.str(dec(info->m_szFax));
    rep.str(dec(info->m_szEmail));
    rep.str(dec(info->m_szHomePage));
    rep.str(dec(info->m_szOther));
    std::vector<std::string> cats;
    if (info->m_szzCategory && seh_touch_zz(info->m_szzCategory)) {
        const char* p = info->m_szzCategory;
        while (*p) {
            cats.push_back(dec(p));
            p += std::strlen(p) + 1;
        }
    }
    rep.u32(static_cast<uint32_t>(cats.size()));
    for (const auto& c : cats) rep.str(c);

    const int32_t cmd_n = (info->m_pBeginCmdInfo && info->m_nCmdCount > 0 &&
                           seh_touch_bytes(info->m_pBeginCmdInfo,
                                           static_cast<size_t>(info->m_nCmdCount) * sizeof(abi::cmd_info)))
                          ? info->m_nCmdCount : 0;
    rep.u32(static_cast<uint32_t>(cmd_n));
    for (int32_t k = 0; k < cmd_n; ++k) {
        const auto& e = info->m_pBeginCmdInfo[k];
        const int32_t an = (e.m_pBeginArgInfo && e.m_nArgCount > 0 &&
                            seh_probe_arg_table(e.m_pBeginArgInfo, e.m_nArgCount))
                           ? e.m_nArgCount : 0;
        rep.u32(static_cast<uint32_t>(k));
        rep.u16(abi::Raw(e.m_wState));
        rep.u16(e.m_wReserved);
        rep.u32(qualify(e.m_dtRetValType));
        rep.i32(an);
        rep.i32(static_cast<int32_t>(e.m_shtCategory));
        rep.i32(static_cast<int32_t>(e.m_shtUserLevel));
        rep.b(e.m_shtCategory == -1 ||
              abi::HasFlag(e.m_wState, abi::CommandState::Hidden | abi::CommandState::Error));
        rep.str(dec(e.m_szName));
        rep.str(dec(e.m_szEgName));
        rep.str(dec(e.m_szExplain));
        rep.u32(static_cast<uint32_t>(an));
        for (int32_t n = 0; n < an; ++n) {
            const auto& arg = e.m_pBeginArgInfo[n];
            rep.u32(qualify(arg.m_dtType));
            rep.u32(abi::Raw(arg.m_dwState));
            rep.str(dec(arg.m_szName));
            rep.str(dec(arg.m_szExplain));
            std::vector<uint8_t> def_tok;
            if (abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue)) {
                if ((arg.m_dtType & 0xFFFF0000u) == 0x80000000u && (arg.m_dtType & 0xFFu) == 1u) {
                    def_tok.push_back(0x17u);
                    push_f64_b(def_tok, static_cast<double>(arg.m_nDefault));
                } else if (arg.m_dtType == abi::sdt_bool) {
                    def_tok.push_back(0x18u);
                    push_u16_b(def_tok, arg.m_nDefault ? 0xFFFFu : 0x0000u);
                } else if (arg.m_dtType == abi::sdt_text && arg.m_nDefault != 0) {
                    const char* raw_s = reinterpret_cast<const char*>(static_cast<intptr_t>(arg.m_nDefault));
                    if (seh_touch_cstr(raw_s)) {
                        const std::string u8 = dec(raw_s);
                        const std::string enc = eobjparse::text::EncodeFromUtf8(u8, proj_cs);
                        def_tok.push_back(0x1Au);
                        push_u32_b(def_tok, static_cast<uint32_t>(enc.size() + 1u));
                        def_tok.insert(def_tok.end(),
                                       reinterpret_cast<const uint8_t*>(enc.data()),
                                       reinterpret_cast<const uint8_t*>(enc.data() + enc.size()));
                        def_tok.push_back(0u);
                    }
                }
            }
            rep.blob(def_tok.data(), def_tok.size());
        }
    }

    auto decode_ary_spec_b = [](const uint8_t* spec) -> std::string {
        if (!spec || !seh_touch_bytes(spec, 1u) || spec[0] == 0 || spec[0] > 200) return {};
        const int dims = spec[0];
        if (!seh_touch_bytes(spec, 1u + static_cast<size_t>(dims) * sizeof(int32_t))) return {};
        std::string out;
        for (int i = 0; i < dims; ++i) {
            int32_t d = 0;
            std::memcpy(&d, spec + 1 + 4 * i, sizeof(int32_t));
            if (dims == 1 && d == 0) return "0";
            if (d > 0) out += std::to_string(d);
            if (i != dims - 1) out.push_back(',');
        }
        return out;
    };
    const int32_t type_n = (info->m_pDataType && info->m_nDataTypeCount > 0 &&
                            seh_touch_bytes(info->m_pDataType,
                                            static_cast<size_t>(info->m_nDataTypeCount) * sizeof(abi::lib_data_type_info)))
                           ? info->m_nDataTypeCount : 0;
    rep.u32(static_cast<uint32_t>(type_n));
    for (int32_t ti = 0; ti < type_n; ++ti) {
        const auto& dt = info->m_pDataType[ti];
        const uint32_t tid = (static_cast<uint32_t>(lib_slot + 1u) << 16u) | static_cast<uint32_t>(ti + 1u);
        const bool is_enum = abi::HasFlag(dt.m_dwState, abi::DataTypeState::Enum);
        rep.u32(tid);
        rep.u32(abi::Raw(dt.m_dwState));
        rep.b(is_enum);
        rep.b(abi::HasFlag(dt.m_dwState, abi::DataTypeState::WindowUnit));
        rep.b(abi::HasFlag(dt.m_dwState, abi::DataTypeState::Hidden | abi::DataTypeState::Error));
        rep.str(dec(dt.m_szName));
        rep.str(dec(dt.m_szEgName));
        rep.str(dec(dt.m_szExplain));

        struct Pm {
            uint32_t mid = 0, vt = 0, el_state = 0;
            uint16_t pr_state = 0;
            int16_t pr_kind = 0;
            bool is_el = false;
            int32_t def_v = 0;
            std::string def_txt, ary_spec, nm, en, ex;
            std::vector<std::string> picks;
        };
        std::vector<Pm> props;
        if (dt.m_pPropertyBegin && dt.m_nPropertyCount > 0 && seh_probe_property_table(&dt)) {
            for (int32_t i = 0; i < dt.m_nPropertyCount; ++i) {
                const auto& pr = dt.m_pPropertyBegin[i];
                if (abi::HasFlag(pr.m_wState, abi::PropertyState::Hidden) || !pr.m_szName) continue;
                Pm pm;
                pm.mid = static_cast<uint32_t>(i + 1);
                pm.vt = abi::UnitPropertyDataType(pr.m_shtType);
                pm.pr_state = abi::Raw(pr.m_wState);
                pm.pr_kind = static_cast<int16_t>(pr.m_shtType);
                pm.is_el = false;
                pm.nm = dec(pr.m_szName);
                pm.en = dec(pr.m_szEgName);
                pm.ex = dec(pr.m_szExplain);
                if (pr.m_szzPickStr && seh_touch_zz(pr.m_szzPickStr) && pr.m_szzPickStr[0] != '\0' &&
                    (pr.m_shtType == abi::PropertyKind::PickSpecInt ||
                     pr.m_shtType == abi::PropertyKind::PickInt ||
                     pr.m_shtType == abi::PropertyKind::PickText ||
                     pr.m_shtType == abi::PropertyKind::EditPickText)) {
                    const char* p = pr.m_szzPickStr;
                    while (*p) {
                        pm.picks.push_back(dec(p));
                        p += std::strlen(p) + 1;
                    }
                }
                props.push_back(std::move(pm));
            }
        }
        if (dt.m_pElementBegin && dt.m_nElementCount > 0 &&
            !abi::HasFlag(dt.m_dwState, abi::DataTypeState::NoElementTable) &&
            seh_touch_bytes(dt.m_pElementBegin,
                            static_cast<size_t>(dt.m_nElementCount) * sizeof(abi::lib_data_type_element))) {
            for (int32_t i = 0; i < dt.m_nElementCount; ++i) {
                const auto& el = dt.m_pElementBegin[i];
                if (abi::HasFlag(el.m_dwState, abi::ElementState::Hidden) || !el.m_szName || !seh_touch_cstr(el.m_szName)) continue;
                Pm pm;
                pm.mid = static_cast<uint32_t>(i + 1);
                pm.vt = qualify(el.m_dtType);
                pm.is_el = true;
                pm.el_state = abi::Raw(el.m_dwState);
                pm.def_v = static_cast<int32_t>(el.m_nDefault);
                if (abi::HasFlag(el.m_dwState, abi::ElementState::HasDefaultValue) &&
                    el.m_dtType == abi::sdt_text && el.m_nDefault != 0) {
                    pm.def_txt = dec(reinterpret_cast<const char*>(static_cast<intptr_t>(el.m_nDefault)));
                }
                if (!is_enum) pm.ary_spec = decode_ary_spec_b(el.m_pArySpec);
                pm.nm = dec(el.m_szName);
                pm.en = dec(el.m_szEgName);
                pm.ex = dec(el.m_szExplain);
                props.push_back(std::move(pm));
            }
        }
        rep.u32(static_cast<uint32_t>(props.size()));
        for (const auto& pm : props) {
            rep.u32(pm.mid);
            rep.u32(pm.vt);
            rep.u16(pm.pr_state);
            rep.i32(static_cast<int32_t>(pm.pr_kind));
            rep.b(pm.is_el);
            rep.u32(pm.el_state);
            rep.i32(pm.def_v);
            rep.str(pm.def_txt);
            rep.str(pm.ary_spec);
            rep.u32(static_cast<uint32_t>(pm.picks.size()));
            for (const auto& opt : pm.picks) rep.str(opt);
            rep.str(pm.nm);
            rep.str(pm.en);
            rep.str(pm.ex);
        }

        struct EvArgB { uint32_t dt = 0; bool by_ref = false; std::string nm, ex; };
        struct EvB { uint32_t st = 0, ret = 0; std::string nm, ex; std::vector<EvArgB> args; };
        std::vector<EvB> events;
        if (dt.m_pEventBegin && dt.m_nEventCount > 0) {
            const bool ev_v2 = abi::HasFlag(dt.m_pEventBegin[0].m_dwState, abi::EventState::Version2);
            const auto* evs1 = reinterpret_cast<const abi::event_info*>(dt.m_pEventBegin);
            for (int32_t i = 0; i < dt.m_nEventCount; ++i) {
                EvB eb;
                if (ev_v2) {
                    const auto& ev = dt.m_pEventBegin[i];
                    if (!ev.m_szName || abi::HasFlag(ev.m_dwState, abi::EventState::Hidden)) continue;
                    eb.st = abi::Raw(ev.m_dwState);
                    eb.ret = qualify(ev.m_dtRetDataType);
                    eb.nm = dec(ev.m_szName);
                    eb.ex = dec(ev.m_szExplain);
                    if (ev.m_pEventArgInfo && ev.m_nArgCount > 0) {
                        for (int32_t a = 0; a < ev.m_nArgCount; ++a) {
                            const auto& ea = ev.m_pEventArgInfo[a];
                            if (!ea.m_szName) break;
                            eb.args.push_back(EvArgB{
                                qualify(ea.m_dtDataType),
                                abi::HasFlag(ea.m_dwState, abi::EventArgState::ByRef),
                                dec(ea.m_szName), dec(ea.m_szExplain)});
                        }
                    }
                } else {
                    const auto& ev = evs1[i];
                    if (!ev.m_szName || abi::HasFlag(ev.m_dwState, abi::EventState::Hidden)) continue;
                    eb.st = abi::Raw(ev.m_dwState);
                    if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnInt)) eb.ret = abi::sdt_int;
                    else if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnBool)) eb.ret = abi::sdt_bool;
                    eb.nm = dec(ev.m_szName);
                    eb.ex = dec(ev.m_szExplain);
                    if (ev.m_pEventArgInfo && ev.m_nArgCount > 0) {
                        for (int32_t a = 0; a < ev.m_nArgCount; ++a) {
                            const auto& ea = ev.m_pEventArgInfo[a];
                            if (!ea.m_szName) break;
                            eb.args.push_back(EvArgB{
                                abi::HasFlag(ea.m_dwState, abi::EventArgState::Bool) ? abi::sdt_bool : abi::sdt_int,
                                abi::HasFlag(ea.m_dwState, abi::EventArgState::ByRef),
                                dec(ea.m_szName), dec(ea.m_szExplain)});
                        }
                    }
                }
                events.push_back(std::move(eb));
            }
        }
        rep.u32(static_cast<uint32_t>(events.size()));
        for (const auto& ev : events) {
            rep.u32(ev.st);
            rep.u32(ev.ret);
            rep.str(ev.nm);
            rep.str(ev.ex);
            rep.u32(static_cast<uint32_t>(ev.args.size()));
            for (const auto& ea : ev.args) {
                rep.u32(ea.dt);
                rep.b(ea.by_ref);
                rep.str(ea.nm);
                rep.str(ea.ex);
            }
        }

        std::vector<uint32_t> mids;
        if (dt.m_pnCmdsIndex && dt.m_nCmdCount > 0 &&
            seh_touch_bytes(dt.m_pnCmdsIndex, static_cast<size_t>(dt.m_nCmdCount) * sizeof(int32_t))) {
            for (int32_t k = 0; k < dt.m_nCmdCount; ++k) {
                if (dt.m_pnCmdsIndex[k] >= 0) mids.push_back(static_cast<uint32_t>(dt.m_pnCmdsIndex[k]));
            }
        }
        rep.u32(static_cast<uint32_t>(mids.size()));
        for (uint32_t m : mids) rep.u32(m);
    }

    const int32_t const_n = (info->m_pLibConst && info->m_nLibConstCount > 0 &&
                             seh_touch_bytes(info->m_pLibConst,
                                             static_cast<size_t>(info->m_nLibConstCount) * sizeof(abi::lib_const_info)))
                            ? info->m_nLibConstCount : 0;
    rep.u32(static_cast<uint32_t>(const_n));
    for (int32_t n = 0; n < const_n; ++n) {
        const auto& lc = info->m_pLibConst[n];
        rep.u32((static_cast<uint32_t>(n + 1) << 16u) | static_cast<uint32_t>(lib_slot + 1u));
        rep.i32(static_cast<int32_t>(lc.m_shtType));
        uint64_t db_bits = 0;
        std::memcpy(&db_bits, &lc.m_dbValue, sizeof(db_bits));
        rep.u32(static_cast<uint32_t>(db_bits & 0xFFFFFFFFull));
        rep.u32(static_cast<uint32_t>((db_bits >> 32u) & 0xFFFFFFFFull));
        rep.str((lc.m_shtType == abi::ConstType::Text && lc.m_szText) ? dec(lc.m_szText) : std::string{});
        rep.str(dec(lc.m_szName));
        rep.str(dec(lc.m_szEgName));
        rep.str(dec(lc.m_szExplain));
    }

    struct WireAttrSchema {
        std::string name, alias, group, doc, default_value, enum_options, ns;
        uint32_t target_mask = 0;
        uint8_t value_kind = 0;
        uint8_t origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
        uint16_t flags = 0;
        int32_t hook_cmd_slot = edk::attrs::kNoHookCmdSlot;
        uint32_t hook_flags = 0;
    };
    std::vector<WireAttrSchema> attr_schemas;
    if (info->m_pfnNotify) {
        const auto* tbl = seh_query_attr_schema_table(info);
        if (tbl && is_readable_mem_range(tbl, edk::attrs::kAttrSchemaTableV1Size) &&
            (tbl->abi_version == edk::attrs::kAttrSchemaAbiVersionV1 ||
             is_readable_mem_range(tbl, sizeof(edk::attrs::attr_schema_table))) &&
            edk::attrs::is_valid_attr_schema_table(tbl, 512u) &&
            tbl->items && tbl->count > 0 &&
            is_readable_mem_range(tbl->items,
                                  static_cast<size_t>(tbl->count) * edk::attrs::attr_schema_item_stride(*tbl))) {
            const std::string ns = (tbl->namespace_utf8 && tbl->namespace_utf8[0])
                ? std::string(tbl->namespace_utf8)
                : dec(info->m_szName);
            attr_schemas.reserve(tbl->count);
            for (uint32_t ai = 0; ai < tbl->count; ++ai) {
                const auto it = edk::attrs::read_attr_schema_item_at(*tbl, ai);
                if (!it.name_utf8 || !it.name_utf8[0]) continue;
                WireAttrSchema ws;
                ws.name = it.name_utf8;
                if (it.alias_utf8) ws.alias = it.alias_utf8;
                if (it.group_utf8) ws.group = it.group_utf8;
                if (it.doc_utf8) ws.doc = it.doc_utf8;
                if (it.default_value_utf8) ws.default_value = it.default_value_utf8;
                if (it.enum_options_utf8) ws.enum_options = it.enum_options_utf8;
                ws.ns = ns;
                ws.target_mask = it.target_mask;
                ws.value_kind = it.value_kind;
                ws.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
                ws.flags = it.flags;
                ws.hook_cmd_slot = it.hook_cmd_slot;
                ws.hook_flags = it.hook_flags;
                attr_schemas.push_back(std::move(ws));
            }
        }
    }
    rep.u32(static_cast<uint32_t>(attr_schemas.size()));
    for (const auto& ws : attr_schemas) {
        rep.str(ws.name);
        rep.str(ws.alias);
        rep.str(ws.group);
        rep.str(ws.doc);
        rep.str(ws.default_value);
        rep.str(ws.enum_options);
        rep.str(ws.ns);
        rep.u32(ws.target_mask);
        rep.u8(ws.value_kind);
        rep.u8(ws.origin);
        rep.u16(ws.flags);
    }

    if (const auto pt = query_platform_table_safe(info)) {
        rep.u8(1u);
        rep.u64(pt->lib_os);
        rep.u64(pt->default_cmd_os);
        rep.u64(pt->default_type_os);
        rep.u32(pt->table_flags);
        rep.u32(static_cast<uint32_t>(pt->overrides.size()));
        for (const auto& ov : pt->overrides) {
            rep.u32(ov.kind);
            rep.u32(ov.index);
            rep.u32(ov.mode);
            rep.u64(ov.os_mask);
        }
    } else {
        rep.u8(0u);
    }

    rep.u32(static_cast<uint32_t>(attr_schemas.size()));
    for (const auto& ws : attr_schemas) {
        rep.i32(ws.hook_cmd_slot);
        rep.u32(ws.hook_flags);
    }

    ctx.ok();
}

} // namespace easycore_ide::fne_host
