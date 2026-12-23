#pragma once
#include <edk/abi.hpp>
#include "easyc/types.hpp"

namespace easyc::codegen {
static_assert(edk::abi::UnitPropertyDataType(edk::abi::PropertyKind::Int) == edk::abi::sdt_int);
static_assert(edk::abi::UnitPropertyDataType(edk::abi::PropertyKind::Text) == edk::abi::sdt_text);
static_assert(edk::abi::UnitPropertyDataType(edk::abi::PropertyKind::Font) == edk::abi::kFontDataType);
inline u32 propertyType(int kind) { return edk::abi::UnitPropertyDataType(kind); }
inline u32 propertyType(edk::abi::PropertyKind kind) { return edk::abi::UnitPropertyDataType(kind); }
} // namespace easyc::codegen
