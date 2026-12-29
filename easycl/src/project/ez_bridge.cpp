#include "easyc/project/ez_bridge.hpp"

#include "easyc/config/settings.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"
#include <easy_libmeta/meta_json_io.hpp>
#include <edk/abi.hpp>
#include <edk/lib_package.hpp>
#include <edk/runtime_identity.hpp>
#include <eobjparse/library_identity.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <optional>
#include <system_error>
#include <unordered_map>

namespace easyc::project {

namespace {

bool EqualsAsciiIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

std::string ToLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        out.push_back(static_cast<char>(uc >= 'A' && uc <= 'Z' ? (uc + 32u) : uc));
    }
    return out;
}

std::string StripSpacesUtf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] == ' ' || s[i] == '\t') {
            ++i;
        } else if (s.substr(i).starts_with("\xE3\x80\x80")) { // U+3000
            i += 3u;
        } else {
            out.push_back(s[i++]);
        }
    }
    return out;
}

bool MatchesNameOrCompact(std::string_view qualifier, std::string_view candidate) {
    if (candidate.empty()) return false;
    if (EqualsAsciiIgnoreCase(qualifier, candidate)) return true;
    const std::string compact = StripSpacesUtf8(candidate);
    return compact.size() != candidate.size() && EqualsAsciiIgnoreCase(qualifier, compact);
}

bool IsCoreRuntimeAlias(std::string_view qualifier) noexcept {
    return EqualsAsciiIgnoreCase(qualifier, "ert") ||
           EqualsAsciiIgnoreCase(qualifier, "krnln") ||
           qualifier == "系统核心支持库" ||
           qualifier == "核心支持库";
}

struct ProbedFneDescriptor {
    std::string guid;
    std::string name;
    uint32_t major = 0;
    uint32_t minor = 0;
    std::vector<easy_libmeta::TypeMeta> types;
};

#ifdef _WIN32
bool IsReadableRange(const void* ptr, std::size_t bytes) noexcept {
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

std::string SafeDecodeLibraryText(const char* ptr, edk::abi::lang language) {
    if (!ptr || reinterpret_cast<std::uintptr_t>(ptr) < 0x10000u) return {};
    constexpr std::size_t kMaxLen = 4096u;
    std::string raw;
    const char* cur = ptr;
    while (raw.size() < kMaxLen) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (::VirtualQuery(cur, &mbi, sizeof(mbi)) != sizeof(mbi)) return {};
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0u) return {};
        constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                    PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((mbi.Protect & kReadMask) == 0u) return {};
        const auto base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const auto addr = reinterpret_cast<std::uintptr_t>(cur);
        if (addr < base) return {};
        const std::size_t avail = std::min<std::size_t>(
            base + mbi.RegionSize - addr, kMaxLen - raw.size());
        const void* nul = std::memchr(cur, '\0', avail);
        if (nul) {
            raw.append(cur, static_cast<const char*>(nul) - cur);
            return easyc::text::DecodeLibraryText(raw, language);
        }
        raw.append(cur, avail);
        cur += avail;
    }
    return {};
}
#endif

