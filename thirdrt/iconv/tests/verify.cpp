// EDK ABI regression. On Windows pass iconv.fne, on Linux link libiconv_static.a.
#include <edk/abi.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#define WINAPI
#endif

namespace a = edk::abi;
using V = a::mdata_inf;
using namespace std::string_literals;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)
static thread_local int live;
static thread_local bool reject_alloc;
static bool reject_growth;
static a::notify_ret_t WINAPI host(a::NotifySys msg, a::notify_param_t x, a::notify_param_t y) {
    switch (msg) {
    case a::NotifySys::NrsMalloc:
        if (reject_alloc) return 0;
        ++live;
        return reinterpret_cast<a::notify_ret_t>(std::calloc(1, x));
    case a::NotifySys::NrsMfree:
        if (x) --live;
        std::free(reinterpret_cast<void*>(x));
        return 0;
    case a::NotifySys::NrsMrealloc:
        if (reject_growth) return 0;
        return reinterpret_cast<a::notify_ret_t>(std::realloc(reinterpret_cast<void*>(x), y));
    default: return 0;
    }
}
static V text(const char* s) {
    V v{};
    v.m_dtDataType = a::sdt_text;
    v.m_pText = const_cast<char*>(s);
    return v;
}
static V num(int n) {
    V v{};
    v.m_dtDataType = a::sdt_int;
    v.m_int = n;
    return v;
}
#ifndef _WIN32
extern "C" {
    a::notify_ret_t iconv_ProcessNotifyLib(a::NotifyLib, a::notify_param_t, a::notify_param_t);
    void iconv_fn_Global_iconv(V*, int, V*);
    void iconv_fn_Global_iconv_open(V*, int, V*);
    void iconv_fn_Global_iconv_iconv(V*, int, V*);
    void iconv_fn_Global_iconv_close(V*, int, V*);
}
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    CHECK(argc == 2);
    auto dll = LoadLibraryA(argv[1]);
    CHECK(dll);
    auto get = reinterpret_cast<a::pfn_get_lib_info_t>(GetProcAddress(dll, "GetNewInf"));
    CHECK(get);
    auto info = get();
    CHECK(info && info->m_nCmdCount == 4 && info->m_nLibConstCount == 116);
    CHECK(!std::strcmp(info->m_szGuid, "{A0005538-9391-4dd9-B4D6-8EB7B9360F08}"));
    CHECK(std::strstr(info->m_szExplain, "GNU libiconv 1.19.1"));
    auto commands = info->m_pCmdsFunc;
    auto notify = info->m_pfnNotify;
#else
    a::pfn_execute_cmd_t commands[]{iconv_fn_Global_iconv, iconv_fn_Global_iconv_open,
                                  iconv_fn_Global_iconv_iconv, iconv_fn_Global_iconv_close};
    auto notify = iconv_ProcessNotifyLib;
#endif
    notify(a::NotifyLib::SysNotifyFunction, reinterpret_cast<a::notify_param_t>(host), 0);
    auto call = [&](int id, std::initializer_list<V> args) {
        std::vector<V> params(args);
        V v{};
        commands[id](&v, static_cast<int>(params.size()), params.data());
        return v;
    };
    auto open = [&](const char* from, const char* to) {
        return call(1, {text(from), text(to)}).m_int;
    };
    auto close = [&](int handle) { return call(3, {num(handle)}).m_bool; };
    auto convert = [&](const std::string& data, const char* from, const char* to, int handle = -1, bool ok = true) {
        std::vector<unsigned char> mem(data.size() + 8);
        int dims[]{1, static_cast<int>(data.size())};
        std::memcpy(mem.data(), dims, 8);
        std::memcpy(mem.data() + 8, data.data(), data.size());
        V bin{}, flag{};
        bin.m_dtDataType = a::sdt_bin;
        bin.m_pBin = mem.data();
        a::bool_t success = 77;
        flag.m_dtDataType = a::sdt_bool;
        flag.m_pBool = &success;
        auto r = handle == -1 ? call(0, {bin, text(from), text(to), flag})
                              : call(2, {num(handle), bin, flag});
        CHECK(success == (ok ? 1 : 0));
        std::string result;
        if (auto p = r.m_pBin) {
            std::memcpy(dims, p, 8);
            CHECK(ok && dims[0] == 1 && dims[1] > 0);
            result.assign(reinterpret_cast<char*>(p + 8), dims[1]);
            host(a::NotifySys::NrsMfree, reinterpret_cast<a::notify_param_t>(p), 0);
        }
        CHECK(live == 0);
        return result;
    };
