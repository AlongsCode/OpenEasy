#include "easyc/rt/offline_meta_loader.hpp"

#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/text.hpp"

#include <easy_libmeta/meta_cache.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <edk/abi.hpp>
#include <edk/lib_package.hpp>
#include <eobjparse/library_identity.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::rt {
namespace {

namespace fs = std::filesystem;
namespace lm = easy_libmeta;

fs::path Utf8Path(std::string_view utf8) {
#if defined(_WIN32)
    return fs::path(text::Utf8ToWide(utf8));
#else
    return fs::path(utf8);
#endif
}

std::string PathUtf8(const fs::path& p) {
#if defined(_WIN32)
    return text::WideToUtf8(p.wstring());
#else
    return p.string();
#endif
}

std::string LowerAscii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        const auto uc = static_cast<unsigned char>(ch);
        if (uc >= 'A' && uc <= 'Z')
            ch = static_cast<char>(uc - 'A' + 'a');
    }
    return out;
}

fs::path CurrentExeDir() {
#if defined(_WIN32)
    wchar_t buf[32768] = {};
    const DWORD n = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf))
        return fs::path(buf, buf + n).parent_path();
    return {};
#else
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec);
    return (!ec && !self.empty()) ? self.parent_path() : fs::path{};
#endif
}

fs::path ResolveInstallRoot(const OfflineMetaResolveOptions& opts) {
    if (!opts.toolchainRoot.empty())
        return opts.toolchainRoot;
#if defined(_WIN32)
    if (!opts.libraryDir.empty())
        return InstallRootForLibraries(opts.libraryDir);
#else
    if (!opts.libraryDir.empty())
        return edk::pkg::install_root_from_lib_dir(opts.libraryDir);
#endif
    return {};
}

bool ValidateFileNameLeaf(std::string_view fileName) {
    if (fileName.empty())
        return false;
    const fs::path p = Utf8Path(fileName);
    return !p.empty() && p == p.filename();
}

void AppendUniquePath(std::vector<fs::path>& list, const fs::path& candidate) {
    if (candidate.empty())
        return;
    std::error_code ec;
    const fs::path norm = candidate.lexically_normal();
    for (const auto& existing : list) {
        if (existing == norm)
            return;
        if (fs::exists(existing, ec) && fs::exists(norm, ec) && fs::equivalent(existing, norm, ec))
            return;
    }
    list.push_back(norm);
}

fs::path LocateBinaryForArch(const OfflineMetaResolveOptions& opts,
                             const fs::path& installRoot,
                             std::string_view archSubdir) {
    if (!opts.libraryDir.empty()) {
        if (auto hit = edk::pkg::find_fne_in_root(opts.libraryDir, opts.fileName, archSubdir); !hit.empty())
            return hit;
    }
    if (!installRoot.empty() && installRoot != opts.libraryDir) {
        if (auto hit = edk::pkg::find_fne_in_root(installRoot, opts.fileName, archSubdir); !hit.empty())
            return hit;
    }
    if (opts.allowProjectLibraries && !opts.projectDir.empty()) {
        if (auto hit = edk::pkg::find_fne_in_root(opts.projectDir, opts.fileName, archSubdir); !hit.empty())
            return hit;
        if (auto hit = edk::pkg::find_fne_in_root(opts.projectDir / Utf8Path("libs"), opts.fileName, archSubdir);
            !hit.empty()) {
            return hit;
        }
    }
    return {};
}

bool IsCanonicalPackageMeta(const fs::path& metaPath, std::string_view stem) {
    if (!edk::pkg::iequals_ascii(PathUtf8(metaPath.filename()), edk::pkg::kMetaFileName))
        return false;
    const fs::path pkgDir = metaPath.parent_path();
    return !pkgDir.empty() && edk::pkg::iequals_ascii(PathUtf8(pkgDir.filename()), stem);
}