bool ProbeFneDescriptor(const std::filesystem::path& fnePath, ProbedFneDescriptor& out) {
#ifdef _WIN32
    if (fnePath.empty()) return false;
    std::error_code ec;
    const std::filesystem::path absPath = std::filesystem::absolute(fnePath, ec);
    if (ec || !std::filesystem::is_regular_file(absPath, ec) || ec) return false;
    HMODULE mod = LoadLibraryExW(absPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) return false;
    struct Guard {
        HMODULE h = nullptr;
        ~Guard() { if (h) FreeLibrary(h); }
    } guard{mod};
    const auto get = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
        GetProcAddress(mod, edk::abi::kFuncNameGetLibInfo));
    const auto* info = get ? get() : nullptr;
    if (!info || !IsReadableRange(info, sizeof(edk::abi::lib_info)) ||
        !edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) ||
        !info->m_szGuid || !IsReadableRange(info->m_szGuid, 1u) || !*info->m_szGuid ||
        !info->m_szName || !IsReadableRange(info->m_szName, 1u) ||
        !easyc::text::IsSupportedLibraryLanguage(info->m_nLanguage)) {
        return false;
    }
    // 某些闭源第三方 .fne（如 e2ee.fne）在 DllMain 注册 VEH 却未在卸载时注销；
    // 卸载后只要进程内抛出 C++ 异常（如 CompilationError）就会跳转到已释放地址引发 0xC0000005。
    // easycl 为短生命周期 CLI 进程，探测成功的 .fne 直接驻留，后续 LibrarySession 可复用同一映射。
    HMODULE pinned = nullptr;
    if (::GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(get), &pinned)) {
        guard.h = nullptr;
    } else {
        guard.h = nullptr;
    }
    out.guid = SafeDecodeLibraryText(info->m_szGuid, edk::abi::lang::english);
    out.name = SafeDecodeLibraryText(info->m_szName, info->m_nLanguage);
    out.major = static_cast<uint32_t>(std::max(0, info->m_nMajorVersion));
    out.minor = static_cast<uint32_t>(std::max(0, info->m_nMinorVersion));
    out.types.clear();
    if (info->m_pDataType && info->m_nDataTypeCount > 0 && info->m_nDataTypeCount <= 65536 &&
        IsReadableRange(info->m_pDataType,
                        static_cast<std::size_t>(info->m_nDataTypeCount) *
                            sizeof(edk::abi::lib_data_type_info))) {
        out.types.reserve(static_cast<std::size_t>(info->m_nDataTypeCount));
        for (int32_t ti = 0; ti < info->m_nDataTypeCount; ++ti) {
            const auto& raw = info->m_pDataType[ti];
            easy_libmeta::TypeMeta tm;
            tm.index = ti;
            tm.state = edk::abi::Raw(raw.m_dwState);
            tm.name = SafeDecodeLibraryText(raw.m_szName, info->m_nLanguage);
            tm.english = SafeDecodeLibraryText(raw.m_szEgName, info->m_nLanguage);
            out.types.push_back(std::move(tm));
        }
    }
    return !out.guid.empty();
#else
    (void)fnePath;
    (void)out;
    return false;
#endif
}

DiagnosticTargetKind ToTargetKind(easy_lang::EzDeclLocation::Kind k) noexcept {
    using K = easy_lang::EzDeclLocation::Kind;
    switch (k) {
        case K::Subroutine:       return DiagnosticTargetKind::Subroutine;
        case K::Parameter:        return DiagnosticTargetKind::Parameter;
        case K::LocalVariable:    return DiagnosticTargetKind::LocalVariable;
        case K::AssemblyVariable: return DiagnosticTargetKind::AssemblyVariable;
        case K::GlobalVariable:   return DiagnosticTargetKind::GlobalVariable;
        case K::DataTypeMember:   return DiagnosticTargetKind::DataTypeMember;
        case K::DllParameter:     return DiagnosticTargetKind::DllParameter;
        case K::DataType:         return DiagnosticTargetKind::DataType;
    }
    return DiagnosticTargetKind::None;
}

}  // namespace

bool IsEzProjectInput(const std::filesystem::path& path) {
    if (path.empty()) return false;
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec) && !ec) {
        return !easy_lang::find_eproj_in_dir(path).empty();
    }
    ec.clear();
    if (std::filesystem::is_regular_file(path, ec) && !ec) {
        return easy_lang::is_eproj_path(path);
    }
    return false;
}

