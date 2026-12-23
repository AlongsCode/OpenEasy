// Both MSVC and build-linux-cxx.sh link this against the packaged archive.
// No test-side dependency on a C++ runtime or on libtorrent headers.
#include <edk/abi.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#define CALL __stdcall
#else
#define CALL
#endif

namespace a=edk::abi;
using V=a::mdata_inf;
extern "C" a::notify_ret_t CALL btdownload_ProcessNotifyLib(a::NotifyLib,a::notify_param_t,a::notify_param_t);
extern "C" void btdownload_fnBtDownConstruct(V*,int,V*);
extern "C" void btdownload_fnBtDownDestroy(V*,int,V*);
extern "C" void btdownload_fnBTGetDownloadNumber(V*,int,V*);
extern "C" void btdownload_fnMakeTorrentFile(V*,int,V*);
extern "C" void btdownload_fnReCheckWhole(V*,int,V*);

static a::notify_ret_t CALL notify(a::NotifySys m,a::notify_param_t p,a::notify_param_t) {
    if (m==a::NotifySys::NrsMalloc) return reinterpret_cast<a::notify_ret_t>(std::calloc(1,p));
    if (m==a::NotifySys::NrsMfree) std::free(reinterpret_cast<void*>(p));
    return 0;
}
static V text(const char* s) {
    V v{};
    v.m_dtDataType=a::sdt_text;
    v.m_pText=const_cast<char*>(s);
    return v;
}
int main() {
    btdownload_ProcessNotifyLib(a::NotifyLib::SysNotifyFunction,reinterpret_cast<a::notify_param_t>(notify),0);
    std::intptr_t handle=0;
    V self{},out{};
    self.m_pCompoundData=&handle;
    btdownload_fnBtDownConstruct(&out,1,&self);
    btdownload_fnBTGetDownloadNumber(&out,1,&self);
    if (!handle || out.m_intptr!=handle) return 1;
    btdownload_fnBtDownDestroy(&out,1,&self);
    if (handle) return 2;

    const char* name="bt-smoke.tmp";
    const char* torrent="bt-smoke.tmp.torrent";
    auto f=std::fopen(name,"wbx");
    if (!f) return 3;
    std::fputs("OpenEasy",f);
    std::fclose(f);
    V create[7]={{},text(name),text("127.0.0.1:1"),text(torrent)};
    create[0].m_dtDataType=create[4].m_dtDataType=a::sdt_int;
    create[0].m_int=2;
    create[4].m_int=1;
    btdownload_fnMakeTorrentFile(&out,7,create);
    int percent=0;
    std::int64_t size=0;
    a::byte_t* data=nullptr;
    V verify[7]={text(torrent),text("."),text("")};
    verify[3].m_pInt=&percent;
    verify[4].m_pInt64=&size;
    verify[5].m_ppBin=&data;
    const int rc=out.m_int;
    if (!rc) btdownload_fnReCheckWhole(&out,7,verify);
    std::remove(name);
    std::remove(torrent);
    const bool ok=!rc && out.m_bool && percent==100 && size==8 && data && data[4]==40 &&
                  !std::memcmp(data+8,"EECLBTHANDER",12);
    std::free(data);
    std::printf("handle=%zu make=%d check=%d%% bytes=%lld\n",sizeof(handle),rc,percent,(long long)size);
    return ok ? 0 : 4;
}
