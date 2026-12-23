// Opt-in end-to-end & unit test for MSVC CRT + Windows SDK downloader and atomic staging.
#include "manager.h"

#include <windows.h>
#include <bcrypt.h>
#include <yyjson.h>
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
namespace fs = std::filesystem;

void write_text(const fs::path &p, std::string_view s) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    if (!out.write(s.data(), std::streamsize(s.size())))
        throw std::runtime_error("write_text failed");
}

std::string read_text(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("read_text failed");
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::wstring sha256_hex(std::string_view data) {
    BCRYPT_HASH_HANDLE h{};
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0) < 0)
        throw std::runtime_error("BCryptCreateHash failed");
    BYTE bytes[32]{};
    const NTSTATUS st1 = BCryptHashData(h, reinterpret_cast<PUCHAR>(const_cast<char *>(data.data())),
                                        ULONG(data.size()), 0);
    const NTSTATUS st2 = BCryptFinishHash(h, bytes, 32, 0);
    BCryptDestroyHash(h);
    if (st1 < 0 || st2 < 0) throw std::runtime_error("BCryptHash failed");
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring out;
    out.reserve(64);
    for (BYTE b : bytes) {
        out.push_back(hex[(b >> 4) & 0xF]);
        out.push_back(hex[b & 0xF]);
    }
    return out;
}

void require(bool cond, const char *msg) {
    if (!cond) throw std::runtime_error(std::string("ASSERT FAILED: ") + msg);
}

