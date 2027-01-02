// 分析层单元测试：变量索引、调用图、类继承方法表与可达性（含屏蔽标志、置入代码虚表保留、模块入口隔离）

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include <edk/bytes.hpp>
#include "easyc/program/calls.hpp"
#include "easyc/program/classes.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/variables.hpp"
#include "easyc/project/reachability.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';           \
        }                                                                        \
    } while (false)

using easyc::program::Assembly;
using easyc::program::CallKind;
using easyc::program::ClassModel;
using easyc::program::Handler;
using easyc::program::ProgramModel;
using easyc::program::Variable;
using easyc::u16;
using easyc::u32;
using easyc::u8;
using Tok = eobjparse::program::Token;

constexpr u32 kIntType = 0x80000301u;
u8 Byte(Tok t) { return eobjparse::program::TokenByte(t); }
void AppendU16(edk::bytes& o, u16 v) { o.push_back(u8(v)); o.push_back(u8(v >> 8)); }
void AppendU32(edk::bytes& o, u32 v) { for (int i = 0; i < 4; ++i) o.push_back(u8(v >> (8 * i))); }

edk::bytes Chain(u32 id) {
    edk::bytes o{Byte(Tok::ReferenceBegin)}; AppendU32(o, id); o.push_back(Byte(Tok::ReferenceEnd)); return o;
}
edk::bytes SubAddr(u32 id) { edk::bytes o{Byte(Tok::SubprogramAddress)}; AppendU32(o, id); return o; }
edk::bytes NoTarget() { return {Byte(Tok::NoCallTarget)}; }

edk::bytes Stmt(u8 tag, u32 cmd, u16 lib, const edk::bytes& target,
                const std::vector<edk::bytes>& args = {}, u16 flags = 0) {
    edk::bytes o{tag};
    AppendU32(o, cmd); AppendU16(o, lib); AppendU16(o, flags); AppendU32(o, 0); AppendU32(o, 0);
    o.append(target);
    for (const auto& a : args) o.append(a);
    o.push_back(Byte(Tok::ArgumentsEnd));
    return o;
}
edk::bytes CallStmt(u32 cmd, u16 lib, const edk::bytes& target = NoTarget(),
                    const std::vector<edk::bytes>& args = {}, u16 flags = 0) {
    return Stmt(Byte(Tok::CallStatement), cmd, lib, target, args, flags);
}
edk::bytes CallExpr(u32 cmd, u16 lib, const std::vector<edk::bytes>& args = {}) {
    return Stmt(Byte(Tok::CallExpression), cmd, lib, NoTarget(), args);
}
edk::bytes BodyStmt() { return CallStmt(52, 0); }
edk::bytes CommentBody() { return CallStmt(0, 0xFFFF); }

Variable MakeVar(u32 id, const char* name, u32 type, u8 dims = 0) {
    Variable v; v.id = id; v.name = name; v.type = type; v.dimensions = dims; return v;
}

eobjparse::sections::SystemInfo MakeSys(eobjparse::sections::CompileTarget t) {
    eobjparse::sections::SystemInfo s; s.target = t; s.charset = easyc::text::Charset::Utf8; return s;
}

struct Builder {
    ProgramModel model;
    Assembly& AddAsm(u32 id, const char* name, u32 base, std::vector<u32> members) {
        Assembly a; a.id = id; a.name = name; a.baseClass = base; a.members = std::move(members);
        model.assemblies.push_back(std::move(a));
        return model.assemblies.back();
    }
    Handler& AddHandler(u32 id, u32 asmId, const char* name, edk::bytes stream = BodyStmt()) {
        Handler h; h.id = id; h.assembly = asmId; h.name = name; h.resultType = kIntType;
        h.code.statements = std::move(stream);
        model.handlers.push_back(std::move(h));
        return model.handlers.back();
    }
};