std::vector<fs::path> CollectDiskMetaCandidates(const OfflineMetaResolveOptions& opts,
                                                const fs::path& installRoot,
                                                const fs::path& fne32,
                                                const fs::path& fne64,
                                                std::string_view stem) {
    std::vector<fs::path> cands;
    auto probe = [&](const fs::path& rootOrBin) {
        if (rootOrBin.empty())
            return;
        if (auto hit = edk::pkg::find_meta_json(rootOrBin, stem); !hit.empty())
            AppendUniquePath(cands, hit);
    };
    probe(opts.libraryDir);
    probe(installRoot);
    probe(fne32);
    probe(fne64);
    if (opts.allowProjectLibraries && !opts.projectDir.empty()) {
        probe(opts.projectDir);
        probe(opts.projectDir / Utf8Path("libs"));
    }
    return cands;
}

bool TryLoadDiskMeta(const std::vector<fs::path>& candidates,
                     const OfflineMetaResolveOptions& opts,
                     std::string_view stem,
                     lm::LibraryMeta& outMeta,
                     fs::path& outPath) {
    for (const auto& cand : candidates) {
        std::error_code ec;
        if (!fs::is_regular_file(cand, ec) || ec)
            continue;
        lm::LibraryMeta loaded;
        std::string ignoredErr;
        if (!lm::load_library_meta_file(cand, loaded, &ignoredErr))
            continue;

        const bool isGenericLibMeta =
            edk::pkg::iequals_ascii(PathUtf8(cand.filename()), edk::pkg::kMetaFileName);
        const bool isPackageScoped = IsCanonicalPackageMeta(cand, stem);

        // 扁平目录下的通用 lib.meta.json 可能属于其他库，必须匹配 stem 或预期 GUID。
        if (isGenericLibMeta && !isPackageScoped) {
            const bool stemMatch = !loaded.file_stem.empty() &&
                                   eobjparse::library_identity::equal(loaded.file_stem, stem);
            bool guidMatch = false;
            if (!opts.expectedGuid.empty()) {
                guidMatch = opts.acceptErtGuidFallback
                    ? eobjparse::library_identity::matches(loaded.guid, edk::abi::kErtLibraryGuid)
                    : eobjparse::library_identity::same(opts.fileName, opts.expectedGuid,
                                                        opts.fileName, loaded.guid);
            }
            if (!stemMatch && !guidMatch)
                continue;
        }
        if (loaded.file_stem.empty())
            loaded.file_stem = std::string(stem);
        outMeta = std::move(loaded);
        outPath = cand;
        return true;
    }
    return false;
}

#if defined(_WIN32)
std::wstring QuoteWinArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos)
        return arg;
    std::wstring out = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0;
            out.push_back(ch);
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

fs::path ResolveMetaCacheDirectory() {
    std::error_code ec;
    wchar_t buf[4096] = {};
    const DWORD n = ::GetEnvironmentVariableW(L"LOCALAPPDATA", buf, static_cast<DWORD>(std::size(buf)));
    fs::path base;
    if (n > 0 && n < std::size(buf)) {
        base = fs::path(buf, buf + n) / L"OpenEasy" / L"meta-cache";
    } else {
        base = fs::temp_directory_path(ec) / L"openeasy-meta-cache";
    }
    fs::create_directories(base, ec);
    if (ec || !fs::is_directory(base, ec)) {
        ec.clear();
        base = fs::temp_directory_path(ec) / L"openeasy-meta-cache";
        fs::create_directories(base, ec);
    }
    return base;
}

std::string CanonicalKeyPart(const fs::path& p) {
    if (p.empty())
        return {};
    std::error_code ec;
    fs::path canon = fs::weakly_canonical(p, ec);
    if (ec || canon.empty())
        canon = fs::absolute(p, ec);
    return LowerAscii(PathUtf8(canon));
}

