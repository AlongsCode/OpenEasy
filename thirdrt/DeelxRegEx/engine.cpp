#include "library.hpp"
#include <edk/text.hpp>
#include <cmath>
#include <limits>
// GCC 13 may have been configured against glibc >= 2.30. Our target is 2.28.
#ifdef __GLIBC__
#if !__GLIBC_PREREQ(2,30)
#undef _GLIBCXX_USE_PTHREAD_COND_CLOCKWAIT
#endif
#endif
#include <memory>
#include <stdexcept>
#include <vector>
#include "third_party/deelx.h"
#undef max
#undef min

namespace deelx {
namespace {
using Value = abi::mdata_inf;
using Text = std::u16string;
using View = std::u16string_view;
using Engine = CRegexpW;
using Subject = std::shared_ptr<const Text>;
struct Pattern {
    Text code;
    int flags;
    Engine engine;
    Pattern(Text s, int f):code(std::move(s)),flags(f),engine(code.c_str(),f){}
};
struct Regex {
    std::shared_ptr<Pattern> compiled;
    Subject input;
    int cursor = 0;
};
struct Result {
    Subject input;
    std::shared_ptr<Pattern> compiled;
    std::vector<std::pair<int,int>> spans;
    int maximum = 0;
    bool matched = false;
    Result() = default;
    Result(const Regex& r, const MatchResult& m)
        :input(r.input), compiled(r.compiled),maximum(m.MaxGroupNumber()),matched(m.IsMatched()!=0) {
        spans.reserve(static_cast<size_t>(std::max(0,maximum))+1);
        for (int i=0;i<=std::max(0,maximum);++i)
            spans.emplace_back(m.GetGroupStart(i),m.GetGroupEnd(i));
    }
    std::pair<int,int> span(int group) const {
        if (group<0 || static_cast<size_t>(group)>=spans.size()) return {-1,-1};
        return spans[group];
    }
};
Text decode(const Value& v, bool wide) {
    if (v.m_dtDataType==abi::sdt_null) return {};
    if (!wide) return v.m_pText ? edk::os::os_string_to_u16(edk::os::to_os_string(v.m_pText)) : Text{};
    if (!v.m_pBin) return {};
    int bytes=0;
    std::memcpy(&bytes,v.m_pBin+4,4);
    if (bytes<2) return {};
    Text text(bytes/2,0);
    std::memcpy(text.data(),v.m_pBin+8,text.size()*2);
    const auto end=text.find(u'\0');
    if (end!=Text::npos) text.resize(end);
    return text;
}
void* output(View s,bool wide) {
    if (s.empty()) return nullptr;
    void* mem;
    if (wide) {
        if (s.size()>(INT_MAX-10)/2) throw std::length_error("UTF-16");
        const int n=int(s.size()*2+2);
        auto* raw=static_cast<unsigned char*>(edk::host::alloc(n+8));
        if (!raw) throw std::bad_alloc();
        int dims=1;
        std::memcpy(raw,&dims,4);std::memcpy(raw+4,&n,4);
        std::memcpy(raw+8,s.data(),n-2);
        raw[n+6]=raw[n+7]=0;
        mem=raw;
    } else {
        mem=edk::host::clone_text(edk::os::from_os_string(edk::os::u16_to_os_string(s)));
    }
    if (!mem) throw std::bad_alloc();
    return mem;
}
void put(Value& v,View s,bool wide) {
    auto* p=output(s,wide);
    if(wide) v.m_pBin=static_cast<abi::byte_t*>(p);
    else v.m_pText=static_cast<char*>(p);
}
void* box(Result r) {
    auto data=std::make_unique<Result>(std::move(r));
    auto** mem=static_cast<Result**>(edk::host::alloc(sizeof(Result*)));
    if (!mem) throw std::bad_alloc();
    *mem=data.release();
    return mem;
}
template<class Make> void* array(size_t n,bool objects,Make make) {
    if(n>(INT_MAX-8)/sizeof(void*)) throw std::length_error("array");
    auto* raw=static_cast<unsigned char*>(edk::host::alloc(8+n*sizeof(void*)));
    if(!raw)throw std::bad_alloc();
    const int header[]={1,static_cast<int>(n)};
    std::memcpy(raw,header,8);
    auto** items=reinterpret_cast<void**>(raw+8);
    size_t i=0;
    try {
        for(;i<n;++i) items[i]=make(i);
    } catch(...) {
        while(i) {
            auto* p=items[--i];
            if(objects && p) delete *static_cast<Result**>(p);
            edk::host::free(p);
        }
        edk::host::free(raw);
        throw;
    }
    return raw;
}
int group(const Value& v,const Result& r) {
    switch(v.m_dtDataType) {
    case abi::sdt_text: case abi::sdt_bin: {
        auto name=decode(v,v.m_dtDataType==abi::sdt_bin);
        return r.compiled && !name.empty()? r.compiled->engine.GetNamedGroupNumber(name.c_str()) : -1;
    }
    case abi::sdt_byte: return v.m_byte;
    case abi::sdt_short: return v.m_short;
    case abi::sdt_int: return v.m_int;
    case abi::sdt_int64: return v.m_int64>=0 && v.m_int64<=INT_MAX ? int(v.m_int64) : -1;
    case abi::sdt_float: case abi::sdt_double: {
        double x=v.m_dtDataType==abi::sdt_float?v.m_float:v.m_double;
        return x>=0 && x<=INT_MAX?int(x):-1;
    }
    default:return -1;
    }
}
void expand(Text& s) {
    auto sub=[&](View from,View to) {
        for (size_t at=0;(at=s.find(from,at))!=Text::npos;at+=to.size())
            s.replace(at,from.size(),to);
    };
    sub(u"#换行符",u"\r\n"); sub(u"#引号",u"\""); sub(u"#左引号",u"“"); sub(u"#右引号",u"”");
}
template<class T> bool lifecycle(int id,int ctor,int dtor,int copy,Value* args,int count) {
    auto** dst=static_cast<T**>(args[0].m_pCompoundData);
    if (id==ctor) { *dst=new T;return true; }
    if (id==dtor) { delete *dst; *dst=nullptr; return true; }
    if (id!=copy) return false;
    auto** src=count>=2 ? static_cast<T**>(args[1].m_pCompoundData):nullptr;
    if (src!=dst) *dst=src && *src ? new T(**src) : new T;
    return true;
}
void run(int id,Value& out,int count,Value* args) {
    if (!args || count<1 || !args[0].m_pCompoundData) return;
    if (lifecycle<Regex>(id,0,1,42,args,count)||lifecycle<Result>(id,3,4,43,args,count)) return;
    const Value empty{};
    auto arg=[&](int i)->const Value&{return i<count?args[i]:empty;};
    auto num=[&](int i,int def=0){return arg(i).m_dtDataType!=abi::sdt_null?arg(i).m_int:def;};
    if ((id>=6 && id<=11) || (id>=19 && id<=22) || id==33 || id==34) {
        const auto* ptr=*static_cast<Result**>(args[0].m_pCompoundData);
        const Result none;
        const auto& r=ptr?*ptr:none;
        switch(id) {
        case 6:out.m_bool=!r.matched;break;
        case 22:out.m_bool=r.matched;break;
        case 7:case 9:out.m_int=r.span(id==7?0:num(1)).first;break;
        case 8:case 10:out.m_int=r.span(id==8?0:num(1)).second;break;
        case 11:case 19:out.m_int=r.maximum;break;
        default: {
            const auto [a,b]=r.span(id==21||id==34?group(arg(1),r):0);
            if(r.input && a>=0 && b>=a && size_t(b)<=r.input->size())
                put(out,View(*r.input).substr(a,b-a),id>=33);
        }}
        return;
    }
    auto*& obj=*static_cast<Regex**>(args[0].m_pCompoundData);
    if(!obj) obj=new Regex;
    auto& r=*obj;
    const bool wide=(id>=26 && id<=35)||id==37||id==39||id==41;
    if (id==2||id==26) {
        Text code=decode(arg(1),wide);
        if (!wide && num(3)) expand(code);
        r={};
        if (!code.empty()) r.compiled=std::make_shared<Pattern>(std::move(code),num(2));
        out.m_bool=bool(r.compiled);
        return;
    }
    auto* eng=r.compiled? &r.compiled->engine:nullptr;
    switch(id) {
    case 13:out.m_int=eng?eng->GetNamedGroupNumber(decode(arg(1),false).c_str()):-1;return;
    case 15:case 30:{
        auto text=decode(arg(1),wide), repl=decode(arg(2),wide);
        if (!eng || text.empty()) return;
        int n=0;
        std::unique_ptr<char16_t,decltype(&Engine::ReleaseString)> value(
            eng->Replace(text.data(),int(text.size()),repl.data(),int(repl.size()),n,num(3,-1),num(4,-1)),
            &Engine::ReleaseString);
        if(value && n>0) put(out,View(value.get(),n),wide);
        return;
    }
    case 16:return; // Replacement storage is already released by the owner.
    case 17:case 31:if(eng)put(out,r.compiled->code,wide);return;
    case 18:case 32:{
        int a=num(1),b=num(2);
        if(r.input && a>=0 && size_t(a)<r.input->size() && (b>=a-1 || wide))
            put(out,View(*r.input).substr(a,b<a || (wide && b==a)?View::npos:size_t(b-a)),wide);
        return;
    }}
    const bool collect=id==25||id==29||id>=38;
    const bool split=id==38||id==39;
    const bool manyResults=id==25||id==29;
    if(id!=24 && (arg(1).m_dtDataType!=abi::sdt_null || id>=38)) {
        r.input=std::make_shared<const Text>(decode(arg(1),wide));
        r.cursor=0;
    }
    const bool rtl=eng && (r.compiled->flags&RIGHTTOLEFT);
    const int length=r.input?int(r.input->size()):0;
    const auto* text=r.input?r.input->c_str():u"";
    int start=id==24?r.cursor:(id>=38?-1:num(2,rtl?-1:0));
    if (id==36||id==37) {
        out.m_bool=eng && length && eng->MatchExact(text,length).IsMatched();
        return;
    }
    if (!collect) {
        Result result;
        if (eng && length && (id!=24 || start>=0)) {
            if(id==12||id==35) result=Result(r,eng->MatchExact(text,length));
            else if(id==14) {
                CContext context;
                if (eng->PrepareMatch(text,length,start,&context)) result=Result(r,MatchResult(&context));
            } else {
                if(start<0 && !rtl)start=r.cursor;
                if(start>=0 || rtl) result=Result(r,eng->Match(text,length,start));
            }
            auto [a,b]=result.span(0);
            if(id!=12 && id!=35)
                r.cursor=!result.matched?-1:(rtl?a-(a==b):b+(a==b));
        }
        out.m_pCompoundData=box(std::move(result));
        return;
    }
    std::vector<Result> results;
    std::vector<View> pieces;
    const int limit=std::max(0,num(2));
    if(eng && length) {
        CContext context;
        int prior=rtl?length:0;
        if(eng->PrepareMatch(text,length,start,&context)) {
            while(true) {
                auto m=eng->Match(&context);
                if(!m.IsMatched()) break;
                const int a=m.GetStart(),b=m.GetEnd();
                if(a<0||b<a||b>length)break;
                if(manyResults) {results.emplace_back(r,m); continue;}
                const int first=split?(rtl?b:prior):a, last=split?(rtl?prior:a):b;
                if(last>first) pieces.emplace_back(text+first,last-first);
                prior=rtl?a:b;
                if(limit && pieces.size()>=size_t(limit)) break;
            }
        }
        if(split && (!limit || pieces.size()<size_t(limit))) {
            if(rtl && prior>0)pieces.emplace_back(text,prior);
            if(!rtl && prior<length)pieces.emplace_back(text+prior,length-prior);
        }
        if(rtl && split)std::reverse(pieces.begin(),pieces.end());
        r.cursor=-1;
    }
    if(manyResults)out.m_pAryData=array(results.size(),true,[&](size_t i){return box(std::move(results[i]));});
    else out.m_pAryData=array(pieces.size(),false,[&](size_t i){return output(pieces[i],wide);});
}
}
void invoke(int id,Value* out,int count,Value* args) noexcept {
    Value result{};
    try { run(id,result,count,args); }
    catch(...) {result={};edk::host::report_error("DEELX: command failed");}
    if(out)*out=result;
}
}
