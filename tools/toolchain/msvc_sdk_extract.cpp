#include "msvc_sdk_internal.hpp"

#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <setupapi.h>

#include <algorithm>
#include <ranges>

namespace tc::sdk_detail {
namespace {

fs::path system_tar_exe() {
    wchar_t sysDir[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (!n || n >= MAX_PATH) throw std::runtime_error("无法定位 Windows System32 目录。");
    const fs::path tar = fs::path(sysDir) / L"tar.exe";
    if (!is_file(tar)) throw std::runtime_error("需要 Windows 自带的 tar.exe 来解压 MSVC CRT 包。");
    return tar;
}

struct MsiHandle {
    MSIHANDLE h{};
    ~MsiHandle() {
        if (h) MsiCloseHandle(h);
    }
    MsiHandle() = default;
    MsiHandle(const MsiHandle &) = delete;
    MsiHandle &operator=(const MsiHandle &) = delete;
};

std::wstring msi_record_string(MSIHANDLE rec, UINT field) {
    DWORD len = 256;
    std::wstring buf(len, L'\0');
    UINT st = MsiRecordGetStringW(rec, field, buf.data(), &len);
    if (st == ERROR_MORE_DATA) {
        buf.resize(len + 1);
        ++len;
        st = MsiRecordGetStringW(rec, field, buf.data(), &len);
    }
    if (st != ERROR_SUCCESS) return {};
    buf.resize(len);
    return buf;
}

std::wstring msi_long_name(std::wstring_view raw) {
    const size_t bar = raw.find(L'|');
    return std::wstring(bar == std::wstring_view::npos ? raw : raw.substr(bar + 1));
}

struct MsiWantedFile {
    std::wstring arch;
    std::wstring destName;
    std::string cabinet;
};

struct MsiPlan {
    std::unordered_map<std::wstring, MsiWantedFile> wantedByKey;
    std::vector<std::string> orderedCabs;
};

MsiPlan inspect_msi(const fs::path &msiPath) {
    MsiHandle db;
    if (const UINT st = MsiOpenDatabaseW(msiPath.c_str(), MSIDBOPEN_READONLY, &db.h); st != ERROR_SUCCESS)
        throw std::runtime_error("无法打开 MSI 数据库: " + utf8(msiPath.filename().wstring()) + " (Win32 " +
                                 std::to_string(st) + ")");

    struct MediaRow {
        int lastSequence{};
        std::string cabinet;
    };
    std::vector<MediaRow> media;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `LastSequence`, `Cabinet` FROM `Media`", &view.h) != ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI Media 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI Media 记录失败。");
            const int lastSeq = MsiRecordGetInteger(rec.h, 1);
            std::wstring cab = msi_record_string(rec.h, 2);
            if (lastSeq == MSI_NULL_INTEGER || cab.empty()) continue;
            if (cab.front() == L'#') cab.erase(cab.begin());
            media.push_back({lastSeq, ascii_lower(utf8(cab))});
        }
    }
    std::sort(media.begin(), media.end(),
              [](const MediaRow &a, const MediaRow &b) { return a.lastSequence < b.lastSequence; });