bool RunProcessCapture(const fs::path& exe,
                       const std::vector<std::wstring>& args,
                       std::string_view stdinBytes,
                       std::string& stdoutOut,
                       std::string& stderrOut,
                       DWORD& exitCodeOut) {
    stdoutOut.clear();
    stderrOut.clear();
    exitCodeOut = 1;

    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE inR = nullptr, inW = nullptr;
    HANDLE outR = nullptr, outW = nullptr;
    HANDLE errR = nullptr, errW = nullptr;

    auto cleanupPipes = [&]() {
        if (inR) ::CloseHandle(inR);
        if (inW) ::CloseHandle(inW);
        if (outR) ::CloseHandle(outR);
        if (outW) ::CloseHandle(outW);
        if (errR) ::CloseHandle(errR);
        if (errW) ::CloseHandle(errW);
    };

    if (!::CreatePipe(&inR, &inW, &sa, 0) ||
        !::CreatePipe(&outR, &outW, &sa, 0) ||
        !::CreatePipe(&errR, &errW, &sa, 0)) {
        cleanupPipes();
        return false;
    }
    ::SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdLine = QuoteWinArg(exe.wstring());
    for (const auto& a : args) {
        cmdLine.push_back(L' ');
        cmdLine += QuoteWinArg(a);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inR;
    si.hStdOutput = outW;
    si.hStdError = errW;

    PROCESS_INFORMATION pi{};
    const BOOL launched = ::CreateProcessW(
        exe.c_str(), cmdLine.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(inR); inR = nullptr;
    ::CloseHandle(outW); outW = nullptr;
    ::CloseHandle(errW); errW = nullptr;
    if (!launched) {
        cleanupPipes();
        return false;
    }

    if (!stdinBytes.empty()) {
        std::size_t off = 0;
        while (off < stdinBytes.size()) {
            DWORD written = 0;
            const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(stdinBytes.size() - off, 65536u));
            if (!::WriteFile(inW, stdinBytes.data() + off, chunk, &written, nullptr) || written == 0)
                break;
            off += written;
        }
    }
    ::CloseHandle(inW); inW = nullptr;

    // 轮询读取 stdout 与 stderr，防止任一管道写满阻塞子进程。
    auto drainPipe = [](HANDLE h, std::string& dst) {
        DWORD avail = 0;
        while (::PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            char buf[4096];
            DWORD rd = 0;
            const DWORD want = static_cast<DWORD>(std::min<DWORD>(avail, sizeof(buf)));
            if (!::ReadFile(h, buf, want, &rd, nullptr) || rd == 0)
                break;
            dst.append(buf, rd);
        }
    };

    const ULONGLONG deadline = ::GetTickCount64() + 30000ull;
    for (;;) {
        drainPipe(outR, stdoutOut);
        drainPipe(errR, stderrOut);
        const DWORD wait = ::WaitForSingleObject(pi.hProcess, 10);
        if (wait == WAIT_OBJECT_0)
            break;
        if (::GetTickCount64() >= deadline) {
            ::TerminateProcess(pi.hProcess, 1);
            break;
        }
    }
    {
        char buf[4096];
        DWORD rd = 0;
        while (::ReadFile(outR, buf, sizeof(buf), &rd, nullptr) && rd > 0)
            stdoutOut.append(buf, rd);
        while (::ReadFile(errR, buf, sizeof(buf), &rd, nullptr) && rd > 0)
            stderrOut.append(buf, rd);
    }

    ::GetExitCodeProcess(pi.hProcess, &exitCodeOut);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    cleanupPipes();
    return true;
}

bool ExtractViaSdkProbe32(const fs::path& probe32,
                          const fs::path& probe64,
                          const fs::path& fne32,
                          const fs::path& fne64,
                          const fs::path& cachedMetaPath,
                          std::string_view stem,
                          lm::LibraryMeta& outMeta,
                          std::string& errOut) {
    std::vector<std::wstring> args;
    args.push_back(L"--emit-meta");
    args.push_back(cachedMetaPath.wstring());
    if (!fne32.empty()) {
        args.push_back(L"--fne");
        args.push_back(fne32.wstring());
    }
    if (!fne64.empty()) {
        args.push_back(L"--fne64");
        args.push_back(fne64.wstring());
    }
    if (!probe64.empty()) {
        args.push_back(L"--probe64");
        args.push_back(probe64.wstring());
    }
    if (!stem.empty()) {
        args.push_back(L"--file-stem");
        args.push_back(text::Utf8ToWide(stem));
    }
    args.push_back(L"--use-cache");

    std::string stdoutText, stderrText;
    DWORD exitCode = 1;
    if (!RunProcessCapture(probe32, args, {}, stdoutText, stderrText, exitCode)) {
        errOut = "启动外部提取工具 sdkprobe.exe 失败";
        return false;
    }
    if (exitCode != 0) {
        errOut = "sdkprobe.exe 提取失败（退出码 " + std::to_string(exitCode) + "）";
        if (!stderrText.empty()) {
            while (!stderrText.empty() && (stderrText.back() == '\r' || stderrText.back() == '\n'))
                stderrText.pop_back();
            errOut += "：" + stderrText;
        }
        return false;
    }
    std::string parseErr;
    if (!lm::load_library_meta_file(cachedMetaPath, outMeta, &parseErr)) {
        errOut = "读取 sdkprobe.exe 生成的元数据失败：" + parseErr;
        return false;
    }
    if (outMeta.file_stem.empty())
        outMeta.file_stem = std::string(stem);
    return true;
}

bool ExtractViaSdkProbe64(const fs::path& probe64,
                          const fs::path& fne64,
                          const fs::path& cachedMetaPath,
                          const fs::path& cacheJsonPath,
                          std::string_view stem,
                          lm::LibraryMeta& outMeta,
                          std::string& errOut) {
    const std::string request = "META\t" + PathUtf8(fne64) + "\t" + std::string(stem) + "\n";
    std::string stdoutText, stderrText;
    DWORD exitCode = 1;
    if (!RunProcessCapture(probe64, {}, request, stdoutText, stderrText, exitCode) || exitCode != 0) {
        errOut = "调用外部 64 位提取工具 sdkprobe64.exe 失败";
        return false;
    }
    std::istringstream iss(stdoutText);
    std::string jsonLine;
    while (std::getline(iss, jsonLine)) {
        if (!jsonLine.empty() && jsonLine.back() == '\r')
            jsonLine.pop_back();
        if (!jsonLine.empty() && jsonLine.front() == '{')
            break;
        jsonLine.clear();
    }
    if (jsonLine.empty()) {
        errOut = "sdkprobe64.exe 未返回有效的 lib.meta.json 内容";
        return false;
    }
    std::string parseErr;
    if (!lm::parse_library_meta_json(jsonLine, outMeta, &parseErr)) {
        errOut = "解析 sdkprobe64.exe 输出的元数据失败：" + parseErr;
        return false;
    }
    if (outMeta.file_stem.empty())
        outMeta.file_stem = std::string(stem);

    // 写入本地缓存与 SHA-256 指纹，供后续编译直接命中。
    std::string ignored;
    if (lm::save_library_meta_file(cachedMetaPath, outMeta, /*pretty=*/false, &ignored)) {
        lm::MetaCacheDocument doc;
        doc.file_stem = outMeta.file_stem;
        doc.guid = outMeta.guid;
        lm::ArchBinaryFingerprint fp;
        if (lm::compute_binary_fingerprint(fne64, outMeta.guid, fp, &ignored)) {
            doc.arches.emplace("win64", std::move(fp));
            (void)lm::save_meta_cache_file(cacheJsonPath, doc, true, &ignored);
        }
    }
    return true;
}
#endif  // _WIN32

std::uint16_t ReadLe16(const std::vector<std::uint8_t>& buf, std::size_t off) noexcept {
    return static_cast<std::uint16_t>(buf[off]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(buf[off + 1]) << 8u);
}

std::uint32_t ReadLe32(const std::vector<std::uint8_t>& buf, std::size_t off) noexcept {
    return static_cast<std::uint32_t>(buf[off]) |
           (static_cast<std::uint32_t>(buf[off + 1]) << 8u) |
           (static_cast<std::uint32_t>(buf[off + 2]) << 16u) |
           (static_cast<std::uint32_t>(buf[off + 3]) << 24u);
}

}  // namespace

