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
    if (!info || info->m_nCmdCount != 17)
        return 4;
    info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(host), 0);
    edk::host::set_notify_sys(host);
    const auto get_interface = info->m_pDataType[2].m_pfnGetInterface;
    const auto create = reinterpret_cast<abi::pfn_create_unit_t>(get_interface(abi::InterfaceId::CreateUnit));
    auto owner = CreateWindowW(L"STATIC", L"Camera test", WS_POPUP, 48, 48, 180, 100, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    unit = create(nullptr, 0, WS_VISIBLE, owner, 2, nullptr, 0, 0, 180, 100, 1, 2, nullptr, FALSE);
    auto canvas = GetDlgItem(owner, 2);
    if (!unit || !canvas)
        return 5;
    const auto call = [&](int id, Value self, std::initializer_list<Value> extra = {}) {
        std::vector<Value> args{self};
        args.insert(args.end(), extra);
        Value result{};
        info->m_pCmdsFunc[id](&result, static_cast<int>(args.size()), args.data());
        return result;
    };
    Value widget{};
    widget.m_unit = {1, 2};
    widget.m_dtDataType = 0x00020001;

    VERIFY(call(16, widget).m_bool);
    BYTE bytes[62] = {};
    bytes[0] = 'B';
    bytes[1] = 'M';
    bytes[2] = 62;
    bytes[10] = 54;
    bytes[14] = 40;
    bytes[18] = 2;
    bytes[22] = 1;
    bytes[26] = 1;
    bytes[28] = 24;
    bytes[54] = 251;
    bytes[58] = 19;
    Value pic{};
    pic.m_dtDataType = abi::sdt_bin;
    pic.m_pBin = edk::host::clone_bin({bytes, sizeof(bytes)});
    VERIFY(call(15, widget, {pic}).m_bool);
    auto encode = call(13, widget, {pic});
    encode.m_dtDataType = abi::sdt_bin;
    auto png = edk::bin_to_span(encode.m_pBin);
    VERIFY(png.size() > 10 && png[1] == 'P');
    auto decode = call(14, widget, {encode});
    auto bmp = edk::bin_to_span(decode.m_pBin);
    VERIFY(bmp.size() >= 62 && bmp[0] == 'B' && bmp[54] == 251 && bmp[58] == 19);
    edk::host::free(pic.m_pBin);
    edk::host::free(encode.m_pBin);
    edk::host::free(decode.m_pBin);
    Value bad{};
    bad.m_dtDataType = abi::sdt_bin;
    VERIFY(!call(15, widget, {bad}).m_bool);
    VERIFY(call(11, widget, {text("frame.bmp")}).m_bool && std::filesystem::file_size("frame.bmp") == 62);
    DestroyWindow(canvas);
    auto scan = info->m_pDataType[0].m_pfnGetInterface;
    auto create_scan = reinterpret_cast<abi::pfn_create_unit_t>(scan(abi::InterfaceId::CreateUnit));
    unit = create_scan(nullptr, 0, WS_VISIBLE, owner, 2, nullptr, 0, 0, 80, 60, 1, 2, nullptr, FALSE);
    VERIFY(unit);
    auto get = reinterpret_cast<abi::pfn_get_property_data_t>(scan(abi::InterfaceId::GetPropertyData));
    abi::unit_property_value count{}, error{};
    bool ok = call(3, widget).m_bool;
    VERIFY(get(unit, 8, &count) && get(unit, 11, &error));
    VERIFY(ok ? count.m_int > 0 : (error.m_szText && *error.m_szText));
    std::cout << "PASS controls=2 bitmap=2x1 PNG-roundtrip=ok invalid=ok save=ok sources=" << count.m_int
              << " " << (error.m_szText ? error.m_szText : "") << "\n";
    auto other = std::filesystem::path(argv[1]).parent_path() / L"EVectorAFrame.fne";
    auto animation = LoadLibraryW(other.c_str());
    VERIFY(animation);
    auto getAnimation = reinterpret_cast<LoadInfo>(GetProcAddress(animation, "GetNewInf"));
    VERIFY(getAnimation);
    auto vectorInfo = getAnimation();
    VERIFY(vectorInfo && vectorInfo != info && vectorInfo->m_nCmdCount == 125);
    VERIFY(_stricmp(vectorInfo->m_szGuid, info->m_szGuid) != 0 && info->m_nCmdCount == 17);
    std::cout << "PASS distinct GUIDs twain=17 EVectorAFrame=125\n";
    DestroyWindow(owner);
}