    struct DirRow {
        std::wstring parent;
        std::wstring segment;
    };
    std::unordered_map<std::wstring, DirRow> dirs;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `Directory`, `Directory_Parent`, `DefaultDir` FROM `Directory`",
                                 &view.h) != ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI Directory 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI Directory 记录失败。");
            std::wstring id = msi_record_string(rec.h, 1);
            std::wstring parent = msi_record_string(rec.h, 2);
            std::wstring defDir = msi_record_string(rec.h, 3);
            const size_t colon = defDir.find(L':');
            std::wstring_view targetPart = (colon == std::wstring::npos) ? std::wstring_view(defDir)
                                                                         : std::wstring_view(defDir).substr(0, colon);
            std::wstring seg = msi_long_name(targetPart);
            if (seg == L".") seg.clear();
            dirs[id] = {std::move(parent), ascii_lower_w(seg)};
        }
    }

    std::unordered_map<std::wstring, std::wstring> dirPathCache;
    auto resolve_dir = [&](const std::wstring &id) -> std::wstring {
        if (auto it = dirPathCache.find(id); it != dirPathCache.end()) return it->second;
        std::vector<std::wstring> segments;
        std::wstring cur = id;
        for (int depth = 0; depth < 64 && !cur.empty(); ++depth) {
            auto it = dirs.find(cur);
            if (it == dirs.end()) break;
            if (!it->second.segment.empty()) segments.push_back(it->second.segment);
            if (it->second.parent == cur) break;
            cur = it->second.parent;
        }
        std::wstring joined;
        for (auto it = segments.rbegin(); it != segments.rend(); ++it) {
            joined += L'/';
            joined += *it;
        }
        dirPathCache[id] = joined;
        return joined;
    };

    std::unordered_map<std::wstring, std::wstring> compToDir;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `Component`, `Directory_` FROM `Component`", &view.h) !=
                ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI Component 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI Component 记录失败。");
            compToDir[msi_record_string(rec.h, 1)] = msi_record_string(rec.h, 2);
        }
    }

    MsiPlan plan;
    std::unordered_set<std::string> seenCabs;
    std::vector<std::pair<int, std::string>> cabOrder;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `File`, `Component_`, `FileName`, `Sequence` FROM `File`",
                                 &view.h) != ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI File 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI File 记录失败。");
            const std::wstring fileKey = msi_record_string(rec.h, 1);
            const std::wstring comp = msi_record_string(rec.h, 2);
            const std::wstring rawName = msi_record_string(rec.h, 3);
            const int seq = MsiRecordGetInteger(rec.h, 4);
            if (fileKey.empty() || comp.empty() || rawName.empty() || seq == MSI_NULL_INTEGER) continue;

            const std::wstring longName = msi_long_name(rawName);
            if (!is_safe_leaf_name(longName) || !ends_with_ci(longName, L".lib")) continue;

            const auto compIt = compToDir.find(comp);
            if (compIt == compToDir.end()) continue;
            const std::wstring dirPath = resolve_dir(compIt->second);
            std::wstring arch;
            if (dirPath.ends_with(L"/um/x86") || dirPath.ends_with(L"/ucrt/x86"))
                arch = L"x86";
            else if (dirPath.ends_with(L"/um/x64") || dirPath.ends_with(L"/ucrt/x64"))
                arch = L"x64";
            else
                continue;

            const auto mediaIt = std::find_if(media.begin(), media.end(),
                                              [&](const MediaRow &m) { return seq <= m.lastSequence; });
            if (mediaIt == media.end() || mediaIt->cabinet.empty())
                throw std::runtime_error("MSI File 序号未匹配到有效 CAB: " + utf8(longName));

            plan.wantedByKey[ascii_lower_w(fileKey)] = {arch, ascii_lower_w(longName), mediaIt->cabinet};
            if (seenCabs.insert(mediaIt->cabinet).second)
                cabOrder.push_back({mediaIt->lastSequence, mediaIt->cabinet});
        }
    }
    std::sort(cabOrder.begin(), cabOrder.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    for (auto &[_, cab] : cabOrder) plan.orderedCabs.push_back(std::move(cab));
    return plan;
}

constexpr size_t kMaxCabContinuations = 32;

struct CabExtractState {
    const Context *ctx{};
    const SelectedManifest *manifest{};
    const std::unordered_map<std::wstring, MsiWantedFile> *wanted{};
    fs::path cabDir;
    fs::path extractBase;
    std::unordered_set<std::string> *downloadedCabs{};
    std::unordered_set<std::string> visitedCabs;
    size_t continuationCount{};
    std::unordered_set<std::wstring> extractedKeys;
    std::wstring pendingKey;
    uint64_t *totalBytes{};
    size_t *cabCount{};
    bool cancelled{};
    std::string error;
};

fs::path ensure_cab_file(const Context &ctx, const SelectedManifest &manifest, const fs::path &cabDir,
                         const std::string &cabLower, std::unordered_set<std::string> &downloadedCabs,
                         uint64_t &totalBytes, size_t &cabCount) {
    const std::wstring cabW = wide(cabLower);
    if (!is_safe_leaf_name(cabW))
        throw std::runtime_error("无效的 CAB 文件名: " + cabLower);
    const fs::path dest = cabDir / cabW;
    if (downloadedCabs.contains(cabLower) && is_file(dest)) return dest;

    const PayloadInfo *payload = nullptr;
    if (auto it = manifest.cabByPath.find("installers/" + cabLower); it != manifest.cabByPath.end())
        payload = &it->second;
    else if (auto it2 = manifest.cabByName.find(cabLower); it2 != manifest.cabByName.end())
        payload = &it2->second;
    if (!payload) throw std::runtime_error("微软官方清单中缺少所需 CAB 包: " + cabLower);

    log_msg(ctx, L"正在下载 Windows SDK 数据包 " + cabW + L"…");
    download_verified(ctx, *payload, dest, totalBytes);
    downloadedCabs.insert(cabLower);
    ++cabCount;
    return dest;
}