fs::path FindSdkProbeExe(const fs::path& toolchainRoot, const fs::path& installRoot) {
#if defined(_WIN32)
    std::error_code ec;
    wchar_t envBuf[4096] = {};
    if (const DWORD n = ::GetEnvironmentVariableW(L"EASYC_SDKPROBE", envBuf, static_cast<DWORD>(std::size(envBuf)));
        n > 0 && n < std::size(envBuf)) {
        fs::path p(envBuf, envBuf + n);
        if (fs::is_regular_file(p, ec))
            return p;
    }
    const fs::path exeDir = CurrentExeDir();
    const std::vector<fs::path> candidates = {
        exeDir.empty() ? fs::path{} : exeDir / L"sdkprobe.exe",
        toolchainRoot.empty() ? fs::path{} : toolchainRoot / L"easycl" / L"sdkprobe.exe",
        toolchainRoot.empty() ? fs::path{} : toolchainRoot / L"sdkprobe.exe",
        installRoot.empty() ? fs::path{} : installRoot / L"easycl" / L"sdkprobe.exe",
        installRoot.empty() ? fs::path{} : installRoot / L"sdkprobe.exe",
    };
    for (const auto& c : candidates) {
        if (!c.empty() && fs::is_regular_file(c, ec))
            return c;
    }
#else
    (void)toolchainRoot;
    (void)installRoot;
#endif
    return {};
}

