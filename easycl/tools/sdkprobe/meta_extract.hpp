#pragma once

// 独立 .fne -> lib.meta.json v2 提取器辅助模块：
// 支持 32 位进程内提取、通过同目录 sdkprobe64.exe 合并 64 位 arch_overrides、
// 以及基于 easy_libmeta::meta_cache 的本地指纹命中跳过。

#include <easy_libmeta/meta_cache.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <easy_libmeta/meta_model.hpp>
#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/lib_package.hpp>
#include <edk/platform.hpp>
#include <eobjparse/library_identity.hpp>

#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace sdkprobe_meta {

namespace abi  = edk::abi;
namespace attr = edk::attrs;
namespace plat = edk::platform;
namespace lm   = easy_libmeta;
namespace fs   = std::filesystem;

[[nodiscard]] inline bool IsReadableRange(const void* ptr, std::size_t bytes) noexcept {
    if (!ptr || bytes == 0u || reinterpret_cast<std::uintptr_t>(ptr) < 0x10000u)
        return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (::VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi))
        return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0u)
        return false;
    constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kReadMask) == 0u)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
    const auto addr = reinterpret_cast<std::uintptr_t>(ptr);
    return addr >= base && (base + mbi.RegionSize - addr) >= bytes;
}

[[nodiscard]] inline bool IsPlausibleNotifyPtr(abi::notify_ret_t raw) noexcept {
    constexpr abi::notify_ret_t kMinAddr = 0x10000u;
    constexpr abi::notify_ret_t kMaxAddr = (~abi::notify_ret_t{0}) - 0x10000u;
    return raw != 0u && raw != abi::nr_err && raw >= kMinAddr && raw <= kMaxAddr;
}

[[nodiscard]] inline std::size_t SafeCStringLen(const char* s, std::size_t max_len = (1u << 20)) noexcept {
    if (!s || !IsReadableRange(s, 1u)) return 0u;
    std::size_t n = 0u;
    while (n < max_len) {
        if ((n & 0xFFFu) == 0u && !IsReadableRange(s + n, 1u)) return n;
        if (s[n] == '\0') break;
        ++n;
    }
    return n;
}

[[nodiscard]] inline std::string SafeDecodeLibraryText(const char* raw, int language) {
    if (!raw || !IsReadableRange(raw, 1u)) return {};
    const std::size_t len = SafeCStringLen(raw);
    if (len == 0u) return {};
    return easyc::text::DecodeLibraryText(std::string_view(raw, len), language);
}

[[nodiscard]] inline std::string SafeUtf8CString(const char* raw) {
    if (!raw || !IsReadableRange(raw, 1u)) return {};
    const std::size_t len = SafeCStringLen(raw);
    return std::string(raw, len);
}

inline void ReadDoubleNulDecoded(const char* szz, int language, std::vector<std::string>& out,
                                 std::size_t max_entries = 65536u) {
    out.clear();
    if (!szz || !IsReadableRange(szz, 1u)) return;
    const char* p = szz;
    std::size_t count = 0u;
    while (count < max_entries && IsReadableRange(p, 1u) && *p != '\0') {
        const std::size_t len = SafeCStringLen(p, 65536u);
        out.push_back(easyc::text::DecodeLibraryText(std::string_view(p, len), language));
        p += len + 1u;
        ++count;
    }
}

[[nodiscard]] inline std::string FormatDoubleBitsHex(double v) {
    static constexpr char kHex[] = "0123456789abcdef";
    const auto bits = std::bit_cast<std::uint64_t>(v);
    std::string out(18u, '0');
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        const unsigned shift = static_cast<unsigned>((15 - i) * 4);
        out[static_cast<std::size_t>(2 + i)] = kHex[(bits >> shift) & 0x0Full];
    }
    return out;
}

[[nodiscard]] inline std::optional<lm::TypedDefault> DecodeTypedDefault(
    abi::data_type_t dt, bool has_default, std::intptr_t raw_default, int language) {
    if (!has_default) return std::nullopt;
    if (dt == abi::sdt_bool) {
        return lm::TypedDefault::make_bool(raw_default != 0);
    }
    if (dt == abi::sdt_text) {
        const auto ptr_raw = static_cast<abi::notify_ret_t>(static_cast<std::uintptr_t>(raw_default));
        if (!IsPlausibleNotifyPtr(ptr_raw)) return std::nullopt;
        const char* s = reinterpret_cast<const char*>(ptr_raw);
        if (!IsReadableRange(s, 1u)) return std::nullopt;
        return lm::TypedDefault::make_text(SafeDecodeLibraryText(s, language));
    }
    return lm::TypedDefault::make_int(static_cast<std::int64_t>(raw_default));
}

[[nodiscard]] inline std::string PathToUtf8(const fs::path& p) {
    return easyc::text::WideToUtf8(p.wstring());
}

[[nodiscard]] inline fs::path Utf8ToPath(std::string_view utf8) {
    return fs::path(easyc::text::Utf8ToWide(utf8));
}

[[nodiscard]] inline std::string InferStem(const fs::path& fne_path) {
    return edk::pkg::strip_lib_extension(PathToUtf8(fne_path.filename()));
}