// 1. 变量索引（低 24 位回退、先到优先）、接收者类型与调用图（含嵌套/方法/取地址/坏语句）
void TestVariablesAndCallGraph() {
    Builder b;
    b.AddAsm(0x09010000u, "程序集", 0, {});
    b.model.globals.push_back(MakeVar(0x05010001u, "全局", kIntType));
    b.model.assemblies[0].variableList.push_back(MakeVar(0x15010002u, "集变", kIntType));
    constexpr u32 kA = 0x04010001u, kB = 0x04010002u, kC = 0x04010003u, kCb = 0x04010007u, kObj = 0x25010005u;
    b.AddHandler(kB, 0x09010000u, "B", {});
    b.AddHandler(kC, 0x09010000u, "C", {});
    b.AddHandler(kCb, 0x09010000u, "回调", {});

    edk::bytes s = CallStmt(kB, 0xFFFE);
    s.append(CallStmt(kC, 0xFFFE, Chain(kObj)));
    s.append(CallStmt(kB, 0xFFFE, NoTarget(), {CallExpr(kB, 0xFFFE), SubAddr(kCb)}));
    s.append(CommentBody());
    auto& hA = b.AddHandler(kA, 0x09010000u, "A", s);
    hA.argumentVariables.push_back(MakeVar(0x25010003u, "参", kIntType));
    hA.localVariables.push_back(MakeVar(kObj, "对象", 0x49010001u));

    const auto vars = easyc::program::BuildVariableIndex(b.model);
    CHECK(vars.Entries().size() == 4 && vars.Find(0x00010005u) != nullptr && vars.Find(0xDEADBEEFu) == nullptr);
    easyc::program::Argument recv; recv.kind = easyc::program::Argument::Kind::Variable; recv.id = kObj;
    CHECK(easyc::program::ReceiverType(vars, recv) == 0x49010001u);

    const auto graph = easyc::program::BuildCallGraph(b.model, easyc::text::Charset::Utf8, vars);
    CHECK(graph.failures.empty() && graph.sites.size() == 4 && graph.addressTaken.size() == 1 &&
          graph.addressTaken[0].handlerId == kCb);
    CHECK(std::ranges::any_of(graph.sites, [](const auto& x) {
        return x.hasReceiver && x.command == kC && x.receiverType == 0x49010001u;
    }));
    CHECK(std::ranges::any_of(graph.sites, [](const auto& x) { return x.kind == CallKind::Nested && x.command == kB; }));

    // 截断语句流记录 failure
    Builder broken;
    broken.AddAsm(0x09010000u, "程序集", 0, {});
    broken.AddHandler(0x04010009u, 0x09010000u, "坏", {0x6A});
    const auto bg = easyc::program::BuildCallGraph(broken.model, easyc::text::Charset::Utf8,
                                                   easyc::program::BuildVariableIndex(broken.model));
    CHECK(bg.failures.size() == 1 && bg.failures[0].handlerId == 0x04010009u);
}

// 2. 类继承扁平方法表（4EDEE0 覆盖）、空注释构造忽略（4E9860）与虚调用目标
void TestClassModel() {
    constexpr u32 kBase = 0x49010001u, kRect = 0x49010002u, kEll = 0x49010003u;
    constexpr u32 kDrawB = 0x04010010u, kColB = 0x04010011u, kInitB = 0x04010012u, kDtorB = 0x04010013u;
    constexpr u32 kDrawR = 0x04010014u, kInitR = 0x04010015u, kDrawE = 0x04010016u;
    Builder b;
    b.AddAsm(kBase, "图形", 0, {kDrawB, kColB, kInitB, kDtorB});
    b.AddAsm(kRect, "矩形", kBase, {kDrawR, kInitR});
    b.AddAsm(kEll, "椭圆", kBase, {kDrawE});
    b.AddHandler(kDrawB, kBase, "绘画"); b.AddHandler(kColB, kBase, "取颜色");
    b.AddHandler(kInitB, kBase, "_初始化"); b.AddHandler(kDtorB, kBase, "_销毁");
    b.AddHandler(kDrawR, kRect, "绘画"); b.AddHandler(kInitR, kRect, "_初始化", CommentBody());
    b.AddHandler(kDrawE, kEll, "绘画");

    const auto cls = ClassModel::Build(b.model, easyc::text::Charset::Utf8);
    const auto* rect = cls.Find(kRect);
    CHECK(cls.Classes().size() == 3 && rect && rect->methods.size() == 2 &&
          rect->methods[0].handlerId == kDrawR && rect->methods[1].handlerId == kColB);
    CHECK(rect->initializeId == 0 && cls.ConstructorChain(kRect) == std::vector<u32>{kInitB} &&
          cls.DestructorChain(kRect) == std::vector<u32>{kDtorB});
    CHECK(cls.VirtualTargets(kBase, kDrawB).size() == 3 &&
          cls.VirtualTargets(kRect, kDrawR) == std::vector<u32>{kDrawR});

    // 模块目标全可达
    const auto modSys = MakeSys(eobjparse::sections::CompileTarget::WindowsModule);
    const auto modReach = easyc::project::AnalyzeReachability(b.model, cls, easyc::text::Charset::Utf8, &modSys, nullptr);
    CHECK(modReach.allReachable && modReach.unreachable.empty());
}

