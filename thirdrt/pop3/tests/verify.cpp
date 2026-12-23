#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <edk.hpp>
#include <vector>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace abi = edk::abi;
using Value = abi::mdata_inf;

namespace {
abi::hunit_t unit{};

abi::notify_ret_t EDK_WINAPI host(abi::NotifySys code, abi::notify_param_t a, abi::notify_param_t b) {
    switch (code) {
    case abi::NotifySys::NasCreateCwndObjectFromHwnd:
    case abi::NotifySys::NasGetHwndOfCwndObject:
        return a;
    case abi::NotifySys::NrsGetUnitPtr:
    case abi::NotifySys::NrsGetAndCheckUnitPtr:
        return b == 2 ? unit : 0;
    case abi::NotifySys::NrsMalloc:
        return reinterpret_cast<abi::notify_ret_t>(std::calloc(1, a));
    case abi::NotifySys::NrsMfree:
        std::free(reinterpret_cast<void *>(a));
        return 0;
    default:
        return 0;
    }
}

Value integer(int n) {
    Value out{};
    out.m_dtDataType = abi::sdt_int;
    out.m_int = n;
    return out;
}

Value text(const char *s) {
    Value v{};
    v.m_dtDataType = abi::sdt_text;
    v.m_pText = const_cast<char *>(s);
    return v;
}
std::string consume(Value v) {
    std::string s = v.m_pText ? v.m_pText : "";
    if (v.m_pText)
        edk::host::free(v.m_pText);
    return s;
}
} // namespace
#define VERIFY(x)                                                                                            \
    if (!(x)) {                                                                                              \
        std::cerr << "FAILED at " << __LINE__ << " " << #x << std::endl;                                     \
        return 11;                                                                                           \
    }
static int bytes = 0;
int WINAPI progress(int op, int id, int len) {
    if (op == 3 && id == 1)
        bytes += len;
    return 1;
}
int wmain(int argc, wchar_t **argv) {
    if (argc < 2)
        return 1;
    std::cout << std::unitbuf;
    const auto module = LoadLibraryW(argv[1]);
    if (!module) {
        std::cerr << GetLastError() << '\n';
        return 2;
    }
    using LoadInfo = abi::lib_info *(WINAPI *)();
    const auto load_info = reinterpret_cast<LoadInfo>(GetProcAddress(module, "GetNewInf"));
    if (!load_info)
        return 3;
    const auto *info = load_info();
    if (!info || info->m_nCmdCount != 33)
        return 4;
    info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(host), 0);
    edk::host::set_notify_sys(host);
    auto call = [&](int i, std::initializer_list<Value> args) {
        Value out{};
        std::vector<Value> v(args);
        info->m_pCmdsFunc[i](&out, (int)v.size(), v.data());
        return out;
    };

    VERIFY(argc == 3);
    auto port = _wtoi(argv[2]);
    VERIFY(call(32, {integer(0), text(""), integer(0), text(""), text("")}).m_bool);
    Value cb{};
    cb.m_dtDataType = abi::sdt_sub_ptr;
    cb.m_dwSubCodeAdr = (uintptr_t)&progress;
    VERIFY(call(31, {cb}).m_bool);
    VERIFY(
        call(10, {text("127.0.0.1"), integer(port), text("local"), text("test"), integer(5000), integer(0)})
            .m_bool);
    // ReceiveVarOrArray uses the bit only for arrays. Scalars carry a plain type and a pointer.
    int n = 0, size = 0;
    Value a{}, b{};
    a.m_dtDataType = b.m_dtDataType = abi::sdt_int;
    a.m_pInt = &n;
    b.m_pInt = &size;
    VERIFY(call(12, {a, b}).m_bool && n == 1 && size > 0);
    int expected = size;
    size = 0;
    VERIFY(call(13, {integer(1), b, integer(1)}).m_bool && size == expected);
    char *uid = nullptr;
    Value u{};
    u.m_dtDataType = abi::sdt_text;
    u.m_ppText = &uid;
    VERIFY(call(29, {integer(1), u}).m_bool && uid && !strcmp(uid, "one"));
    edk::host::free(uid);
    void *list = nullptr;
    Value ar{};
    ar.m_dtDataType = abi::sdt_int | abi::dt_is_ary;
    ar.m_ppAryData = &list;
    VERIFY(call(13, {integer(-1), ar, integer(1)}).m_bool && list && ((int *)list)[1] == 1 &&
           ((int *)list)[2] == expected);
    edk::host::free(list);
    list = nullptr;
    ar.m_dtDataType = abi::sdt_text | abi::dt_is_ary;
    VERIFY(call(29, {integer(-1), ar}).m_bool && list && ((int *)list)[1] == 1);
    auto item = *(char **)((int *)list + 2);
    VERIFY(item && !strcmp(item, "one"));
    edk::host::free(item);
    edk::host::free(list);
    auto mail = call(14, {integer(1)});
    mail.m_dtDataType = 0x20001;
    VERIFY(mail.m_pCompoundData && bytes == expected);
    VERIFY(consume(call(3, {mail})) == "local@example.invalid");
    VERIFY(consume(call(4, {mail})) == "测试" && call(5, {mail}).m_date > 40000 &&
           call(6, {mail}).m_int == expected);
    VERIFY(consume(call(7, {mail})).find(".dot") != std::string::npos);
    VERIFY(consume(call(21, {mail})) == "Test" && consume(call(22, {mail})) == "reply@example.invalid");
    VERIFY(consume(call(23, {mail})).find("multipart") != std::string::npos &&
           consume(call(26, {mail})).find("<b>Hi</b>") != std::string::npos);
    VERIFY(call(8, {mail}).m_int == 1);
    auto files = call(9, {mail});
    auto arr = (int *)files.m_pAryData;
    VERIFY(arr && arr[1] == 1);
    auto file = Value{};
    file.m_dtDataType = 0x20002;
    file.m_pCompoundData = *(void **)(arr + 2);
    VERIFY(call(16, {file}).m_int == 4 && consume(call(17, {file})) == "application/octet-stream");
    VERIFY(consume(call(18, {file})) == "a.bin" && consume(call(19, {file})) == "base64");
    VERIFY(call(27, {file}).m_bool && consume(call(28, {file})) == "a.bin");
    auto bin = call(20, {file});
    auto payload = edk::bin_to_span(bin.m_pBin);
    VERIFY(payload.size() == 4 && payload[0] == 0 && payload[3] == 255);
    edk::host::free(bin.m_pBin);
    Value cp{};
    cp.m_dtDataType = 0x20001;
    cp.m_pCompoundData = calloc(1, 160);
    call(0, {cp});
    call(1, {cp, mail});
    call(2, {mail});
    free(mail.m_pCompoundData);
    VERIFY(consume(call(4, {cp})) == "测试" && call(8, {cp}).m_int == 1);
    call(2, {cp});
    free(cp.m_pCompoundData);
    auto first = call(30, {integer(1), integer(0)});
    first.m_dtDataType = 0x20001;
    VERIFY(consume(call(4, {first})) == "测试");
    call(2, {first});
    free(first.m_pCompoundData);
    VERIFY(call(24, {integer(1)}).m_bool && call(25, {}).m_bool);
    call(11, {});
    VERIFY(!call(25, {}).m_bool && !consume(call(15, {})).empty());
    std::cout << "PASS STAT LIST UIDL TOP RETR progress MIME UTF8 HTML binary copy DELE RSET QUIT error\n";
}