[[nodiscard]] inline bool ExtractLibraryMetaFromFne32(
    const fs::path& fne32_path,
    std::string_view file_stem,
    lm::LibraryMeta& out,
    std::string& err) {
    std::error_code ec;
    const fs::path abs_path = fs::absolute(fne32_path, ec);
    HMODULE mod = ::LoadLibraryExW(abs_path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) {
        err = "LoadLibraryExW 失败 (" + std::to_string(::GetLastError()) + "): " + PathToUtf8(abs_path);
        return false;
    }

    const auto get_inf = reinterpret_cast<abi::pfn_get_lib_info_t>(
        ::GetProcAddress(mod, abi::kFuncNameGetLibInfo));
    if (!get_inf) {
        err = "支持库未导出 GetNewInf: " + PathToUtf8(abs_path);
        return false;
    }

    const abi::lib_info* info = get_inf();
    if (!info || !abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) ||
        !info->m_szGuid || !IsReadableRange(info->m_szGuid, 1u) || !*info->m_szGuid ||
        !info->m_szName || !IsReadableRange(info->m_szName, 1u)) {
        err = "支持库 LIB_INFO 头部无效: " + PathToUtf8(abs_path);
        return false;
    }

    const int language = abi::Raw(info->m_nLanguage);
    if (!easyc::text::IsSupportedLibraryLanguage(language)) {
        err = "不支持的库语言编码 (" + std::to_string(language) + "): " + PathToUtf8(abs_path);
        return false;
    }

    lm::LibraryMeta meta{};
    meta.schema_version = lm::kMetaSchemaVersion;
    meta.format_version = info->m_dwLibFormatVer;
    meta.guid           = SafeDecodeLibraryText(info->m_szGuid, language);
    meta.name           = SafeDecodeLibraryText(info->m_szName, language);
    meta.file_stem      = file_stem.empty() ? InferStem(abs_path) : std::string(file_stem);

    meta.version.major = info->m_nMajorVersion;
    meta.version.minor = info->m_nMinorVersion;
    meta.version.build = info->m_nBuildNumber;

    meta.requirements.sys_major  = info->m_nRqSysMajorVer;
    meta.requirements.sys_minor  = info->m_nRqSysMinorVer;
    meta.requirements.core_major = info->m_nRqSysKrnlLibMajorVer;
    meta.requirements.core_minor = info->m_nRqSysKrnlLibMinorVer;

    meta.language = language;
    meta.state    = abi::Raw(info->m_dwState);
    meta.explain  = SafeDecodeLibraryText(info->m_szExplain, language);

    meta.author.name     = SafeDecodeLibraryText(info->m_szAuthor, language);
    meta.author.zip_code = SafeDecodeLibraryText(info->m_szZipCode, language);
    meta.author.address  = SafeDecodeLibraryText(info->m_szAddress, language);
    meta.author.phone    = SafeDecodeLibraryText(info->m_szPhoto, language);
    meta.author.fax      = SafeDecodeLibraryText(info->m_szFax, language);
    meta.author.email    = SafeDecodeLibraryText(info->m_szEmail, language);
    meta.author.homepage = SafeDecodeLibraryText(info->m_szHomePage, language);
    meta.author.other    = SafeDecodeLibraryText(info->m_szOther, language);

    if (info->m_szzCategory && info->m_nCategoryCount > 0) {
        ReadDoubleNulDecoded(info->m_szzCategory, language, meta.categories,
                             static_cast<std::size_t>(info->m_nCategoryCount));
    }
    if (info->m_szzDependFiles) {
        ReadDoubleNulDecoded(info->m_szzDependFiles, language, meta.depend_files);
    }
    if (info->m_szzSuperTemplateInfo && IsReadableRange(info->m_szzSuperTemplateInfo, 1u) &&
        *info->m_szzSuperTemplateInfo != '\0') {
        meta.super_template_info = SafeDecodeLibraryText(info->m_szzSuperTemplateInfo, language);
    }

    const std::int32_t cmd_count =
        (info->m_pBeginCmdInfo && info->m_nCmdCount > 0 &&
         IsReadableRange(info->m_pBeginCmdInfo, static_cast<std::size_t>(info->m_nCmdCount) * sizeof(abi::cmd_info)))
            ? info->m_nCmdCount
            : 0;

    // 探测可选 NotifyLib 扩展（14 / 15 / 16 / 1040 / 1055）
    const char* const* notify_cmd_syms = nullptr;
    if (info->m_pfnNotify) {
        if (cmd_count > 0) {
            const auto r = info->m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0);
            if (IsPlausibleNotifyPtr(r) &&
                IsReadableRange(reinterpret_cast<const void*>(r),
                                static_cast<std::size_t>(cmd_count) * sizeof(const char*))) {
                notify_cmd_syms = reinterpret_cast<const char* const*>(r);
            }
        }
        {
            const auto r = info->m_pfnNotify(abi::NotifyLib::GetNotifyLibFuncName, 0, 0);
            if (IsPlausibleNotifyPtr(r)) {
                meta.static_link.notify_symbol =
                    SafeDecodeLibraryText(reinterpret_cast<const char*>(r), language);
            }
        }
        {
            const auto r = info->m_pfnNotify(abi::NotifyLib::GetDependentLibs, 0, 0);
            if (IsPlausibleNotifyPtr(r)) {
                ReadDoubleNulDecoded(reinterpret_cast<const char*>(r), language,
                                     meta.static_link.dependent_libs);
            }
        }
        {
            const auto r = info->m_pfnNotify(abi::NotifyLib::NasGetAttrSchema, 0, 0);
            if (IsPlausibleNotifyPtr(r)) {
                const auto* tbl = reinterpret_cast<const attr::attr_schema_table*>(r);
                if (IsReadableRange(tbl, attr::kAttrSchemaTableV1Size) &&
                    (tbl->abi_version == attr::kAttrSchemaAbiVersionV1 ||
                     IsReadableRange(tbl, sizeof(attr::attr_schema_table))) &&
                    attr::is_valid_attr_schema_table(tbl, 4096u) &&
                    tbl->items != nullptr && tbl->count > 0u &&
                    IsReadableRange(tbl->items,
                                    static_cast<std::size_t>(tbl->count) * attr::attr_schema_item_stride(*tbl))) {
                    const std::string ns =
                        (tbl->namespace_utf8 && IsReadableRange(tbl->namespace_utf8, 1u) &&
                         *tbl->namespace_utf8 != '\0')
                            ? SafeUtf8CString(tbl->namespace_utf8)
                            : meta.name;
                    meta.attr_schemas.reserve(tbl->count);
                    for (std::uint32_t i = 0u; i < tbl->count; ++i) {
                        const auto it = attr::read_attr_schema_item_at(*tbl, i);
                        const std::string name = SafeUtf8CString(it.name_utf8);
                        if (name.empty()) continue;
                        lm::AttrSchemaMeta am{};
                        am.name           = name;
                        am.alias          = SafeUtf8CString(it.alias_utf8);
                        am.group          = SafeUtf8CString(it.group_utf8);
                        am.doc            = SafeUtf8CString(it.doc_utf8);
                        am.default_value  = SafeUtf8CString(it.default_value_utf8);
                        am.enum_options   = SafeUtf8CString(it.enum_options_utf8);
                        am.namespace_name = ns;
                        am.target_mask    = it.target_mask;
                        am.value_kind     = it.value_kind;
                        am.origin         = it.origin;
                        am.flags          = it.flags;
                        am.hook_cmd_slot  = it.hook_cmd_slot;
                        am.hook_flags     = it.hook_flags;
                        meta.attr_schemas.push_back(std::move(am));
                    }
                }
            }
        }
        {
            const auto r = info->m_pfnNotify(abi::NotifyLib::NasGetPlatformTable, 0, 0);
            if (IsPlausibleNotifyPtr(r)) {
                const auto* tbl = reinterpret_cast<const plat::platform_support_table*>(r);
                if (IsReadableRange(tbl, sizeof(plat::platform_support_table)) &&
                    plat::is_valid_table(tbl) &&
                    (tbl->override_count == 0u ||
                     IsReadableRange(tbl->overrides,
                                     static_cast<std::size_t>(tbl->override_count) *
                                         sizeof(plat::platform_override)))) {
                    meta.platform_table = plat::TableSnapshot::from_abi_table(*tbl);
                }
            }
        }
    }

    // commands[]
    meta.commands.reserve(static_cast<std::size_t>(cmd_count));
    for (std::int32_t ci = 0; ci < cmd_count; ++ci) {
        const auto& c = info->m_pBeginCmdInfo[ci];
        lm::CommandMeta cm{};
        cm.index        = ci;
        cm.name         = SafeDecodeLibraryText(c.m_szName, language);
        cm.english      = SafeDecodeLibraryText(c.m_szEgName, language);
        cm.explain      = SafeDecodeLibraryText(c.m_szExplain, language);
        cm.symbol       = notify_cmd_syms ? SafeDecodeLibraryText(notify_cmd_syms[ci], language) : std::string{};
        cm.category     = c.m_shtCategory;
        cm.state        = abi::Raw(c.m_wState);
        cm.return_type  = c.m_dtRetValType;
        cm.syntax_key   = c.m_wReserved;
        cm.user_level   = abi::Raw(c.m_shtUserLevel);
        cm.bitmap_index = c.m_shtBitmapIndex;
        cm.bitmap_count = c.m_shtBitmapCount;

        if (c.m_pBeginArgInfo && c.m_nArgCount > 0 && c.m_nArgCount <= 65535 &&
            IsReadableRange(c.m_pBeginArgInfo, static_cast<std::size_t>(c.m_nArgCount) * sizeof(abi::arg_info))) {
            cm.args.reserve(static_cast<std::size_t>(c.m_nArgCount));
            for (std::int32_t ai = 0; ai < c.m_nArgCount; ++ai) {
                const auto& a = c.m_pBeginArgInfo[ai];
                lm::CommandArgMeta am{};
                am.name          = SafeDecodeLibraryText(a.m_szName, language);
                am.explain       = SafeDecodeLibraryText(a.m_szExplain, language);
                am.bitmap_index  = a.m_shtBitmapIndex;
                am.bitmap_count  = a.m_shtBitmapCount;
                am.type          = a.m_dtType;
                am.state         = abi::Raw(a.m_dwState);
                am.default_value = DecodeTypedDefault(
                    a.m_dtType, abi::HasFlag(a.m_dwState, abi::ArgState::HasDefaultValue),
                    a.m_nDefault, language);
                cm.args.push_back(std::move(am));
            }
        }
        meta.commands.push_back(std::move(cm));
    }

    // types[]
    const std::int32_t type_count =
        (info->m_pDataType && info->m_nDataTypeCount > 0 &&
         IsReadableRange(info->m_pDataType, static_cast<std::size_t>(info->m_nDataTypeCount) * sizeof(abi::lib_data_type_info)))
            ? info->m_nDataTypeCount
            : 0;
    meta.types.reserve(static_cast<std::size_t>(type_count));
    for (std::int32_t ti = 0; ti < type_count; ++ti) {
        const auto& dt = info->m_pDataType[ti];
        lm::TypeMeta tm{};
        tm.index         = ti;
        tm.name          = SafeDecodeLibraryText(dt.m_szName, language);
        tm.english       = SafeDecodeLibraryText(dt.m_szEgName, language);
        tm.explain       = SafeDecodeLibraryText(dt.m_szExplain, language);
        tm.state         = abi::Raw(dt.m_dwState);
        tm.unit_bmp_id   = dt.m_dwUnitBmpID;
        tm.has_interface = (dt.m_pfnGetInterface != nullptr);

        if (dt.m_pnCmdsIndex && dt.m_nCmdCount > 0 &&
            IsReadableRange(dt.m_pnCmdsIndex, static_cast<std::size_t>(dt.m_nCmdCount) * sizeof(std::int32_t))) {
            tm.method_cmd_ids.assign(dt.m_pnCmdsIndex, dt.m_pnCmdsIndex + dt.m_nCmdCount);
        }

        // properties[]
        if (dt.m_pPropertyBegin && dt.m_nPropertyCount > 0 &&
            IsReadableRange(dt.m_pPropertyBegin, static_cast<std::size_t>(dt.m_nPropertyCount) * sizeof(abi::unit_property))) {
            tm.properties.reserve(static_cast<std::size_t>(dt.m_nPropertyCount));
            for (std::int32_t pi = 0; pi < dt.m_nPropertyCount; ++pi) {
                const auto& pr = dt.m_pPropertyBegin[pi];
                lm::UnitPropertyMeta pm{};
                pm.index   = pi;
                pm.name    = SafeDecodeLibraryText(pr.m_szName, language);
                pm.english = SafeDecodeLibraryText(pr.m_szEgName, language);
                pm.explain = SafeDecodeLibraryText(pr.m_szExplain, language);
                pm.kind    = abi::Raw(pr.m_shtType);
                pm.state   = abi::Raw(pr.m_wState);
                if (pr.m_szzPickStr && IsReadableRange(pr.m_szzPickStr, 1u)) {
                    if (pr.m_shtType == abi::PropertyKind::FileName) {
                        const char* p = pr.m_szzPickStr;
                        for (int k = 0; k < 4; ++k) {
                            const std::size_t len = SafeCStringLen(p, 65536u);
                            pm.pick_strings.push_back(
                                easyc::text::DecodeLibraryText(std::string_view(p, len), language));
                            p += len + 1u;
                        }
                    } else {
                        ReadDoubleNulDecoded(pr.m_szzPickStr, language, pm.pick_strings);
                    }
                }
                tm.properties.push_back(std::move(pm));
            }
        }

        // elements[]
        const bool has_elem_table = !abi::HasFlag(dt.m_dwState, abi::DataTypeState::NoElementTable);
        if (has_elem_table && dt.m_pElementBegin && dt.m_nElementCount > 0 &&
            IsReadableRange(dt.m_pElementBegin, static_cast<std::size_t>(dt.m_nElementCount) * sizeof(abi::lib_data_type_element))) {
            tm.elements.reserve(static_cast<std::size_t>(dt.m_nElementCount));
            for (std::int32_t ei = 0; ei < dt.m_nElementCount; ++ei) {
                const auto& el = dt.m_pElementBegin[ei];
                lm::TypeElementMeta em{};
                em.index   = ei;
                em.type    = el.m_dtType;
                em.name    = SafeDecodeLibraryText(el.m_szName, language);
                em.english = SafeDecodeLibraryText(el.m_szEgName, language);
                em.explain = SafeDecodeLibraryText(el.m_szExplain, language);
                em.state   = abi::Raw(el.m_dwState);
                if (el.m_pArySpec && IsReadableRange(el.m_pArySpec, 1u)) {
                    const std::uint8_t dims = el.m_pArySpec[0];
                    if (dims > 0u && dims <= 200u &&
                        IsReadableRange(el.m_pArySpec, 1u + static_cast<std::size_t>(dims) * sizeof(std::int32_t))) {
                        em.array_dims.reserve(dims);
                        for (std::uint8_t d = 0u; d < dims; ++d) {
                            std::int32_t bound = 0;
                            std::memcpy(&bound, el.m_pArySpec + 1u + static_cast<std::size_t>(d) * sizeof(std::int32_t),
                                        sizeof(bound));
                            em.array_dims.push_back(bound);
                        }
                    }
                }
                em.default_value = DecodeTypedDefault(
                    el.m_dtType, abi::HasFlag(el.m_dwState, abi::ElementState::HasDefaultValue),
                    el.m_nDefault, language);
                tm.elements.push_back(std::move(em));
            }
        }

        // events[]
        const std::int32_t ev_count = (dt.m_pEventBegin && dt.m_nEventCount > 0) ? dt.m_nEventCount : 0;
        const bool ev_v2 = (ev_count == 0) ||
                           (IsReadableRange(dt.m_pEventBegin, sizeof(abi::event_info)) &&
                            abi::HasFlag(dt.m_pEventBegin[0].m_dwState, abi::EventState::Version2));
        tm.event_version = ev_v2 ? 2 : 1;
        if (ev_count > 0) {
            if (ev_v2 && IsReadableRange(dt.m_pEventBegin, static_cast<std::size_t>(ev_count) * sizeof(abi::event_info2))) {
                tm.events.reserve(static_cast<std::size_t>(ev_count));
                for (std::int32_t evi = 0; evi < ev_count; ++evi) {
                    const auto& ev = dt.m_pEventBegin[evi];
                    lm::EventMeta em{};
                    em.index       = evi;
                    em.name        = SafeDecodeLibraryText(ev.m_szName, language);
                    em.explain     = SafeDecodeLibraryText(ev.m_szExplain, language);
                    em.state       = abi::Raw(ev.m_dwState);
                    em.return_type = ev.m_dtRetDataType;
                    if (ev.m_pEventArgInfo && ev.m_nArgCount > 0 &&
                        IsReadableRange(ev.m_pEventArgInfo, static_cast<std::size_t>(ev.m_nArgCount) * sizeof(abi::event_arg_info2))) {
                        em.args.reserve(static_cast<std::size_t>(ev.m_nArgCount));
                        for (std::int32_t ea = 0; ea < ev.m_nArgCount; ++ea) {
                            const auto& arg = ev.m_pEventArgInfo[ea];
                            em.args.push_back(lm::EventArgMeta{
                                SafeDecodeLibraryText(arg.m_szName, language),
                                SafeDecodeLibraryText(arg.m_szExplain, language),
                                abi::Raw(arg.m_dwState),
                                arg.m_dtDataType,
                            });
                        }
                    }
                    tm.events.push_back(std::move(em));
                }
            } else if (!ev_v2 && IsReadableRange(dt.m_pEventBegin, static_cast<std::size_t>(ev_count) * sizeof(abi::event_info))) {
                const auto* evs1 = reinterpret_cast<const abi::event_info*>(dt.m_pEventBegin);
                tm.events.reserve(static_cast<std::size_t>(ev_count));
                for (std::int32_t evi = 0; evi < ev_count; ++evi) {
                    const auto& ev = evs1[evi];
                    lm::EventMeta em{};
                    em.index   = evi;
                    em.name    = SafeDecodeLibraryText(ev.m_szName, language);
                    em.explain = SafeDecodeLibraryText(ev.m_szExplain, language);
                    em.state   = abi::Raw(ev.m_dwState);
                    if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnInt)) em.return_type = abi::sdt_int;
                    else if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnBool)) em.return_type = abi::sdt_bool;
                    else em.return_type = abi::sdt_null;
                    if (ev.m_pEventArgInfo && ev.m_nArgCount > 0 &&
                        IsReadableRange(ev.m_pEventArgInfo, static_cast<std::size_t>(ev.m_nArgCount) * sizeof(abi::event_arg_info))) {
                        em.args.reserve(static_cast<std::size_t>(ev.m_nArgCount));
                        for (std::int32_t ea = 0; ea < ev.m_nArgCount; ++ea) {
                            const auto& arg = ev.m_pEventArgInfo[ea];
                            em.args.push_back(lm::EventArgMeta{
                                SafeDecodeLibraryText(arg.m_szName, language),
                                SafeDecodeLibraryText(arg.m_szExplain, language),
                                abi::Raw(arg.m_dwState),
                                abi::HasFlag(arg.m_dwState, abi::EventArgState::Bool) ? abi::sdt_bool : abi::sdt_int,
                            });
                        }
                    }
                    tm.events.push_back(std::move(em));
                }
            }
        }

        meta.types.push_back(std::move(tm));
    }

    // constants[]
    const std::int32_t const_count =
        (info->m_pLibConst && info->m_nLibConstCount > 0 &&
         IsReadableRange(info->m_pLibConst, static_cast<std::size_t>(info->m_nLibConstCount) * sizeof(abi::lib_const_info)))
            ? info->m_nLibConstCount
            : 0;
    meta.constants.reserve(static_cast<std::size_t>(const_count));
    for (std::int32_t ci = 0; ci < const_count; ++ci) {
        const auto& c = info->m_pLibConst[ci];
        lm::ConstantMeta cm{};
        cm.index   = ci;
        cm.name    = SafeDecodeLibraryText(c.m_szName, language);
        cm.english = SafeDecodeLibraryText(c.m_szEgName, language);
        cm.explain = SafeDecodeLibraryText(c.m_szExplain, language);
        cm.layout  = c.m_shtLayout;
        cm.kind    = c.m_shtType;
        switch (c.m_shtType) {
            case abi::ConstType::Num:
                cm.num_value    = c.m_dbValue;
                cm.num_bits_hex = FormatDoubleBitsHex(c.m_dbValue);
                break;
            case abi::ConstType::Bool:
                cm.bool_value = (c.m_dbValue != 0.0);
                break;
            case abi::ConstType::Text:
                cm.text_value = SafeDecodeLibraryText(c.m_szText, language);
                break;
            case abi::ConstType::Null:
            default:
                break;
        }
        meta.constants.push_back(std::move(cm));
    }

    // 不调用 FreeLibrary：部分闭源第三方 .fne 在卸载后会破坏进程退出路径，留给短生命周期进程退出清理。
    out = std::move(meta);
    return true;
}