// 3. 可达性核心规则：控制台（构造/虚方法/取地址）、窗体事件、外部导入、降级与屏蔽标志 0x20
void TestReachabilityCoreAndMasking() {
    // 控制台：入口 -> A -> obj.取颜色(虚分发+构造) + &回调；死函数不可达
    {
        constexpr u32 kBase = 0x49010001u, kRect = 0x49010002u;
        constexpr u32 kMain = 0x04020001u, kA = 0x04020002u, kDead = 0x04020003u, kCb = 0x04020004u;
        constexpr u32 kInit = 0x04020005u, kCol = 0x04020006u, kColR = 0x04020007u, kObj = 0x25020001u;
        Builder b;
        b.AddAsm(0x09010000u, "程序集", 0, {});
        b.AddAsm(kBase, "图形", 0, {kInit, kCol});
        b.AddAsm(kRect, "矩形", kBase, {kColR});
        b.AddHandler(kInit, kBase, "_初始化"); b.AddHandler(kCol, kBase, "取颜色");
        b.AddHandler(kColR, kRect, "取颜色"); b.AddHandler(kDead, 0x09010000u, "死");
        b.AddHandler(kCb, 0x09010000u, "回调");
        b.AddHandler(kA, 0x09010000u, "A", CallStmt(kCol, 0xFFFE, Chain(kObj)))
            .localVariables.push_back(MakeVar(kObj, "对象", kBase, 1));
        edk::bytes ms = CallStmt(kA, 0xFFFE);
        ms.append(CallStmt(0x71, 0, NoTarget(), {SubAddr(kCb)}));
        b.AddHandler(kMain, 0x09010000u, "_启动子程序", ms);

        const auto sys = MakeSys(eobjparse::sections::CompileTarget::WindowsConsole);
        const auto r = easyc::project::AnalyzeReachability(
            b.model, ClassModel::Build(b.model, easyc::text::Charset::Utf8), easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(!r.allReachable && !r.degraded && r.reachable.count(kInit) && r.reachable.count(kColR) &&
              r.reachable.count(kCb) && r.unreachable == std::vector<u32>{kDead});
    }

    // 窗体事件、外部模块（0x0C 区间 / ExternalDeclarations）、无入口降级
    {
        Builder b;
        b.AddAsm(0x19010001u, "窗口集", 0, {});
        b.AddHandler(0x04030001u, 0x19010001u, "__启动窗口_创建完毕");
        b.AddHandler(0x04030002u, 0x19010001u, "未达");
        eobjparse::sections::ProgramResource res;
        auto& f = res.forms.emplace_back();
        f.id = 0x52010001u; f.record.assemblyId = 0x19010001u; f.name = "_启动窗口";
        f.units.emplace_back().id = f.id; f.units[0].name = f.name;
        const auto sys = MakeSys(eobjparse::sections::CompileTarget::WindowsForm);
        const auto cls = ClassModel::Build(b.model, easyc::text::Charset::Utf8);
        const auto r = easyc::project::AnalyzeReachability(b.model, cls, easyc::text::Charset::Utf8, &sys, &res);
        CHECK(r.reachable.count(0x04030001u) == 1 && r.reachable.count(0x04030002u) == 0);
        // 无入口资源时保守全可达（降级）
        const auto deg = easyc::project::AnalyzeReachability(b.model, cls, easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(deg.allReachable && deg.degraded);
    }
    {
        Builder b;
        b.AddAsm(0x09010000u, "宿主", 0, {});
        b.AddAsm(0x09000100u, "模块", 0, {0x08000100u});
        b.AddHandler(0x04050001u, 0x09010000u, "_启动子程序");
        b.AddHandler(0x08000100u, 0x09000100u, "模块函数");
        const auto cls = ClassModel::Build(b.model, easyc::text::Charset::Utf8);
        const auto sys = MakeSys(eobjparse::sections::CompileTarget::WindowsConsole);
        const std::set<u32> extH{0x08000100u}, extA{0x09000100u};
        easyc::project::ExternalDeclarations ext{&extH, &extA};
        const auto r = easyc::project::AnalyzeReachability(b.model, cls, easyc::text::Charset::Utf8, &sys, nullptr, nullptr, &ext);
        CHECK(r.externalHandlers == 1 && r.unreachable.empty());
        // 模块 0x0C 区间与导入 _启动子程序不劫持宿主
        b.model.importedHandlerIds.insert(0x08000100u);
        b.model.handlers[1].name = "_启动子程序";
        const auto r2 = easyc::project::AnalyzeReachability(b.model, cls, easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(r2.reachable.count(0x04050001u) == 1 && r2.reachable.count(0x08000100u) == 0);
    }

    // 屏蔽语句 (flags=0x20) 及屏蔽 循环判断首 配对的循环尾均不入可达集
    {
        constexpr u32 kMain = 0x04010001u, kLive = 0x04010002u, kMasked = 0x04010003u, kDeadTail = 0x04010004u;
        edk::bytes body = CallStmt(kMasked, 0xFFFE, NoTarget(), {}, 0x20);
        body.append(Stmt(Byte(Tok::LoopBegin), 60, 0, NoTarget(), {}, 0x20));
        body.append(CallStmt(kLive, 0xFFFE));
        body.push_back(Byte(Tok::LoopBodyEnd));
        body.append(Stmt(Byte(Tok::LoopTail), 61, 0, NoTarget(), {CallExpr(kDeadTail, 0xFFFE)}));
        Builder b;
        b.AddAsm(0x09010000u, "宿主", 0, {kMain, kLive, kMasked, kDeadTail});
        b.AddHandler(kMain, 0x09010000u, "_启动子程序", body);
        b.AddHandler(kLive, 0x09010000u, "活"); b.AddHandler(kMasked, 0x09010000u, "蔽");
        b.AddHandler(kDeadTail, 0x09010000u, "废尾");
        const auto sys = MakeSys(eobjparse::sections::CompileTarget::WindowsConsole);
        const auto r = easyc::project::AnalyzeReachability(
            b.model, ClassModel::Build(b.model, easyc::text::Charset::Utf8), easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(r.reachable.count(kLive) == 1 && r.reachable.count(kMasked) == 0 && r.reachable.count(kDeadTail) == 0);
    }
}

// 4. 置入代码类构造保留 COM 虚表槽、多态派生虚表保留、且绝不泄漏未实例化死派生类
void TestNativeMachineCodeVtableRetention() {
    const auto sys = MakeSys(eobjparse::sections::CompileTarget::WindowsConsole);

    // 共享含置入代码的基类构造：仅已实例化派生类保留前 3 个 COM 槽，死派生类不泄漏
    {
        constexpr u32 kBase = 0x49010100u, kLive = 0x49010110u, kDead = 0x49010120u;
        constexpr u32 kMain = 0x04010001u, kDeadFn = 0x04010002u, kBCtor = 0x04010101u;
        constexpr u32 kQi = 0x04010111u, kAdd = 0x04010112u, kRel = 0x04010113u, kExt = 0x04010114u, kDAdd = 0x04010121u;
        Builder b;
        b.AddAsm(0x09010000u, "宿主", 0, {kMain, kDeadFn});
        b.AddAsm(kBase, "Base", 0xFFFFFFFFu, {kBCtor});
        b.AddAsm(kLive, "Live", kBase, {kQi, kAdd, kRel, kExt});
        b.AddAsm(kDead, "Dead", kBase, {kDAdd});
        b.AddHandler(kMain, 0x09010000u, "_启动子程序").localVariables.push_back(MakeVar(0x05010001u, "l", kLive));
        b.AddHandler(kDeadFn, 0x09010000u, "死").localVariables.push_back(MakeVar(0x05010002u, "d", kDead));
        b.AddHandler(kBCtor, kBase, "_初始化", CallStmt(656, 0));
        b.AddHandler(kQi, kLive, "查询接口"); b.AddHandler(kAdd, kLive, "addref");
        b.AddHandler(kRel, kLive, "RELEASE"); b.AddHandler(kExt, kLive, "Extra");
        b.AddHandler(kDAdd, kDead, "AddRef");

        const auto r = easyc::project::AnalyzeReachability(
            b.model, ClassModel::Build(b.model, easyc::text::Charset::Utf8), easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(r.reachable.count(kQi) && r.reachable.count(kAdd) && r.reachable.count(kRel) &&
              !r.reachable.count(kExt) && !r.reachable.count(kDAdd));
    }

    // 外部置入代码函数接收基类参数 / 直接调用多态派生类的置入代码方法：保留全部虚表槽，不泄漏死派生类与普通类多余槽
    {
        constexpr u32 kHost = 0x09010000u, kMain = 0x04010001u, kFill = 0x04010003u, kDist = 0x04010004u;
        constexpr u32 kBase = 0x49010200u, kLive = 0x49010210u, kDead = 0x49010220u, kPlain = 0x49010230u;
        constexpr u32 kLCtor = 0x04010210u, kLM5 = 0x04010216u, kDM5 = 0x04010226u, kPCtor = 0x04010230u, kPUn = 0x04010234u;
        Builder b;
        b.AddAsm(kHost, "宿主", 0, {kMain, kFill, kDist});
        b.AddAsm(kBase, "引擎", 0xFFFFFFFFu, {});
        b.AddAsm(kLive, "LiveRng", kBase, {kLCtor, 0x04010211u, 0x04010212u, 0x04010213u, kLM5});
        b.AddAsm(kDead, "DeadRng", kBase, {kDM5});
        b.AddAsm(kPlain, "Plain", 0xFFFFFFFFu, {kPCtor, 0x04010231u, 0x04010232u, 0x04010233u, kPUn});
        auto& mh = b.AddHandler(kMain, kHost, "_启动子程序", CallStmt(kFill, 0xFFFE));
        mh.localVariables = {MakeVar(0x05010201u, "rng", kLive), MakeVar(0x05010202u, "str", kPlain)};
        b.AddHandler(kFill, kHost, "填充", CallStmt(656, 0)).argumentVariables.push_back(MakeVar(0x25010204u, "e", kBase));
        b.AddHandler(kDist, kHost, "Dist");
        b.AddHandler(kLCtor, kLive, "_初始化", CallStmt(656, 0));
        b.AddHandler(0x04010211u, kLive, "AddRef"); b.AddHandler(0x04010212u, kLive, "Release");
        b.AddHandler(0x04010213u, kLive, "Seed"); b.AddHandler(kLM5, kLive, "Uniform", CallStmt(kDist, 0xFFFE));
        b.AddHandler(kDM5, kDead, "Uniform");
        b.AddHandler(kPCtor, kPlain, "_初始化", CallStmt(656, 0));
        b.AddHandler(0x04010231u, kPlain, "AddRef"); b.AddHandler(0x04010232u, kPlain, "Release");
        b.AddHandler(0x04010233u, kPlain, "Len"); b.AddHandler(kPUn, kPlain, "Unused");

        const auto r = easyc::project::AnalyzeReachability(
            b.model, ClassModel::Build(b.model, easyc::text::Charset::Utf8), easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(r.reachable.count(kLM5) && r.reachable.count(kDist) && !r.reachable.count(kDM5) &&
              r.reachable.count(0x04010233u) && !r.reachable.count(kPUn));
    }

    // 根类普通方法调用外部含置入代码辅助函数（如精易模块 类_取内部方法地址）：须保留该类全部虚表回调槽
    {
        constexpr u32 kHost = 0x09010000u, kMain = 0x04010001u, kGetAddr = 0x04010002u;
        constexpr u32 kCls = 0x49010300u, kInit = 0x04010301u, kSubProc = 0x04010302u;
        Builder b;
        b.AddAsm(kHost, "宿主", 0, {kMain, kGetAddr});
        b.AddAsm(kCls, "类_超列", 0xFFFFFFFFu, {kSubProc, kInit});
        auto& mh = b.AddHandler(kMain, kHost, "_启动子程序", CallStmt(kInit, 0xFFFE, Chain(0x05010301u)));
        mh.localVariables.push_back(MakeVar(0x05010301u, "lbk", kCls));
        b.AddHandler(kGetAddr, kHost, "类_取内部方法地址", CallStmt(656, 0));
        b.AddHandler(kInit, kCls, "表项_初始化", CallStmt(kGetAddr, 0xFFFE));
        b.AddHandler(kSubProc, kCls, "子类化回调");

        const auto r = easyc::project::AnalyzeReachability(
            b.model, ClassModel::Build(b.model, easyc::text::Charset::Utf8), easyc::text::Charset::Utf8, &sys, nullptr);
        CHECK(r.reachable.count(kInit) == 1 && r.reachable.count(kGetAddr) == 1 && r.reachable.count(kSubProc) == 1);
    }
}

}  // namespace

int main() {
    TestVariablesAndCallGraph();
    TestClassModel();
    TestReachabilityCoreAndMasking();
    TestNativeMachineCodeVtableRetention();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