program::SourceMap ConvertEasyLangSourceMap(const easy_lang::EzCompileLoadResult& loaded) {
    program::SourceMap out;
    const auto& smap = loaded.source_map;
    for (const auto& [hid, hmap] : smap.handlers) {
        const std::string file =
            (hmap.file_index < smap.files.size()) ? smap.files[hmap.file_index] : std::string{};
        if (!file.empty() && hmap.decl_line > 0) {
            out.declarations[program::DeclSourceKey{
                DiagnosticTargetKind::Subroutine, hid, 0u, 0u}] =
                program::SourceLocation{file, hmap.decl_line, hmap.decl_col};
        }
        for (const auto& st : hmap.statements) {
            if (!file.empty() && st.line > 0) {
                out.statements[{hid, st.orig_stmt_offset}] =
                    program::SourceLocation{file, st.line, st.col};
            }
        }
    }
    for (const auto& decl : loaded.decl_locations) {
        if (!decl.location.valid()) continue;
        const program::DeclSourceKey key{
            ToTargetKind(decl.kind), decl.handler_id, decl.owner_id, decl.item_index};
        out.declarations[key] =
            program::SourceLocation{decl.location.file, decl.location.line, decl.location.col};
    }
    return out;
}

bool LoadEzProject(const std::filesystem::path& dirOrManifest,
                   LoadedEzProject& out,
                   const EzLoadOptions& options) {
    out = LoadedEzProject{};

    std::string libDirUtf8 = options.supportLibraryDir;
    if (libDirUtf8.empty()) {
        libDirUtf8 = easyc::rt::FindSupportLibraryDirectory();
    }
    const std::filesystem::path libDirFs =
        libDirUtf8.empty() ? std::filesystem::path{} : easyc::config::Utf8ToPath(libDirUtf8);
    const std::filesystem::path installRootFs =
        libDirFs.empty() ? std::filesystem::path{} : edk::pkg::install_root_from_lib_dir(libDirFs);

    std::error_code rootEc;
    const std::filesystem::path resolvedManifestHint = easy_lang::resolve_eproj_manifest(dirOrManifest);
    std::filesystem::path projRootHint =
        !resolvedManifestHint.empty()
            ? resolvedManifestHint.parent_path()
            : (std::filesystem::is_regular_file(dirOrManifest, rootEc) && !rootEc
                   ? dirOrManifest.parent_path()
                   : dirOrManifest);
    if (projRootHint.empty()) projRootHint = ".";

    bool metasLoaded = false;
    std::vector<std::optional<easy_libmeta::LibraryMeta>> slotMetas;
    std::unordered_map<std::string, std::optional<easy_libmeta::LibraryMeta>> metaCacheByStem;
    std::unordered_map<std::string, std::optional<ProbedFneDescriptor>> fneCacheByStem;

    auto collectSearchRoots = [&]() {
        std::vector<std::filesystem::path> roots;
        auto pushRoot = [&](const std::filesystem::path& r) {
            if (r.empty()) return;
            for (const auto& existing : roots) {
                if (existing == r) return;
            }
            roots.push_back(r);
        };
        pushRoot(libDirFs);
        pushRoot(installRootFs);
        pushRoot(projRootHint / "libs");
        pushRoot(projRootHint / "lib");
        pushRoot(projRootHint);
        return roots;
    };
    const std::vector<std::filesystem::path> searchRoots = collectSearchRoots();

    auto findMetaForStem = [&](std::string_view stem,
                               std::string_view expectedGuid) -> const easy_libmeta::LibraryMeta* {
        if (stem.empty()) return nullptr;
        const std::string key = ToLowerAscii(stem);
        if (expectedGuid.empty()) {
            if (auto it = metaCacheByStem.find(key); it != metaCacheByStem.end()) {
                return it->second ? &*it->second : nullptr;
            }
        }
        std::vector<std::filesystem::path> metaCands;
        for (const auto& root : searchRoots) {
            if (auto mp = edk::pkg::find_meta_json(root, stem); !mp.empty()) {
                metaCands.push_back(std::move(mp));
            }
            if (auto fne = edk::pkg::find_fne_in_root(root, stem, "win32", false); !fne.empty()) {
                if (auto mp = edk::pkg::find_meta_json(fne, stem); !mp.empty()) {
                    metaCands.push_back(std::move(mp));
                }
            }
        }
        for (const auto& mp : metaCands) {
            easy_libmeta::LibraryMeta meta;
            std::string ignoredErr;
            if (!easy_libmeta::load_library_meta_file(mp, meta, &ignoredErr)) continue;
            if (!expectedGuid.empty() && !meta.guid.empty() &&
                !eobjparse::library_identity::same(
                    stem, expectedGuid,
                    meta.file_stem.empty() ? stem : std::string_view(meta.file_stem),
                    meta.guid)) {
                continue;
            }
            auto [it, _] = metaCacheByStem.insert_or_assign(key, std::move(meta));
            return &*it->second;
        }
        if (expectedGuid.empty()) {
            metaCacheByStem.emplace(key, std::nullopt);
        }
        return nullptr;
    };

    auto findProbedFneForStem = [&](std::string_view stem,
                                    std::string_view expectedGuid = {}) -> const ProbedFneDescriptor* {
        if (stem.empty()) return nullptr;
        const std::string key = ToLowerAscii(stem);
        if (auto it = fneCacheByStem.find(key); it != fneCacheByStem.end()) {
            if (!it->second) {
                if (expectedGuid.empty()) return nullptr;
            } else if (expectedGuid.empty() ||
                       eobjparse::library_identity::same(stem, expectedGuid, stem, it->second->guid)) {
                return &*it->second;
            }
        }
        for (const auto& root : searchRoots) {
            const auto fne = edk::pkg::find_fne_in_root(root, stem, "win32");
            if (fne.empty()) continue;
            ProbedFneDescriptor probed;
            if (!ProbeFneDescriptor(fne, probed)) continue;
            if (!expectedGuid.empty() &&
                !eobjparse::library_identity::same(stem, expectedGuid, stem, probed.guid)) {
                continue;
            }
            auto [it, _] = fneCacheByStem.insert_or_assign(key, std::move(probed));
            return &*it->second;
        }
        if (expectedGuid.empty()) {
            fneCacheByStem.emplace(key, std::nullopt);
        }
        return nullptr;
    };

    auto ensureMetas = [&](const eobjparse::Project& proj) {
        if (metasLoaded && slotMetas.size() == proj.program.libraries.size()) return;
        metasLoaded = true;
        slotMetas.assign(proj.program.libraries.size(), std::nullopt);
        for (std::size_t li = 0; li < proj.program.libraries.size(); ++li) {
            const auto& desc = proj.program.libraries[li];
            const std::string stem(eobjparse::library_identity::stem(desc.file));
            if (stem.empty()) continue;
            if (const auto* meta = findMetaForStem(stem, desc.guid)) {
                slotMetas[li] = *meta;
            } else if (const auto* probed = findProbedFneForStem(stem, desc.guid)) {
                easy_libmeta::LibraryMeta synth;
                synth.file_stem = stem;
                synth.guid = probed->guid;
                synth.name = probed->name;
                synth.version.major = static_cast<std::int32_t>(probed->major);
                synth.version.minor = static_cast<std::int32_t>(probed->minor);
                synth.types = probed->types;
                slotMetas[li] = std::move(synth);
            }
        }
    };

    easy_lang::EzCompileLoadOptions loadOpts;
    loadOpts.module_password = options.modulePassword;
    loadOpts.module_passwords = options.modulePasswords;
    loadOpts.enrich_library = [&](size_t slot, eobjparse::sections::LibraryDescriptor& desc) {
        const std::string stem(eobjparse::library_identity::stem(desc.file));
        if (stem.empty()) return;
        if (slot == 0u) {
            if (const auto* meta = findMetaForStem(stem, {})) {
                if (edk::runtime::from_guid(meta->guid) == edk::runtime::CoreKind::Ert) {
                    if (desc.guid.empty()) desc.guid = meta->guid;
                    if (!meta->name.empty()) desc.name = meta->name;
                    if (desc.major == 0u && desc.minor == 0u) {
                        desc.major = static_cast<uint32_t>(std::max(0, meta->version.major));
                        desc.minor = static_cast<uint32_t>(std::max(0, meta->version.minor));
                    }
                    return;
                }
            }
            if (const auto* probed = findProbedFneForStem(stem, {})) {
                if (edk::runtime::from_guid(probed->guid) == edk::runtime::CoreKind::Ert) {
                    if (desc.guid.empty()) desc.guid = probed->guid;
                    if (!probed->name.empty()) desc.name = probed->name;
                    if (desc.major == 0u && desc.minor == 0u) {
                        desc.major = probed->major;
                        desc.minor = probed->minor;
                    }
                }
            }
            return;
        }
        if (const auto* meta = findMetaForStem(stem, desc.guid)) {
            if (desc.guid.empty() && !meta->guid.empty()) desc.guid = meta->guid;
            if ((desc.name.empty() || EqualsAsciiIgnoreCase(desc.name, stem)) && !meta->name.empty()) {
                desc.name = meta->name;
            }
            if (desc.major == 0u && desc.minor == 0u) {
                desc.major = static_cast<uint32_t>(std::max(0, meta->version.major));
                desc.minor = static_cast<uint32_t>(std::max(0, meta->version.minor));
            }
            if (!desc.guid.empty()) {
                desc.wellFormed = true;
                return;
            }
        }
        if (const auto* probed = findProbedFneForStem(stem, desc.guid)) {
            if (desc.guid.empty() ||
                eobjparse::library_identity::same(desc.file, desc.guid, stem, probed->guid)) {
                if (desc.guid.empty()) desc.guid = probed->guid;
                if ((desc.name.empty() || EqualsAsciiIgnoreCase(desc.name, stem)) && !probed->name.empty()) {
                    desc.name = probed->name;
                }
                if (desc.major == 0u && desc.minor == 0u) {
                    desc.major = probed->major;
                    desc.minor = probed->minor;
                }
                desc.wellFormed = true;
            }
        }
    };
    loadOpts.resolve_external_type = [&](const eobjparse::Project& proj, std::string_view typeName) -> uint32_t {
        if (typeName.empty()) return 0u;
        ensureMetas(proj);

        std::string_view qual;
        std::string_view bare = typeName;
        if (const std::size_t sep = typeName.find("::"); sep != std::string_view::npos) {
            qual = typeName.substr(0, sep);
            bare = typeName.substr(sep + 2);
        }
        if (bare.empty()) return 0u;

        auto matchesSlot = [&](std::size_t li, std::string_view q) -> bool {
            if (q.empty()) return true;
            if (li == 0u && IsCoreRuntimeAlias(q)) return true;
            const auto& desc = proj.program.libraries[li];
            const std::string_view descStem = eobjparse::library_identity::stem(desc.file);
            if (MatchesNameOrCompact(q, descStem) || MatchesNameOrCompact(q, desc.name)) return true;
            if (slotMetas[li]) {
                if (MatchesNameOrCompact(q, slotMetas[li]->file_stem) ||
                    MatchesNameOrCompact(q, slotMetas[li]->name)) {
                    return true;
                }
            }
            return false;
        };

        auto searchSlots = [&](std::string_view q, bool allowHidden) -> uint32_t {
            for (std::size_t li = 0; li < slotMetas.size(); ++li) {
                if (!slotMetas[li] || !matchesSlot(li, q)) continue;
                const auto& types = slotMetas[li]->types;
                for (std::size_t ti = 0; ti < types.size(); ++ti) {
                    const auto& dt = types[ti];
                    const auto st = static_cast<edk::abi::DataTypeState>(dt.state);
                    if (edk::abi::HasFlag(st, edk::abi::DataTypeState::Error)) continue;
                    if (!allowHidden && edk::abi::HasFlag(st, edk::abi::DataTypeState::Hidden)) continue;
                    if (dt.name.empty() && dt.english.empty()) continue;
                    if (dt.name == bare || (!dt.english.empty() && EqualsAsciiIgnoreCase(dt.english, bare))) {
                        return (static_cast<uint32_t>(li + 1u) << 16u) | static_cast<uint32_t>(ti + 1u);
                    }
                }
            }
            return 0u;
        };

        if (const uint32_t hit = searchSlots(qual, false); hit != 0u) return hit;
        if (const uint32_t hit = searchSlots(qual, true); hit != 0u) return hit;
        if (!qual.empty()) {
            if (const uint32_t hit = searchSlots({}, false); hit != 0u) return hit;
            if (const uint32_t hit = searchSlots({}, true); hit != 0u) return hit;
        }
        return 0u;
    };

    loadOpts.resolve_module_path = [](const std::filesystem::path& rootDir,
                                      std::string_view recorded) -> std::filesystem::path {
        if (recorded.empty()) return {};
        const bool installed = recorded.front() == '$';
        std::string bare(installed ? recorded.substr(1) : recorded);
        while (installed && !bare.empty() && (bare.front() == '/' || bare.front() == '\\')) {
            bare.erase(bare.begin());
        }
        if (bare.empty()) return {};
        const std::filesystem::path recPath(easyc::text::Utf8ToWide(bare));
        const std::filesystem::path fname = recPath.filename();
        std::vector<std::filesystem::path> cands;
        if (!installed && recPath.is_absolute()) cands.push_back(recPath);
        if (!fname.empty()) cands.push_back(rootDir / fname);
        if (!recPath.is_absolute()) cands.push_back(rootDir / recPath);
        if (!fname.empty() && rootDir.has_parent_path()) cands.push_back(rootDir.parent_path() / fname);
        for (const auto& dirUtf8 : easyc::config::ResolveModuleDirs()) {
            const std::filesystem::path dir = easyc::config::Utf8ToPath(dirUtf8);
            if (!fname.empty()) cands.push_back(dir / fname);
            if (!recPath.is_absolute()) cands.push_back(dir / recPath);
        }
        for (const auto& cand : cands) {
            std::error_code ec;
            if (!cand.empty() && std::filesystem::is_regular_file(cand, ec) && !ec) {
                return cand;
            }
        }
        return {};
    };

    easy_lang::EzCompileLoadResult raw;
    const bool ok = easy_lang::load_ez_project_for_compile(dirOrManifest, raw, loadOpts);
    out.rootDir = std::move(raw.root_dir);
    out.manifestPath = !raw.manifest_path.empty()
                           ? std::move(raw.manifest_path)
                           : easy_lang::resolve_eproj_manifest(dirOrManifest);
    out.sourceFileCount = raw.scan.source_files.size();
    out.diagnostics = std::move(raw.diagnostics);
    if (!ok) {
        return false;
    }

    out.sourceMap = ConvertEasyLangSourceMap(raw);

    auto& dst = out.project;
    dst.system = std::move(raw.project.systemInfo);
    dst.user = std::move(raw.project.userInfo);
    dst.program = std::move(raw.project.program);
    dst.resource = std::move(raw.project.resource);
    dst.modules = std::move(raw.project.moduleRecords);
    dst.names = std::move(raw.project.lostProgram);
    dst.initialModules = std::move(raw.project.initialModules);
    dst.conditions = std::move(raw.project.compileConditions);
    dst.extendedAttributes = std::move(raw.project.extendedAttributes);
    dst.packages.packageNames.assign(dst.program.handlers.size(), {});
    dst.moduleProtection = std::move(raw.project.auxInfo3);
    out.BindSourceMap();
    return true;
}

}  // namespace easyc::project