[[nodiscard]] inline fs::path CurrentExeDir() {
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD n = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return n > 0 ? fs::path(buf, buf + n).parent_path() : fs::path{};
}

[[nodiscard]] inline fs::path FindSdkProbe64Exe(const fs::path& explicit_path) {
    std::error_code ec;
    if (!explicit_path.empty() && fs::is_regular_file(explicit_path, ec)) return explicit_path;
    wchar_t env_buf[4096]{};
    if (const DWORD n = ::GetEnvironmentVariableW(L"EASYC_SDKPROBE64", env_buf, 4096);
        n > 0 && n < 4096) {
        const fs::path p(env_buf, env_buf + n);
        if (fs::is_regular_file(p, ec)) return p;
    }
    const fs::path exe_dir = CurrentExeDir();
    if (!exe_dir.empty()) {
        const fs::path sibling = exe_dir / L"sdkprobe64.exe";
        if (fs::is_regular_file(sibling, ec)) return sibling;
    }
    return {};
}

[[nodiscard]] inline bool RunSdkProbe64(
    const fs::path& probe64_exe,
    const std::string& stdin_payload,
    std::string& stdout_out,
    std::string& err) {
    stdout_out.clear();
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE inR = nullptr, inW = nullptr, outR = nullptr, outW = nullptr;
    if (!::CreatePipe(&inR, &inW, &sa, 0) || !::CreatePipe(&outR, &outW, &sa, 0)) {
        if (inR) ::CloseHandle(inR);
        if (inW) ::CloseHandle(inW);
        if (outR) ::CloseHandle(outR);
        if (outW) ::CloseHandle(outW);
        err = "创建 sdkprobe64 管道失败";
        return false;
    }
    ::SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inR;
    si.hStdOutput = outW;
    si.hStdError = outW;

    PROCESS_INFORMATION pi{};
    std::wstring cmd_line = L"\"" + probe64_exe.wstring() + L"\"";
    const BOOL launched = ::CreateProcessW(
        probe64_exe.c_str(), cmd_line.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(inR);
    ::CloseHandle(outW);
    if (!launched) {
        ::CloseHandle(inW);
        ::CloseHandle(outR);
        err = "启动 sdkprobe64.exe 失败 (" + std::to_string(::GetLastError()) + "): " + PathToUtf8(probe64_exe);
        return false;
    }

    std::size_t off = 0u;
    while (off < stdin_payload.size()) {
        DWORD wr = 0u;
        if (!::WriteFile(inW, stdin_payload.data() + off,
                         static_cast<DWORD>(stdin_payload.size() - off), &wr, nullptr) || wr == 0u) {
            break;
        }
        off += wr;
    }
    ::CloseHandle(inW);

    char chunk[8192];
    DWORD rd = 0u;
    while (::ReadFile(outR, chunk, sizeof(chunk), &rd, nullptr) && rd > 0u) {
        stdout_out.append(chunk, rd);
    }
    ::CloseHandle(outR);

    ::WaitForSingleObject(pi.hProcess, 30000);
    DWORD exit_code = 1u;
    ::GetExitCodeProcess(pi.hProcess, &exit_code);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);

    if (exit_code != 0u) {
        err = "sdkprobe64.exe 退出码异常: " + std::to_string(exit_code);
        return false;
    }
    return true;
}

