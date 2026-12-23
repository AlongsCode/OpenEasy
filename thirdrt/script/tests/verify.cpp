#include <windows.h>
#include <edk.hpp>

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
        std::free(reinterpret_cast<void*>(a));
        return 0;
    default: return 0;
    }
}

Value integer(int n) {
    Value out{};
    out.m_dtDataType = abi::sdt_int;
    out.m_int = n;
    return out;
}


Value text(const char*s){ Value v{};v.m_dtDataType=abi::sdt_text;v.m_pText=const_cast<char*>(s);return v;}
std::string consume(Value v){std::string s=v.m_pText?v.m_pText:"";if(v.m_pText)edk::host::free(v.m_pText);return s;}
}
#define VERIFY(x) if(!(x)){std::cerr<<"FAILED at "<<__LINE__<<" "<<#x<<std::endl;return 11;}
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 1;
    std::cout << std::unitbuf;
    const auto module = LoadLibraryW(argv[1]);
    if (!module) { std::cerr << GetLastError() << '\n'; return 2; }
    using LoadInfo = abi::lib_info*(WINAPI*)();
    const auto load_info = reinterpret_cast<LoadInfo>(GetProcAddress(module, "GetNewInf"));
    if (!load_info) return 3;
    const auto* info = load_info();
    if (!info || info->m_nCmdCount != 4) return 4;
    info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(host), 0);
    edk::host::set_notify_sys(host);
    const auto get_interface = info->m_pDataType[0].m_pfnGetInterface;
    const auto create = reinterpret_cast<abi::pfn_create_unit_t>(get_interface(abi::InterfaceId::CreateUnit));
    auto owner = CreateWindowW(L"STATIC", L"EVA comparison", WS_POPUP, 48, 48, 180, 100,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    unit = create(nullptr, 0, WS_VISIBLE, owner, 2, nullptr, 0, 0, 180, 100, 1, 2, nullptr, FALSE);
    auto canvas = GetDlgItem(owner, 2);
    if (!unit || !canvas) return 5;
    const auto call = [&](int id, Value self, std::initializer_list<Value> extra = {}) {
        std::vector<Value> args{self};
        args.insert(args.end(), extra);
        Value result{};
        info->m_pCmdsFunc[id](&result, static_cast<int>(args.size()), args.data());
        return result;
    };
    Value widget{};
    widget.m_unit = {1,2};
    widget.m_dtDataType = 0x00020001;

    auto lang=reinterpret_cast<abi::pfn_notify_property_changed_t>(get_interface(abi::InterfaceId::NotifyPropertyChanged));
    auto read=reinterpret_cast<abi::pfn_get_property_data_t>(get_interface(abi::InterfaceId::GetPropertyData));
    for(auto language:{"JScript","VBScript"}){
      bool js=language[0]=='J';
      abi::unit_property_value v{};v.m_szText=const_cast<char*>(language);char* tip{};
      lang(unit,8,&v,&tip);
      auto s=consume(call(1,widget,{text("(5+3)*3")}));
      std::cout<<language<<" expr="<<s;
      if(s!="24"){read(unit,9,&v);std::cerr<<" "<<(v.m_szText?v.m_szText:"")<<"\n";return 12;}
      auto src=js?"function joinTest(a,b){return a+b;}":"Function joinTest(a,b)\r\njoinTest=a & b\r\nEnd Function";
      VERIFY(call(0,widget,{text(src)}).m_bool);
      auto result=consume(call(3,widget,{text("joinTest"),text("中文"),text("123")}));
      VERIFY(result=="中文123");
      VERIFY(!call(0,widget,{text("1+(")}).m_bool);
      VERIFY(read(unit,9,&v)&&v.m_szText&&*v.m_szText);
      call(2,widget);
      VERIFY(consume(call(3,widget,{text("joinTest"),integer(1),integer(2)})).empty());
      std::cout<<" execute=ok run=ok errors=ok clear=ok\n";
    }
    DestroyWindow(owner);return 0;
}