UINT CALLBACK cabinet_callback(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2) {
    auto *st = static_cast<CabExtractState *>(context);
    if (!st || !st->ctx) return NO_ERROR;

    if (notification == SPFILENOTIFY_CABINETINFO) return NO_ERROR;

    if (notification == SPFILENOTIFY_FILEINCABINET) {
        if (st->ctx->cancelled && st->ctx->cancelled()) {
            st->cancelled = true;
            SetLastError(ERROR_CANCELLED);
            return FILEOP_ABORT;
        }
        auto *info = reinterpret_cast<PFILE_IN_CABINET_INFO_W>(param1);
        if (!info || !info->NameInCabinet) return FILEOP_SKIP;
        const std::wstring key = ascii_lower_w(info->NameInCabinet);
        const auto it = st->wanted->find(key);
        if (it == st->wanted->end() || st->extractedKeys.contains(key)) return FILEOP_SKIP;

        const std::wstring target = (st->extractBase / it->second.arch / it->second.destName).wstring();
        if (target.size() >= MAX_PATH) {
            st->error = "CAB 解压目标路径超过 MAX_PATH 限制。";
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            return FILEOP_ABORT;
        }
        std::copy(target.begin(), target.end(), info->FullTargetName);
        info->FullTargetName[target.size()] = L'\0';
        st->pendingKey = key;
        return FILEOP_DOIT;
    }

    if (notification == SPFILENOTIFY_FILEEXTRACTED) {
        const auto *fp = reinterpret_cast<PFILEPATHS_W>(param1);
        if (fp && fp->Win32Error != NO_ERROR) {
            st->error = "提取 Windows SDK 文件失败 (Win32 " + std::to_string(fp->Win32Error) + ")";
            return fp->Win32Error;
        }
        if (!st->pendingKey.empty()) {
            st->extractedKeys.insert(st->pendingKey);
            st->pendingKey.clear();
        }
        if (st->ctx->cancelled && st->ctx->cancelled()) {
            st->cancelled = true;
            return ERROR_CANCELLED;
        }
        return NO_ERROR;
    }

    if (notification == SPFILENOTIFY_NEEDNEWCABINET) {
        if (st->ctx->cancelled && st->ctx->cancelled()) {
            st->cancelled = true;
            return ERROR_CANCELLED;
        }
        const auto *cabInfo = reinterpret_cast<PCABINET_INFO_W>(param1);
        auto *newPath = reinterpret_cast<PWSTR>(param2);
        if (!cabInfo || !cabInfo->CabinetFile || !newPath) return ERROR_INVALID_PARAMETER;
        const std::wstring_view rawCab(cabInfo->CabinetFile);
        if (!is_safe_leaf_name(rawCab)) {
            st->error = "CAB 续包文件名包含非法路径字符。";
            return ERROR_INVALID_NAME;
        }
        const std::string nextLower = ascii_lower(utf8(rawCab));
        if (st->continuationCount >= kMaxCabContinuations || !st->visitedCabs.insert(nextLower).second) {
            st->error = "检测到重复或过多的 CAB 续包请求: " + nextLower;
            return ERROR_INVALID_DATA;
        }
        ++st->continuationCount;
        std::wstring dir = st->cabDir.wstring();
        if (!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
        if (dir.size() >= MAX_PATH || dir.size() + rawCab.size() >= MAX_PATH) {
            st->error = "CAB 续包目录路径超过 MAX_PATH 限制。";
            return ERROR_FILENAME_EXCED_RANGE;
        }
        try {
            ensure_cab_file(*st->ctx, *st->manifest, st->cabDir, nextLower, *st->downloadedCabs, *st->totalBytes,
                            *st->cabCount);
        } catch (const std::exception &e) {
            if (st->ctx->cancelled && st->ctx->cancelled()) {
                st->cancelled = true;
                return ERROR_CANCELLED;
            }
            st->error = e.what();
            return ERROR_FILE_NOT_FOUND;
        }
        std::copy(dir.begin(), dir.end(), newPath);
        newPath[dir.size()] = L'\0';
        return NO_ERROR;
    }

    return NO_ERROR;
}

} // namespace

