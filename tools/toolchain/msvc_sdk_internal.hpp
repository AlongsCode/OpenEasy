#pragma once

#include "manager.h"

#include <yyjson.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tc::sdk_detail {

inline constexpr const wchar_t *kRequiredMsvcLibs[] = {
    L"libcmt.lib",
    L"libvcruntime.lib",
    L"libcpmt.lib",
    L"oldnames.lib",
};

inline constexpr const wchar_t *kRequiredWinSdkLibs[] = {
    L"kernel32.lib",
    L"user32.lib",
    L"gdi32.lib",
    L"advapi32.lib",
    L"ole32.lib",
    L"shell32.lib",
    L"ws2_32.lib",
    L"bcrypt.lib",
    L"libucrt.lib",
};

inline constexpr const wchar_t *kVsChannelUrl = L"https://aka.ms/vs/stable/channel";
inline constexpr const wchar_t *kMsLicenseUrl = L"https://visualstudio.microsoft.com/license-terms/";

struct DirCleanupGuard {
    fs::path dir;
    bool active = true;
    explicit DirCleanupGuard(fs::path p) : dir(std::move(p)) {}
    ~DirCleanupGuard() {
        if (active && !dir.empty()) {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    }
    void release() { active = false; }
};

struct JsonDoc {
    yyjson_doc *doc{};
    explicit JsonDoc(yyjson_doc *d) : doc(d) {}
    ~JsonDoc() {
        if (doc) yyjson_doc_free(doc);
    }
    JsonDoc(const JsonDoc &) = delete;
    JsonDoc &operator=(const JsonDoc &) = delete;
};

struct PayloadInfo {
    std::wstring url;
    std::wstring sha256;
    std::string fileName;
    uint64_t size{};
};

struct SelectedManifest {
    PayloadInfo crtX86;
    PayloadInfo crtX64;
    PayloadInfo crtStoreX86;
    PayloadInfo crtStoreX64;
    std::wstring msvcVersion;
    bool hasCrt{};

    PayloadInfo msiX86;
    PayloadInfo msiX64;
    PayloadInfo msiStore;
    PayloadInfo msiUcrt;
    std::unordered_map<std::string, PayloadInfo> cabByPath;
    std::unordered_map<std::string, PayloadInfo> cabByName;
    std::wstring sdkVersion;
    bool hasSdk{};
};

bool is_file(const fs::path &p);
void check_cancel(const Context &ctx);
void log_msg(const Context &ctx, const std::wstring &msg);
std::string ascii_lower(std::string_view s);
std::wstring ascii_lower_w(std::wstring_view s);
std::string normalize_rel_path(std::string_view s);
bool is_hex_sha256(std::string_view s);
bool is_safe_leaf_name(std::wstring_view name);
bool ends_with_ci(std::wstring_view text, std::wstring_view suffix);
std::vector<uint64_t> parse_version(std::string_view s);
void move_file_safe(const fs::path &src, const fs::path &dst);

JsonDoc parse_json_bytes(std::string_view raw, const char *label);
std::string_view json_str(yyjson_val *obj, const char *key);
bool read_payload(yyjson_val *payloadObj, PayloadInfo &out);
void download_verified(const Context &ctx, const PayloadInfo &payload, const fs::path &dest, uint64_t &totalBytes);

SelectedManifest fetch_selected_manifest(const Context &ctx, bool needMsvc, bool needSdk, uint64_t &downloadedBytes);

size_t extract_crt_vsix(const Context &ctx, const PayloadInfo &payload, const wchar_t *arch,
                        const wchar_t *tag, const fs::path &stagingArchDir, uint64_t &totalBytes);
fs::path prepare_short_cab_base(const fs::path &tempDir);
size_t extract_sdk_msi(const Context &ctx, const SelectedManifest &manifest, const PayloadInfo &msiPayload,
                       const std::wstring &tag, const fs::path &shortBase, const fs::path &stagingRoot,
                       std::unordered_set<std::string> &downloadedCabs, uint64_t &totalBytes, size_t &cabCount);

} // namespace tc::sdk_detail