#ifdef _WIN32
    for (int i = 0; i < info->m_nLibConstCount; ++i) {
        auto name = info->m_pLibConst[i].m_szText;
        CHECK(close(open(name, "UTF-8")));
        CHECK(close(open("UTF-8", name)));
    }
#endif
    CHECK(convert("中文", "utf-8", "gbk") == "\xd6\xd0\xce\xc4");
    CHECK(convert("a\0b"s, "UTF-8", "UTF-16LE") == "a\0\0\0b\0"s);
    CHECK(convert("", "UTF-8", "GBK").empty());
    CHECK(convert("A\xff", "UTF-8", "UTF-8", -1, false).empty());
    CHECK(convert("A\xe4", "UTF-8", "GBK", -1, false).empty());
    CHECK(convert("中", "UTF-8", "ASCII", -1, false).empty());
    CHECK(convert("abc", "unknown", "GBK", -1, false).empty());
    CHECK(open("unknown", "UTF-8") == -1);
    reject_alloc = true;
    CHECK(convert("abc", "UTF-8", "UTF-8", -1, false).empty());
    reject_alloc = false;
    const std::string large(65536, 'x');
    auto utf32 = convert(large, "UTF-8", "UTF-32LE");
    CHECK(utf32.size() == 4 * large.size());
    CHECK(convert(utf32, "UTF-32LE", "UTF-8") == large);
    reject_growth = true;
    CHECK(convert(large, "UTF-8", "UTF-32LE", -1, false).empty());
    reject_growth = false;
    int h = open("UTF-8", "UTF-16");
    CHECK(h > 0);
    CHECK(convert("中", "", "", h) == "\xfe\xff\x4e\x2d"s);
    CHECK(convert("", "", "", h).empty());
    CHECK(convert("中", "", "", h) == "\x4e\x2d"s);
    CHECK(close(h) && !close(h));
    CHECK(convert("x", "", "", h, false).empty());
    // A shared descriptor emits exactly one BOM across concurrent callers.
    int shared = open("UTF-8", "UTF-16");
    CHECK(shared > 0);
    std::string results[8];
    std::vector<std::thread> workers;
    for (int i = 0; i < 8; ++i) {
        workers.emplace_back([&, i] {
            results[i] = convert("中", "", "", shared);
            int temp = open("UTF-8", "GBK");
            CHECK(temp > 0 && convert("中文", "", "", temp) == "\xd6\xd0\xce\xc4"s);
            CHECK(close(temp));
        });
    }
    for (auto& worker : workers) worker.join();
    int boms = 0;
    for (auto& result : results) {
        if (result == "\xfe\xff\x4e\x2d"s) ++boms;
        else CHECK(result == "\x4e\x2d"s);
    }
    CHECK(boms == 1 && close(shared));
    int other = open("UTF-8", "ISO-2022-JP");
    CHECK(other > 0 && other != h);
    CHECK(convert("中", "", "", other) == "\x1b$BCf"s);
    CHECK(convert("中", "", "", other) == "Cf"s);
    notify(a::NotifyLib::FreeLibData, 0, 0);
    CHECK(!close(other));
    int fresh = open("UTF-8", "GBK");
    CHECK(fresh > 0 && fresh != other && !close(other) && close(fresh));
    CHECK(live == 0);
    std::puts("PASS iconv: 4 commands, state, empty input, errors, growth, 8 threads, cleanup");
}
