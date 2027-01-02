#define NOMINMAX
#include <edk.hpp>
#include <edk/text.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <set>
#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __linux__
#include "exports.hpp"
#endif
namespace a=edk::abi;
using V=a::mdata_inf;
using U=std::u16string;
static const a::pfn_execute_cmd_t* funcs;
static std::set<void*> live;
static std::set<int> covered;
static bool original;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
a::notify_ret_t EDK_WINAPI notify(a::NotifySys msg,a::notify_param_t p,a::notify_param_t) {
    if(msg==a::NotifySys::NrsMalloc){auto* ptr=std::calloc(1,p);CHECK(ptr);live.insert(ptr);return (a::notify_ret_t)ptr;}
    if(msg==a::NotifySys::NrsMfree && p){CHECK(live.erase((void*)p));std::free((void*)p);}
    if(msg==a::NotifySys::NrsRuntimeErr){std::fprintf(stderr,"%s\n",(char*)p);std::exit(1);}
    return 0;
}
void drop(void* p){if(p){CHECK(live.erase(p));std::free(p);}}
V obj(void* x){V v{};v.m_pCompoundData=x;v.m_dtDataType=a::local_type(0);return v;}
V number(int x){V v{};v.m_int=x;v.m_dtDataType=a::sdt_int;return v;}
V str(const char* s){V v{};v.m_pText=const_cast<char*>(s);v.m_dtDataType=a::sdt_text;return v;}
struct Bin {
    std::vector<unsigned char> bytes;
    Bin(const U& s):bytes(s.size()*2+10,0){
        int header[]={1,int(bytes.size()-8)};memcpy(bytes.data(),header,8);memcpy(bytes.data()+8,s.data(),s.size()*2);
    }
    operator V(){V v{};v.m_pBin=bytes.data();v.m_dtDataType=a::sdt_bin;return v;}
};
V call(int i,V self,std::initializer_list<V> args={}) {
    V out{};std::vector<V> in{self};in.insert(in.end(),args);
    CHECK(funcs[i]);covered.insert(i);funcs[i](&out,int(in.size()),in.data());return out;
}
std::string text(V v){std::string s=v.m_pText?v.m_pText:"";drop(v.m_pText);return s;}
U wide(void* p){
    CHECK(p);int header[2];memcpy(header,p,8);
    CHECK(header[0]==1 && header[1]>=2 && (header[1]&1)==0);
    U out(header[1]/2,0);memcpy(out.data(),(char*)p+8,header[1]);CHECK(!out.back());out.pop_back();drop(p);return out;
}
void release(V v){call(4,v);drop(v.m_pCompoundData);}
void check_array(V val,int mode) {
    auto* raw=(int*)val.m_pAryData;CHECK(raw && raw[0]==1 && raw[1]==2);
    auto** arr=(void**)(raw+2);
    for(int i=0;i<2;++i) {
        if(mode==0){CHECK(std::string((char*)arr[i])==(i?"22":"1"));drop(arr[i]);}
        if(mode==1){
            const auto x=wide(arr[i]);
            // Original SplitW counts the supplied terminator as part of the final segment.
            if(original && i==1) CHECK(x==U(u"22\0",3));
            else CHECK(x==(i?u"22":u"1"));
        }
        if(mode==2){V v=obj(arr[i]);CHECK(call(22,v).m_bool);CHECK(text(call(20,v))==(i?"22":"1"));release(v);}
    }
    drop(raw);
}
int main(int argc,char** argv){
#ifdef _WIN32
    CHECK(argc>1);
    auto h=LoadLibraryA(argv[1]);CHECK(h);
    auto entry=(const a::lib_info*(WINAPI*)())GetProcAddress(h,"GetNewInf");CHECK(entry);
    auto* lib=entry();CHECK(lib->m_nCmdCount==44&&lib->m_nDataTypeCount==6);
    funcs=lib->m_pCmdsFunc;
    lib->m_pfnNotify(a::NotifyLib::SysNotifyFunction,(a::notify_param_t)notify,0);
#else
    funcs=deelx_test::entries;
    DeelxRegEx_ProcessNotifyLib(a::NotifyLib::SysNotifyFunction,(a::notify_param_t)notify,0);
#endif
    original=argc>2;
    void* handle=nullptr,*snapshot=nullptr,*copy=nullptr,*empty=nullptr;
    V r=obj(&handle),c=obj(&copy),s=obj(&snapshot),e=obj(&empty);
    call(0,r);call(3,e);CHECK(call(6,e).m_bool);call(4,e);
    CHECK(call(2,r,{str("(?<num>[0-9]+)"),{}, {}}).m_bool);
    CHECK(call(13,r,{str("num")}).m_int==1);
    auto found=call(5,r,{str("A1B22"),{}});
    CHECK(call(7,found).m_int==1 && call(8,found).m_int==2);
    CHECK(call(9,found,{number(1)}).m_int==1 && call(10,found,{number(1)}).m_int==2);
    CHECK(call(11,found).m_int==1 && call(19,found).m_int==1);
    CHECK(text(call(21,found,{str("num")}))=="1");
    CHECK(wide(call(33,found).m_pBin)==u"1");
    CHECK(wide(call(34,found,{number(1)}).m_pBin)==u"1");
    call(43,s,{found});release(found);
    CHECK(text(call(18,r,{number(1),number(2)}))=="1");
    CHECK(wide(call(32,r,{number(1),number(2)}).m_pBin)==u"1");
    CHECK(text(call(17,r))=="(?<num>[0-9]+)");
    CHECK(wide(call(31,r).m_pBin)==u"(?<num>[0-9]+)");
    call(42,c,{r});
    found=call(24,r);CHECK(text(call(20,found))=="22");release(found);
    found=call(12,r,{str("22")});CHECK(call(22,found).m_bool);release(found);
    found=call(23,r,{str("a1"),{}});CHECK(call(22,found).m_bool);release(found);
    CHECK(call(36,r,{str("42")}).m_bool);
    CHECK(text(call(15,r,{str("a1b22"),str("ok"),{},{}}))=="aokbok");
    call(16,r);
    check_array(call(25,r,{str("a1b22"),{}}),2);
    check_array(call(40,r,{str("a1b22"),{}}),0);
    Bin subj(u"中\U0001F6001b22"),one(u"123"),sub(u"ok"),pattern(u"[0-9]+");
    CHECK(call(26,r,{pattern,{}}).m_bool);
    found=call(27,r,{subj,{}}); CHECK(call(7,found).m_int==3 && call(8,found).m_int==4);release(found);
    found=call(28,r,{subj,{}});CHECK(call(7,found).m_int==3);release(found);
    found=call(35,r,{one});CHECK(call(22,found).m_bool);release(found);
    CHECK(call(37,r,{one}).m_bool);
    check_array(call(29,r,{subj,{}}),2);
    CHECK(wide(call(30,r,{subj,sub,{},{}}).m_pBin)==u"中\U0001F600okbok");
    if(!original)check_array(call(41,r,{subj,{}}),1);
    CHECK(call(2,r,{str(","),{}, {}}).m_bool);
    check_array(call(38,r,{str("1,,22"),{}}),0);
    Bin separated(u"1,,22");
    check_array(call(39,r,{separated,{}}),1);
    if(!original) {
        auto prepared=call(14,r,{str("1,22"),{}}); release(prepared);
        CHECK(call(2,r,{str("(?=a)"),{}, {}}).m_bool);
        auto a0=call(5,r,{str("aa"),{}});CHECK(call(7,a0).m_int==0);release(a0);
        auto a1=call(24,r);CHECK(call(7,a1).m_int==1);release(a1);
        CHECK(call(2,r,{str("[0-9]"),number(16),{}}).m_bool);
        auto b=call(5,r,{str("1a2"),{}});CHECK(call(7,b).m_int==2);release(b);
        auto b2=call(24,r);CHECK(call(7,b2).m_int==0);release(b2);
        CHECK(call(2,r,{str("[[:blank:]]"),{}, {}}).m_bool);
        CHECK(call(36,r,{str(" ")}).m_bool);
        CHECK(call(36,r,{str("\t")}).m_bool);
        CHECK(!call(36,r,{str("\n")}).m_bool);
        CHECK(!call(36,r,{str("中")}).m_bool);
        Bin tab(u"\t"), line(u"\n"), han(u"中");
        CHECK(call(37,r,{tab}).m_bool);
        CHECK(!call(37,r,{line}).m_bool);
        CHECK(!call(37,r,{han}).m_bool);
    }
    call(1,r);CHECK(text(call(21,s,{str("num")}))=="1");call(4,s);
    CHECK(call(36,c,{str("42")}).m_bool);call(1,c);
    printf("covered=%zu/44 live=%zu UTF16=3..4\n",covered.size(),live.size());
    CHECK(live.empty());CHECK(covered.size()==(original?42:44));
}
