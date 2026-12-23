// Deliberately no dependency on the test machine's C++ runtime.
#include <edk/abi.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace a=edk::abi;
using V=a::mdata_inf;
extern "C" a::notify_ret_t DeelxRegEx_ProcessNotifyLib(a::NotifyLib,a::notify_param_t,a::notify_param_t);
extern "C" void DeelxRegEx_Reg_Create(V*,int,V*);
extern "C" void DeelxRegEx_CreateW(V*,int,V*);
extern "C" void DeelxRegEx_MatchW(V*,int,V*);
extern "C" void DeelxRegEx_GetStart(V*,int,V*);
extern "C" void DeelxRegEx_GetEnd(V*,int,V*);
extern "C" void DeelxRegEx_MatchResult_Release(V*,int,V*);
extern "C" void DeelxRegEx_Reg_Release(V*,int,V*);
a::notify_ret_t notify(a::NotifySys m,a::notify_param_t p,a::notify_param_t) {
    if(m==a::NotifySys::NrsMalloc)return (a::notify_ret_t)calloc(1,p);
    if(m==a::NotifySys::NrsMfree)free((void*)p);
    return 0;
}
template<int N> struct Wide{
    int dim=1,n=N*2;
    char16_t text[N];
    Wide(const char16_t (&input)[N]) {memcpy(text,input,n);}
};
int main(){
    DeelxRegEx_ProcessNotifyLib(a::NotifyLib::SysNotifyFunction,(a::notify_param_t)notify,0);
    void* slot=nullptr;
    V args[3]{},v{},r{};
    args[0].m_pCompoundData=&slot;
    DeelxRegEx_Reg_Create(&v,1,args);
    Wide pattern(u"[0-9]+"); Wide input(u"中\U0001F6001b22");
    args[1].m_dtDataType=a::sdt_bin;
    args[1].m_pBin=(a::byte_t*)&pattern;
    DeelxRegEx_CreateW(&v,3,args);
    if(!v.m_bool)return 1;
    args[1].m_pBin=(a::byte_t*)&input;
    DeelxRegEx_MatchW(&r,3,args);
    if(!r.m_pCompoundData)return 2;
    DeelxRegEx_GetStart(&v,1,&r);
    int start=v.m_int;
    DeelxRegEx_GetEnd(&v,1,&r);
    int end=v.m_int;
    DeelxRegEx_MatchResult_Release(&v,1,&r);
    free(r.m_pCompoundData);
    DeelxRegEx_Reg_Release(&v,1,args);
    printf("UTF-16 = %d..%d\n",start,end);
    return start==3 && end==4 ? 0:3;
}
