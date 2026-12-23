#include "library.hpp"
#include <cstring>
#include <limits>
#include <new>

namespace bt {
namespace {
using Value = abi::mdata_inf;
using Byte = abi::byte_t;
using edk::host::free;

// EDK composite records are packed. The receiver stores one platform integer.
#pragma pack(push,1)
struct Task {
    char *file, *folder, *name;
    std::uintptr_t server, peer, other;
    int active, maximum;
    Byte* resume;
};
struct Global {
    int per_host, first, last, choke, idle, kind;
    char* proxy;
    int port;
    char *user, *password;
    int server_timeout, peer_timeout;
};
struct FileInfo {
    char *trackers, *comment, *creator, *name;
    std::int64_t size;
    int piece, count;
    void *lengths, *names;
    char* hash;
    double created;
};
#pragma pack(pop)
static_assert(sizeof(Task)==7*sizeof(void*)+8);
static_assert(sizeof(FileInfo)==7*sizeof(void*)+24);
static_assert(sizeof(Global)==3*sizeof(void*)+36);

const char* str(const char* p) { return p ? p : ""; }
const char* text(const Value& v) { return v.m_dtDataType==abi::sdt_null ? "" : str(v.m_pText); }
char* clone(const char* p) {
    if (!p) return nullptr;
    auto result=edk::host::clone_text(p);
    if (!result && *p) throw std::bad_alloc();
    return result;
}
std::span<const Byte> binary(const Byte* p) {
    if (!p) return {};
    int header[2];
    std::memcpy(header,p,8);
    if (header[0]!=1 || header[1]<=0) return {};
    return {p+8,static_cast<size_t>(header[1])};
}
Bytes bytes(const Byte* p) {
    const auto v=binary(p);
    return {v.begin(),v.end()};
}
bool store(Byte** target, const Bytes& data) {
    if (!target) return false;
    Byte* copy=data.empty() ? nullptr : edk::host::clone_bin(data);
    if (!copy && !data.empty()) return false;
    free(*target);
    *target=copy;
    return true;
}

template<class T> T* array(size_t n) {
    if (n>(INT32_MAX-8)/sizeof(T)) throw std::bad_alloc();
    const size_t len=8+n*sizeof(T);
    auto p=static_cast<int*>(edk::host::alloc(len));
    if (!p) throw std::bad_alloc();
    std::memset(p,0,len);
    p[0]=1;
    p[1]=static_cast<int>(n);
    return reinterpret_cast<T*>(p+2);
}
template<class T> T* items(void* p) { return reinterpret_cast<T*>(static_cast<int*>(p)+2); }
int length(void* p) { return p ? static_cast<int*>(p)[1] : 0; }
void clear(FileInfo& f) {
    free(f.trackers); free(f.comment); free(f.creator); free(f.name); free(f.hash);
    free(f.lengths);
    for (int i=0; i<length(f.names); ++i) free(items<char*>(f.names)[i]);
    free(f.names);
    f={};
}
void clear(Task& t) {
    free(t.file); free(t.folder); free(t.name); free(t.resume);
    t={};
}
void assign(FileInfo& f, const Info& in) {
    f={};
    try {
        f.trackers=clone(in.trackers.c_str());
        f.comment=clone(in.comment.c_str());
        f.creator=clone(in.creator.c_str());
        f.name=clone(in.name.c_str());
        f.hash=clone(in.hash.c_str());
        f.size=in.bytes; f.piece=in.piece_size; f.count=in.count; f.created=in.created;
        auto sizes=array<std::int64_t>(in.sizes.size());
        f.lengths=reinterpret_cast<int*>(sizes)-2;
        auto names=array<char*>(in.names.size());
        f.names=reinterpret_cast<int*>(names)-2;
        for (size_t i=0;i<in.sizes.size();++i) sizes[i]=in.sizes[i];
        for (size_t i=0;i<in.names.size();++i) names[i]=clone(in.names[i].c_str());
    } catch (...) { clear(f); throw; }
}
Info copy(const FileInfo& f) {
    Info in;
    in.trackers=str(f.trackers); in.comment=str(f.comment); in.creator=str(f.creator);
    in.name=str(f.name); in.hash=str(f.hash);
    in.bytes=f.size; in.piece_size=f.piece; in.count=f.count; in.created=f.created;
    for (int i=0;i<length(f.lengths);++i) in.sizes.push_back(items<std::int64_t>(f.lengths)[i]);
    for (int i=0;i<length(f.names);++i) in.names.emplace_back(str(items<char*>(f.names)[i]));
    return in;
}
void copy_task(Task& dest, const Task& src) {
    dest={};
    try {
        dest.file=clone(src.file); dest.folder=clone(src.folder); dest.name=clone(src.name);
        dest.server=src.server; dest.peer=src.peer; dest.other=src.other;
        dest.active=src.active; dest.maximum=src.maximum;
        if (src.resume && !(dest.resume=edk::host::clone_bin(binary(src.resume)))) throw std::bad_alloc();
    } catch (...) { clear(dest); throw; }
}

void run(int slot, Value& out, int n, Value* a) {
    if (!a || n<1) return;
    auto self=a[0].m_pCompoundData;
    switch (slot) {
    case 10: case 11: case 12: {
        if (!self) return;
        auto& f=*static_cast<FileInfo*>(self);
        if (slot==10) assign(f,{});
        else if (slot==12) clear(f);
        else if (n>=2 && a[1].m_pCompoundData && self!=a[1].m_pCompoundData)
            assign(f,copy(*static_cast<FileInfo*>(a[1].m_pCompoundData)));
        return;
    }
    case 13: {
        auto p=static_cast<FileInfo*>(edk::host::alloc(sizeof(FileInfo)));
        if (!p) return;
        try {
            Info info;
            try { info=inspect(text(a[0])); }
            catch (const std::exception&) { /* Return an empty, destructible record. */ }
            assign(*p,info);
        } catch (...) { free(p); throw; }
        out.m_pCompoundData=p;
        return;
    }
    case 14:
        out.m_int=n<5 ? -1 : make(a[0].m_dtDataType ? a[0].m_int : 2,text(a[1]),text(a[2]),
            text(a[3]),a[4].m_int,n>=6 ? text(a[5]) : "",n>=7 && a[6].m_dtDataType ? text(a[6]) : nullptr);
        return;
    case 15: case 16: case 17: {
        if (!self) return;
        auto& t=*static_cast<Task*>(self);
        if (slot==15) { t={}; t.active=5; t.maximum=10; }
        else if (slot==17) clear(t);
        else if (n>=2 && a[1].m_pCompoundData && self!=a[1].m_pCompoundData)
            copy_task(t,*static_cast<Task*>(a[1].m_pCompoundData));
        return;
    }
    case 20: {
        const auto g=edk::get_compound_param<Global>(a[0]);
        if (g) out.m_bool=configure({g->per_host,g->first,g->last,g->choke,g->idle,g->kind,
            str(g->proxy),g->port,str(g->user),str(g->password),g->server_timeout,g->peer_timeout});
        return;
    }
    case 22: {
        if (n<6 || !a[3].m_pInt || !a[4].m_pInt64 || !a[5].m_ppBin) return;
        *a[3].m_pInt=0;
        *a[4].m_pInt64=0;
        store(a[5].m_ppBin,{});
        Request req{text(a[0]),text(a[1]),text(a[2])};
        if (n>=7 && a[6].m_dtDataType) req.other=a[6].m_dwSubCodeAdr;
        const auto result=recheck(req);
        if (!store(a[5].m_ppBin,result.resume)) return;
        *a[3].m_pInt=result.percent;
        *a[4].m_pInt64=result.bytes;
        out.m_bool=1;
        return;
    }
    }
    if (!self) return;
    auto& id=*static_cast<Handle*>(self);
    switch (slot) {
    case 0: case 27: id=create(); break;
    case 1: { const Handle old=id; id=0; destroy(old); break; }
    case 2:
        if (n>=2) {
            const auto t=edk::get_compound_param<Task>(a[1]);
            if (t) out.m_bool=start(id,{str(t->file),str(t->folder),str(t->name),t->server,t->peer,
                                        t->other,t->active,t->maximum,bytes(t->resume)});
        }
        break;
    case 3: out.m_bool=pause(id); break;
    case 4: out.m_bool=resume(id,n>=2 && a[1].m_dtDataType ? bytes(a[1].m_pBin) : Bytes{}); break;
    case 5: out.m_bool=stop(id); break;
    case 6: out.m_bool=add(id,n>=2 ? text(a[1]) : "",n>=3 ? a[2].m_int : 0); break;
    case 7: out.m_bool=reduce(id); break;
    case 8: case 9: out.m_int=rate(id,slot==9); break;
    case 18: case 19: if (n>=2) out.m_bool=limit(id,slot==19,a[1].m_int); break;
    case 21:
        if (n>=2) {
            Bytes record;
            const bool ok=snapshot(id,record);
            out.m_bool=store(a[1].m_ppBin,record) && ok;
        }
        break;
    case 23: out.m_intptr=id; break;
    case 24: out.m_bool=stopped(id); break;
    case 26: if (n>=2) out.m_bool=tracker(id,text(a[1]),n>=3 && a[2].m_dtDataType ? a[2].m_int : 6969); break;
    }
}
}
void dispatch(int slot, Value* result, int argc, Value* args) noexcept {
    Value out{};
    try { run(slot,out,argc,args); }
    catch (...) {
        out={};
        if (slot==14) out.m_int=-2;
    }
    if (result) *result=out;
}
}