[[nodiscard]] inline bool ExtractLibraryMetaFromFne64(
    const fs::path& fne64_path,
    std::string_view file_stem,
    const fs::path& probe64_exe,
    lm::LibraryMeta& out,
    std::string& err) {
    if (probe64_exe.empty()) {
        err = "找不到 sdkprobe64.exe，无法提取 64 位支持库元数据";
        return false;
    }
    std::error_code ec;
    const fs::path abs_path = fs::absolute(fne64_path, ec);
    const std::string stem = file_stem.empty() ? InferStem(abs_path) : std::string(file_stem);
    const std::string payload = "META\t" + PathToUtf8(abs_path) + "\t" + stem + "\n";

    std::string json_out;
    if (!RunSdkProbe64(probe64_exe, payload, json_out, err)) return false;
    if (json_out.empty()) {
        err = "sdkprobe64.exe 未返回有效元数据: " + PathToUtf8(abs_path);
        return false;
    }
    return lm::parse_library_meta_json(json_out, out, &err);
}

[[nodiscard]] inline bool MergeX64OverridesFromProbe64(
    lm::LibraryMeta& meta32,
    const fs::path& fne64_path,
    const fs::path& probe64_exe,
    std::string& err) {
    if (probe64_exe.empty()) {
        err = "找不到 sdkprobe64.exe，无法合并 64 位 arch_overrides";
        return false;
    }
    std::error_code ec;
    const fs::path abs_path = fs::absolute(fne64_path, ec);
    const std::string payload = "0\t" + PathToUtf8(abs_path) + "\n";

    std::string raw_out;
    if (!RunSdkProbe64(probe64_exe, payload, raw_out, err)) return false;
    if (raw_out.empty()) {
        err = "sdkprobe64.exe 未返回 64 位探测记录: " + PathToUtf8(abs_path);
        return false;
    }

    bool verified_lib = false;
    lm::ArchOverride x64_ov{};

    std::istringstream iss(raw_out);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 2u) continue;
        std::istringstream ls(line);
        char kind = 0;
        std::size_t slot = 0u;
        std::size_t idx = 0u;
        if (!(ls >> kind >> slot >> idx) || slot != 0u) continue;

        if (kind == 'L') {
            std::int32_t minor = 0;
            std::string guid64;
            if ((ls >> minor >> guid64) &&
                static_cast<std::int32_t>(idx) == meta32.version.major &&
                minor == meta32.version.minor &&
                eobjparse::library_identity::same(meta32.file_stem, meta32.guid, meta32.file_stem, guid64)) {
                verified_lib = true;
            }
        } else if (kind == 'T') {
            std::size_t ec_cnt = 0u;
            if (!(ls >> ec_cnt) || idx >= meta32.types.size()) continue;
            const auto& dt32 = meta32.types[idx];
            lm::ArchTypeOverride tov{};
            tov.index = static_cast<std::int32_t>(idx);
            const std::size_t limit = (std::min)(ec_cnt, dt32.elements.size());
            for (std::size_t ei = 0u; ei < limit; ++ei) {
                abi::data_type_t dt64 = 0u;
                if ((ls >> std::hex >> dt64) && dt64 != dt32.elements[ei].type) {
                    tov.elements.push_back(lm::ArchElementOverride{static_cast<std::int32_t>(ei), dt64});
                }
            }
            if (!tov.elements.empty()) {
                x64_ov.types.push_back(std::move(tov));
            }
        } else if (kind == 'C') {
            abi::data_type_t ret64 = 0u;
            std::size_t ac = 0u;
            if (!(ls >> std::hex >> ret64 >> std::dec >> ac) || idx >= meta32.commands.size()) continue;
            const auto& c32 = meta32.commands[idx];
            lm::ArchCommandOverride cov{};
            cov.index = static_cast<std::int32_t>(idx);
            bool changed = false;
            if (ret64 != c32.return_type) {
                cov.return_type = ret64;
                changed = true;
            }
            const std::size_t limit = (std::min)(ac, c32.args.size());
            for (std::size_t ai = 0u; ai < limit; ++ai) {
                abi::data_type_t at64 = 0u;
                if ((ls >> std::hex >> at64) && at64 != c32.args[ai].type) {
                    cov.args.push_back(lm::ArchArgOverride{static_cast<std::int32_t>(ai), at64});
                    changed = true;
                }
            }
            if (changed) {
                x64_ov.commands.push_back(std::move(cov));
            }
        }
    }

    if (!verified_lib) {
        err = "64 位支持库与 32 位支持库的 GUID 或版本号不匹配: " + PathToUtf8(abs_path);
        return false;
    }

    if (!x64_ov.empty()) {
        meta32.arch_overrides["x64"] = std::move(x64_ov);
        meta32.arch_overrides["arm64"] = lm::ArchOverride{"x64", {}, {}};
    } else {
        meta32.arch_overrides.erase("x64");
        meta32.arch_overrides.erase("arm64");
    }
    return true;
}

