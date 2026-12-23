#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <edk.hpp>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace abi = edk::abi;
namespace fs = std::filesystem;
using Value = abi::mdata_inf;

bool original;
const abi::lib_info* library;

void check(const bool result, const char* name) {
    if (!result) {
        std::cerr << "FAIL " << name << '\n';
        std::exit(1);
    }
}

abi::notify_ret_t EDK_WINAPI notify(abi::NotifySys code, abi::notify_param_t a, abi::notify_param_t) {
    if (code == abi::NotifySys::NrsMalloc) {
        return reinterpret_cast<abi::notify_ret_t>(std::calloc(1, a));
    }
    if (code == abi::NotifySys::NrsMfree) {
        std::free(reinterpret_cast<void*>(a));
    }
    return 0;
}

std::string narrow(std::wstring_view value) {
    const UINT codepage = original ? CP_ACP : CP_UTF8;
    const int size = WideCharToMultiByte(codepage, 0, value.data(), static_cast<int>(value.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    if (size) WideCharToMultiByte(codepage, 0, value.data(), static_cast<int>(value.size()),
                                  result.data(), size, nullptr, nullptr);
    return result;
}

std::wstring wide(const std::string& value) {
    const UINT codepage = original ? CP_ACP : CP_UTF8;
    const int size = MultiByteToWideChar(codepage, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    std::wstring result(size, L'\0');
    if (size) MultiByteToWideChar(codepage, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
    return result;
}

Value string(const std::string& text) {
    Value value{};
    value.m_dtDataType = abi::sdt_text;
    value.m_pText = const_cast<char*>(text.c_str());
    return value;
}

Value number(int n) {
    Value value{};
    value.m_dtDataType = abi::sdt_int;
    value.m_int = n;
    return value;
}

Value call(int slot, std::initializer_list<Value> input = {}) {
    Value result{};
    std::vector<Value> args(input);
    library->m_pCmdsFunc[slot](&result, static_cast<int>(args.size()), args.data());
    return result;
}

std::wstring text(Value value) {
    const auto result = value.m_pText ? wide(value.m_pText) : std::wstring{};
    std::free(value.m_pText);
    return result;
}

std::string read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

BOOL CALLBACK dismiss_folder(HWND window, LPARAM flag) {
    wchar_t name[16]{};
    GetClassNameW(window, name, 16);
    if (std::wstring_view(name) != L"#32770" || !GetDlgItem(window, IDCANCEL)) {
        return TRUE;
    }
    PostMessageW(window, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
    *reinterpret_cast<bool*>(flag) = true;
    return FALSE;
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--marker") {
        std::ofstream file("shell-executed.txt");
        file << "shell fixture";
        return file ? 0 : 1;
    }
    if (argc != 4) return 2;
    original = std::wstring_view(argv[3]) == L"original";
    check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM apartment");
    const auto module = LoadLibraryW(argv[1]);
    check(module != nullptr, "load FNE");
    using Entry = abi::lib_info*(WINAPI*)();
    const auto get = reinterpret_cast<Entry>(GetProcAddress(module, "GetNewInf"));
    check(get && (library = get()) && library->m_nCmdCount == 9 &&
          library->m_nLibConstCount == 24, "load original ABI");
    library->m_pfnNotify(abi::NotifyLib::SysNotifyFunction,
                         reinterpret_cast<abi::notify_param_t>(notify), 0);

    const auto project = fs::absolute(argv[2]).make_preferred();
    const auto path = [&](const fs::path& child) {
        return narrow((project / child).make_preferred().wstring());
    };
    fs::create_directories(project / L"source");
    fs::create_directories(project / L"copied");
    fs::create_directories(project / L"moved");
    std::ofstream(project / L"source/文件甲.txt") << "alpha";
    std::ofstream(project / L"source/文件乙.txt") << "beta";
    std::ofstream(project / L"source/wild.txt") << "wild";
    const auto alpha = path(L"source/文件甲.txt"), beta = path(L"source/文件乙.txt");
    const auto blank = text(call(1, {string(path(L"missing"))}));
    check(blank.empty(), "missing link");
    check(call(0, {string(path(L"快捷方式")), string(alpha), string("shell"), string("argument"),
                  string(path(L"source"))}).m_bool, "create shortcut");
    const auto full = text(call(1, {string(path(L"快捷方式.lnk"))}));
    const auto implied = text(call(1, {string(path(L"快捷方式"))}));
    check(!full.empty() && fs::equivalent(fs::path(full), project / L"source/文件甲.txt"), "shortcut target");
    std::cout << "shortcut_implied_extension=" << (!implied.empty()) << '\n';
    if (!original) check(implied == full, "implied link extension");

    struct TextArray { std::int32_t dimensions, length; const char* items[2]; };
    TextArray files{1, 2, {alpha.c_str(), beta.c_str()}};
    Value array{};
    array.m_dtDataType = abi::sdt_text | abi::dt_is_ary;
    array.m_pAryData = &files;
    check(call(4, {string(path(L"copied")), array}).m_bool &&
          read_file(project / L"copied/文件甲.txt") == "alpha" &&
          read_file(project / L"copied/文件乙.txt") == "beta", "text array copied");
    check(call(4, {string(path(L"copied")), string(path(L"source/w*.txt"))}).m_bool &&
          read_file(project / L"copied/wild.txt") == "wild", "wildcard copied");
    check(call(5, {string(path(L"moved")), string(path(L"copied/文件甲.txt")),
                   string(path(L"copied/文件乙.txt"))}).m_bool &&
          read_file(project / L"moved/文件甲.txt") == "alpha" &&
          read_file(project / L"moved/文件乙.txt") == "beta" &&
          !fs::exists(project / L"copied/文件甲.txt") && !fs::exists(project / L"copied/文件乙.txt"),
          "variadic paths moved");

    const DWORD thread = GetCurrentThreadId();
    std::thread cancel([thread] {
        bool posted = false;
        for (int attempts = 0; attempts < 80 && !posted; ++attempts) {
            EnumThreadWindows(thread, dismiss_folder, reinterpret_cast<LPARAM>(&posted));
            if (!posted) Sleep(50);
        }
        check(posted, "find native folder dialog to cancel");
    });
    const auto selected = text(call(2, {string("Shell folder probe")}));
    cancel.join();
    check(selected.empty(), "cancel folder dialog");

    call(6, {number(4), string(narrow(fs::absolute(argv[0]).wstring())), string("--marker"),
             string(narrow(project.wstring())), number(1)});
    const auto marker = project / L"shell-executed.txt";
    for (int attempt = 0; attempt < 70 && read_file(marker) != "shell fixture"; ++attempt) Sleep(50);
    check(read_file(marker) == "shell fixture", "execute with arguments and working directory");

    const auto root = project.root_path().wstring();
    SHQUERYRBINFO before{sizeof(SHQUERYRBINFO)}, after{sizeof(SHQUERYRBINFO)};
    const bool counted = SUCCEEDED(SHQueryRecycleBinW(root.c_str(), &before));
    std::ofstream(project / L"source/shell-recycle-probe.txt") << "disposable test file";
    check(call(3, {number(7), string(path(L"source/shell-recycle-*.txt"))}).m_bool &&
          !fs::exists(project / L"source/shell-recycle-probe.txt"), "recycle generated wildcard fixture");
    if (counted && SUCCEEDED(SHQueryRecycleBinW(root.c_str(), &after))) {
        check(after.i64NumItems > before.i64NumItems, "recycle bin item count increased");
        std::cout << "recycle_bin_count=increased\n";
    }
    for (int kind = 1; kind <= 11; ++kind) {
        const auto dir = text(call(7, {number(kind)}));
        if (!dir.empty()) check(dir.ends_with(L'\\'), "special directory trailing separator");
        if (kind >= 9) check(!dir.empty(), "Windows, system and temporary directories");
        std::wcout << L"directory-" << kind << L'=' << dir << L'\n';
    }
    check(text(call(7, {number(0)})).empty() && !call(8, {number(0)}).m_bool,
          "reject unknown folder and power action");
    std::cout << "PASS shortcut,copy,move,browse-cancel,execute,recycle,dirs,invalid-power\n";
    CoUninitialize();
}