fs::path FindSdkProbe64Exe(const fs::path& toolchainRoot, const fs::path& installRoot) {
#if defined(_WIN32)
    std::error_code ec;
    wchar_t envBuf[4096] = {};
    if (const DWORD n = ::GetEnvironmentVariableW(L"EASYC_SDKPROBE64", envBuf, static_cast<DWORD>(std::size(envBuf)));
        n > 0 && n < std::size(envBuf)) {
        fs::path p(envBuf, envBuf + n);
        if (fs::is_regular_file(p, ec))
            return p;
    }
    const fs::path exeDir = CurrentExeDir();
    const std::vector<fs::path> candidates = {
        exeDir.empty() ? fs::path{} : exeDir / L"sdkprobe64.exe",
        toolchainRoot.empty() ? fs::path{} : toolchainRoot / L"easycl" / L"sdkprobe64.exe",
        toolchainRoot.empty() ? fs::path{} : toolchainRoot / L"sdkprobe64.exe",
        installRoot.empty() ? fs::path{} : installRoot / L"easycl" / L"sdkprobe64.exe",
        installRoot.empty() ? fs::path{} : installRoot / L"sdkprobe64.exe",
    };
    for (const auto& c : candidates) {
        if (!c.empty() && fs::is_regular_file(c, ec))
            return c;
    }
#else
    (void)toolchainRoot;
    (void)installRoot;
#endif
    return {};
}

bool HasLibraryMetadataOrBinary(const OfflineMetaResolveOptions& opts) {
    if (!ValidateFileNameLeaf(opts.fileName))
        return false;
    const std::string stem = edk::pkg::strip_lib_extension(opts.fileName);
    const fs::path installRoot = ResolveInstallRoot(opts);
    const fs::path fne32 = LocateBinaryForArch(opts, installRoot, "win32");
    if (!fne32.empty())
        return true;
    const fs::path fne64 = LocateBinaryForArch(opts, installRoot, "win64");
    if (!fne64.empty())
        return true;
    const auto cands = CollectDiskMetaCandidates(opts, installRoot, fne32, fne64, stem);
    return !cands.empty();
}