int run_unit_tests() {
    const fs::path base =
        fs::temp_directory_path() / (L"oe-sdk-ut-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base);
    int rc = 1;
    try {
        // 1. URL allowlist checks
        require(tc::is_microsoft_download_url(L"https://aka.ms/vs/stable/channel", true), "aka.ms allowed");
        require(!tc::is_microsoft_download_url(L"https://aka.ms/vs/stable/channel", false), "aka.ms rejected when false");
        require(tc::is_microsoft_download_url(L"https://download.visualstudio.microsoft.com/a/b", false), "vs cdn allowed");
        require(!tc::is_microsoft_download_url(L"http://download.visualstudio.microsoft.com/a/b", false), "http rejected");
        require(!tc::is_microsoft_download_url(L"https://download.visualstudio.microsoft.com:8443/a/b", false), "non-443 rejected");
        require(!tc::is_microsoft_download_url(L"https://user@download.visualstudio.microsoft.com/a/b", false), "userinfo rejected");
        require(!tc::is_microsoft_download_url(L"https://aka.ms.evil.com/vs/stable/channel", true), "subdomain spoof rejected");
        require(!tc::is_microsoft_download_url(L"https://evil-download.visualstudio.microsoft.com/x", false), "prefix spoof rejected");
        std::cout << "PASS unit: is_microsoft_download_url\n";

        // 2. commit_sdk_staging fresh install
        const fs::path sdkRoot = base / L"tools/sdk";
        const fs::path libRoot = sdkRoot / L"lib";
        fs::create_directories(sdkRoot);
        {
            const fs::path stg = sdkRoot / L".staging-fresh";
            write_text(stg / L"x86/libcmt.lib", "crt-v1");
            write_text(stg / L"x64/libcmt.lib", "crt64-v1");
            tc::commit_sdk_staging(stg, libRoot);
            require(!fs::exists(stg), "fresh staging moved");
            require(read_text(libRoot / L"x86/libcmt.lib") == "crt-v1", "fresh x86 written");
            require(read_text(libRoot / L"x64/libcmt.lib") == "crt64-v1", "fresh x64 written");
        }
        std::cout << "PASS unit: commit_sdk_staging fresh\n";

        // 3. commit_sdk_staging incremental merge (preserves untouched libs + replaces updated libs)
        {
            const fs::path stg = sdkRoot / L".staging-inc";
            write_text(stg / L"x86/kernel32.lib", "sdk-v1");
            write_text(stg / L"x64/kernel32.lib", "sdk64-v1");
            write_text(stg / L"x86/libcmt.lib", "crt-v2");
            tc::commit_sdk_staging(stg, libRoot);
            require(!fs::exists(stg), "inc staging moved");
            require(read_text(libRoot / L"x86/libcmt.lib") == "crt-v2", "updated x86 lib");
            require(read_text(libRoot / L"x64/libcmt.lib") == "crt64-v1", "preserved untouched x64 lib");
            require(read_text(libRoot / L"x86/kernel32.lib") == "sdk-v1", "added x86 sdk lib");
            require(read_text(libRoot / L"x64/kernel32.lib") == "sdk64-v1", "added x64 sdk lib");
            for (const auto &entry : fs::directory_iterator(sdkRoot))
                require(!entry.path().filename().wstring().starts_with(L".backup-"), "no backup dir left");
        }
        std::cout << "PASS unit: commit_sdk_staging incremental merge\n";

        // 4. commit_sdk_staging locked libRoot -> fails without touching libRoot
        {
            const fs::path stg = sdkRoot / L".staging-lock1";
            write_text(stg / L"x86/libcmt.lib", "crt-v3");
            write_text(stg / L"x64/libcmt.lib", "crt64-v3");
            HANDLE hLock = CreateFileW((libRoot / L"x86/libcmt.lib").c_str(), GENERIC_READ, 0, nullptr,
                                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            require(hLock != INVALID_HANDLE_VALUE, "lock handle opened");
            bool threw = false;
            try {
                tc::commit_sdk_staging(stg, libRoot);
            } catch (const std::exception &) {
                threw = true;
            }
            CloseHandle(hLock);
            require(threw, "locked libRoot must throw");
            require(read_text(libRoot / L"x86/libcmt.lib") == "crt-v2", "libRoot untouched on backup lock");
            fs::remove_all(stg, ec);
        }
        std::cout << "PASS unit: commit_sdk_staging locked-target rejection\n";

        // 5. commit_sdk_staging second-rename failure -> rolls back backup -> libRoot cleanly
        {
            const fs::path stg = sdkRoot / L".staging-lock2";
            write_text(stg / L"x86/libcmt.lib", "crt-v4");
            write_text(stg / L"x64/libcmt.lib", "crt64-v4");
            HANDLE hLock = CreateFileW((stg / L"x86/libcmt.lib").c_str(), GENERIC_READ, 0, nullptr,
                                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            require(hLock != INVALID_HANDLE_VALUE, "staging lock handle opened");
            bool threw = false;
            try {
                tc::commit_sdk_staging(stg, libRoot);
            } catch (const std::exception &) {
                threw = true;
            }
            CloseHandle(hLock);
            require(threw, "locked staging must throw");
            require(read_text(libRoot / L"x86/libcmt.lib") == "crt-v2", "libRoot rolled back after swap failure");
            require(read_text(libRoot / L"x64/kernel32.lib") == "sdk64-v1", "libRoot x64 intact after rollback");
            for (const auto &entry : fs::directory_iterator(sdkRoot))
                require(!entry.path().filename().wstring().starts_with(L".backup-"), "no backup left after rollback");
            fs::remove_all(stg, ec);
        }
        std::cout << "PASS unit: commit_sdk_staging swap-failure rollback\n";

        // 6. Live download_microsoft_json SHA-256 verification (channel + VisualStudio.vsman)
        {
            tc::Context ctx{base, base, [](const std::wstring &) {}};
            const std::string ch = tc::download_microsoft_json(ctx, L"https://aka.ms/vs/stable/channel");
            std::string_view chView(ch);
            if (chView.size() >= 3 && static_cast<unsigned char>(chView[0]) == 0xEF) chView.remove_prefix(3);
            yyjson_doc *doc = yyjson_read(chView.data(), chView.size(), 0);
            require(doc != nullptr, "channel json parsed");
            std::wstring vsmanUrl, channelSha;
            yyjson_val *items = yyjson_obj_get(yyjson_doc_get_root(doc), "channelItems");
            size_t i = 0, m = 0;
            yyjson_val *item = nullptr;
            yyjson_arr_foreach(items, i, m, item) {
                yyjson_val *idv = yyjson_obj_get(item, "id");
                if (!idv || !yyjson_is_str(idv) ||
                    std::string_view(yyjson_get_str(idv)) != "Microsoft.VisualStudio.Manifests.VisualStudio")
                    continue;
                yyjson_val *p = yyjson_arr_get_first(yyjson_obj_get(item, "payloads"));
                vsmanUrl = tc::wide(yyjson_get_str(yyjson_obj_get(p, "url")));
                channelSha = tc::wide(yyjson_get_str(yyjson_obj_get(p, "sha256")));
                break;
            }
            yyjson_doc_free(doc);
            require(!vsmanUrl.empty() && channelSha.size() == 64, "vsman url & channel sha256 found");

            const std::string vsman = tc::download_microsoft_json(ctx, vsmanUrl, 64 * 1024 * 1024);
            const std::wstring actualSha = sha256_hex(vsman);
            std::cout << "INFO vsman bytes=" << vsman.size()
                      << " actual_sha256=" << tc::utf8(actualSha)
                      << " channel_sha256=" << tc::utf8(channelSha)
                      << " match=" << (actualSha == channelSha ? "true" : "false") << "\n";

            // Passing exact actual SHA-256 must pass
            const std::string vsmanVerified =
                tc::download_microsoft_json(ctx, vsmanUrl, 64 * 1024 * 1024, actualSha);
            require(vsmanVerified.size() == vsman.size(), "verified vsman size matches");

            // Passing wrong 64-hex SHA-256 must fail
            bool mismatchThrew = false;
            try {
                (void)tc::download_microsoft_json(
                    ctx, L"https://aka.ms/vs/stable/channel", 32 * 1024 * 1024,
                    L"0000000000000000000000000000000000000000000000000000000000000000");
            } catch (const std::exception &) {
                mismatchThrew = true;
            }
            require(mismatchThrew, "mismatched sha256 must throw");

            // Passing malformed short SHA-256 must fail
            bool shortThrew = false;
            try {
                (void)tc::download_microsoft_json(ctx, L"https://aka.ms/vs/stable/channel", 32 * 1024 * 1024,
                                                  L"1234");
            } catch (const std::exception &) {
                shortThrew = true;
            }
            require(shortThrew, "short sha256 must throw");
        }
        std::cout << "PASS unit: download_microsoft_json SHA-256 verify & reject\n";
        rc = 0;
    } catch (const std::exception &e) {
        std::cerr << "UNIT TEST ERROR: " << e.what() << std::endl;
    }
    fs::remove_all(base, ec);
    return rc;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--unit-test") return run_unit_tests();
    if (argc < 2) {
        std::cerr << "Usage: toolchain_sdk_test.exe <target-root> | --unit-test\n";
        return 2;
    }
    const fs::path root = fs::absolute(fs::path(argv[1])).lexically_normal();
    const fs::path temp =
        fs::temp_directory_path() / (L"oe-sdk-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(temp, ec);
    if (!fs::create_directories(temp, ec) && ec) {
        std::cerr << "Failed to create temp dir\n";
        return 2;
    }

    int rc = 1;
    try {
        const auto t0 = std::chrono::steady_clock::now();
        tc::Context ctx{root, temp, [](const std::wstring &msg) {
            std::cout << tc::utf8(msg) << std::endl;
        }};
        const auto stats = tc::install_msvc_sdk(ctx, true, true, true);
        const auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();

        uint64_t diskBytes = 0;
        size_t x86Count = 0, x64Count = 0;
        for (const auto &entry : fs::directory_iterator(root / L"tools/sdk/lib/x86")) {
            if (entry.is_regular_file()) {
                ++x86Count;
                diskBytes += entry.file_size();
            }
        }
        for (const auto &entry : fs::directory_iterator(root / L"tools/sdk/lib/x64")) {
            if (entry.is_regular_file()) {
                ++x64Count;
                diskBytes += entry.file_size();
            }
        }
        const bool msvcOk = tc::local_msvc_ready(root);
        const bool sdkOk = tc::local_winsdk_ready(root);
        std::cout << "SUMMARY msvc=" << tc::utf8(stats.msvcVersion)
                  << " sdk=" << tc::utf8(stats.sdkVersion)
                  << " downloaded_bytes=" << stats.downloadedBytes
                  << " cabs=" << stats.cabCount
                  << " crt_libs=" << stats.crtLibCount
                  << " sdk_libs=" << stats.sdkLibCount
                  << " x86_files=" << x86Count
                  << " x64_files=" << x64Count
                  << " disk_bytes=" << diskBytes
                  << " elapsed_ms=" << elapsedMs
                  << " msvc_ready=" << msvcOk
                  << " sdk_ready=" << sdkOk << std::endl;
        if (msvcOk && sdkOk && x86Count > 0 && x64Count > 0) rc = 0;
    } catch (const std::exception &e) {
        std::cerr << "ERROR: " << e.what() << std::endl;
    }
    fs::remove_all(temp, ec);
    return rc;
}