inline void PrintUsage() {
    std::cerr
        << "OpenEasy 支持库探测与离线元数据提取工具 (sdkprobe)\n"
        << "用法:\n"
        << "  1. 兼容批量 TSV 探测模式:\n"
        << "     sdkprobe <request_file> <output_file>\n"
        << "  2. 独立提取标准 lib.meta.json v2 模式:\n"
        << "     sdkprobe --emit-meta <out.json> [<win32.fne>] [--fne <win32.fne>] [--fne64 <win64.fne>]\n"
        << "              [--file-stem <stem>] [--probe64 <sdkprobe64.exe>]\n"
        << "              [--use-cache | --cache <cache.json>] [--force] [--compact] [--preserve-ide-contributes]\n"
        << "  3. 按支持库包目录提取模式（自动发现 native/win32 与 native/win64 并生成 arch_overrides）:\n"
        << "     sdkprobe --emit-pkg <pkg_dir> [--out <out.json>] [--file-stem <stem>]\n"
        << "              [--probe64 <sdkprobe64.exe>] [--use-cache | --cache <cache.json>] [--force] [--compact]\n";
}

[[nodiscard]] inline int RunEmitMetaCli(int argc, wchar_t** argv) {
    bool emit_meta = false;
    bool emit_pkg = false;
    bool use_cache = false;
    bool force = false;
    bool pretty = true;
    bool preserve_ide = false;

    fs::path out_json;
    fs::path pkg_dir;
    fs::path fne32;
    fs::path fne64;
    fs::path probe64_explicit;
    fs::path cache_path;
    std::string file_stem;

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"-h" || arg == L"--help") {
            PrintUsage();
            return 0;
        } else if (arg == L"--emit-meta" && i + 1 < argc) {
            emit_meta = true;
            out_json = fs::path(argv[++i]);
        } else if (arg == L"--emit-pkg" && i + 1 < argc) {
            emit_pkg = true;
            pkg_dir = fs::path(argv[++i]);
            preserve_ide = true;
        } else if (arg == L"--out" && i + 1 < argc) {
            out_json = fs::path(argv[++i]);
        } else if (arg == L"--fne" && i + 1 < argc) {
            fne32 = fs::path(argv[++i]);
        } else if (arg == L"--fne64" && i + 1 < argc) {
            fne64 = fs::path(argv[++i]);
        } else if (arg == L"--file-stem" && i + 1 < argc) {
            file_stem = easyc::text::WideToUtf8(argv[++i]);
        } else if (arg == L"--probe64" && i + 1 < argc) {
            probe64_explicit = fs::path(argv[++i]);
        } else if (arg == L"--cache" && i + 1 < argc) {
            use_cache = true;
            cache_path = fs::path(argv[++i]);
        } else if (arg == L"--use-cache") {
            use_cache = true;
        } else if (arg == L"--force") {
            force = true;
        } else if (arg == L"--compact") {
            pretty = false;
        } else if (arg == L"--preserve-ide-contributes") {
            preserve_ide = true;
        } else if (!arg.empty() && arg[0] != L'-' && fne32.empty()) {
            fne32 = fs::path(arg);
        } else {
            std::cerr << "未知或缺少参数的选项: " << easyc::text::WideToUtf8(arg) << "\n";
            PrintUsage();
            return 2;
        }
    }

    if (!emit_meta && !emit_pkg) {
        PrintUsage();
        return 2;
    }

    std::error_code ec;
    if (emit_pkg) {
        if (pkg_dir.empty() || !fs::is_directory(pkg_dir, ec)) {
            std::cerr << "支持库包目录不存在: " << PathToUtf8(pkg_dir) << "\n";
            return 2;
        }
        const fs::path norm_pkg = pkg_dir.lexically_normal();
        const fs::path pkg_leaf = norm_pkg.has_filename() ? norm_pkg.filename() : norm_pkg.parent_path().filename();
        if (file_stem.empty()) {
            file_stem = PathToUtf8(pkg_leaf);
        }
        if (out_json.empty()) {
            out_json = pkg_dir / L"lib.meta.json";
        }
        if (fne32.empty()) {
            fne32 = edk::pkg::find_fne_in_root(pkg_dir, file_stem, "win32");
        }
        if (fne64.empty()) {
            fne64 = edk::pkg::find_fne_in_root(pkg_dir, file_stem, "win64");
        }
    }

    if (out_json.empty()) {
        std::cerr << "必须指定输出路径 --emit-meta <out.json> 或 --out <out.json>\n";
        return 2;
    }
    if (fne32.empty() && fne64.empty()) {
        std::cerr << "未找到可提取的 32 位或 64 位 .fne/.fnl 文件\n";
        return 2;
    }

    std::map<std::string, fs::path> arch_bins;
    if (!fne32.empty()) arch_bins["win32"] = fne32;
    if (!fne64.empty()) arch_bins["win64"] = fne64;

    if (use_cache && cache_path.empty()) {
        cache_path = lm::default_meta_cache_path(out_json);
    }

    std::map<std::string, lm::ArchBinaryFingerprint> computed_fps;
    if (use_cache) {
        std::string cache_msg;
        if (!force && lm::is_meta_cache_fresh(cache_path, out_json, arch_bins, {}, &computed_fps, &cache_msg)) {
            return 0;
        }
    }

    const fs::path probe64 = FindSdkProbe64Exe(probe64_explicit);
    lm::LibraryMeta meta{};
    std::string err;

    if (!fne32.empty()) {
        if (!ExtractLibraryMetaFromFne32(fne32, file_stem, meta, err)) {
            std::cerr << "提取 32 位元数据失败: " << err << "\n";
            return 3;
        }
        if (!fne64.empty()) {
            if (!MergeX64OverridesFromProbe64(meta, fne64, probe64, err)) {
                std::cerr << "合并 64 位架构覆盖失败: " << err << "\n";
                return 4;
            }
        }
    } else {
        if (!ExtractLibraryMetaFromFne64(fne64, file_stem, probe64, meta, err)) {
            std::cerr << "提取 64 位元数据失败: " << err << "\n";
            return 3;
        }
    }

    if (preserve_ide && meta.ide_contributes.empty() && fs::is_regular_file(out_json, ec)) {
        lm::LibraryMeta existing{};
        std::string ignored;
        if (lm::load_library_meta_file(out_json, existing, &ignored) &&
            !existing.ide_contributes.empty()) {
            meta.ide_contributes = std::move(existing.ide_contributes);
        }
    }

    if (!lm::save_library_meta_file(out_json, meta, pretty, &err)) {
        std::cerr << "写入元数据文件失败: " << err << "\n";
        return 5;
    }

    if (use_cache) {
        lm::MetaCacheDocument cache_doc{};
        cache_doc.file_stem = meta.file_stem;
        cache_doc.guid      = meta.guid;
        if (computed_fps.empty()) {
            for (const auto& [arch, bin_path] : arch_bins) {
                lm::ArchBinaryFingerprint fp{};
                if (lm::compute_binary_fingerprint(bin_path, meta.guid, fp, &err)) {
                    computed_fps.emplace(arch, std::move(fp));
                }
            }
        } else {
            for (auto& [arch, fp] : computed_fps) {
                fp.guid = meta.guid;
            }
        }
        cache_doc.arches = std::move(computed_fps);
        if (!lm::save_meta_cache_file(cache_path, cache_doc, true, &err)) {
            std::cerr << "写入本地指纹缓存失败: " << err << "\n";
            return 6;
        }
    }

    return 0;
}

} // namespace sdkprobe_meta