bool LoadOfflineLibraryMeta(const OfflineMetaResolveOptions& opts, OfflineMetaLoadResult& out) {
    out = OfflineMetaLoadResult{};
    if (!ValidateFileNameLeaf(opts.fileName)) {
        out.error = "支持库文件名无效：" + opts.fileName;
        return false;
    }
    const std::string stem = edk::pkg::strip_lib_extension(opts.fileName);
    const fs::path installRoot = ResolveInstallRoot(opts);
    out.fne32Path = LocateBinaryForArch(opts, installRoot, "win32");
    out.fne64Path = LocateBinaryForArch(opts, installRoot, "win64");

    // 1. 优先直接读取已有 lib.meta.json / <stem>.meta.json（零子进程、零 LoadLibrary）
    const auto diskCands = CollectDiskMetaCandidates(opts, installRoot, out.fne32Path, out.fne64Path, stem);
    if (TryLoadDiskMeta(diskCands, opts, stem, out.meta, out.metaPath)) {
        out.fromDiskMeta = true;
        return true;
    }

    if (out.fne32Path.empty() && out.fne64Path.empty()) {
        out.error = "找不到支持库“" + stem +
                    "”的离线元数据文件（lib.meta.json）或支持库二进制。请检查工具链目录，或运行支持库扫描 / easy_pkg sync-meta。";
        return false;
    }

#if defined(_WIN32)
    if (opts.allowExternalProbe) {
        const fs::path cacheDir = ResolveMetaCacheDirectory();
        const std::string keySeed =
            "v2|" + LowerAscii(stem) + "|" + CanonicalKeyPart(out.fne32Path) + "|" + CanonicalKeyPart(out.fne64Path);
        const std::string hash16 = lm::compute_sha256_hex(keySeed).substr(0, 16);
        const fs::path cachedMetaPath = cacheDir / Utf8Path(stem + "-" + hash16 + ".meta.json");
        const fs::path cacheJsonPath = lm::default_meta_cache_path(cachedMetaPath);

        std::map<std::string, fs::path> archBins;
        if (!out.fne32Path.empty()) archBins["win32"] = out.fne32Path;
        if (!out.fne64Path.empty()) archBins["win64"] = out.fne64Path;

        // 2a. 本地 SHA-256 指纹缓存命中时直接加载，不启动提取子进程。
        std::string cacheErr;
        if (!archBins.empty() && lm::is_meta_cache_fresh(cacheJsonPath, cachedMetaPath, archBins, {}, nullptr, &cacheErr)) {
            lm::LibraryMeta cached;
            if (lm::load_library_meta_file(cachedMetaPath, cached, &cacheErr)) {
                if (cached.file_stem.empty())
                    cached.file_stem = stem;
                out.meta = std::move(cached);
                out.metaPath = cachedMetaPath;
                out.extractedViaProbe = false;
                return true;
            }
        }

        const fs::path probe32 = FindSdkProbeExe(opts.toolchainRoot, installRoot);
        const fs::path probe64 = FindSdkProbe64Exe(opts.toolchainRoot, installRoot);
        std::string probeErr;

        // 2b. 优先调用外部 32 位提取工具 sdkprobe.exe（支持同时合并 64 位 arch_overrides 与 --use-cache）。
        if (!probe32.empty() && (!out.fne32Path.empty() || (!out.fne64Path.empty() && !probe64.empty()))) {
            if (ExtractViaSdkProbe32(probe32, probe64, out.fne32Path, out.fne64Path,
                                     cachedMetaPath, stem, out.meta, probeErr)) {
                out.metaPath = cachedMetaPath;
                out.extractedViaProbe = true;
                return true;
            }
        }

        // 2c. 仅存在 64 位提取工具 sdkprobe64.exe 与 64 位 .fne 时，经独立 64 位子进程提取。
        if (!probe64.empty() && !out.fne64Path.empty()) {
            std::string probe64Err;
            if (ExtractViaSdkProbe64(probe64, out.fne64Path, cachedMetaPath, cacheJsonPath,
                                     stem, out.meta, probe64Err)) {
                out.metaPath = cachedMetaPath;
                out.extractedViaProbe = true;
                return true;
            }
            if (probeErr.empty())
                probeErr = std::move(probe64Err);
        }

        out.error = "缺少支持库“" + stem + "”的离线元数据文件（lib.meta.json）";
        if (!probeErr.empty()) {
            out.error += "，且自动提取失败（" + probeErr + "）";
        } else {
            out.error += "，且未找到外部提取工具 sdkprobe.exe";
        }
        out.error += "。请先运行支持库扫描或执行 easy_pkg sync-meta 生成 lib.meta.json。";
        return false;
    }
#endif

    out.error = "缺少支持库“" + stem +
                "”的离线元数据文件（lib.meta.json），且当前环境不支持直接提取 .fne。请先在 Windows 环境下运行支持库扫描或执行 easy_pkg sync-meta 生成 lib.meta.json。";
    return false;
}

