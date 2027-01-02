#include "sema_test_helpers.hpp"

namespace easyc::tests::sema {

int g_failures = 0;
int g_checks = 0;

u8 Tb(Tok t) { return eobjparse::program::TokenByte(t); }

void AppendU16(edk::bytes& out, u16 v) {
    out.push_back(static_cast<u8>(v & 0xFFu));
    out.push_back(static_cast<u8>((v >> 8) & 0xFFu));
}

void AppendU32(edk::bytes& out, u32 v) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<u8>((v >> (8 * i)) & 0xFFu));
}

edk::bytes Var(u32 id) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, id);
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

edk::bytes VarMember(u32 id, u32 memberId, u32 ownerType) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, id);
    out.push_back(Tb(Tok::MemberAccess));
    AppendU32(out, memberId);
    AppendU32(out, ownerType);
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

edk::bytes Number(double v) {
    edk::bytes out{Tb(Tok::NumberLiteral)};
    u8 raw[sizeof(double)] = {};
    std::memcpy(raw, &v, sizeof(double));
    out.insert(out.end(), raw, raw + sizeof(double));
    return out;
}

edk::bytes Call(u8 tag, u32 cmd, const std::vector<edk::bytes>& args,
                u16 lib, u32 receiver, u16 flags) {
    edk::bytes out{tag};
    AppendU32(out, cmd);
    AppendU16(out, lib);
    AppendU16(out, flags);
    AppendU32(out, 0);
    AppendU32(out, 0);
    if (receiver) {
        const auto ref = Var(receiver);
        out.insert(out.end(), ref.begin() + 1, ref.end());
    } else {
        out.push_back(Tb(Tok::NoCallTarget));
    }
    for (const auto& a : args)
        out.insert(out.end(), a.begin(), a.end());
    out.push_back(Tb(Tok::ArgumentsEnd));
    return out;
}

edk::bytes CallStmt(u32 cmd, const std::vector<edk::bytes>& args,
                    u16 lib, u32 receiver, u16 flags) {
    return Call(Tb(Tok::CallStatement), cmd, args, lib, receiver, flags);
}

edk::bytes CallExpr(u32 cmd, const std::vector<edk::bytes>& args,
                    u16 lib, u32 receiver) {
    return Call(Tb(Tok::CallExpression), cmd, args, lib, receiver);
}

edk::bytes CallResult(u32 cmd, u16 lib) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, eobjparse::program::kCallResultReferenceId);
    out.push_back(Tb(Tok::ArrayIndexBegin));
    const auto expr = CallExpr(cmd, {}, lib);
    out.insert(out.end(), expr.begin(), expr.end());
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

easyc::program::Variable MakeVar(u32 id, const char* name, u32 type, u16 flags) {
    easyc::program::Variable v;
    v.id = id;
    v.name = name;
    v.type = type;
    v.flags = flags;
    v.decoded = true;
    return v;
}

eobjparse::sections::ExtendedAttribute MakeAttr(u32 tid, u32 oid, AttrKind k, std::string n, std::string v) {
    eobjparse::sections::ExtendedAttribute a;
    a.targetId = tid;
    a.ownerId = oid;
    a.targetKind = k;
    a.name = std::move(n);
    a.value = std::move(v);
    return a;
}

bool HasDiag(const std::vector<easyc::Diagnostic>& ds, std::string_view code,
             easyc::Severity sev, std::string_view needle) {
    return std::ranges::any_of(ds, [&](const auto& d) {
        return d.code == code && d.severity == sev &&
               (needle.empty() || d.message.find(needle) != std::string::npos);
    });
}

void SetStmts(easyc::program::Handler& h, const std::vector<edk::bytes>& rows) {
    h.code.statements.clear();
    h.code.offsets.clear();
    for (const auto& r : rows) {
        h.code.offsets.push_back(static_cast<u32>(h.code.statements.size()));
        h.code.statements.insert(h.code.statements.end(), r.begin(), r.end());
    }
}

Fixture MakeFixture(std::vector<edk::bytes> stmts) {
    Fixture f;
    for (const auto& s : stmts)
        f.code.insert(f.code.end(), s.begin(), s.end());

    easyc::program::Assembly a;
    a.id = kAssemblyId;
    a.name = "程序集1";
    f.model.assemblies.push_back(std::move(a));

    easyc::program::Handler h;
    h.id = kHandlerId;
    h.assembly = kAssemblyId;
    h.name = "测试子程序";
    h.argumentVariables.push_back(MakeVar(kParamId, "参数", kIntType));
    h.code.statements = edk::bytes(f.code.data(), f.code.size());
    f.model.handlers.push_back(std::move(h));
    return f;
}

} // namespace easyc::tests::sema
