#pragma once

// 复用 eobjparse::program 窗口事件绑定与运行期窗口资源序列化，兼容原有 PackageForm* 别名。

#include "easyc/types.hpp"
#include "eobjparse/program/form_serializer.hpp"
#include "eobjparse/program/token.hpp"

using easyc::i8;
using easyc::i16;
using easyc::i32;
using easyc::i64;
using easyc::u8;
using easyc::u16;
using easyc::u32;
using easyc::u64;
using eobjparse::program::Token;
using eobjparse::program::TokenByte;

using PackageFormBytes = edk::bytes;
using PackageFormParameter = eobjparse::program::FormEventParameter;
using PackageFormEvent = eobjparse::program::FormEventDesc;
using PackageFormTypeEvents = eobjparse::program::FormTypeEvents;
using PackageFormHandler = eobjparse::program::FormHandlerDesc;
using PackageFormUnit = eobjparse::program::FormUnitPayload;
using PackageSourceForm = eobjparse::program::FormSource;

inline u32 PackageFormGet(const PackageFormBytes& b, u32 at) {
    return eobjparse::program::detail::GetU32(b, at);
}
inline void PackageFormSet(PackageFormBytes& b, u32 at, u32 n) {
    eobjparse::program::detail::SetU32(b, at, n);
}
inline bool PackageFormSpecial(u32 id) { return edk::ids::IsMenuItemId(id); }

inline u32 PackageFormZEnd(const PackageFormBytes& b, u32 at) {
    while (at < b.size() && b[at]) ++at;
    if (at == b.size()) throw "Truncated form string";
    return at + 1;
}
inline u32 PackageFormCWndAt(const PackageFormBytes& b) {
    return PackageFormZEnd(b, PackageFormZEnd(b, static_cast<u32>(edk::form::kNameOffset)));
}
inline u32 PackageFormEventCountAt(const PackageFormBytes& b) {
    edk::form::UnitRecordSpans spans{};
    if (!edk::form::ParseUnitRecordSpans(b.data(), b.size(), spans))
        throw "Invalid form unit record";
    return static_cast<u32>(spans.afterTagOffset + edk::form::kUnitAfterTagEventCountOffset);
}
inline u32 PackageFormSpecialHandlerAt(const PackageFormBytes& b) {
    edk::form::MenuRecordSpans spans{};
    if (!edk::form::ParseMenuRecordSpans(b.data(), b.size(), spans))
        throw "Invalid form menu record";
    return static_cast<u32>(spans.tailOffset + edk::form::kMenuTailHandlerOffset);
}

using eobjparse::program::BindFormEvents;
using eobjparse::program::SerializeForms;