bool PeExportsSymbol(const fs::path& pePath,
                     std::string_view symbolName,
                     bool expectX64,
                     std::string* errorOut) {
    auto fail = [&](std::string msg) {
        if (errorOut) *errorOut = std::move(msg);
        return false;
    };
    std::ifstream f(pePath, std::ios::binary | std::ios::ate);
    if (!f)
        return fail("无法打开 PE 文件：" + PathUtf8(pePath));
    const auto sz = f.tellg();
    if (sz < 0x100 || sz > 256LL * 1024LL * 1024LL)
        return fail("PE 文件大小无效：" + PathUtf8(pePath));
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(buf.data()), sz))
        return fail("读取 PE 文件失败：" + PathUtf8(pePath));

    if (buf[0] != 'M' || buf[1] != 'Z')
        return fail("无效的 PE DOS 头：" + PathUtf8(pePath));
    const std::uint32_t nt = ReadLe32(buf, 0x3C);
    if (nt > buf.size() || buf.size() - nt < 24u || std::memcmp(buf.data() + nt, "PE\0\0", 4) != 0)
        return fail("无效的 PE NT 头：" + PathUtf8(pePath));

    const std::uint16_t machine = ReadLe16(buf, nt + 4u);
    const std::uint16_t numSecs = ReadLe16(buf, nt + 6u);
    const std::uint16_t optSize = ReadLe16(buf, nt + 20u);
    const std::uint16_t chars = ReadLe16(buf, nt + 22u);
    constexpr std::uint16_t kMachineI386 = 0x014Cu;
    constexpr std::uint16_t kMachineAmd64 = 0x8664u;
    constexpr std::uint16_t kImageFileDll = 0x2000u;
    if ((chars & kImageFileDll) == 0u || machine != (expectX64 ? kMachineAmd64 : kMachineI386))
        return fail("PE 文件架构或 DLL 属性不匹配：" + PathUtf8(pePath));

    const std::size_t opt = static_cast<std::size_t>(nt) + 24u;
    const std::size_t sh = opt + optSize;
    if (optSize < 104u || sh > buf.size() || static_cast<std::size_t>(numSecs) * 40u > buf.size() - sh)
        return fail("PE 节表损坏：" + PathUtf8(pePath));

    const std::uint16_t magic = ReadLe16(buf, opt);
    const std::size_t ddOff = opt + (magic == 0x020Bu ? 112u : (magic == 0x010Bu ? 96u : 0u));
    if (ddOff == opt || ddOff + 8u > sh)
        return fail("PE 可选头格式不支持：" + PathUtf8(pePath));

    struct Section {
        std::uint32_t va;
        std::uint32_t vsize;
        std::uint32_t rawSize;
        std::uint32_t rawPtr;
    };
    std::vector<Section> secs;
    secs.reserve(numSecs);
    for (std::uint16_t i = 0; i < numSecs; ++i) {
        const std::size_t o = sh + static_cast<std::size_t>(i) * 40u;
        secs.push_back({ReadLe32(buf, o + 12u), ReadLe32(buf, o + 8u),
                        ReadLe32(buf, o + 16u), ReadLe32(buf, o + 20u)});
    }

    auto rvaToOffset = [&](std::uint32_t rva) -> std::size_t {
        for (const auto& s : secs) {
            const std::uint32_t span = std::max(s.vsize, s.rawSize);
            if (rva >= s.va && rva - s.va < span) {
                const std::size_t off = static_cast<std::size_t>(s.rawPtr) + (rva - s.va);
                if (off < buf.size())
                    return off;
            }
        }
        return 0;
    };

    const std::uint32_t expRva = ReadLe32(buf, ddOff);
    if (expRva == 0u)
        return false;
    const std::size_t expOff = rvaToOffset(expRva);
    if (expOff == 0u || expOff + 40u > buf.size())
        return false;

    const std::uint32_t numNames = ReadLe32(buf, expOff + 24u);
    const std::uint32_t namesRva = ReadLe32(buf, expOff + 32u);
    const std::size_t namesOff = rvaToOffset(namesRva);
    if (namesOff == 0u || static_cast<std::size_t>(numNames) > (buf.size() - namesOff) / 4u)
        return false;

    for (std::uint32_t i = 0; i < numNames; ++i) {
        const std::uint32_t nameRva = ReadLe32(buf, namesOff + static_cast<std::size_t>(i) * 4u);
        const std::size_t nameOff = rvaToOffset(nameRva);
        if (nameOff == 0u || nameOff >= buf.size())
            continue;
        const char* p = reinterpret_cast<const char*>(buf.data() + nameOff);
        const std::size_t maxLen = buf.size() - nameOff;
        const void* nul = std::memchr(p, '\0', maxLen);
        if (!nul)
            continue;
        const std::size_t len = static_cast<std::size_t>(static_cast<const char*>(nul) - p);
        if (std::string_view(p, len) == symbolName)
            return true;
    }
    return false;
}

}  // namespace easyc::rt
