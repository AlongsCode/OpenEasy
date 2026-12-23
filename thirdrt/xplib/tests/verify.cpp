#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <edk.hpp>
#include <cstdio>
#include <set>
#include <vector>
#include <algorithm>
namespace a=edk::abi;
int wmain(int argc,wchar_t** argv) {
    if(argc<2) return 1;
    auto mod=LoadLibraryW(argv[1]); if(!mod) return 2;
    auto get=reinterpret_cast<const a::lib_info*(WINAPI*)()>(GetProcAddress(mod,"GetNewInf"));
    if(!get) return 3;
    auto lib=get(); if(!lib || lib->m_nCmdCount!=1 || lib->m_nLibConstCount!=4) return 4;
    HWND parent=CreateWindowW(L"STATIC",L"fixture",WS_POPUP,-15000,-15000,320,150,0,0,0,0);
    auto button=[&] {return CreateWindowW(L"BUTTON",L"XP",WS_CHILD|WS_VISIBLE,6,8,120,36,parent,0,0,0);};
    HWND h=button(); ShowWindow(parent,SW_SHOWNOACTIVATE);
    auto sample=[](HWND b) {
        RedrawWindow(b,nullptr,nullptr,RDW_UPDATENOW|RDW_INVALIDATE|RDW_FRAME);
        auto dc=GetDC(b); auto m=CreateCompatibleDC(dc); auto bm=CreateCompatibleBitmap(dc,120,36);
        auto old=SelectObject(m,bm); PatBlt(m,0,0,120,36,WHITENESS);
        SendMessageW(b,WM_PRINTCLIENT,(WPARAM)m,PRF_CLIENT|PRF_ERASEBKGND);
        unsigned hash=0;
        for(int i=0;i<36;++i) hash=hash*16777619u+GetPixel(m,18,i);
        printf(" %08x:%06x/%06x/%06x",hash,GetPixel(m,18,0),GetPixel(m,18,12),GetPixel(m,18,34));
        SelectObject(m,old); DeleteObject(bm);DeleteDC(m);ReleaseDC(b,dc);
        return hash;
    };
    auto init=sample(h); puts("");std::set<unsigned> colors;bool ok=true;
    for(int n:{1,2,3,0,-1,4,0}){
        a::mdata_inf r{},v{};v.m_dtDataType=a::sdt_int;v.m_int=n;
        lib->m_pCmdsFunc[0](&r,1,&v);
        printf("%d ret=%d",n,r.m_bool);auto c=sample(h);auto late=button();auto other=sample(late);DestroyWindow(late);puts("");
        if(n>0&&n<4){colors.insert(c);ok &= r.m_bool && c!=init && c==other;}
        if(!n)ok &= c==init;
    }
    DestroyWindow(parent);
    lib->m_pfnNotify(a::NotifyLib::FreeLibData,0,0);
    FreeLibrary(mod);
    return argc>2 || (ok&&colors.size()==3)?0:5;
}