size_t extract_crt_vsix(const Context &ctx, const PayloadInfo &payload, const wchar_t *arch,
                        const wchar_t *tag, const fs::path &stagingArchDir, uint64_t &totalBytes) {
    check_cancel(ctx);
    const fs::path vsixPath = ctx.temp / (std::wstring(L"msvc-crt-") + tag + L".vsix");
    const fs::path unpackDir = ctx.temp / (std::wstring(L"vsix-") + tag);
    DirCleanupGuard unpackGuard(unpackDir);
    std::error_code ec;
    fs::remove(vsixPath, ec);
    fs::remove_all(unpackDir, ec);
    fs::create_directories(unpackDir);

    log_msg(ctx, std::wstring(L"正在下载 MSVC CRT (") + tag + L")…");
    download_verified(ctx, payload, vsixPath, totalBytes);
    check_cancel(ctx);

    log_msg(ctx, std::wstring(L"正在解压 MSVC CRT (") + tag + L")…");
    const int rc = run_hidden(system_tar_exe(), {L"-xf", vsixPath.wstring(), L"-C", unpackDir.wstring()},
                              ctx.cancelled);
    fs::remove(vsixPath, ec);
    if (rc != 0) throw std::runtime_error("解压 MSVC CRT 包失败，退出码 " + std::to_string(rc));
    check_cancel(ctx);

    const fs::path msvcRoot = unpackDir / L"Contents/VC/Tools/MSVC";
    if (!fs::is_directory(msvcRoot, ec))
        throw std::runtime_error("MSVC CRT 包缺少 Contents/VC/Tools/MSVC 目录。");

    fs::path bestLibDir;
    std::vector<uint64_t> bestVer;
    ec.clear();
    for (fs::directory_iterator it(msvcRoot, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code itemEc;
        if (it->is_symlink(itemEc)) continue;
        if (itemEc) throw std::runtime_error("检查 MSVC 版本目录属性失败: " + itemEc.message());
        if (!it->is_directory(itemEc)) {
            if (itemEc) throw std::runtime_error("检查 MSVC 版本目录失败: " + itemEc.message());
            continue;
        }
        const fs::path candidate = it->path() / L"lib" / arch;
        if (!fs::is_directory(candidate, itemEc)) {
            if (itemEc) throw std::runtime_error("检查 MSVC lib 目录失败: " + itemEc.message());
            continue;
        }
        const auto ver = parse_version(utf8(it->path().filename().wstring()));
        if (bestLibDir.empty() || ver > bestVer) {
            bestLibDir = candidate;
            bestVer = ver;
        }
    }
    if (ec) throw std::runtime_error("遍历 MSVC 版本目录失败: " + ec.message());
    if (bestLibDir.empty())
        throw std::runtime_error("MSVC CRT 包中未找到 lib/" + utf8(arch) + " 目录。");

    size_t count = 0;
    ec.clear();
    for (fs::directory_iterator it(bestLibDir, ec), end; !ec && it != end; it.increment(ec)) {
        check_cancel(ctx);
        std::error_code itemEc;
        if (it->is_symlink(itemEc)) continue;
        if (itemEc) throw std::runtime_error("检查 MSVC CRT 文件属性失败: " + itemEc.message());
        if (!it->is_regular_file(itemEc)) {
            if (itemEc) throw std::runtime_error("检查 MSVC CRT 文件失败: " + itemEc.message());
            continue;
        }
        const std::wstring name = it->path().filename().wstring();
        if (!is_safe_leaf_name(name) || !ends_with_ci(name, L".lib")) continue;
        const std::wstring lowerName = ascii_lower_w(name);
        move_file_safe(it->path(), stagingArchDir / lowerName);
        ++count;
    }
    if (ec) throw std::runtime_error("遍历 MSVC CRT 静态库目录失败: " + ec.message());
    if (!count) throw std::runtime_error("未能从 MSVC CRT 包中提取到任何 .lib 文件。");
    return count;
}

fs::path prepare_short_cab_base(const fs::path &tempDir) {
    fs::path base = tempDir / L"c";
    fs::create_directories(base / L"d");
    fs::create_directories(base / L"x86");
    fs::create_directories(base / L"x64");
    if (base.wstring().size() > 160) {
        wchar_t shortBuf[MAX_PATH]{};
        const DWORD n = GetShortPathNameW(base.c_str(), shortBuf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) base = fs::path(shortBuf);
    }
    if (base.wstring().size() > 180)
        throw std::runtime_error("临时目录路径过长，无法满足 Windows CAB 解压路径限制。");
    return base;
}

size_t extract_sdk_msi(const Context &ctx, const SelectedManifest &manifest, const PayloadInfo &msiPayload,
                       const std::wstring &tag, const fs::path &shortBase, const fs::path &stagingRoot,
                       std::unordered_set<std::string> &downloadedCabs, uint64_t &totalBytes, size_t &cabCount) {
    check_cancel(ctx);
    const fs::path msiPath = shortBase / (tag + L".msi");
    log_msg(ctx, L"正在下载 Windows SDK 索引 (" + tag + L")…");
    download_verified(ctx, msiPayload, msiPath, totalBytes);
    check_cancel(ctx);

    const MsiPlan plan = inspect_msi(msiPath);
    std::error_code ec;
    fs::remove(msiPath, ec);
    if (plan.wantedByKey.empty())
        throw std::runtime_error("MSI 索引中未找到任何 x86/x64 静态库条目: " + utf8(tag));

    const fs::path cabDir = shortBase / L"d";
    CabExtractState state;
    state.ctx = &ctx;
    state.manifest = &manifest;
    state.wanted = &plan.wantedByKey;
    state.cabDir = cabDir;
    state.extractBase = shortBase;
    state.downloadedCabs = &downloadedCabs;
    state.totalBytes = &totalBytes;
    state.cabCount = &cabCount;

    for (const auto &cab : plan.orderedCabs) {
        check_cancel(ctx);
        const bool hasRemaining = std::ranges::any_of(plan.wantedByKey, [&](const auto &kv) {
            return kv.second.cabinet == cab && !state.extractedKeys.contains(kv.first);
        });
        if (!hasRemaining) continue;

        const fs::path cabPath =
            ensure_cab_file(ctx, manifest, cabDir, cab, downloadedCabs, totalBytes, cabCount);
        log_msg(ctx, L"正在提取 Windows SDK .lib (" + tag + L")…");
        state.pendingKey.clear();
        state.visitedCabs.clear();
        state.visitedCabs.insert(cab);
        state.continuationCount = 0;
        const BOOL ok = SetupIterateCabinetW(cabPath.c_str(), 0, cabinet_callback, &state);
        if (state.cancelled) throw std::runtime_error("已取消安装。");
        if (!ok || !state.error.empty()) {
            const DWORD err = GetLastError();
            if (!state.error.empty()) throw std::runtime_error(state.error);
            throw std::runtime_error("解压 Windows SDK CAB 失败: " + cab + " (Win32 " + std::to_string(err) + ")");
        }
    }

    if (state.extractedKeys.size() != plan.wantedByKey.size())
        throw std::runtime_error("Windows SDK 静态库提取不完整 (" + utf8(tag) + ": " +
                                 std::to_string(state.extractedKeys.size()) + "/" +
                                 std::to_string(plan.wantedByKey.size()) + ")");

    size_t moved = 0;
    for (const wchar_t *arch : {L"x86", L"x64"}) {
        const fs::path srcDir = shortBase / arch;
        const fs::path dstDir = stagingRoot / arch;
        ec.clear();
        for (fs::directory_iterator it(srcDir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code itemEc;
            if (!it->is_regular_file(itemEc)) {
                if (itemEc) throw std::runtime_error("检查已提取的 Windows SDK 文件失败: " + itemEc.message());
                continue;
            }
            move_file_safe(it->path(), dstDir / it->path().filename());
            ++moved;
        }
        if (ec) throw std::runtime_error("遍历临时 CAB 解压目录失败: " + ec.message());
    }
    return moved;
}

} // namespace tc::sdk_detail
